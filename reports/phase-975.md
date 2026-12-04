# Phase 0.975-beta — Generic Interfaces and Equality

Release label `0.972-beta` -> `0.975-beta`.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | `interface Into<T>` parses its type parameter list | `Frontend/Token.*`, `Frontend/Parser.*`, `Frontend/Ast.h` |
| 2 | Generic interfaces register as templates, not as plain interfaces | `Sema/TypeChecker.cpp`, `Sema/TypeChecker.h` |
| 3 | `impl Into<int> for Meters` instantiates the template and substitutes its parameters | `Sema/TypeChecker.cpp` |
| 4 | The instantiated methods are the ones the impl block is checked against | `Sema/TypeChecker.cpp` |
| 5 | `Into<int>` in an annotation names the instantiated interface | `Sema/TypeChecker.cpp` |
| 6 | `a != b` desugars to `!a.eq(b)` through `Eq` | `Sema/TypeChecker.cpp` |
| 7 | The `<`/`!=` rewrites lower as the method calls they became | `TIR/Builder.cpp` |
| 8 | Fixtures: generic interface dispatch, `!=`, state machine (kept for 0.972) | `tests/integration/positive/` |

## Verification

- `nirqoba --version`: `0.975-beta (Phase 16)`.
- Unit suite: green.
- Integration suite: green, including the two new fixtures.

## Not in this release

`async` class methods are still rejected. The receiver has to survive a suspension
as a machine field, and the CDMM does not allow a pointer field in an aggregate
yet; the diagnostic names that instead of the previous generic refusal.
