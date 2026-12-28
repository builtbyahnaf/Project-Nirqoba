# NVE 1.217-beta Qualification Report — Phase 10: Compiler Correctness & Verified Lowering

**Starting baseline:** `daa012aecd4783d3b4e22a1adc868c394278d85a` (`1.212-beta`)
**Target version:** `1.217-beta`
**Branch:** `main`
**Platform qualified:** Windows x64 (`x86_64-pc-windows-msvc`, `build/msvc-dev` RelWithDebInfo)
**Date:** 2026-12-28

## Summary

NVE Phase 10 extends the NVE evidence chain beyond source-level checks with **independent translation validation** across six compiler boundaries: `ast-to-tir`, `tir-to-mlir`, `mlir-to-llvm-raw`, `llvm-optimize`, `llvm-to-object` and `object-to-executable`. Each validated step is described by a canonical `NVE-TRANSFORM-V1` evidence bundle that binds the transformation identity, specification digest, fixed mandatory check list, exact input/output SHA-256 and size descriptors, and SHA-256 links to predecessor bundles.

Evidence generation is untrusted; checking is performed by a small, deterministic, bounded, separately linked kernel (`nirqoba_tv_kernel`) and standalone verifier (`nirqoba-tv-check`) linked only to the TV kernel and the unchanged Phase 9 proof kernel. Artifact bytes are parsed independently (AST/TIR text, two-section MLIR, LLVM IR, COFF/PE binary structure) rather than trusting compiler-internal data. The six-state vocabulary and exit codes are shared with Phase 9, missing or mismatched evidence never counts as proof, and unsupported constructs fail closed.

This is translation validation of the documented supported subset against explicit contracts and a stated TCB. It is **not** a fully verified compiler.

## A. Git and version summary

- **Starting commit:** `daa012aecd4783d3b4e22a1adc868c394278d85a` (`1.212-beta`, NVE Phase 9 baseline).
- **Preceding Phase 10 commits (oldest to newest):**
  - `2cddfb7f` — `docs(nve): add 1.217-beta compiler correctness design`
  - `90aea166` — `feat(nve): add translation-validation evidence vocabulary`
  - `c0b59bcc` — `feat(nve): add canonical TV bundle serializer`
  - `38ed130a` — `feat(nve): add independent TV artifact parsers`
  - `6d7cfff5` — `feat(nve): add independent TV evidence checker`
  - `2941d307` — `feat(nve): add untrusted TV bundle generator`
  - `850bc2f7` — `test(nve): add TV kernel unit tests`
  - `31f16a56` — `feat(tv): add nirqoba-tv-check command-line verifier`
  - `44fa9369` — `feat(tv): add nirqoba-tv-gen evidence generator CLI`
  - `1ac1696b` — `build(nve): wire TV kernel, generator and tools into CMake`
  - `faa700a9` — `test(nve): wire TV unit tests into the test build`
  - `70f495fd` — `fix(nve): reject conflicting pre-optimization target in TV target-abi check`
  - `a55dcd0c` — `test(tv): add standalone CLI qualification tests for translation validation`
  - `1c338abe` — `test(tv): add compiler-output translation-validation tests`
  - `b03cd460` — `test(tv): add unified translation-validation test dispatcher`
  - `4c11a9c3` — `docs(tv): document the TV test suites`
  - `1f349bb9` — `test(tv): add adversarial mutation sweeps for TV evidence`
  - `31f4d6c1` — `docs(tests): list translation-validation and proof test suites`
  - `563e10c8` — `docs(nve): document TV implementation components and checker CLI`
  - `962345d6` — `docs(nve): record TV qualification status and explicit limits`
  - `6b8d6c62` — `docs(nve): describe Phase 10 translation-validation architecture`
  - `ae57d262` — `docs(nve): define translation-validation preservation semantics`
  - `af87153c` — `docs(nve): extend threat model for translation validation`
  - `141d8f72` — `docs(nve): add Phase 10 verification matrix`
  - `9f8ca4fe` — `docs(nve): record Phase 10 implementation status`
  - `0d4714fc` — `docs(roadmap): record Phase 10 implementation status`
  - `c0e98d0f` — `docs(release): add 1.217-beta version log entry`
  - `771f86ad` — `test(tv): cover report formatting, escaping and status mapping`
  - `ff704550` — `test(tv): cover dependency propagation and duplicate bundle handling`
  - `f4fe31a4` — `test(tv): cover COFF and PE parser structure and limits`
  - `5cb18895` — `test(tv): cover manifest decoding and type and clause normalization`
  - `930cfd59` — `test(tv): cover LLVM metadata, calling conventions and unsupported forms`
  - `cdf90988` — `test(tv): cover generator dependency binding and exact limits`
  - `c7abdf93` — `chore(release): bump version label to 1.217-beta`
  - `084b2f6d` — `docs(nve): update Phase 10 unit-test counts`
