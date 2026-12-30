# Source-Aware Readonly and Tracked Working Values

**Status:** implemented and validated on Windows x64 in `1.029-beta`. No
Linux-specific validation was done for this phase; the runtime source is
portable C++ and is listed for both Windows and Linux builds.

Source-aware readonly adds two related tools:

1. `readonly T&` is a zero-copy, non-owning, read-only borrow of a local value.
2. `T working = readonly source` is an independently mutable, tracked working
   value. It shares the source's bytes until the first local write, then uses
   copy-on-write (COW) and reports source conflicts.

It works independently of the concurrency runtime and does not change
existing ownership, HMMM/CDMM cleanup or concurrency behavior.

## Syntax

### Read-only borrow

```nrqba
var Point p = Point { x: 1, y: 2 };
readonly Point& view = p;       // view is bound to p for this scope
print(view.x);                  // reads go straight to p
p.x = 5;
print(view.x);                  // 5: no copy was made

int function read_point(readonly Point& value) {
    return value.x;
}
print(read_point(view));        // pass an existing readonly reference
print(read_point(&p));          // or pass &source when no working shares p
```

`readonly T&` takes no ownership. It cannot mutate the source, cannot be
reassigned to another source, and cannot be returned from a function. It is
allowed as a local declaration type and as a function parameter type. Element
indexing works for `readonly T[N]&` with the existing bounds check.

### Tracked working value

```nrqba
var Point source = Point { x: 1, y: 2 };
Point working = readonly source;        // type-first form
// var Point working = readonly source; // explicit var form
print(working.x);                       // reads source bytes directly
print(working.hasChanges());             // false
working.x = 9;                          // first write copies lazily
print(working.hasChanges());             // true
print(source.x);                        // still 1
print(working.commit());                // true: copies back to source
print(source.x);                        // 9
```

The initializer `readonly source` is valid only in a declaration. The source
must be a mutable local `var` binding and cannot itself be a tracked working
value.

### Supported and unsupported types

Supported tracked types are plain value types:

- scalar values (integers, unsigned integers, floats, `bool`, `char`)
- enums
- fixed arrays (including nested fixed arrays)
- tuples
- structs whose fields are recursively supported plain values
- non-owned `string` values

Unsupported tracked types are rejected at compile time with a clear
diagnostic: dynamic arrays and owned arrays, ADTs/enums with owning payloads,
owned/shared/borrowed pointers, tasks, channels and function values. Owned
resources with `Drop` behavior are not trackable.

Nested structs, fixed arrays, tuples and strings can all be read and mutated
through a working value. Mutating a nested field, array element or tuple
element copies the whole working value on the first write.

## Tracked Working Semantics

Every tracked working value has a hidden compiler-managed handle:

```text
{ source_ptr, source_version*, baseline_version, owned_ptr, size, dirty }
```

The source has a hidden per-source `uint64` version slot. Direct writes to a
source local (assignment, compound assignment, increment/decrement, nested
element/field assignment) increment that version.

| Operation | Clean working value | Locally modified working value | Result |
|---|---|---|---|
| Read | Reads source bytes live | Reads private COW bytes | No copy |
| `hasChanges()` | `false` | `true` | Returns dirty state |
| `updated()` | `true` only while the source version equals the baseline | `false` | True when clean and in sync |
| `update()` / `refresh()` | Pulls source state and resets the baseline; returns `true` | If the source changed, returns `false` and changes nothing; otherwise discards local changes and returns `true` | Conflict-safe refresh |
| `commit()` | Adopts the current source version; returns `true`; no copy | If the source changed since the copy-on-write baseline, returns `false` and changes nothing; otherwise copies working bytes to the source, increments the source version, frees the private copy and returns `true` | Conflict-safe write-back |
| `detach()` | Copies current bytes into a new plain `T` value, releases the handle and frees any private copy | Same | Consumes the working binding |

Other rules:

- A clean working value shares the source's live bytes. If the source changes
  while the working value is clean, reads immediately see the new value and
  `updated()` returns `false` until `refresh()`, `update()`, or `commit()`
  adopts the current source version.
- The first local write copies the current source bytes into private storage
  and adopts the current source version as its baseline. A source change made
  before the first write is therefore not a conflict; only changes after the
  copy-on-write baseline cause conflict.
- A successful `commit()` increments the source version. Other working values
  on the same source now report a conflict if they are dirty, and readonly
  views see the committed bytes immediately.
- `detach()` returns a plain value independent of the source. The working
  binding is consumed: any later use is a compile-time error. A detached value
  can be modified without tracking overhead.
- Handles are released deterministically on every scope exit, loop iteration,
  early return and `detach()`. `nrq_ro_live_handles()` and
  `nrq_ro_live_owned_bytes()` are runtime diagnostics used by tests and
  benchmarks; a clean working value contributes zero owned bytes.

## Compile-Time Rules and Diagnostics

- Writing through a readonly reference is rejected: `cannot write through
  immutable borrowed pointer 'view'` (`NRQ3015`).
- Reassigning a readonly reference is rejected: `cannot reassign readonly
  reference 'view'; it is bound to its source for its whole scope` (`NRQ3014`).
- An immutable `let` source is rejected: `readonly source 'source' must be a
  mutable 'var' binding` (`NRQ3015`).
- A working value cannot be a source: `source 'first' is itself a tracked
  working value; detach it before using it as a readonly source` (`NRQ3015`).
- Unsupported tracked types report: `type '...' cannot be tracked as a
  readonly working value; plain value types ... are supported` (`NRQ3015`).
- Using `readonly source` outside a declaration reports: `'readonly source' is
  only valid as the initializer of a readonly reference or tracked working
  declaration` (`NRQ3015`).
