# NVE Memory Safety Integration (Phase 8.1, 1.189-beta)

This document records the Phase 8.1 integration between NVE and Nirqoba's
Hybrid Memory Management Model (HMMM) / CDMM ownership model. It is updated as
the milestone is implemented; the authoritative qualification report is
`reports/nve-1.189-beta.md`.

## Baseline audit (starting commit 9f419ccd)

- Branch `main`, baseline `9f419ccd` (Phase 7 completion commit).
- Pre-existing unstaged user edits to `docs/TODO.md` and
  `docs/compiler/cli.md` were preserved untouched; the pre-existing
  `stash@{0}` was preserved untouched.
- No native Linux host or WSL distribution is available on this machine
  (`wsl.exe -l -v` reports that the Windows Subsystem for Linux is not
  installed). Native Linux qualification of 1.185-beta and 1.189-beta is
  therefore deferred with the exact steps recorded in `TODO_FOR_LINUX.md`.

### Existing memory-model mechanisms reused (no competing ownership model)

| Layer | Mechanism | Location |
|---|---|---|
| Ownership vocabulary | `ValueOwnership` categories `Trivial`, `Owned`, `Manual`, `Borrowed`, `MutableBorrowed`, `Shared`, `GcManaged`, `Raw`, `ArenaBound`, `Weak` | `compiler/include/nirqoba/Common/Type.h` |
| Expression ownership | `Expr::ownership()`, `Expr::transfers_ownership()` set by Sema | `compiler/include/nirqoba/Frontend/Ast.h` |
| Tracked bindings and diagnostics | Move/borrow/use-after-free checking, `NRQ3033` | `compiler/lib/Sema/TypeChecker.cpp` |
| TIR ownership records | `tir.move`, `tir.borrow`, `tir.end_borrow`, `tir.drop`, `tir.address_of`, lifetime and destruction obligations | `compiler/include/nirqoba/TIR/IR.h`, `compiler/lib/TIR/Builder.cpp` |
| Borrow and lifetime analyses | `verify_borrow_flow`, `LifetimeAnalysis` | `compiler/lib/TIR/BorrowFlow.cpp`, `compiler/lib/TIR/LifetimeAnalysis.cpp` |
| Memory API surface | `memory.allocate`, `memory.deallocate`, `memory.manual_allocate`, `memory.manual_release`, `memory.shared_allocate`, `memory.shared_release`, `memory.arena`, `memory.pool`, arena-scoped allocation | `compiler/lib/Sema/TypeChecker.cpp`, docs/memory* |
| NVE proof model | `ProofState`, `Obligation`, `FunctionVerification`, manifest V4 encoding | `compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp` |
| NVE static engine | Clause analysis, stable obligation ids, diagnostics `NRQ3050`-`NRQ3053` | `compiler/lib/NVE/StaticVerifier.cpp` |
| NVE runtime ABI | `nrq_nve_guard(int32_t, const char*, const char*, const char*)`, deterministic exit 70 with `NRQ3061` | `runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp` |

### Integration point

`TypeChecker::run_static_verification` runs `nve::StaticVerifier` and
`nve::ProvenanceEngine` over the typed AST. Phase 8.1 adds
`nve::MemorySafetyVerifier` to this same pipeline. It analyses only
functions that already carry an NVE verification record (functions containing
at least one verify clause), appends memory-safety obligations to that same
`FunctionVerification` table, and uses the existing proof-state vocabulary.
Ordinary programs without NVE clauses are not analysed and receive no new
obligations, metadata or diagnostics.

TIR lowering emits one `VerifyObligation` marker per obligation record (the
TIR verifier enforces this one-to-one invariant), and pipeline manifest
integrity compares the AST-level and TIR-level manifests. Memory obligations
therefore travel through the existing Phase 5-7 metadata pipeline unchanged.