- **Ending commit:** this report commit (the commit that adds `reports/nve-1.217-beta.md`), immediately following `084b2f6d`. Meaningful Phase 10 commit count: **36** (35 preceding commits plus this report).
- **Version transition:** `NIRQOBA_VERSION_LABEL` changed from `1.212-beta` to `1.217-beta` only after the implementation, tests and documentation were complete. The numeric project version in `CMakeLists.txt` remains `0.431.0`. Post-bump executable output:
  ```
  $ build/msvc-dev/bin/nirqoba.exe --version
  Nirqoba version 1.217-beta
  ```
- **Working-tree preservation:** 97 pre-existing unrelated dirty/untracked paths (including `docs/compiler/cli.md`, root `README.md`, deleted/moved docs and reports, untracked `docs/agents/`, `docs/language/`, `docs/releases/VERSION_LOG_v1.md`, deleted `project_context/NVE_ROADMAP.md`) remain untouched, as does `stash@{0}`. Only explicit Phase 10 paths were staged and committed. No reset, clean, stash mutation, push, tag, publish, or release was performed. No AI attribution or `Co-authored-by` trailer was added.

## B. Correctness architecture and trusted computing base

### Supported subset and contracts

`docs/nve/COMPILER_CORRECTNESS_DESIGN.md` defines the supported subset and preservation contracts; `docs/nve/SEMANTICS.md` records them as observable boundary semantics:

| Transformation | Mandatory checks |
|---|---|
| `ast-to-tir` | function-inventory, signature-preservation, verification-obligations, module-qualification, entry-point |
| `tir-to-mlir` | function-inventory, signature-preservation, verification-obligations, runtime-guards, manifest-integrity, call-graph-preservation, drop-lowering, entry-point |
| `mlir-to-llvm-raw` | function-inventory, signature-preservation, verification-obligations, runtime-guards, manifest-integrity, call-graph-preservation, entry-point |
| `llvm-optimize` | manifest-integrity, exported-symbols, signature-preservation, runtime-guards, target-abi, entry-point |
| `llvm-to-object` | object-symbols, target-abi, runtime-guards, exported-symbols |
| `object-to-executable` | executable-structure, target-abi, runtime-guards, entry-point |

Target assumptions are explicit: Windows x64 (`x86_64-pc-windows-msvc`), COFF machine `0x8664`, PE32+ with an entry point inside an executable section, default `ccc` calling convention and the `nrq_nve_guard`/`nrq_nve_reject_guard` runtime guard ABI.

### Evidence format (`NVE-TRANSFORM-V1`)

Canonical LF-terminated ASCII/UTF-8 text with fixed field order: format version, transformation, transform version, percent-encoded `spec_id`, `spec_sha256`, percent-encoded `producer_kind`, input/output artifact kind + SHA-256 + size, `required_check_count` and exact mandatory check names, sorted unique `dependency` digests with count, and an `integrity_sha256` footer over all preceding bytes. Non-canonical encodings (lowercase escapes, encoded unreserved bytes, CR/NUL, missing final LF), count/order violations, weak check lists, unsorted/duplicate dependencies, size overflow and footer mismatch are rejected.

### Independent kernel and tooling

- `compiler/include/nirqoba/NVE/TVEvidence.h`, `TVSerializer.{h,cpp}`, `TVArtifacts.{h,cpp}`, `TVChecker.{h,cpp}` build the independent `nirqoba_tv_kernel` static library.
- `TVArtifacts` independently parses AST/TIR text, two-section MLIR (unlowered `nrq` + lowered LLVM dialect), LLVM IR (definitions, declarations, calling conventions, calls, guard calls, string constants, target triple/metadata, manifest metadata), and COFF/PE structure (machine, sections, entry point, defined/undefined symbols, guard markers).
- `TVChecker` executes every mandatory check, binds artifacts by exact SHA-256 and size, recursively verifies declared dependencies, requires each predecessor's output descriptor to equal the consumer's input descriptor, enforces status precedence and deterministic bounds.
- `nirqoba-tv-check` is a separate-process verifier supporting `verify` and `hash`, `--input`/`--output` bindings, content-addressed `--artifact`, `--dep`, text/JSON reports, and `--max-bytes`/`--max-artifact-bytes`/`--max-dependencies`/`--max-depth`.
- `nirqoba-tv-gen` is an untrusted convenience producer outside the TCB.

### Trusted computing base

Trusted: `nirqoba_tv_kernel` (`TVEvidence`, `TVSerializer`, `TVArtifacts`, `TVChecker`), the `nirqoba-tv-check` CLI wrapper, reused `nirqoba_proof_kernel` (`ProofCrypto`, status vocabulary), and the supported-subset semantics plus fixed mandatory check table. Everything else — compiler and emitters, `nirqoba-tv-gen`, tests, LLVM, MLIR, linker, runtime, OS and hardware — is outside the TCB. Reports always carry `generator_trusted: false` and list `trusted_components`.

The Phase 9 proof kernel is reused, not forked or duplicated: `nirqoba-proof-check` and proof tests remain independently usable.

### Statuses, precedence and exit codes

