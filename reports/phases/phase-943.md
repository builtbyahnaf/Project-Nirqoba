# Phase 0.943-beta — Standard Collections and One Result

Release label `0.939-beta` -> `0.943-beta`. The standard library gains `List<T>`,
`HashMap<K, V>` and `Set<T>`, all written in `.nrqba`, and the two `Result`
representations become one: the enum the standard library declares.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | Canonical `enum Result<T, E> { Ok(T), Err(E) }` | `lib/std/result.nrqba` |
| 2 | Canonical `enum Option<T> { Some(T), None }` | `lib/std/option.nrqba` |
| 3 | `List<T>` over one owned block | `lib/std/collections/list.nrqba` |
| 4 | `HashMap<K, V>` with caller-supplied hashes | `lib/std/collections/hashmap.nrqba` |
| 5 | `Set<T>` over an open-addressed table | `lib/std/collections/set.nrqba` |
| 6 | Built-in `Result` box factory removed | `compiler/include/nirqoba/Common/Type.h`, `Type.cpp` |
| 7 | `Result<T, E>` resolves only from the standard library | `compiler/lib/Sema/TypeChecker.cpp` |
| 8 | `result.ok` / `result.err` build the enum | `compiler/lib/Sema/TypeChecker.cpp`, `TIR/Builder.cpp` |
| 9 | `?`, `is_ok`, `is_err`, `unwrap`, `unwrap_err` read the enum | `compiler/lib/TIR/Builder.cpp` |
| 10 | `lib` and `lib/std` are module search paths | `compiler/lib/Driver/CompilationPipeline.cpp` |
| 11 | Module-qualified generic types and variant patterns resolve | `compiler/lib/Sema/TypeChecker.cpp` |
| 12 | 8 result fixtures migrated to the standard enum | `tests/integration/...` |
| 13 | 4 new fixtures for one Result and the collections | `tests/integration/positive/...` |

## Syntax

```nirqoba
import result;
import list;

result.Result<int, string> function parse(int value) {
    if (value < 0) {
        return result.err("negative");
    }
    return result.ok(value);
}

int function twice(int value) {
    let int parsed = parse(value)?;
    return parsed * 2;
}
```

A collection is a header plus one owned block:

```nirqoba
var ptr list.List<int> numbers =
    memory.allocate<list.List<int>>(sizeof(list.List<int>));
(*numbers).items = memory.allocate<int>(sizeof(int) * 3);
(*numbers).len = 0;
(*numbers).cap = 3;
list.list_push<int>(numbers, 10);
```

## One Result

`Type::result_type` built a compiler-created box named `__nrq_result_…`, and an
annotated `Result<T, E>` silently fell back to it, so `attempt` (which requires a
source-declared enum) and `result.ok` (which built the box) rejected each other's
values. The box is gone:

- `Type::is_result()` answers for the ADT named `Result`, with or without its
  module qualifier, and `result_value_type()` / `result_error_type()` read the
  `Ok` and `Err` payloads from the enum's own variants.
- `resolve_aggregate_type` reports `'Result' is the standard library's enum` and
  points at `import result;` instead of synthesizing a box.
- `result.ok` and `result.err` lower to `tir.adt_construct` with the `Ok` or
  `Err` tag, exactly as `Result.Ok(value)` does, and a moved payload stops
  owning its source binding on both paths.
- `?` lowers to `tir.adt_tag`, a comparison against the `Ok` tag,
  `tir.adt_project` for the payload it carries forward, and an `Err` value for
  the caller built from the enclosing function's error type, with every deferred
  call and CDMM region exit run first.
- `is_ok`, `is_err`, `unwrap` and `unwrap_err` read the enum's tag and project
  the half they want; the unwrap failure paths keep the `panic` plus
  `unreachable` shape they had.

## Collections

- `List<T>` owns one block of `T` and records `len` and `cap`. The block belongs
  to the list, so the CDMM field walk releases it when the list dies: no `free`
  call and no destructor to write. `list_push` reports `false` into a full list
  instead of growing, because an owned field cannot be re-pointed at a bigger block
  from inside the program today.
- `HashMap<K, V>` and `Set<T>` are open-addressed tables in the same shape.
  Keys are compared with the language's own `==`, which is concrete by the time a
  call is instantiated. Hashing cannot be derived from `K` (there is no operator
  overloading), so the caller passes the hash; `hash_text`, `hash_int` and
  `hash_bool` cover the usual keys, and `TextMap<V>` fixes `K` to `string` so the
  hash is never written by hand.
- `map_get` and `list_get_checked` answer with `Option`, and the stdlib's own
  `map_contains`, `map_get_or` and `text_map_contains` read that answer with
  `match`.

## Limits recorded

- A generic `impl` is not a language feature yet (`unknown type 'Bag<T>' in 'impl
  Drop for Bag<T>'`), so a `List<T>` cannot declare `impl Drop for List<T>`.
  Its owned block is released by the CDMM field walk instead, which is the whole
  teardown a non-owning element type needs.
- An owned array may not contain elements that own allocations yet (`owned arrays
  cannot contain elements that own nested allocations yet`), so a list of
  `string_owned` is rejected. Element-wise teardown for an owning element type
  therefore has no collection to apply to today; `list_clear` forgets elements,
  and the block is released with the list.
- Capacity is fixed at construction and a full table reports the failure, because
  an owned field cannot be reallocated and re-pointed from inside the program.

## Verification

- Build: `build/run_build.bat` — clean.
- Unit: 581/581.
- Integration: 916/916 (Total: 916 | Passed: 916 | Failed: 0 | Skipped: 0).
- `nirqoba --version` reports `0.943-beta (Phase 16)`.
