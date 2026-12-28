# NVE 1.212-beta Qualification Report — Phase 9: Proof System & Independent Verification

**Starting baseline:** `8b4d65ebfba999c5efba586cdf81f1d1e62bcda3` (`1.207-beta`)
**Target version:** `1.212-beta`
**Branch:** `main`
**Platform qualified:** Windows x64 (`x86_64-pc-windows-msvc`, `build/msvc-dev` RelWithDebInfo)
**Date:** 2026-12-28

## Summary

NVE Phase 9 adds an independently checkable proof layer on top of the NVE Phase 8.4 resource-guarantee baseline. Proof **generation** is untrusted; proof **checking** is a small, deterministic, separately linked kernel. The milestone delivers stable content-derived proof obligations, deterministic canonical `NVE-PROOF-V1` certificates and bundles, six distinct proof states, a minimal trusted verification kernel, explicit trust-boundary reports, dependency tracking with content-keyed incremental reuse and selective invalidation, fail-closed cache integrity, untrusted AI candidate sanitization, a standalone zero-LLVM/MLIR/AI verifier (`nirqoba-proof-check`), dedicated unit/adversarial tests, separate-process CLI qualification fixtures, reproducible benchmarks, documentation, and the `1.212-beta` version label.

The implementation does not claim automatic compiler certificate generation, general theorem proving, quantifier reasoning, specification correctness, or runtime/FFI guarantees.

## A. Git and version summary

- **Starting commit:** `8b4d65ebfba999c5efba586cdf81f1d1e62bcda3` (`docs(reports): add NVE 1.207-beta qualification report`, version label `1.207-beta`).
- **Preceding Phase 9 commits (oldest to newest):**
  - `dd426cee` — `feat(nve): add proof system kernel, cache, and standalone verifier`
  - `3e5fb9e5` — `docs(nve): specify Phase 9 proof system and update NVE documentation`
  - `7906481e` — `chore(release): bump version label to 1.212-beta`
  - `f627722d` — `test(nve): isolate proof benchmark cache invalidation timing`
  - `f43350d3` — `test(nve): cover dependency fingerprint invalidation and unknown rules`
  - `e42d786c` — `fix(nve): validate transitive proof dependencies before reuse`
  - `6b642f13` — `docs(nve): clarify transitive dependency checks and qualification counts`
  - `35b2e809` — `docs(nve): correct target version wording in proof design`
- **Ending commit:** this report commit (the commit that adds `reports/nve-1.212-beta.md`), immediately following version-log commit `5fda57ef` on top of `35b2e809`. Meaningful Phase 9 commit count: **10** (8 preceding commits, `5fda57ef`, and this report).
- **Version transition:** `NIRQOBA_VERSION_LABEL` changed from `1.207-beta` to `1.212-beta` only after acceptance tests passed. The numeric project version in `CMakeLists.txt` remains `0.431.0`. Post-bump executable output:
  ```
  $ build/msvc-dev/bin/nirqoba.exe --version
  Nirqoba version 1.212-beta
  ...
  Using LLVM/MLIR: version 23.1.4
  Variant target: x86_64-pc-windows-msvc
  ```
- **Working-tree preservation:** all pre-existing unrelated staged/unstaged/untracked changes were preserved. Only explicit Phase 9 paths were staged and committed. Pre-existing dirty files (for example `README.md`, deleted documentation files, modified standard-library/report files) and untracked work remain untouched; existing `stash@{0}` remains in place. No reset, clean, stash mutation, push, tag, publish, or release was performed. No AI attribution or `Co-authored-by` trailer was added.

## B. Proof architecture

### Obligation representation

`ProofObligation` (`compiler/include/nirqoba/NVE/ProofIR.h`) contains:

