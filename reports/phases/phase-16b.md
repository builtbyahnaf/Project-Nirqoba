# Macro Phase 16b — Error Handling Syntax (`is`, `attempt`, `fetch_error`)

**Version:** `0.861-beta` -> `0.872-beta`
**Baseline:** clean tree after Macro Phase 16a
**Date:** 30 November 2026

## 1. Scope delivered

| Step | Deliverable | Status |
|---|---|---|
| 1 | `is` operator: parse, validate, payload extraction bound to the true branch | Delivered |
| 2 | `attempt` + `fetch_error` + `error_type` + `OR` + `default`: parse and check | Delivered |
| 2 | Exhaustiveness and terminality rules | Delivered |
| 3 | `fallback` and CFG lowering with a shared result slot | Delivered |
| 4 | Integration fixtures for every case in the brief | Delivered |
| 4 | Version bump to `0.872-beta` | Delivered |

## 2. `is`

```nirqoba
if (file_res is Option.Some(Config conf)) {
    server.start(conf);          // 'conf' exists only here
} else {
    print("no config");
}
```

* **AST** — `IsExpr` carries the subject, the written `Type.Variant`, and the payload
  binding list (reusing `SwitchPatternBinding`, the node `switch` arms already use).
* **Sema** — the subject must be an ADT; the written owner must name that ADT (by base
  name for a generic ADT); the variant must exist on it; and the binding count must
  match the payload arity. A mismatched explicit binding type is reported against the
  declared payload type. The resolved discriminator is stored on the node.
* **Branch scope** — `check_if` pushes a scope and declares the bindings before the true
  branch is checked; the existing restore of the incoming symbol table removes them
  before the else branch, so `return conf;` after the `if` is an undeclared variable.
* **Lowering** — `tir.adt_tag` + `tir.const_int` + `tir.binary.eq` produces the
  condition. When the test binds a payload, `lower_expression` is *not* called twice:
  the `if` lowering keeps the subject value, and the true edge projects each payload
  with `tir.adt_project` into an alloca that lives in the branch's own scope.

Payload bindings are views of storage the tested value still owns; the branch does not
take ownership and schedules no destruction for them.

## 3. `attempt` / `fetch_error`

```nirqoba
let int value = attempt read_value(mode) fetch_error {
    error_type FileDoesNotExist: fallback 7;
    error_type AccessDenied OR SecurityRejected: fallback 9;
};
```

* **AST** — `AttemptExpr` (subject + arms) and `FallbackStmt`. An arm is a variant-name
  list plus a statement or block, and is marked `default` when it routes the rest.
* **Sema** — the subject must be an ADT with `Ok(T)` and `Err(E)` payload variants. The
  error type may be a payload-carrying ADT (variants from the ADT) or a payload-free
  enum (variants from the enum catalog); a type with no variants is told to use
  `error_type default`.
  * Exhaustiveness: every variant not covered by an arm needs a `default`; each missing
    variant is reported at the `attempt`.
  * Duplicates, unknown variants, and a second `default` are rejected.
  * Every arm runs with `error : E` declared in its own scope.
  * Terminality: an arm whose body can fall through is rejected
    (`statement_can_fall_through`, which now also treats `panic(...)` and `fallback` as
    leaving control).
  * `fallback` outside an attempt is rejected, and its value must be the attempt's `T`.
* **Lowering** — one result alloca; `tir.adt_tag` on the subject selects the success
  edge, which projects the Ok payload into the slot and branches to the merge. The error
  edge projects the `Err` payload into an `error` alloca, then routes by discriminator:
  an ADT error reads `tir.adt_tag`, a payload-free enum compares the loaded value
  itself. Each tag gets its own `tir.branch_cond`, so `A OR B` sends both
  discriminators to the same arm without materialising a boolean. `fallback` stores its
  value into the slot and branches to the merge, so the merge point always loads a fully
  initialized result. Each arm is lowered in its own scope with `error` bound; an arm
  that reaches its end without branching is given a branch to the merge rather than
  falling into the next arm's block.

## 4. Tests

Positive: `is_operator_payload` (payload extraction, the `None` edge, a payload-free
variant), `attempt_fetch_error` (an `OR` arm, a second arm, and the Ok path; expected
`41`, `9`, `7`).

Negative: `is_binding_out_of_scope`, `is_unknown_variant`, `attempt_non_exhaustive`,
`attempt_arm_falls_through`, `fallback_outside_attempt`.

## 5. Known boundaries

* The grouped form `attempt { ... } fetch_error { ... }` (with `yield`, statement and
  expression blocks, and the nested-bubbling rules) is specified in
  `project_context/Error_Handling_in_Nirqoba.md` section 4 but is **not implemented**
  in this release. Only the inline form `attempt <expr> fetch_error { ... }` exists.
* `Result` must be the source-declared ADT (`enum Result<T, E> { Ok(T), Err(E) }`). The
  earlier built-in `Result<T, E>` struct box (`Type::result_type`) is a different
  representation and is not accepted by `attempt`; the checker says so by naming the type
  it received.
* `fallback` is a statement, so it is the last thing an arm does; an arm may not compute
  after yielding.
* Payload and `error` bindings are views: moving out of them or destroying them is not
  supported in this phase, because the Result value remains the owner.
* `is` is supported in `if` conditions. Using it as a bare boolean elsewhere works
  (it is an ordinary `bool` expression), but there is no binding support outside `if`,
  where there is no branch to scope the payload to.
