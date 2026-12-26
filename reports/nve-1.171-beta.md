# NVE Phase 5 Completion Report — `1.171-beta`

**Milestone:** NVE Phase 5: Rejection Engine (`1.171-beta`)
**Branch:** `main`
**Starting commit:** `59581ada` (`docs(input): add 1.167-beta completion report`)
**Implementation ending commit:** `b0607e7d` (`docs: record 1.171-beta in
version log`); the final commit adds this report. Full milestone history:
`git log --oneline 59581ada..HEAD` (46 commits, including the final report
commit).
**Version:** release label `1.167-beta` -> `1.171-beta` (`NIRQOBA_VERSION_LABEL`
in `CMakeLists.txt` only); numeric project version remains `0.431.0`.
**Validated target:** Windows x64 (`x86_64-pc-windows-msvc`), LLVM/MLIR
`23.1.4`. Native Linux validation is deferred in `TODO_FOR_LINUX.md`; macOS is
out of scope.
**Out of scope and not started:** NVE Phase 6 provenance/taint, runtime/hybrid
verification, `assume`, runtime enforcement, proof certificates.

## 1. Exact syntax and semantics

### Accepted syntax

```
verify-statement ::= "verify" "{" verify-clause+ "}"
verify-clause    ::= ("require" | "assert" | "ensure" | "invariant" | "reject")
                     expression ";"
reject-statement ::= "reject" "{" forbid-clause+ "}"
forbid-clause    ::= "forbid" expression ";"
```

- `reject` and `forbid` conditions must have type `bool`.
- Placement follows local `require`/`assert` (`FunctionScope`, `Loop`,
  `ScopedBlock`); reject clauses are never a special entry assumption.
- `old(...)` and `result` are parsed in reject clauses so Sema reports a
  precise `NRQ3049` context error.
- `verify`/`reject` remain contextual keywords and can be ordinary identifiers.
- Standalone and embedded reject blocks are rejected in `async` functions
  (before the coroutine transform) and in `comptime` functions (`NRQ3049`).
- Unsupported forms are rejected explicitly with one `NRQ2022` (balanced block
  skipped where applicable): `verify runtime/hybrid`, `reject runtime/hybrid`,
  `forbid runtime/hybrid`, conditional `reject/forbid ... if|when`,
  operation-form `reject <expr> ...`, `forbid` inside `verify`, and `assume`.
  Static conditionality is expressed with ordinary `if`/loop control flow.
- Malformed/empty blocks and missing `;` report `NRQ2021`.

### Negative-proof semantics

A rejection clause asserts that its predicate `P` is **provably false** at the
clause point; the proof state describes whether that rejection is satisfied:

| Evaluation of `P` | Proof state | Result | Diagnostic |
|---|---|---|---|
| Proven false (`P` cannot hold) | `Proven` | Accepted; state refined with `P = false`; zero runtime code | — |
| Proven true (`P` holds) | `Contradicted` | Compilation fails | `NRQ3051`, failure category `forbidden_state` |
| Unknown / insufficient facts | `Unproven` | Compilation fails closed | `NRQ3050` |
| Unmodelable / impure / external / unsupported | `Unsupported` | Compilation fails closed, preserving the underlying category | `NRQ3052` |
| Unreachable clause point | `Proven` (vacuous, `reachable=false`) | Accepted and recorded | — |

- Outcome inversion in the verifier maps only `Proven`/`Contradicted`; an
  `Unproven` or `Unsupported` predicate is never inverted into a proof, even
  under negation.
- Reject clauses never receive the top-level `require` assumed-precondition
  exemption. An accepted rejection proof that depends on an assumed
  precondition inherits `TrustClassification::Assumed`.
- A callee summary containing reject clauses is usable only when every reject
  clause is `Proven`.
- Multi-clause reject blocks check every clause in order; branch refinement,
  early returns, loops, mutation tracking and alias/pointer-write invalidation
  apply before rejection checks exactly as for other local obligations.
- Rejected programs cannot compile as if verification succeeded; there is no
  warning-only or runtime-deferred path.

## 2. Compiler architecture and IR changes

- **AST/parser (`compiler/include/nirqoba/Frontend/Ast.h`, `Parser.h`,
  `compiler/lib/Frontend/Parser.cpp`, `AstPrinter.cpp`):**
  `VerifyClauseKind::Reject`, `VerifyStmt::is_standalone_reject()`/
  `set_standalone_reject(bool)`, `parse_reject()`, reject clause parsing,
  contextual keyword dispatch, explicit `NRQ2022` forms, and precise parsing of
  `old`/`result` inside reject clauses.
- **Sema (`compiler/lib/Sema/TypeChecker.cpp`, `Comptime.cpp`,
  `GenericInstantiation.cpp`):** reject/forbid placement, `bool` type check,
  `old()`/`result` invalidity, async and comptime rejection (`NRQ3049`), clone
  preservation of the standalone flag, and comptime diagnostics. TIR
  `Builder.cpp` maps the clause to the `"reject"` marker.
