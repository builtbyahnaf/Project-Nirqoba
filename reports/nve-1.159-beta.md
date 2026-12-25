# NVE Milestone 1.159-beta: Strict Static Verification

Release label `1.155-beta` -> `1.159-beta`. Branch `main`, starting commit
`1a86180b docs: added nve roadmap`. Target: Windows x64
(`x86_64-pc-windows-msvc`).

## Summary

This milestone implements NVE Phases 0-3 as **strict static verification only**:

- `verify { require <bool-expr>; assert <bool-expr>; }` is parsed and
  type-checked strictly.
- Verification obligations are recorded in a durable verification IR and
  preserved through AST -> TIR -> MLIR -> LLVM with canonical manifest checks
  at every stage.
- A conservative abstract interpreter proves or rejects every obligation using
  exactly four proof states: `Proven`, `Contradicted`, `Unproven`, `Unsupported`.
- Anything that is not `Proven` fails compilation with a structured diagnostic
  (`NRQ3050` unproven, `NRQ3051` contradicted, `NRQ3052` unsupported); an
  obligation that is lost or altered in the pipeline fails with `NRQ3053`.
- Verification conditions are never evaluated at runtime; programs with and
  without `verify` blocks run normally.

Deliberately **not** implemented (later NVE phases): `verify runtime`,
`verify hybrid`, contracts, `assume`, `ensure`, `invariant`, `reject`, runtime
rejection, provenance/taint tracking, security policies, proof certificates.
HMMM + CDMM, deterministic ownership, and the existing compiler/runtime
architecture are unchanged.

## Environment and baseline

- Starting commit: `1a86180b` (`docs: added nve roadmap`) on `main`.
- Baseline compiler for benchmarks: `1.155-beta`, built from `1a86180b` in a
  separate worktree with `scripts/build.ps1 -Configuration RelWithDebInfo
  -Target nirqoba`.
- Candidate compiler: `Nirqoba version 1.159-beta`, built on Windows 11
  (`Windows-11-10.0.26300-SP0`) with MSVC and LLVM/MLIR `23.1.4`.
- Only the release label in the root `CMakeLists.txt` changed
  (`1.155-beta` -> `1.159-beta`); numeric project version remains `0.431.0`.
- Pre-existing unrelated worktree changes (`compiler/lib/CLI/Driver.cpp`,
  `docs/compiler/cli.md`, `tests/unit/cli_test.cpp`, and the existing Altair
  entries in `docs/TODO.md`) were preserved untouched and are not part of this
  milestone's commits.

## Phase 0: Reconnaissance and audit findings

The audit covered the parser/Sema pipeline, TIR, MLIR lowering, the LLVM
emitter, diagnostics, and the compilation driver. Key findings that shaped the
implementation:

- **No existing verification subsystem or proof-state model.** `verify` was an
  ordinary identifier; the diagnostics layer had no proof-status/failure-category
  model or NVE diagnostic codes. The milestone therefore added `VerifyStmt` /
  `VerifyClause` AST nodes, `NRQ2021`/`NRQ2022`/`NRQ3049`-`NRQ3053`, and a new
  `compiler/include/nirqoba/NVE/` + `compiler/lib/NVE/` module pair.
- **Condition source text needed threading.** `ModuleResolver::load_module`
  previously constructed `Parser` with tokens only. The parser now receives the
  module source text (`src->text()`) so the original clause expression can be
  retained verbatim for diagnostics and verification IR records.
- **Existing constant evaluation is not a range domain.** Comptime evaluation
  could fold constants, but there was no width-aware interval domain with
  overflow/underflow/division-by-zero tracking. `IntegerDomain` was added and
  kept portable (no compiler-specific 128-bit type; host signed overflow is
  never used).
- **TIR/MLIR/LLVM had no obligation carrier.** TIR gained a bookkeeping
  `VerifyObligation` op and per-function verification table; `TirToMlir` emits
  `nirqoba.nve_obligations` per function and an always-present module
  `nirqoba.nve_manifest`; `LLVMEmitter` emits LLVM named metadata
  `nirqoba.nve`. Stage-by-stage checks live in `CompilationPipeline`.
- **Programs without `verify` needed a canonical empty manifest.** During
  validation, programs with no obligations initially failed translation with
  `NRQ3053` because the manifest attribute was omitted. `TirToMlir` now always
  emits the canonical empty manifest
  (`NVE-MANIFEST-V1|14650fb0739d0383|0`), and `positive/nve_verify_no_obligations`
  covers it.
- **Existing Sema stages run verification after type checking.** Definite
  initialization and ownership diagnostics are preserved; `VerifyStmt` is
  handled by `AstPrinter`, comptime and generic-instantiation walkers. Async
  and comptime contexts are rejected with `NRQ3049` before coroutine/local
  rewrites.

