# Phase 0.972-beta — Result Payloads and Type Ergonomics

Release label `0.969-beta` -> `0.972-beta`.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | `unwrap`/`unwrap_err` consume the box: slot emptied, cleanup disabled | `compiler/lib/TIR/Builder.cpp` |
| 2 | A live `Result` binding releases its variant through a real `aggregate.owned_drop` call | `compiler/lib/TIR/Builder.cpp` |
| 3 | The ADT destructor drops the payload as a nested value, running its `Drop` first | `compiler/lib/Lowering/TirToMlir.cpp` |
| 4 | `list_dir` answers `Result<List<string_owned>, int>` | `lib/std/file.nrqba` |
| 5 | `file_operations` lists whole directories | `tests/integration/positive/file_operations` |
| 6 | `type Name = Target;` parsing and transparent substitution | `Frontend/Token.*`, `Frontend/Parser.*` |
| 7 | `Add`, `Sub`, `Eq` are built-in operator interfaces | `Sema/TypeChecker.cpp`, `Sema/TypeChecker.h` |
| 8 | `a + b`, `a - b`, `a == b` rewrite into the trait method call | `Sema/TypeChecker.cpp`, `TIR/Builder.cpp`, `Frontend/AST.h` |
| 9 | Fixtures: collection payload, transparent alias, operator traits | `tests/integration/positive/` |

## Verification

- `nirqoba --version`: `0.972-beta (Phase 16)`.
- Unit suite: green.
- Integration suite: green, including the three new fixtures.

## Not in this release

Generic interface type parameters (`interface Into<T>`) are still rejected; only
generic `impl` blocks over generic types are accepted. Interface dispatch,
generic functions and generic structs are unchanged. `Eq` covers `==` only;
`!=` continues to compare byte-for-byte.