- `obligation_id` — stable content-derived ID (`obl-<sha256>`); `obligation_from_nve` builds a length-prefixed payload from origin kind, NVE obligation kind, function/contract metadata, control-flow context, source file/line/column, source text, type information, static bound, and canonical proposition hash. Compiler numeric IDs, pointers, and transient addresses are excluded.
- `proposition` — typed proposition tree (`BoolConst`, signed 64-bit `IntConst`, `Var`, `Not`, `And`, `Or`, `Implies`, `Iff`, `Eq`, `Ne`, `Lt`, `Le`, `Gt`, `Ge`, `InRange`, and representable-but-unsupported `ForAll`/`Exists`).
- `source_file`, `source_line`, `source_column`, `origin_kind`, `dependency_ids`, and `spec_sha256`.
- Canonical structure comparison and canonical string/SHA-256 encoding; checker rejects irrelevant fields so structural and hash equality cannot disagree.

### Certificate format

`NVE-PROOF-V1` is canonical LF-terminated ASCII/UTF-8 text with ordered records for obligation binding, generator kind, conclusion step, declared assumptions/axioms, dependencies, steps, `END-STEPS`, and an `integrity_sha256` footer over all preceding bytes. `serialize_bundle()` wraps an obligation and certificate in `NVE-PROOF-BUNDLE-V1` with explicit section delimiters.

Canonicality rules: percent-encoding uses uppercase hex only; encoding of unreserved characters, `%00`, control bytes, invalid escapes, or invalid UTF-8 after decoding is rejected; integers are canonical decimal with range checks; step IDs are non-zero and unique; premises must reference strictly earlier verified steps; counts must match remaining input; exact marker/field order is required.

### Minimal trusted verification kernel

The TCB static library `nirqoba_proof_kernel` consists of:

- `ProofCrypto` — SHA-256 and constant-time comparison.
- `ProofIR` — propositions, statuses, canonical strings and hashes.
- `ProofSerializer` — deterministic serialization and hardened parsing.
- `ProofChecker` — inference checking, limits, dependency validation, and `TrustReport`.

`nirqoba-proof-check` links only this library (no LLVM, MLIR, Sema, `ProofGenerator`, AI, network, or evaluation code). Its wrapper adds only argument/file I/O and exit-code mapping.

### Supported inference rules

`ProofChecker` implements: `Assumption`, `Axiom`, `TrueIntro`, `Refl`, `AndIntro`, `AndElimLeft`, `AndElimRight`, `OrIntroLeft`, `OrIntroRight`, `OrElim`, `ImpliesElim`, `ImpliesIntro`, `NotIntro`, `NotElim`, `DoubleNegElim`, `ExFalso`, `IntCompareEval`, `IntervalEntails`, `IntervalCompare`, and `DependencyRef`.

- `IntCompareEval` evaluates exact signed 64-bit comparisons (no wrapping). A false un-negated comparison is only a refutation (`Disproven`) when it is the final step matching the target; a false intermediate step is invalid, and `Not(cmp)` can be derived when `cmp` is false.
- `IntervalEntails` and `IntervalCompare` require valid closed integer intervals; `IntervalCompare` covers both operand orders, singleton equality, and disequality outside the interval.
- `ForAll`, `Exists`, and `Iff` are representable but classified `Unsupported` (never approximated). Unknown rule identifiers are rejected as `InvalidCertificate`.

### Six distinct proof states

| State | Exit code | Meaning |
|---|---:|---|
| `Proven` | `0` | Valid certificate derives the exact target proposition under the kernel rules and explicit premises/dependencies; conditional on reported assumptions/axioms. |
| `Disproven` | `2` | Kernel established refutation: final `Not(target)`, or final target-matching ground integer comparison evaluates false. |
| `Unproven` | `3` | Well-formed supported input, but a required direct or transitive dependency is missing or `Unproven`. |
| `Unsupported` | `4` | Obligation/step uses `ForAll`, `Exists`, or `Iff`, or a dependency is `Unsupported`. |
| `InvalidCertificate` | `5` | Binding, version, canonical syntax, UTF-8/encoding, integer, integrity, structure, rule signature, premise authorization, hash, or dependency consistency failure. |
| `ResourceLimit` | `6` | A deterministic safety bound (bytes, steps, proposition depth, premises, dependency count/depth) was exceeded. |

