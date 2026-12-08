# Macro Phase 16a — User Generics and Algebraic Data Types

**Version:** `0.861-beta` (Phase 16)
**Baseline:** `0.847-beta` (Macro Phase 15)

## 1. Deliverables

| Step | Deliverable | Status |
|---|---|---|
| 1 | Generic `struct`/`enum` declarations and lazy monomorphization in Sema | Delivered |
| 2 | Payload-bearing enums, tagged-union layout, ADT TIR ops and MLIR lowering | Delivered |
| 3 | Runtime tag-switched CDMM drop-walks for ADTs | Delivered |
| 4 | Unit and integration fixtures, version bump to `0.861-beta` | Delivered |

Out of scope (Phase 16b): `attempt`, `fetch_error`, `fallback`, and the `is` operator.

## 2. Implementation Summary

* `Type`/`DataLayout`: `TypeKind::Adt`, `{ i32 tag, [N x unit] }` layout.
* `Parser`/`Ast`: generic parameters, payload variants, ADT switch patterns.
* `TypeChecker`: lazy instantiation of generic structs/enums, constructors, methods,
  exhaustive pattern switch, ownership of owning payloads.
* TIR: `AdtConstruct`, `AdtTag`, `AdtProject`; verifier, lifetime and borrow-flow support.
* `TirToMlir`: ADT layout, `__nrq_adt_drop_*`, `__nrq_adt_ptr_drop_*`,
  `__nrq_adt_retain_*`.

## 3. Verification

* **Unit suite:** `581/581` passed.
* **Integration suite:** `827/827` passed, including `generic_struct_monomorphization`,
  `adt_option_and_variants`, `adt_cdmm_drop_walk`, `adt_non_exhaustive_switch`, and
  `generic_arity_and_type_mismatch`.