Detailed architecture and audit maps are in
[docs/nve/ARCHITECTURE.md](../docs/nve/ARCHITECTURE.md).

## Phase 1: Formal semantics and strict syntax

Specification: [docs/nve/SEMANTICS.md](../docs/nve/SEMANTICS.md).

- Grammar: `verify "{" ("require" | "assert") expression ";" + "}"`.
- Diagnostics:
  - `NRQ2021` — malformed block (empty block, empty condition, missing `;`,
    trailing garbage, wrong clause form).
  - `NRQ2022` — unsupported mode or clause (`verify runtime`, `verify hybrid`,
    `ensure`, `reject`, `assume`, `invariant`, ...), emitted as a single
    diagnostic without cascading parser errors.
  - `NRQ3049` — non-`bool` condition, `verify` inside a `comptime` function, or
    `verify` inside an `async` function (top-level or nested).
- `verify` remains a contextual keyword; an identifier named `verify` is
  accepted (`positive/nve_verify_identifier_keyword`).
- `require` and `assert` are both mandatory obligations; neither is an
  assumption and neither generates runtime code. The kind is preserved in
  obligation IDs/records and diagnostics.
- Obligations on statically unreachable paths are recorded with
  `reachable = false` and proven vacuously; they remain in the manifest.
- Conditions are never executed at runtime, so side-effecting calls in a
  condition cannot become proof facts; unverified/impure calls are
  `Unsupported`.

Proof states: exactly `Proven`, `Contradicted`, `Unproven`, `Unsupported`.
The strictness law: compilation succeeds only if every obligation in every
function is `Proven`.

## Phase 2: Verification IR and pipeline integrity

Specification: [docs/nve/ARCHITECTURE.md](../docs/nve/ARCHITECTURE.md).

- AST/Sema records: obligation id, kind (`require`/`assert`), function
  symbol/name, clause location, original expression source, `bool` type,
  control-flow context, dependencies, proof state, failure category, rule,
  inferred values, explanation and guidance.
- Canonical manifest format `NVE-MANIFEST-V1|<fnv1a64>|<count>`, records sorted
  by `function_symbol` then `id`, 21 percent-encoded `;`-separated fields; a
  decoder validates header/digest/field count/encoding and a comparator reports
  missing/extra/changed obligations.
- TIR: `OpKind::VerifyObligation` bookkeeping markers, per-function verification
  table, textual inspection comments, and a TIR verifier that pairs every table
  record with exactly one marker and checks matching kind/state/source
  (`NRQ3053` on tampering).
- MLIR: `nirqoba.nve_obligations` per function, always-present
  `nirqoba.nve_manifest`; `VerifyObligation` lowers to no runtime code.
- LLVM: named metadata `nirqoba.nve` (`MDString` manifest), preserved by LLVM
  optimization.
- `CompilationPipeline` derives the expected manifest from Sema results and
  checks it after TIR lowering, MLIR translation, MLIR optimization, MLIR
  lowering, LLVM translation, and LLVM optimization/LTO. Any difference fails
  with `NRQ3053` naming the stage. `--verbose` prints
  `nve: obligations=N proven=N contradicted=N unproven=N unsupported=N verified_functions=N`.

## Phase 3: Static engine, proof states and diagnostics

Status and limits: [docs/nve/IMPLEMENTATION_STATUS.md](../docs/nve/IMPLEMENTATION_STATUS.md),
[VERIFICATION_MATRIX.md](../docs/nve/VERIFICATION_MATRIX.md),
[THREAT_MODEL.md](../docs/nve/THREAT_MODEL.md).

Implemented engine:

- Portable width-aware integer interval domain (`IntegerDomain`) for 8-64 bit
  signed/unsigned integers and type bounds, with exact wrapping/overflow/
  underflow/division-by-zero detection, constant bitwise/shift modelling,
  cast truncation tracking, comparisons and three-valued boolean truth.
- Abstract interpreter (`StaticVerifier`) tracking integer ranges, booleans,
  nullability, fixed string-literal lengths, unsupported markers and path
  reachability per local; assignments/mutation; branch refinement including
  else edges, negation and `&&`/`||`; branch joins that propagate unsupported
  state; conservative loop widening with exact constant-bounded loop handling;
  early returns; unreachable paths recorded vacuously; pure scalar function
  summaries validated by definition/dependency fingerprints with dependent
  invalidation.
- Structured diagnostics carry stable code, location, original expression,
  proof status, failure category, rule, inferred values, explanation and
  guidance. Examples observed in fixtures:

| Case | Diagnostic | Category / rule | Key message |
|---|---|---|---|
| `require x == 5; assert x == 6;` | `NRQ3051` | `contradicted` / `range_analysis` | `assert obligation 'x == 6' is contradicted`, inferred `x = 5`; suggestion: fix the program or specification because a contradicted obligation cannot be discharged by adding assumptions or runtime checks in `1.159-beta` |
| `require d != 0;` on unknown parameter | `NRQ3050` | `insufficient_information` / range analysis | condition may be true or false with incoming facts; guidance identifies the unknown value |
| `assert a / b == 0;` with unguarded divisor | `NRQ3050` | `division_by_zero` | divisor may be zero |
| extern `ext_add(x, 1) == x + 1` | `NRQ3052` | `unverified_call` / `unsupported_expression` | function `'ext_add'` has no body; external functions are unverified |
| `arr[0] == 0` / pointer index | `NRQ3052` | `unsupported_expression` | index expressions read memory and are not supported in verification obligations |
| `length(arr) == 3` | `NRQ3052` | `unverified_call` | call to `'length'` is not a verified user function; builtins and external calls are unverified |

- Positive capabilities covered by fixtures: constants, signed/unsigned
  boundaries, exact widening casts, guarded division/overflow, branch/else
  refinement, mutation tracking, constant-bounded loop guards and
  break-exit refinement, early returns, pure function summaries, nested/multiple
  blocks, empty programs, and runtime non-evaluation at `-O0`, `-O2`, debug
  builds and `check`/`build`/`run`.

## Tests and validation

All results below were run on the final rebuilt candidate binaries unless
noted. The full repository integration suite was intentionally not re-run for
this milestone (per scoped validation); only the NVE-relevant suite was run.

- **Unit tests:** `build/msvc-dev/tests/nirqoba_unit_tests.exe Nve`
  -> **50 / 50 passed** (`NveIntegerDomain`, `NveVerificationIR`,
  `NveStaticVerifier`, `NveTirIntegrity`).
- **Integration fixtures:** `python tests/run_tests.py --compiler
  build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "nve_"`
  -> **59 / 59 passed**, 0 failed, 0 skipped (18 positive + 41 negative
  `nve_verify_*` fixtures).
- **Compiler build:** `scripts/build.ps1 -Configuration RelWithDebInfo -Target
  nirqoba` and `-Target nirqoba_unit_tests` both exited `0`; `nirqoba version`
  reports `Nirqoba version 1.159-beta`; empty-manifest probe (`run` prints `42`,
  exit `0`).
- **Coverage matrix:** syntax, sema, constants/ranges, signed/unsigned
  boundaries, overflow/underflow, division by zero, casts, contradictions,
  unproven/unsupported, branches, mutation, merges, loops, early returns,
  definite initialization preserved, bounds/indexing unsupported,
  ownership/borrow reads unsupported, summaries, optimization/build-mode
  consistency, diagnostics, adversarial cases, IR integrity and runtime
  non-evaluation.

### Build-mode and optimization consistency

Verification runs in Sema before any lowering. The same result is therefore
used for `check`, `build`, `run`, debug/release builds and `-O0`/`-O2`.
Integrity checks confirm the manifest survives TIR, MLIR translation, MLIR
optimization/lowering, LLVM translation and LLVM optimization/LTO. Fixtures
`positive/nve_verify_runtime_o0`, `_o2`, `_debug`,
`positive/nve_verify_debug_ir`, `positive/nve_verify_optimized_ir_o2`,
`negative/nve_verify_optimization_o0_contradicted`,
`negative/nve_verify_optimization_o2_contradicted` and
`negative/nve_verify_debug_build_contradicted` pass, showing both accepted
programs and rejected contradictions behave identically across modes.

## Benchmarks

Harness: [benchmarks/nve/run_benchmark.py](../benchmarks/nve/run_benchmark.py),
method: [benchmarks/nve/README.md](../benchmarks/nve/README.md), recorded
measurements: [benchmarks/nve/results.json](../benchmarks/nve/results.json).

**Corpus:** deterministic generated program with 120 scalar functions
(arithmetic, branches, mutation, constant-bounded loops). The verified variant
adds 3 proven obligations per function plus 1 in `main` = **361 obligations**.
The same generated sources were used for every run (source SHA-256 digests in
`results.json`: baseline `2efd4929...`, verified `18411b89...`).

**Method:** Windows 11, Python 3.12.7, baseline `1.155-beta` binary built from
`1a86180b`, candidate `1.159-beta` binary; 1 warmup + 7 measured runs per
workload; wall time via `perf_counter`, peak working set sampled every 1 ms via
`GetProcessMemoryInfo`; `--emit=llvm-raw -O2` IR stdout SHA-256 recorded.
Single-machine noise can exceed small differences; treat these as measured
records for this host, not portable guarantees.