Exit code `1` is reserved for CLI usage or file-I/O errors and is not a proof state. States are never collapsed into a generic success/failure result.

### Default resource limits

`max_steps=4096`, `max_prop_depth=64`, `max_cert_bytes=1 MiB`, `max_dependencies=256`, `max_dep_depth=32`; hard proposition depth cap `1024`, hard dependency depth cap `256`; cache input cap `4 MiB` and `4096` entries. Exceeding a bound fails closed as `ResourceLimit`.

## C. Independent verification

### Verification workflow

```text
nirqoba-proof-check verify <bundle.nveproof> [--json]
  [--max-steps N] [--max-depth N] [--max-bytes N]
  [--strict-assumptions] [--strict-axioms]
nirqoba-proof-check hash <file>
```

The verifier reads a bundle, verifies the integrity footer, parses canonical data, re-checks every rule and dependency, and emits a deterministic text or JSON report. It requires no compiler, generator, AI model, source-file, or cache access. Strict flags reject any assumption/axiom unless a non-empty host allowlist exists; the CLI has no allowlist option, so strict modes reject all assumption/axiom steps.

### Generator independence and reproducibility

- `tests/proof/run_proof_cli_tests.py` constructs canonical certificates and bundles directly in Python without using `ProofGenerator`, the compiler, or any AI model, then invokes `nirqoba-proof-check.exe` in **separate processes**.
- The suite checks all six exit states, JSON report fields, strict modes, host-independent execution, malformed inputs, and determinism: two executions on identical bytes produce identical output.
- Result: **15 / 15 passed, 0 failed**.
- `nirqoba-proof-check.exe` is 567,296 bytes and links only `nirqoba_proof_kernel`; `nirqoba.exe` is 86,293,504 bytes and retains LLVM/MLIR. The kernel rejects unknown proof rules even after re-signing a certificate (`NveProofSerializer.RejectsUnknownProofRuleAfterResign`).

### Serialization results

- Canonical round-trip and deterministic serialization are covered by `NveProofSerializer.*` tests.
- Adversarial inputs are rejected fail-closed: noncanonical percent escapes, lowercase hex, `%00`, controls, invalid UTF-8, noncanonical integers (`+`, leading zero, `-0`), bare CR, duplicate/empty list entries, implausible counts, trailing data, malformed quantifiers, missing delimiters, and tampered integrity footers.
- Cryptographic integrity is explicitly not treated as mathematical validity: a forged certificate can be re-hashed, and the kernel still rejects invalid reasoning.

## D. Dependency and caching

- **Dependency graph:** `DependencyGraph` records node artifact fingerprints and dependency IDs, detects cycles iteratively, and computes deterministic transitive fingerprints over sorted reachable nodes. Changing a dependency changes its fingerprint and every dependent's fingerprint.
- **Cache key:** `ProofCacheKey` commits to `obligation_id`, `prop_sha256`, `cert_sha256`, `dep_fingerprint_sha256`, and format version through a length-prefixed digest. Only exact keys can hit.
- **Cache integrity:** entries bind key digest, status, and checker ID under SHA-256; only complete valid content hashes, cacheable statuses (`Proven`/`Disproven`/`Unproven`/`Unsupported`), and `ProofChecker::kCheckerId` are accepted. Lookup revalidates key equality, digest, checker ID, status, and integrity. `strict_recheck=true` bypasses reuse. Deserialization rejects oversized input, excess entries, malformed hashes, unknown checker IDs, non-cacheable statuses, duplicates, count mismatches, and corrupt entries without mutating existing state.
- **Invalidation semantics:** `invalidate_with_dependents(graph, changed_id)` removes the changed node and all transitive dependents while preserving unrelated entries. `NveProofCache.DependencyFingerprintChangeInvalidatesReuse` verifies that changing a base artifact fingerprint changes the dependent's fingerprint so its old key no longer matches, while unaffected entries still hit; selective invalidation removes the changed node and dependent only.
- **Transitive reuse safety:** `ProofChecker` validates every declared dependency and all transitive context dependencies: each must be present, id-consistent, and `Proven`; missing/unproven yields `Unproven` (reported unresolved), unsupported yields `Unsupported`, and self/cyclic/non-verified entries are `InvalidCertificate`. `NveProofChecker.TransitiveDependenciesMustBeProven` covers missing, unproven, and valid chains.
- **Correctness priority:** the standalone checker never consults `ProofCache`. Cache reuse is memoization of byte-identical evidence, proposition, and dependency fingerprints under the same kernel/format version, never a substitute for the initial independent check.
- **Cache limitation:** cache hashes detect corruption and un-rehashed edits, not adversarial key-and-hash rewriting; cache files are untrusted optimization data.