- Using a working value after `detach()` reports: `working value 'work' was
  detached; assign the value returned by detach() before using it` (`NRQ3033`).
- Taking the address of a source while a working value shares it reports:
  `cannot take the address of 'source' while a tracked working value shares its
  storage` (`NRQ3015`). Address-taking is allowed again once the working
  binding's scope has exited.
- Tracking a source whose address was already taken reports: `cannot track
  'source' as a readonly working value because its address was taken earlier;
  create the working value before borrowing the source` (`NRQ3015`). Such a
  pointer alias could write to the source without bumping its hidden version.
- Calling `detach()` on a working binding declared outside a loop is rejected
  when the call is inside a loop: `cannot detach tracked working value '...'
  inside a loop; the loop could detach it more than once`. A working value
  declared and detached inside the same loop is allowed.
- A second `detach()` reports: `working value '...' was already detached; it
  cannot be used again` (`NRQ3033`). Branch merges conservatively OR-merge
  may-be-detached and address-taken state, so using a value after detaching it
  in one arm of an `if` is rejected.
- Capturing a tracked working value in a closure reports: `cannot capture
  tracked working value '...'; detach it to a plain value or pass a readonly
  reference to the closure instead` (`NRQ3015`). Capturing a readonly
  reference and dereferencing it in the closure remains supported.
- A readonly reference return type is rejected: `readonly reference return type
  'readonly T&' is not supported; ... cannot escape through a return`.
- Storing a readonly reference in a struct field is rejected: `'readonly T&' is
  only supported for local declarations and function parameters, not struct
  fields`.
- A working struct value does not expose user methods through the working
  binding in this phase; call plain value operations after `detach()` or use
  fields directly.

## Compiler and Runtime Changes

- `compiler/lib/Frontend/Parser.cpp` parses `readonly T&` types and
  `readonly source` initializers.
- `compiler/lib/Sema/TypeChecker.cpp` checks trackability, source mutability,
  nested lvalue writes, readonly-reference mutation/reassignment, lifecycle
  use-after-detach and readonly parameters.
- `compiler/lib/TIR/Builder.cpp` emits hidden source-version and working-handle
  slots, source version bumps, handle cleanup, `readonly.*` operations, and
  protected address-of rules.
- `compiler/lib/Lowering/TirToMlir.cpp` maps `readonly.*` calls to the runtime
  `nrq_ro_*` ABI.
- `runtime/src/readonly.cpp` and
  `runtime/include/nirqoba/runtime/readonly.h` implement handle creation,
  shared reads, lazy copy-on-write, dirty/updated/conflict checks, refresh,
  commit, detach, destruction and diagnostic live counters.

Readonly references are tracked as borrowed, non-owning TIR values and are not
destroyed. Working values are plain values with a compiler-managed hidden
handle; no existing owned/shared resource is embedded in a working value.
HMMM/CDMM ownership is preserved.

## Tests and Benchmarks

- Positive integration fixtures: `readonly_borrow`, `readonly_working_basic`,
  `readonly_working_nested`, `readonly_working_conflicts`,
  `readonly_working_lifecycle`, `readonly_working_details`.
- Negative fixtures: `readonly_borrow_field_mutation`,
  `readonly_borrow_index_mutation`, `readonly_borrow_reassign`,
  `readonly_expression_outside_declaration`, `readonly_return_type`,
  `readonly_working_address_of_source`,
  `readonly_working_alias_before_tracking`, `readonly_working_chained_source`,
  `readonly_working_closure_capture`, `readonly_working_detach_in_loop`,
  `readonly_working_detach_twice`, `readonly_working_source_immutable`,
  `readonly_working_struct_field`, `readonly_working_unsupported_type`,
  `readonly_working_use_after_detach`,
  `readonly_working_use_after_detach_branch`. On Windows all 6 positive, 16
  negative and 1 memory-model readonly fixtures passed (25/25 including two
  readonly-related MLIR cases).
- Memory-model fixture: `tests/memory_model/readonly_working_lifecycle`.
- Runtime unit tests: `tests/unit/readonly_runtime_test.cpp` (pointer sharing,
  lazy COW allocation, conflict behavior, detach, 1 MiB sharing/cleanup).
- Benchmark: `benchmarks/readonly/` (`main.nrqba`, `run_benchmark.py`,
  `results.json`, `README.md`). On the recorded Windows host, readonly borrow
  reads were `1.0162x` direct (same generated access; difference is run-to-run
  scheduling noise), clean working reads were `2.3340x` direct because each
  access resolves through the runtime handle, and 2,048-byte COW plus commit
  took `452.09` cycles per round. Clean owned bytes stayed `0`, peak COW owned
  bytes was exactly `2048`, and both live counters ended at `0`.

## Limitations

- Tracking is limited to local mutable plain values. It does not cover globals,
  dynamic arrays, owned resources, pointers, ADTs, channels, tasks or function
  values.
- Working struct user methods are not dispatched through the working binding;
  fields, fixed arrays and tuples are supported directly.
- Tracking handles and source version slots are not synchronized for data races
  with concurrent threads. Do not share a working value or its source across
  threads without external synchronization; this phase is independent of the
  concurrency runtime.
- Readonly references cannot escape a function, and the source address cannot
  be taken while a working value shares its storage.
- Clean working reads pay a runtime read-pointer call per access; the compiler
  does not currently cache the resolved pointer in a local register across a
  loop.
- Tracking does not add structural sharing of nested subobjects or reference
  counting. Each working value has at most one private full-value copy, made
  lazily on first write.
- No Linux-specific validation was performed for this phase, and the phase
  makes no Altair or cross-platform performance claim.