| Workload | Compiler | Median ms | Min-max ms | Median peak MiB | Max peak MiB | IR SHA-256 |
|---|---|---:|---:|---:|---:|---|
| baseline program `check` | baseline `1.155-beta` | 58.762 | 57.708-60.138 | 21.957 | 22.012 | — |
| baseline program `check` | candidate `1.159-beta` | 69.965 | 62.161-72.896 | 23.172 | 23.262 | — |
| baseline program `build --emit=llvm-raw -O2` | baseline `1.155-beta` | 189.318 | 180.156-219.532 | 37.527 | 37.629 | `8ff3964b...` |
| baseline program `build --emit=llvm-raw -O2` | candidate `1.159-beta` | 213.528 | 205.334-220.654 | 38.594 | 38.773 | `337042c5...` |
| verified program `check` (361 obligations) | candidate `1.159-beta` | 91.404 | 89.607-93.198 | 25.809 | 25.844 | — |
| verified program `build --emit=llvm-raw -O2` | candidate `1.159-beta` | 232.290 | 219.735-245.915 | 41.312 | 41.590 | `72c51ef6...` |

Derived from the measured medians: candidate median `check` overhead on the
non-verify program is **+19.07%** (69.965 vs 58.762 ms) and median `build
--emit=llvm-raw -O2` overhead is **+12.79%** (213.528 vs 189.318 ms). On the
361-obligation verified program the candidate's `check` adds 21.439 ms over the
same candidate's baseline-program `check` (+30.65%) and its `build` adds
18.762 ms (+8.79%). Peak working set rises by roughly 1 MiB for the non-verify
program and about 2.7 MiB for the verified build. The baseline compiler predates
NVE and cannot compile the verified variant; the IR hashes differ between
baseline and candidate because the candidate emits the NVE manifest metadata.

## Platform coverage

- **Windows x64 (`x86_64-pc-windows-msvc`)**: implemented, built and validated
  for this milestone.
- **Linux x86_64**: not built or validated for `1.159-beta`; deferred with
  explicit steps in [TODO_FOR_LINUX.md](../TODO_FOR_LINUX.md). The NVE code is
  portable C++ with no Windows-specific verification logic, but no native Linux
  validation was performed.
- **macOS**: out of scope and not validated.
- **Other architectures**: not validated.

## Limitations (intentional for this milestone)

The verifier fails closed and is deliberately conservative. The following are
unproven/unsupported and reject compilation with `NRQ3050`/`NRQ3052` rather
than being approximated:

- Values from function parameters/globals without a proven guard or earlier
  proven requirement.
- Dynamic-bound loops, loop invariants and loop-derived equalities without exact
  constant bounds; arbitrary early-return merging beyond tracked facts.
- Narrowing casts that may truncate (even constant out-of-range narrowing).
- `@Nullable` refinement after null checks.
- Fixed-array `.length` (also existing type error `NRQ3015`), `length(arr)`
  calls, and variable string/owned-array `.length`.
- Pointers, indexing, memory reads, aggregates, allocation/lifetime reasoning
  and ownership/borrowing proofs inside obligations (existing ownership
  diagnostics remain).
- External/FFI/body-less functions, impure function summaries, builtins
  outside the integer/boolean/string-literal-length model, and calls whose
  summaries contain possible division by zero or overflow for some argument.
- No runtime enforcement, rejection, provenance/taint, security policies,
  contracts, `assume`/`ensure`/`invariant`/`reject`, or proof certificates.

## NVE-Beta prerequisites (before moving beyond this milestone)

- Decide and specify later-phase semantics (`verify runtime`, hybrid,
  contracts, `reject`, provenance/taint) before accepting any of their syntax.
- Extend the abstract domain and summaries if precision limits above are to be
  relaxed: loop invariants, nullability refinement, array/string length facts,
  bounded pointer/index modeling, and richer interprocedural summaries.
- Add a native Linux build + NVE unit/integration/benchmark validation record
  (Windows x64 remains the primary validated target).
- Establish proof-certificate/evidence format and audit requirements if
  machine-checkable proof artifacts are required, plus a memory-safety modeling
  plan before allowing pointer/index obligations.
- Broaden diagnostic/fuzz/adversarial testing and, if desired, a full-suite
  regression run and multi-host benchmark comparison.

## Commit summary

Work is split into atomic GitHub-conventional commits on `main` (never pushed),
grouped by: NVE semantics/integer domain/verification IR/static verifier
sources; frontend/Sema parser and checks; TIR/MLIR/LLVM/pipeline integration
including the empty-manifest fix and `ModuleResolver` source text threading;
diagnostic codes and rendering; unit suite and wiring; positive/negative
integration fixtures; documentation (`docs/nve/*`, roadmap, TODO, Linux TODO);
benchmark harness and measured results; version label; version log; and this
report. The unrelated pre-existing user changes are not committed.

## Blockers

None for the scoped milestone. Native Linux validation and the later NVE phases
are deferred by design, not blockers to `1.159-beta`.
