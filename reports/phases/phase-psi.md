# Phase Psi — V1.0 Stabilization

**Release label:** `0.927-psi` (from `0.918-beta`)
**Branch:** main
**Scope:** static interface tables, interface ownership and CDMM drop routing.

## 1. Static interface tables

`impl` lowering no longer builds a table at every coercion. `TirBuilder::lower_interface_value`
emits one `tir::OpKind::VtableRef` per coercion site; the operation names a module global and
carries its entries in slot order. `TirToMlir` materializes that global the first time it is
seen and returns its address:

```mlir
llvm.mlir.global internal constant @__nrq_vtable_Sized_Payload() {alignment = 8 : i64} : !llvm.array<2 x ptr> {
  %0 = llvm.mlir.undef : !llvm.array<2 x ptr>
  %1 = llvm.mlir.addressof @__nrq_trampoline___nrq_drop_Payload : !llvm.ptr
  %2 = llvm.insertvalue %1, %0[0] : !llvm.array<2 x ptr>
  ...
}
```

and the coercion itself is one `llvm.mlir.addressof`. Function addresses come from the same
trampoline a first-class function value uses, created once per target symbol.

Slot layout: **0 = drop entry**, then the interface's methods in declaration order, so a
dispatch site indexes `i + 1`.

`interface_dispatch_loop` coerces a value 20 000 times and dispatches through the table on
every pass; it prints `120000` and the emitted module holds exactly one table for the pair.

## 2. Interface ownership and the drop walk

- `TirBuilder::ensure_drop_function` creates one `__nrq_drop_<Type>` function per concrete
  type and module: it calls `memory.deallocate` with the object pointer. Its address is slot 0
  of every table that type appears in.
- A binding whose type is an interface and whose initializer is an allocation **call** owns
  the object, because no binding names it. Lowering registers an `__iface_drop` obligation for
  it; the scope exit loads the fat pointer, extracts the table, loads slot 0 and issues
  `CallIndirect(slot0, data_ptr)`.
- A coercion of a **named** binding leaves ownership with that binding, so nothing is released
  twice. A coercion of a stack value copies it into the interface's own frame slot, which no
  drop walks.

Evidence: the runtime's checked deallocator reported
`memory.deallocate received an invalid or already freed pointer` when a helper returned an
allocated object and the interface also owned it — the drop was executing. The shipped
fixture keeps one owner per object and runs clean.

`interface_drop_heap_lifetime` (passing, stdout `42 42 3 7`):

- interface over a named stack value dispatches,
- interface over an allocated temporary owns and releases it,
- the original named binding is still readable afterwards,
- a later allocation succeeds, so the earlier block was genuinely returned to the allocator.

## 3. Diagnostics

`memory.profiler.live_bytes()` returns the allocator snapshot the profiler already computed
(`nrq_memory_profiler_get_current_bytes`). It reports the profiler's tracked shards only, so
raw `memory.allocate` blocks are not visible to it; the drop fixture therefore relies on the
checked deallocator rather than a byte delta.

## 4. Verification

| Check | Result |
| --- | --- |
| `nirqoba_unit_tests.exe` | 581/581 |
| `python tests/run_tests.py --configuration RelWithDebInfo` | 854/854 |
| `nirqoba --version` | `nirqoba compiler version 0.927-psi (Phase 16)` |

New fixtures: `interface_drop_heap_lifetime`, `interface_dispatch_loop`.

## 5. Boundaries

- The drop entry releases the object's storage. Fields the object owns are walked by the
  type's own teardown wherever the object has a binding; an interface owns storage, not a
  nested ownership graph.
- Interfaces still do not coerce to a different interface, and a concrete local still cannot
  be returned as an interface.
