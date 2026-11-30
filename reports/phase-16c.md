# Macro Phase 16c — Grouped Attempt Blocks & Error Routing

**Version:** `0.872-beta` -> `0.883-beta`
**Baseline:** `85987fb1` (clean tree, Phase 16b)
**Date:** 30 November 2026

## 1. Scope delivered

| Step | Deliverable | Status |
|---|---|---|
| 1 | `attempt { ... } fetch_error { ... }` parsing | Delivered |
| 1 | `resolve <expr>;` keyword, AST node and parsing | Delivered |
| 2 | Bubbling: `attempt <expr>;` inside a block routes to that block's handler | Delivered |
| 2 | `resolve` type agreement with the block's value type | Delivered |
| 2 | `goto` boundary rejection (in, out, and inside a block) | Delivered |
| 3 | `resolve` lowered as a store plus a branch to the block's merge point | Delivered |
| 3 | Bubbling lowered as a conditional branch to the block's dispatch label | Delivered |
| 4 | Integration fixtures, version bump, this report | Delivered |

## 2. Syntax

```nirqoba
let int total = attempt {
    let int a = attempt step(mode);      // unwraps, or jumps to fetch_error
    let int b = attempt step(0);
    resolve a + b;                       // the block's value
} fetch_error {
    error_type AccessDenied: fallback 100;
    error_type FileDoesNotExist OR ParseError: return -1;
};
```

`attempt { ... }` is recognised before the expression form, so the two never compete.
Inside a block, a bare `attempt <expr>` (no `fetch_error`) is a new third form of
`AttemptExpr`; outside one it is rejected with a message naming both ways to get a
handler. `resolve` is contextual: `resolve(0)` stays a call to a function of that name.

## 3. Semantics

* **Error type inference.** A group's `E` is the error type of its `attempt` statements.
  They must all agree; a disagreeing one is reported at that statement. Arms are then
  checked against `E` with the same exhaustiveness, duplicate, unknown-variant, `OR`
  and implicit `error` rules as the inline form; the arm checker is shared
  (`check_attempt_arms`).
* **Value type.** The first `resolve` sets the block's type; every later one must match.
  A block with no `resolve` is a statement group and has type `void`.
* **Terminality is form-dependent.** The inline form's arms must produce the assigned
  value, so they must end in `fallback`, `resolve`, `return` or `panic`. A grouped
  block's arm may instead fall out of the handler, which is exactly what "continues at
  the statement after the block" means in the specification.
* **A block with no fallible operation** is legal (a plain grouping scope producing a
  `resolve` value); spelling a handler for it is rejected as unreachable.
* **`goto`.** A jump may not leave a block, may not enter one from outside, and may not
  be used inside one at all in this release, because any such jump would skip the
  routing the block builds. `resolve`, `fallback` and nested blocks are the supported
  ways to move within it.

## 4. Lowering

Each grouped block owns a result slot, an error slot, a dispatch label and a merge
label. An `attempt <expr>` inside it emits the same tag test as the inline form; its
success edge unwraps the payload, its failure edge stores the `Err` payload into the
block's error slot and branches to the dispatch label. `resolve` and `fallback` both
store into the result slot and branch to the merge, so the value is initialized on
every path that reaches the statement after the block. The variant chain and arm bodies
are shared with the inline form (`lower_attempt_routing`), so `A OR B`, `default` and
per-enum-value routing are implemented once.

A block with no bubbles skips the error slot and dispatch entirely.

## 5. Tests

Positive: `grouped_attempt_resolve` (`20`, `100`, `-1` from success, `fallback` and a
propagating `return`), `grouped_attempt_nested` (inner recovers to `7`, outer adds `3`;
a `Fatal` inner error returns from the function), `grouped_attempt_statement`
(handler falls through, execution continues), `grouped_attempt_arm_resolve`
(`resolve` inside an arm as well as in the body).

Negative: `grouped_attempt_goto_boundary`, `resolve_outside_group`.

## 6. Known boundaries

* No `goto` inside a grouped block (see above).
* A group's error type comes only from its own `attempt <expr>` statements; there is no
  type annotation on `fetch_error`, so an empty handler with unreachable arms is a
  diagnostic rather than an annotation-driven check.
* `resolve`/`fallback` values are stored into one slot; an owned aggregate produced on
  several paths is not released separately per path, because the slot is written only
  on the path that reaches the merge.
* The inline form still requires arms to terminate; a mixed form (inline attempt whose
  arm falls through) is rejected as before.