## E. AI integration

### Supported workflows

- **Untrusted certificate candidates:** external tools and AI systems may produce a `CandidateSubmission` certificate. `AiCandidateAdapter::sanitize_candidate` forces `generator_kind` to `untrusted-ai` (or a bounded sanitized `untrusted-*` tag), clears pre-existing integrity digests, and removes **all** candidate-declared assumptions and axioms. The candidate must still be validated by the independent kernel; no confidence value, claimed status, or generator identity can make it accepted.
- **Untrusted counterexample candidates:** `CandidateCounterexample` starts with `validated=false`; no adapter marks it verified. It remains a candidate requiring independent validation.
- **Obligation construction bridge:** trusted host code may construct obligations from established NVE records with `obligation_from_nve`; untrusted generators may construct certificates against those obligations with `SimpleCertificateBuilder` or external tooling.
- **Candidate specifications/invariants:** AI systems may propose them only as untrusted input. There is no adapter that marks a candidate specification or invariant validated or injects it as a trusted obligation. A host/compiler must explicitly build a `ProofObligation` with recorded source reference and `spec_sha256` before checking; adequacy of the specification remains a separate judgment.

### Trust boundaries and restrictions

- Only the independent verification kernel may accept a certificate. AI code is outside the TCB and is not linked into `nirqoba-proof-check`.
- AI candidates cannot authorize their own assumptions or axioms: only a host-supplied `CheckerContext` allowlist can authorize premises, and authorization is recorded in the trust report.
- AI candidates cannot override strict verification, suppress failed obligations, convert unsupported results to proven, bypass certificate validation, alter proof status with confidence scores, or modify the checker.
- `AiCandidateAdapter::is_trusted_generator` always returns `false`; `generator_trusted` in every `TrustReport` is always `false`.
- The kernel and standalone checker remain fully functional with no AI integration present.

## F. Security and qualification

### Kernel audit and fixes

Audit-focused fixes completed during qualification:

1. **Refutation soundness:** false integer comparisons were prevented from verifying intermediate steps; only final target-matching refutation or explicit `Not(cmp)` derivation is accepted (`IntCompareEval`), with regression tests.
2. **Rule completeness/signatures:** added and tested `OrElim`, `NotIntro`, `NotElim`; classified `ForAll`, `Exists`, and `Iff` as `Unsupported`; fixed the interval builder to emit the single range premise the checker expects.
3. **Premise authorization:** assumption/axiom authorization is host-context scoped; AI candidates strip all declared assumptions/axioms; trust reports list only conclusion-scoped undischarged premises.
4. **Dependency soundness:** added explicit declaration checks, context ID/status mapping, and transitive dependency validation before reuse (`e42d786c`).
5. **Parser hardening:** canonical encoding/UTF-8/integer validation, duplicate/empty list rejection, count-versus-remaining-input checks before reservation, hard depth caps, unknown rule rejection, and exact field/marker checks.
6. **Arithmetic/resource safety:** exact signed 64-bit parsing/comparison with no wrapping; checked interval bounds; overflow-safe next step ID; deterministic depth/premise/dependency/byte limits; iterative cycle detection for deep graphs.
7. **Cache integrity:** strict key/hash/checker/status validation, bounded deserialization, fail-closed malformed cache handling, selective invalidation, and fingerprint-change invalidation.
8. **AI boundary:** sanitized generator kind, ignored claims/confidence/requested assumptions, cleared candidate declarations and digests, and a checker binary with no AI dependency.
9. **Benchmark correctness:** isolated pure cache invalidation timing from cache repopulation and measured noncanonical rejection instead of a hardcoded value (`f627722d`).

