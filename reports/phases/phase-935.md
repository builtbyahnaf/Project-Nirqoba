# Phase 0.935-beta — User Destructors and the Drop Interface

Release label `0.931-beta` -> `0.935-beta`. A struct can now name its own
teardown, and every CDMM destruction site runs it before the compiler's own
teardown.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | `FunctionDecl::is_destructor` and the AST marking | `compiler/include/nirqoba/Frontend/Ast.h` |
| 2 | Destructor marking in the `impl` desugaring | `compiler/lib/Frontend/Parser.cpp` |
| 3 | Explicit `self` in an impl method signature | `compiler/lib/Frontend/Parser.cpp` |
| 4 | Built-in `Drop` interface (signature synthesized by Sema) | `compiler/lib/Sema/TypeChecker.cpp` |
| 5 | Destructor signature enforcement | `compiler/lib/Sema/TypeChecker.cpp` |
| 6 | Manual-call rejection (`value.drop()`) | `compiler/lib/Sema/TypeChecker.cpp` |
| 7 | Destructor registry and `is_drop_interface` / `find_destructor` | `Sema/TypeChecker.h`, `Sema/TypeChecker.cpp` |
| 8 | Deferred cleanup carries the user destructor | `compiler/include/nirqoba/TIR/Builder.h` |
| 9 | Destruction order: user body first, then the field walk | `compiler/lib/TIR/Builder.cpp` |
| 10 | Return moves the value instead of destroying it | `compiler/lib/TIR/Builder.cpp` |
| 11 | Owned parameters are destroyed where the callee's frame ends | `compiler/lib/TIR/Builder.cpp` |
| 12 | Interface table entry calls the destructor before releasing the object | `compiler/lib/TIR/Builder.cpp` |
| 13 | Payload packs carry the destructor symbol | `TIR/IR.h`, `TIR/Builder.cpp` |
| 14 | Arena / pool / shared registries run the destructor | `compiler/lib/Lowering/TirToMlir.cpp` |
| 15 | Runtime registration entry points | `runtime/include/nirqoba/runtime/{cdmm,allocator}.h` |
| 16 | Runtime records and ordering (destructor before field teardowns) | `runtime/src/allocator_windows.cpp` |

## Syntax

```nirqoba
struct Tracker {
    int id;
}

impl Drop for Tracker {
    void function drop() {
        print(self.id);
    }
}
```

`Drop` is built in: the compiler declares it with one method, and a program only
implements it. The receiver is the implicit `borrow mut self` every impl method
receives, so `function drop()` is the whole signature; `function drop(borrow mut
self)` also parses, naming the receiver the block would otherwise insert.

## Sema rules

- **The signature is fixed.** `drop` returns nothing and takes no parameters
  beyond its receiver. Both violations are reported at the method.
- **`Drop` cannot be declared.** `interface Drop { ... }` and `trait Drop { ... }`
  are rejected; the name belongs to the language.
- **The method must be named `drop`.** An implementation that provides anything
  else is refused with the exact body to write.
- **The destructor is not an ordinary method.** It is recorded in the
  destructor catalog and deliberately kept out of the type's method table, so
  `value.drop()` is not a call that resolves. Asking for it reports that the
  destructor runs with the value's lifetime and cannot be called directly —
  calling it and then letting the scope end would destroy the value twice.
- **The implementation still counts as an `impl`.** `Drop for T` is recorded in
  the impl catalog, so metadata and bounds that ask about it answer true.

## CDMM integration

The drop walk itself did not change shape: a type with a destructor simply has
one more thing to run at the top of it. That single insertion point is shared by
every path that already destroyed a value:

- **Scope exit and early return** — the cleanup registered for the binding runs
  the destructor, then the field walk, then clears the slot.
- **Loop bodies** — each iteration's binding is destroyed at the end of that
  iteration.
- **Failed `attempt`** — the block's live bindings are destroyed before the
  failure arm runs, so the destructor runs there too.
- **Owned parameters** — the callee's frame ends by destroying what it was
  handed, exactly as it does for a local.
- **Return** — the returned local is moved to the caller. The frame skips that
  binding's cleanup, because the bits that leave the frame are now the caller's
  value.
- **Interface-owned objects** — the table's drop entry (slot 0) calls the
  destructor on the object pointer before releasing the object's storage.
- **Arena, pool and shared payloads** — the allocation site registers the
  destructor with the registry that owns the storage
  (`nrq_cdmm_arena_register_drop`, `nrq_cdmm_pool_register_drop`,
  `nrq_memory_shared_register_drop`). Both arena and pool registries run newest
  first and the destructor is registered after the field records, so the program
  sees the payload before its fields are released. A shared payload runs its
  destructor in the final release, which is the release that also runs the field
  teardowns and unregisters the collector root; a release that only decrements
  the count leaves it alone.

The destructor crosses into the runtime as an opaque context, the same way a
first-class function pointer does: the compiler takes the address of an internal
trampoline (`__nrq_trampoline_<drop symbol>`) because a `func.func` is not
addressable from the LLVM dialect.

## Limits

- A destructor runs for the value's *own* destruction. A field whose type
  implements `Drop` is not destroyed by the outer aggregate's walk unless it
  also owns managed storage; a collection that holds values must destroy them
  from its own `drop` body.
- Values are still copied where the language copies them (`let b = a;`, a
  by-value argument). Each copy is its own value and runs the destructor once,
  which is the same rule an aggregate with an `owned` field already follows.
- Generic struct instances keep the destructor of their declaration's target
  name; a bound on `Drop` is not part of the generic bound syntax.

## Fixtures

Eleven positive fixtures cover scope order, declaration order, early return,
loops, a failed `attempt`, parameters, return transfer, destruction before field
release, an interface-owned object, a shared payload and an arena payload. Five
negative fixtures cover a valued return, an extra parameter, a manual call, a
hand-written `Drop` declaration and a missing `drop` method.