- **Static verifier (`compiler/lib/NVE/StaticVerifier.cpp`):**
  `reject_outcome_for`, clause predicate wrapper, `obligation_kind_for`,
  refinement of accepted rejection (`P=false`), trust propagation, summary
  gating, unreachable handling, and rejection diagnostics/help text with
  version `1.171-beta`. Reuses the existing abstract interpreter, interval
  domain, state-path tracking, contracts, summaries and integrity machinery; no
  SMT solver or new proof machinery was introduced.
- **Verification IR (`compiler/include/nirqoba/NVE/VerificationIR.h`,
  `compiler/lib/NVE/VerificationIR.cpp`):** `ObligationKind::Reject` and
  `"reject"` roundtrip; manifest header bumped to `NVE-MANIFEST-V3` because the
  obligation-kind set changed. The canonical 24-field percent-encoded record
  layout is unchanged; decoder, comparison and six pipeline integrity checks
  (`NRQ3053`) remain in force across TIR, MLIR translation/optimization/
  lowering and LLVM translation/optimization/LTO.
- **Diagnostics:** contradicted forbidden state `NRQ3051` category
  `forbidden_state`; unproven `NRQ3050`; unsupported `NRQ3052`; context/type
  `NRQ3049`; syntax `NRQ2021`; unsupported forms `NRQ2022`; pipeline integrity
  `NRQ3053`.

## 3. Proof/rejection behavior examples

Accepted false predicate (refines state, emits no runtime code):

```nrqba
int function clamp_input(int x) {
    if (x > 0) {
        verify {
            reject x <= 0;       // Proven; state refined x > 0
        }
    }
    return x;
}
```

Contradicted forbidden state (`NRQ3051`):

```
error[NRQ3051]: reject obligation 'x == 5' is contradicted [failure category: forbidden_state]
  proof status: contradicted
```

Standalone block with proven-false forbid:

```nrqba
int function guarded(int x) {
    int k = 3;
    reject {
        forbid k != 3;           // k == 3, so the forbidden predicate is false -> Proven
    }
    return x;
}
```

Unknown predicate (`NRQ3050`) and unsupported external call (`NRQ3052`) fail
closed; mutation to make a forbidden predicate true yields `NRQ3051`; an
unproven predicate after an alias/pointer write stays `Unproven`. Accepted
rejection depending on an assumed `require x == i;` produces a proof with
trust `Assumed`, and call sites must discharge the precondition as with other
contracts. Note: equality-guard interiors such as `if (x != 5)` do not create
an interior range hole, so `reject x == 5` there stays `Unproven`; ordered
guards or early returns are used in the positive fixtures.

## 4. Tests, adversarial fixtures and optimization validation

- **Unit suite:** `build/msvc-dev/tests/nirqoba_unit_tests.exe Nve` —
  **91 passed**. Includes the new `NveRejection.*` suite: manifest V3
  roundtrip/tamper, proven-false refinement with zero runtime code, standalone
  forbid blocks, contradicted `NRQ3051`/`forbidden_state`, top-level never
  assumed, unsupported fail-closed, branches/early returns/unreachable paths,
  mutation invalidation, loops, contracts/trust, summaries,
  unsupported/conditional/mode `NRQ2022`, malformed syntax `NRQ2021`,
  type/context/`old()`/`result`, async/comptime, and TIR markers/manifest
  tampering `NRQ3053`.
- **Integration fixtures:** `python tests/run_tests.py --compiler
  build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "nve_"` —
  **139 total, 139 passed, 0 failed, 0 skipped**. 29 new fixtures: 8 positive
  (`nve_reject_clause_proven`, `contracts_trust`, `control_flow`, `debug_ir`,
  `loop_proven`, `mutation_tracks_state`, `o0_build_and_run`,
  `optimized_ir_o2`) and 21 negative (`alias_pointer_write_unproven`,
  `async_context`, `comptime_context`, `conditional_unsupported`,
  `consistency_debug`, `consistency_o0`, `consistency_o2`,
  `consistency_release`, `forbid_in_verify_unsupported`, `loop_unproven`,
  `mode_hybrid`, `mode_runtime`, `mutation_contradicted`, `old_invalid`,
  `result_invalid`, `standalone_contradicted`, `standalone_empty`,
  `syntax_missing_semicolon`, `type_not_bool`, `unproven`,
  `unsupported_external`). Existing `nve_*` expectations were updated for
  `NVE-MANIFEST-V3`, `1.171-beta` diagnostic version strings and rejection
  clause semantics.
- **Adversarial coverage:** unsupported/unknown predicates never invert to
  acceptance; alias/pointer writes and mutations cannot preserve stale facts;
  conditional and runtime/hybrid rejection requests are rejected rather than
  approximated; tampered manifest records (including `reject`) are caught by
  `NRQ3053`.
- **Optimization/build-mode validation:** rejection consistency fixtures cover
  debug, release, `-O0` and `-O2`; accepted rejection emits no runtime
  evaluation (`nve_reject_o0_build_and_run`) and `reject` records survive
  optimized IR (`nve_reject_optimized_ir_o2`, `nve_reject_debug_ir`).