`Proven` (0), `Disproven` (2), `Unproven` (3), `Unsupported` (4), `InvalidCertificate` (5), `ResourceLimit` (6); CLI/I/O errors (1). Precedence: `Disproven > ResourceLimit > InvalidCertificate > Unsupported > Unproven > Proven`. Missing artifacts/dependencies are `Unproven`; malformed evidence or binding mismatches are `InvalidCertificate`; malformed artifacts are `Disproven`; parser-classified unmodeled constructs are `Unsupported`; exceeded byte/count/depth caps are `ResourceLimit`.

## C. Independent verification and actual compiler-output results

Tests are split into five layers, all run in separate processes against the built executables:

| Layer | Command | Result (Windows x64 RelWithDebInfo) |
|---|---|---|
| TV kernel unit tests | `nirqoba_unit_tests.exe NveTV` | **34/34 passed** (was 25, six added test groups) |
| Standalone CLI fixtures | `python tests/tv/run_tv_cli_tests.py` | **58/58 passed** |
| Actual compiler-output validation | `python tests/tv/run_tv_compiler_tests.py` | **69/69 passed** |
| Adversarial mutation sweeps | `python tests/tv/run_tv_adversarial_tests.py` | **20/20 checks, 648 checker invocations** |
| Phase 9 regression | `NveProof` unit + `tests/proof/run_proof_cli_tests.py` | **61/61 unit, 15/15 CLI** |
| NVE integration regression | `python tests/run_tests.py --skip-memory-model --filter "nve_"` | **381/381 passed** |
| Four TV fixtures individually | `--filter "nve_(runtime_guard_pass|...)"` | **4/4 passed** |

The compiler-output suite compiles four real NVE fixtures — `nve_runtime_guard_pass`, `nve_reject_contracts_trust`, `nve_capability_runtime_allow`, `nve_runtime_standalone_reject_pass` — with `nirqoba`, captures the actual AST, TIR, two-section MLIR, raw LLVM, optimized LLVM, COFF object and linked PE bytes at each stage, generates canonical evidence for all six boundaries per fixture (24 boundary proofs), and checks them through `nirqoba-tv-check` supplied with only `--artifact`, `--dep`, or `--input`/`--output` arguments. Adversarial mutations of those real artifacts (removed guards/obligations, altered manifests, dropped symbols, retargeted ABI, corrupted COFF/PE, bad dependency chains, stale descriptors) are rejected with the documented statuses.

Adversarial sweeps add 648 checker invocations over real bundles: single-byte flips across bundles, prefix truncations, determinism and JSON/text parity checks, exact and one-less `--max-bytes`/`--max-artifact-bytes`/`--max-dependencies`/`--max-depth` boundaries, duplicate and missing dependency entries, `hash` matching Python SHA-256, and oversized unrelated artifacts failing `ResourceLimit`.

The ABI fix (`70f495fd`) tightened `llvm-optimize`: a pre-optimization module may be target-neutral, but if it declares a `target triple` or `nrqoba.target.triple` metadata value that disagrees with the optimized target, the `target-abi` check fails `Disproven`.

## D. Performance evidence

No benchmark was added. Translation validation is standalone evidence generation and checking tooling: it does not alter compiler code generation, executable layout, artifact bytes, or program runtime. Verification is deterministic and bounded by documented byte/count/depth limits, and `--max-bytes` applies to the top bundle and every dependency bundle.

## E. Assumptions, explicit limits and unsupported areas

- **Not a fully verified compiler:** TV checks listed transformations against this design's contracts and TCB; it does not prove compiler implementation correctness, source-language semantics conformance, LLVM/MLIR/linker internals, runtime, OS, or target hardware.
- **Boundary granularity:** no separately serialized Sema artifact exists, so AST→Sema→TIR is validated as one `ast-to-tir` boundary; TIR transforms have no serialized before/after artifacts and are validated through their observable contract at `tir-to-mlir` and downstream.
- **Manifest contract scope:** for `tir-to-mlir`, the contract is the decoded obligation record set plus equality of the unlowered and lowered manifest strings; the `NVE-MANIFEST-V5` header hash is not recomputed. For `mlir-to-llvm-raw` and `llvm-optimize`, full manifest strings are compared.
- **Unsupported / fail-closed:** aggregate/drop-heavy helper inventories, non-default calling conventions such as `fastcc`, generic/import/capability constructs outside the subset, and unmodeled parser constructs are `Unsupported` or `Disproven`, never proof. `adt_cdmm_drop_walk` fails closed; the dead-slot-clear helper is not validated in isolation.
- **Platform:** Windows x64 `RelWithDebInfo` is the only qualified platform. Native Linux qualification remains deferred and Debug builds remain unsupported by design. Two pre-existing PGO integration fixtures are skipped under `--skip-memory-model`; the `nve_` integration filter is targeted regression, not a full-repository rerun.

## F. Non-claims

This milestone does not claim a fully verified compiler, universal correctness of LLVM/MLIR/linker/COFF/PE handling, source-language semantic equivalence beyond the stated boundary contracts, runtime or hardware correctness, native Linux qualification, or proof of unvalidated helpers/constructs. `Proven` means only that the independent checker accepted canonical evidence for the declared transformation under the documented TCB and subset.