### Test and regression results (Windows x64, RelWithDebInfo)

| Check | Result |
|---|---|
| Build targets (`nirqoba`, `nirqoba_unit_tests`, `nirqoba-proof-check`, `nirqoba-proof-bench`) | All succeeded; no compiler warnings in captured proof/tool build logs |
| `nirqoba_unit_tests.exe NveProof` | **61 / 61 passed** |
| `nirqoba_unit_tests.exe Nve` | **216 / 216 passed** (155 pre-existing NVE + 61 proof) |
| `nirqoba_unit_tests.exe` (full) | **1374 / 1374 passed** |
| `python tests/proof/run_proof_cli_tests.py` | **15 / 15 passed, 0 failed** |
| NVE integration fixtures (`--filter nve_ --skip-memory-model`) | **381 / 381 passed, 0 failed, 0 skipped** |
| Full integration (`--skip-memory-model`, final post-fix build) | **1950 discovered / 1948 passed / 0 failed / 2 skipped, exit 0** |
| Version output | `Nirqoba version 1.212-beta` |

The full integration skips are the two pre-existing PGO profile fixtures (`pgo/profile_consumption_branch` and `pgo/profile_consumption_loop`) because the pinned toolchain has no PGO profile runtime (`clang_rt.profile-x86_64.lib`); they are reported as skipped, not passed. Two pre-existing dirty test files and existing workspace state were not modified.

### Adversarial and soundness coverage

- **Positive:** valid certificates and all supported rule paths; authorized assumptions/axioms; valid dependency chains; serialization round-trip; deterministic re-verification; incremental cache reuse; host-authorized AI candidate flows.
- **Negative:** invalid rule signatures and unknown rules; malformed/forged certificates; missing dependencies; transitive dependency failures; invalid or unauthorized assumptions; incorrect propositions/target mismatch; corrupted serialization/integrity; stale cache keys and changed dependency fingerprints; unsupported dependencies/status mapping.
- **Adversarial:** depth-4096 propositions rejected `ResourceLimit`; 1 MiB+1 byte input rejected `ResourceLimit`; signed 64-bit boundary values; cyclic/self dependencies; duplicate IDs/list entries; implausible counts; noncanonical percent encodings; invalid UTF-8; malformed quantifiers; huge cache input/entry counts; deep dependency graph cycle detection.
- **Independent verification:** separate-process verification with bundles built in Python without generator/AI code; strict assumption/axiom modes; deterministic output; explicit dependency-fingerprint invalidation and selective cache invalidation tests.

### Performance measurements

Final benchmark run (`build/msvc-dev/bin/nirqoba-proof-bench.exe`, single Windows x64 host; timings are measurements, not portable guarantees):

Certificate scaling:

| Steps | Bytes | Serialize µs | Parse µs | Verify µs | Status |
|---:|---:|---:|---:|---:|---|
| 1 | 314 | 2.4 | 2.7 | 4.2 | Proven |
| 16 | 938 | 8.0 | 9.7 | 20.3 | Proven |
| 64 | 2,954 | 24.2 | 29.7 | 78.8 | Proven |
| 256 | 11,177 | 155.0 | 212.1 | 491.8 | Proven |
| 1,024 | 44,228 | 343.3 | 593.4 | 1,815.4 | Proven |
| 4,096 | 179,396 | 1,694.7 | 1,876.1 | 7,635.6 | Proven |