- **Platform:** all validation above ran on Windows x64 only.

## 5. Performance measurements

Harness: `benchmarks/nve/run_benchmark.py`; host Windows 11 (10.0.26300),
Python 3.12.7, `1.155-beta` baseline (`..\nirqoba-baseline-1155\build\msvc-dev\
bin\nirqoba.exe`) versus `1.171-beta` candidate (`build/msvc-dev/bin/
nirqoba.exe`). Repetitions 11, warmup 2 (the shared host showed multi-run timing
noise; historical `1.163-beta` numbers in `benchmarks/nve/results.json` used 7
repetitions). Full data: `benchmarks/nve/results-1.171-beta.json`.

| Workload (median ms / peak MiB) | `1.155-beta` baseline | `1.171-beta` candidate | `1.163-beta` record (for reference) |
|---|---:|---:|---:|
| Ordinary `check` | 50.885 / 26.293 | 60.505 / 28.371 | 63.648 / 28.320 |
| Ordinary `build -O2 --emit=llvm-raw` | 118.081 / 41.598 | 128.220 / 43.621 | 126.398 / 43.578 |
| Verified `check` | n/a | 76.880 / 31.258 | 72.886 / 31.219 |
| Verified `build -O2` | n/a | 148.996 / 46.613 | 152.765 / 46.488 |
| Contract-heavy `check` | n/a | 84.947 / 33.113 | 99.561 / 33.203 |
| Contract-heavy `build -O2` | n/a | 166.618 / 48.242 | 169.105 / 48.270 |
| Call-heavy `check` | n/a | 66.830 / 27.332 | 62.122 / 27.527 |
| Call-heavy `build -O2` | n/a | 159.151 / 37.578 | 134.176 / 37.582 |
| Reject-heavy `check` (new) | n/a | 80.641 / 31.434 | n/a |
| Reject-heavy `build -O2` (new) | n/a | 166.586 / 46.590 | n/a |

Relative measurements from the same run: candidate overhead versus `1.155-beta`
on code without `verify` was **+18.91%** for `check` and **+8.59%** for `build
-O2`; verified corpus overhead versus the ordinary candidate corpus was
**+27.06%** for `check` and **+16.20%** for `build -O2`. The new reject-heavy
corpus (120 functions, 360 rejection obligations, all accepted, zero runtime
code) compiled in 80.641 ms for `check` and 166.586 ms for `build -O2`, close to
the contract-heavy corpus (84.947/166.618 ms) and with similar peak memory
(31.434/46.590 MiB vs 33.113/48.242 MiB). Absolute timings vary materially
between runs on this host; small differences versus the 7-run `1.163-beta`
record (for example call-heavy build and verified `check`) are within observed
host noise and are not claimed as regressions or improvements. Rejection
analysis adds no runtime code.

## 6. Remaining limitations and security implications

- Static rejection only: `reject runtime/hybrid`, `forbid runtime/hybrid`,
  conditional `reject/forbid ... if|when`, operation-form `reject` and `assume`
  are rejected (`NRQ2022`). There is no runtime policy engine, hybrid mode,
  enable/disable switch, counterexample witness or proof certificate.
- The verifier remains conservative: dynamic loops, pointer dereferences,
  dynamic indices, narrowing casts that may truncate, `@Nullable` guard
  refinement, variable `.length`, external/impure calls and unsupported
  expressions fail closed with `NRQ3050`/`NRQ3052` rather than being modeled.
  Equality guards such as `if (x != 5)` do not create an interior range hole.
- Trust: accepted rejection that relies on an assumed entry precondition is
  trust `Assumed`, not `Verified`; summaries are per compilation unit,
  pure-scalar only, fingerprinted and invalidated on change, and usable only
  when all reject clauses are proven. Method/receiver and indirect calls still
  do not discharge preconditions at call sites.
- Security boundary: integrity checks (`NRQ3053`, manifest V3) protect against
  internal lowering/pass loss or tampering of obligation records, not against a
  malicious compiler binary or edited generated IR. Rejection policies are
  compile-time invariants; they do not sanitize untrusted runtime input,
  enforce memory safety or provide provenance/taint (Phase 6).
- Platform: Windows x64 only was built and tested for `1.171-beta`; native
  Linux validation is deferred (`TODO_FOR_LINUX.md`), macOS is out of scope.
- Phase 6 provenance/taint was not started.

## 7. Recommended next NVE milestone

**Phase 6: Provenance & Taint Tracking** in a subsequent milestone (not part of
`1.171-beta`), building on the fail-closed proof states, obligation records and
manifest integrity framework. It should stay strict/static first, reuse the
existing abstract state and state-path machinery, avoid weakening the current
diagnostics, and explicitly reject unsupported constructs rather than
approximating them. Runtime/hybrid rejection policies and `assume` should
remain deferred until explicitly scoped.
