# Phase 0.939-beta — The `match` Expression

Release label `0.935-beta` -> `0.939-beta`. Dispatch becomes an expression: one arm
runs, its value is the value of the whole construct, and the arm that binds a
payload owns it.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | `match` keyword | `compiler/include/nirqoba/Frontend/Token.h`, `Token.cpp`, `Lexer.cpp` |
| 2 | `=>` arm arrow (`FatArrow`) | `compiler/include/nirqoba/Frontend/Token.h`, `Token.cpp`, `Lexer.cpp` |
| 3 | `MatchArm`, `MatchPatternBinding`, `MatchExpr` | `compiler/include/nirqoba/Frontend/Ast.h` |
| 4 | `Expr::Kind::Match` | `compiler/include/nirqoba/Frontend/Ast.h` |
| 5 | `parse_match` / `parse_match_arm` | `compiler/lib/Frontend/Parser.cpp`, `Parser.h` |
| 6 | `match` as a primary expression | `compiler/lib/Frontend/Parser.cpp` |
| 7 | `check_match`: subject, scope, guards, unification | `compiler/lib/Sema/TypeChecker.cpp` |
| 8 | Exhaustiveness for enums, ADTs, `bool` and open subjects | `compiler/lib/Sema/TypeChecker.cpp` |
| 9 | Payload ownership and subject move decision | `compiler/lib/Sema/TypeChecker.cpp` |
| 10 | Result ownership carried out of the selected arm | `compiler/lib/Sema/TypeChecker.cpp` |
| 11 | `lower_match`: result slot, test chain, merge label | `compiler/lib/TIR/Builder.cpp`, `Builder.h` |
| 12 | Payload projection and per-arm cleanup scope | `compiler/lib/TIR/Builder.cpp` |
| 13 | Guard lowering with arm unwinding on failure | `compiler/lib/TIR/Builder.cpp` |
| 14 | Payload handed back as the arm's value | `compiler/lib/TIR/Builder.cpp` |
| 15 | Unbound consuming subject released by its arm | `compiler/lib/TIR/Builder.cpp` |
| 16 | Generic instantiation clones a match | `compiler/lib/Sema/GenericInstantiation.cpp` |
| 17 | Closure capture rewriting reaches match bodies | `compiler/lib/Sema/TypeChecker.cpp` |
| 18 | Mutation detection reaches match bodies | `compiler/lib/Sema/TypeChecker.cpp` |
| 19 | AST printer spelling | `compiler/lib/Frontend/AstPrinter.cpp` |

## Syntax

```nirqoba
enum Shape {
    Circle(int),
    Rect(int, int),
    Point
}

int function area(Shape s) {
    return match s {
        Shape.Circle(r) if r > 0 => r * r * 3,
        Shape.Circle(r) => 0,
        Shape.Rect(w, h) => w * h,
        Shape.Point => 0
    };
}
```

`match` is an expression: it initializes a binding, returns, nests inside another
match and appears in an argument list. Patterns are a variant with optional
payload bindings, a unit variant, an enumerator (qualified or bare), a constant
(`1`, `-1`, `'x'`, `true`, `"text"`) or `_`.

## Sema

- The subject must be an integer, char, bool, string, enum or ADT.
- Each arm is checked from the state the match was entered with and opens its own
  scope, so payload bindings cannot escape and may shadow outer names.
- Every arm must produce the same type; that type is the match's type.
- A guard must be `bool`, and a guarded arm does not cover its pattern.
- An enum or ADT must name every variant, `bool` must name both values, and an
  open subject needs `_`. A wildcard after an unguarded wildcard is rejected as
  unreachable, as is any arm that follows one.
- A payload bound by value becomes an owner whose cleanup the arm runs; the
  subject is moved into the match when a binding reads its payload, so the source
  binding does not free it again.

## TIR and CDMM

- One result slot is the merge point; exactly one arm stores into it and the merge
  loads it. This is the shape the conditional expression already uses.
- ADT tests compare the subject's tag; enum, constant and text patterns compare
  the subject's value (text through `string.equals`).
- A guard runs inside its arm, after the payload was projected. A failed guard
  unwinds that arm's cleanups and branches to the next test, so a failed guard
  releases what it bound.
- An arm that binds nothing on a consuming subject releases the subject it
  selected; an arm that binds the payload owns it and releases it at arm exit.
- A payload returned as the arm's value transfers: the arm deactivates its cleanup
  and the receiving binding installs one, so the value is released exactly once.

## Fixtures

Thirteen positive fixtures: `match_enum_exhaustive`, `match_enum_explicit_values`,
`match_adt_payload_binding`, `match_guard_clause`, `match_wildcard_fallback`,
`match_nested_expression`, `match_call_subject`, `match_arm_scope_shadowing`,
`match_struct_result`, `match_pointer_payload`, `match_payload_ownership_transfer`,
`match_payload_drop_walk`, `match_payload_of_adt`.

Eleven negative fixtures: `match_missing_variant`, `match_enum_missing_variant`,
`match_open_subject_needs_wildcard`, `match_arm_type_mismatch`,
`match_binding_scope_escape`, `match_duplicate_pattern`, `match_guard_not_bool`,
`match_arm_after_wildcard`, `match_binding_arity_mismatch`,
`match_unknown_variant`, `match_pattern_type_mismatch`.

## Verification

- `nirqoba --version` -> `0.939-beta (Phase 16)`
- Unit suite: 581/581
- Integration suite: 912/912