Malformed-input worst cases: oversized 1 MiB+1 input rejected `ResourceLimit` in 0.4 µs; depth-4096 proposition rejected `ResourceLimit` in 226.7 µs; noncanonical percent escape rejected `InvalidCertificate` in 0.1 µs.

Dependency/cache (1,000 nodes): dependency fingerprint chain 1,225.5 µs; transitive dependents query 912.5 µs (999 dependents); acyclic cycle check 278.1 µs; cache store 1,000 entries 5,463.8 µs; cache lookup 9.7 µs/entry; pure selective invalidation 1,470.6 µs (1,000 removed); peak working set 15.47 MB.

## G. Guarantees and limitations

### What has actually been established

- A certificate is accepted only if the independent kernel re-checks every step against the exact obligation proposition, explicit authorized premises, valid premise references, supported rules, and verified direct/transitive dependencies.
- The six proof states remain distinct, with deterministic exit codes and trust reports; unsupported logic never becomes `Proven`, and resource exhaustion never becomes `Proven`.
- Serialization is deterministic and canonical; malformed, noncanonical, oversized, and adversarially nested inputs fail closed.
- Dependency fingerprints and cache keys bind content and kernel/format identity; selective invalidation preserves unaffected entries; stale keys are rejected; the standalone checker always revalidates.
- Trust reports explicitly identify checker identity, TCB components, undischarged assumptions/axioms, dependencies used, unresolved obligations, untrusted generator status, and the distinction between proof validity and specification correctness.
- AI candidates remain untrusted, cannot self-authorize premises, and cannot alter verification results through confidence or claims.

### What remains unproven / explicit non-claims

- No automatic compiler certificate generation in this milestone; existing compiler NVE analysis/enforcement behavior is unchanged.
- No general theorem prover, quantifier instantiation, induction/coinduction, termination, concurrency/temporal reasoning, SMT, non-linear/real/floating-point reasoning, or external solver-certificate support.
- A valid proof does not establish that the specification captures the intended requirement; specification adequacy is a separate judgment.
- No proof of arbitrary FFI bodies, OS behavior, hardware faults, or side channels; assumptions and axioms are visible but not automatically true.
- SHA-256 integrity footers/cache hashes are not signatures; adversarial rewriting of both payload and hash is not prevented by hashing, only by kernel re-checking (and cache entries are untrusted optimization data).
- Windows x64 `RelWithDebInfo` is qualified; native Linux qualification remains deferred in `TODO_FOR_LINUX.md`; Debug remains unsupported by design.

### Trusted assumptions and trusted computing base

- **TCB:** `ProofCrypto`, `ProofIR`, `ProofSerializer`, `ProofChecker` in `nirqoba_proof_kernel`, plus the minimal `nirqoba-proof-check` argument/file/exit-code wrapper.
- **Outside TCB:** `ProofGenerator`, obligation bridge/builder, `AiCandidateAdapter`, `ProofCache`, `DependencyGraph`, benchmark harness, compiler integration, and all external/AI generators.
- **Trusted premises:** only assumptions/axioms explicitly authorized by host `CheckerContext` allowlists or explicit certificate declarations accepted by host policy; dependency entries supplied as `Proven` by the host context are trusted only after the kernel's direct/transitive status and cycle checks. Host/compiler configuration, the SHA-256 implementation, the C++ runtime/toolchain, and the Windows x64 measurement platform are trusted infrastructure.

### Explicit non-claims

Phase 9 does not claim that NIRQOBA programs are generally correct, that AI-generated proofs are trustworthy without checking, that checked specifications are correct, that the cache is tamper-proof, or that unsupported logic has been reasoned about. The checker is the authority; the certificate is the evidence; the specification defines what is being proven.
