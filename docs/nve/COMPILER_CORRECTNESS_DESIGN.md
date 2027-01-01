# Compiler Correctness and Translation Validation Design (NVE Phase 10, `1.217-beta`)

This document defines the supported subset, the observable semantics checked at
each compiler boundary, the independent translation-validation (TV) evidence
format, the checker rules, and the trust boundary for Phase 10. It describes the
actual compiler pipeline in this repository; it does not describe an idealized
language or a fully verified compiler.

## 1. Scope and non-claims

Phase 10 adds an independent, fail-closed validator for concrete compiler
outputs and a stable evidence bundle format. It builds on the Phase 9 proof
kernel by reusing its SHA-256 implementation, status vocabulary, and exit-code
mapping. The Phase 9 proof kernel remains an independently usable library and
standalone CLI (`nirqoba-proof-check`); its serialized proof format and checker
rules are unchanged.

Translation validation is **not** a fully verified compiler. The checker proves
only that the supplied evidence bundle is well formed, binds to the supplied
artifact bytes, links correctly to predecessor evidence, and passes the
kernel's fixed preservation checks for the supported subset. The checker itself
is part of the trusted computing base. Source specifications, runtime behavior,
the operating system, the linker, the assembler, LLVM/MLIR, and the target
architecture remain outside the proved boundary.

Phase 10 does not add concurrency, termination, liveness, side-channel,
floating-point, or general theorem-proving guarantees. Those remain Phase 11+
work.

## 2. Supported subset and source semantics

The supported subset for TV is deliberately small and is enforced fail-closed:
an artifact containing an unmodeled construct is reported as `Unsupported`,
never silently accepted.

For a supported program:

- The entry module defines `int function main()`. Imported modules may define
  functions; non-entry module functions are qualified as `<module>.<name>` in
  TIR and later artifacts. Extern declarations have no body and are not
  required to appear as defined TIR functions.
- Function parameters and return types are drawn from a mapped scalar/pointer
  set: `int`/`int64`/`uint`/`uint64` (TIR `i64`), `int32`/`uint32`
  (`i32`), `bool` (`i1`), `string`/`uint8*`/`ptr` (`ptr`), aggregate
  arrays written `T[N]` where `T` is in the subset, and named struct types
  declared in the AST (lowered to `S<length><name>`). Unrecognized types make
  the artifact `Unsupported`.
- Verification clauses use the documented NVE forms: static `verify`,
  `verify runtime`, `verify hybrid`, static `reject`, and
  `reject runtime`, with clauses `require`, `assert`, `ensure`,
  `invariant`, `reject`, and `forbid`. At the TIR boundary `forbid` and
  `reject` clauses are both represented as obligation kind `reject`.
- Contract clause expressions are compared as normalized source text (outer
  parentheses stripped, quote escapes unescaped). Phase 10 does not parse
  arbitrary contract expressions into logical formulas; that remains the
  Phase 9 proof kernel's explicit small-logic model.

Semantics are expressed observationally at each boundary rather than as a
full operational big-step semantics of every language feature.

### 2.1 Compiler stages observed by TV

`run_pipeline` performs: module resolution, lexing/parsing, semantic analysis
and NVE static verification, TIR lowering and TIR verification, TIR→MLIR
translation, the MLIR lowering pipeline, MLIR→LLVM IR translation, target
machine creation, LLVM optimization, object emission, and linking. There is no
serialized semantic IR between the AST and TIR; semantic analysis is validated
through its first observable artifact, TIR. The TV boundary named
`ast-to-tir` therefore covers the combined frontend/sema/TIR-lowering
boundary, not a separately serialized Sema artifact.

## 3. Intermediate representation contracts

### 3.1 TIR

`--emit=tir` is the stable textual TIR. For the supported subset the TV parser
extracts:

- defined functions with parameter and return types;
- `tir.verify_obligation` records with kind, state, contract id, scope, trust,
  and source text;
- calls (`tir.call @name(...)`) and the guard-call forms
  `@nve.runtime_guard` and `@nve.reject_guard`;
- TIR drop operations when present.

Verification-aware TIR invariant checked by TV: a clause whose AST mode is a
runtime mode lowers either to a statically proven obligation or to a
`runtime_enforced` obligation; each `runtime_enforced` obligation in a
function must have a matching lowered guard call in the same function (count
per function). A static-mode clause must not silently become a runtime-only
obligation in the supported subset.

### 3.2 MLIR

`--emit=mlir` contains two sections: unlowered MLIR (nrq/func dialect) and
lowered MLIR (LLVM dialect). The module carries `nirqoba.nve_manifest` and
functions carry `nirqoba.nve_obligations`. TV parses both sections
independently and treats their manifest attributes and function-level
obligation attributes as part of the preservation contract.

TIR→MLIR and MLIR lowering obligations checked by TV:

- TIR obligations are represented by the decoded MLIR manifest records with
  equal `(function, kind, state, contract, scope, trust, text)`;
- unlowered and lowered MLIR have identical function inventories, function
  obligation attributes, manifest strings, and per-function guard-call counts;
- internal calls present in TIR to TIR-defined functions remain as calls in
  unlowered MLIR;
- when TIR contains a drop operation, lowering expands it to a call to the
  recorded release callee rather than dropping destruction silently.

The dead-slot-clear removal helper in `TirToMlir.cpp` is not separately
serialized; TV does not claim to prove that simplification in isolation. Its
effect is covered by the existing TIR/TIR-verifier and lowering regression
suites and by the observable MLIR contracts above.

### 3.3 LLVM IR and optimization

`--emit=llvm-raw` and `--emit=llvm` are parsed for definitions,
declarations, normalized signatures, calling convention, calls, guard calls,
decoded string constants, NVE metadata manifest, and target metadata.

- Raw→optimized: manifest metadata is byte-for-byte equal; the optimized module
  declares the supported target triple (`x86_64-pc-windows-msvc`) and its
  `nrqoba.target.triple` metadata agrees with it; externally visible
  definitions keep their names and normalized signatures/default calling
  convention; `main` remains defined; total runtime guard call counts are
  preserved (not reduced); guard metadata strings present in raw LLVM remain
  present after optimization.
- Unsupported target triples or non-default external calling conventions are
  reported as `Unsupported`; a mismatch between raw and optimized ABI shape is
  `Disproven`.

### 3.4 Object and executable artifacts

`--emit=obj` produces a COFF object. The TV parser validates the COFF header,
section table, symbol table bounds and string table, and extracts defined and
undefined external symbols. TV checks:

- machine type is x86_64 COFF (`0x8664`); another machine is `Unsupported`;
- externally visible LLVM definitions appear as defined symbols in the object;
- runtime functions called by LLVM appear as undefined external symbols in the
  object;
- guard metadata string constants from LLVM appear in the object bytes.

The linked executable is a PE32+ image. TV validates MZ/PE headers, x86_64
machine, PE32+ optional header, section bounds, and that the entry point lies
in an executable section. It also checks that guard metadata string constants
present in the object appear in the executable bytes. Full behavioral
correctness of the executable is **not** proved by the PE structural check; it
is covered separately by build-and-run regression tests, which are testing
evidence, not formal proof.

## 4. Evidence bundles and binding

The independent evidence format is `NVE-TRANSFORM-V1`, serialized
canonically with percent-encoded strings (the same canonical alphabet as the
proof kernel: `[A-Za-z0-9_.-]` literal, everything else `%XX` uppercase) and a
SHA-256 integrity footer over the exact body bytes.

A bundle records:

- `transformation`: one of `ast-to-tir`, `tir-to-mlir`,
  `mlir-to-llvm-raw`, `llvm-optimize`, `llvm-to-object`,
  `object-to-executable`;
- `transform_version=1`, `spec_id`, `spec_sha256` (hash of the semantics
  specification text/record used to justify the check set);
- untrusted `producer_kind` (always reported with `generator_trusted=false`);
- exact input artifact kind, SHA-256 and byte size;
- exact output artifact kind, SHA-256 and byte size;
- the required check list (fixed per transformation and validated by the
  checker against its own table; the generator cannot weaken it);
- sorted unique dependency bundle SHA-256 values for an explicit chain.

The bundle contains hashes and descriptors, not artifact bodies. The CLI binds
artifact bytes with `--artifact <sha256>=<path>` (or the `--input`/`--output`
conveniences for the top-level bundle). The checker recomputes every SHA-256
and byte size itself and rejects mismatches as `InvalidCertificate`.

Generation (`nirqoba-tv-gen`) is deliberately outside the checker TCB and has
no authority: it only hashes files and writes canonical bundles. The checker
never trusts its claims, check list, dependency claims or status; it re-parses
both artifacts and re-runs every mandatory check.

## 5. Independent checker and status semantics

`nirqoba_tv_kernel` contains only `TVEvidence`, `TVSerializer`,
`TVArtifacts` (independent parsers) and `TVChecker`, and links only the
Phase 9 proof kernel for SHA-256 and the shared status vocabulary. It has no
compiler, MLIR, LLVM, generator, cache, network or runtime dependency. The
standalone tool is `nirqoba-tv-check`.

Statuses and exit codes match Phase 9:

| Status | Exit | Meaning in TV |
|---|---:|---|
| `Proven` | 0 | Bundle/bindings valid and every mandatory check passed, with all dependencies proven |
| `Disproven` | 2 | A mandatory preservation check failed (behavior-changing or malformed transformation output) |
| `Unproven` | 3 | Evidence is incomplete: a declared dependency or required artifact is missing |
| `Unsupported` | 4 | Transformation, artifact feature, type, target or ABI is outside the supported subset |
| `InvalidCertificate` | 5 | Malformed/noncanonical bundle, bad footer, tampered/mismatched hash or size, bad chain link, cycle, or invalid input artifact binding |
| `ResourceLimit` | 6 | Bounded resource limit exceeded (bytes, functions, obligations, dependencies, depth) |

Exit code 1 is reserved for CLI usage and file I/O errors. Checks are
deterministic: identical bytes and limits produce identical output, and the
checker keeps no cache or mutable state.

## 6. Backend, ABI, memory and runtime assumptions

The validated backend assumptions are explicit:

- Target: Windows x64 using the `x86_64-pc-windows-msvc` triple, COFF object
  format, PE32+ executable format, and the default C calling convention for
  externally visible functions.
- The LLVM and MLIR implementations, the system linker, the C runtime, the
  statically linked Nirqoba runtime, the operating system loader, and the
  physical x86-64 processor are trusted components.
- TV checks structural ABI facts (triple, machine, symbol/signature
  preservation, guard-call and guard-metadata preservation, executable entry
  point). It does not model every instruction or the x86-64 memory model, does
  not prove the optimizer's instruction rewrites, and does not prove runtime
  library code.
- Runtime guard semantics observed at the IR boundaries are that
  `runtime_enforced` obligations lower to `nrq_nve_guard` or
  `nrq_nve_reject_guard` calls with their contract metadata; the runtime's
  enforcement implementation is assumed and covered by runtime tests.
- No claim of end-to-end verification is made. The evidence chain from AST
  through executable is explicit and independently re-checked, but it remains
  conditional on the TCB and assumptions above.

## 7. Trusted computing base and separation

Trusted for TV:

- `nirqoba_tv_kernel`: evidence serializer/parser, artifact parsers,
  preservation checks, bounded deterministic driver;
- `nirqoba_proof_kernel` crypto/status primitives reused by TV;
- `nirqoba-tv-check` CLI argument/file handling;
- the semantics definitions in this document and the fixed mandatory check
  table compiled into the checker.

Untrusted / outside the TCB:

- `nirqoba-tv-gen`, tests, and any other bundle producer;
- the compiler and its emitters (the producer of the artifacts being checked);
- LLVM, MLIR, linker, runtime, OS and hardware.

The Phase 9 proof kernel remains separately built and tested; its proof
certificate format and checker logic are not modified by Phase 10.

## 8. Validation matrix.

| Boundary | Input → output artifacts | Mandatory checks |
|---|---|---|
| `ast-to-tir` | `--emit=ast` → `--emit=tir` | function-inventory, signature-preservation, verification-obligations, module-qualification, entry-point |
| `tir-to-mlir` | `--emit=tir` → `--emit=mlir` (both sections) | function-inventory, signature-preservation, verification-obligations, runtime-guards, manifest-integrity, call-graph-preservation, drop-lowering, entry-point |
| `mlir-to-llvm-raw` | `--emit=mlir` → `--emit=llvm-raw` | function-inventory, signature-preservation, verification-obligations, runtime-guards, manifest-integrity, call-graph-preservation, entry-point |
| `llvm-optimize` | `--emit=llvm-raw` → `--emit=llvm` | manifest-integrity, exported-symbols, signature-preservation, runtime-guards, target-abi, entry-point |
| `llvm-to-object` | `--emit=llvm` → `--emit=obj` | object-symbols, target-abi, runtime-guards, exported-symbols |
| `object-to-executable` | COFF object → linked PE executable | executable-structure, target-abi, runtime-guards, entry-point |

Each check is implemented in the independent kernel; the bundle's check list is
rejected if it does not exactly match this table for the declared
transformation.

## 9. Adversarial and regression coverage

Tests cover actual compiler outputs for every boundary in the matrix, plus
adversarial cases: equivalent and behavior-altering transformations, tampered
bundles and certificates, stale evidence after artifact/source change, missing
dependencies/artifacts, wrong or unsupported transformations, ABI/target
mismatches, resource limits, determinism, and Phase 9 kernel regression tests.
Compiler build-and-run programs are tested separately and clearly labeled as
testing evidence. Single-host Windows x64 `RelWithDebInfo` qualification is the
only claimed platform; native Linux qualification remains deferred and Debug
builds remain unsupported by design.

## 10. Implementation notes.

### 10.1 Components and build targets

- `compiler/include/nirqoba/NVE/TVEvidence.h`, `TVSerializer.{h,cpp}`,
  `TVArtifacts.{h,cpp}`, `TVChecker.{h,cpp}` and `TVGenerator.{h,cpp}`
  implement the independent kernel, canonical `NVE-TRANSFORM-V1` serializer,
  five artifact-family parsers (text AST/TIR, two-section MLIR, LLVM IR,
  COFF/PE binaries), checker, and untrusted generator used by tests.
- `compiler/tools/nirqoba-tv-check/main.cpp` builds
  `nirqoba-tv-check`, linked only to `nirqoba_tv_kernel` and the Phase 9
  proof kernel. It performs no compilation and never calls the generator.
- `compiler/tools/nirqoba-tv-gen/main.cpp` builds `nirqoba-tv-gen`, an
  untrusted bundle producer. `nirqoba-tv-gen --spec-hash <file>` prints the
  SHA-256 used as `spec_sha256`; verification runs with
  `nirqoba-tv-check verify <bundle>`.
- TV builds are separate static libraries and executables; the Phase 9 proof
  kernel is linked, not forked or duplicated.

### 10.2 Checker invocation and result reporting

```
nirqoba-tv-check verify <bundle.nvetv>
    --input <artifact> --output <artifact>
    --artifact [<claimed-sha256>=]<file> ...
    --dep <bundle.nvetv> ...
    [--json]
    [--max-bytes N] [--max-artifact-bytes N]
    [--max-dependencies N] [--max-depth N]
```

`--input` and `--output` bind a file to the bundle's declared input/output
digest; a digest or size disagreement is `InvalidCertificate`. A plain
`--artifact` file is content-addressed by its actual hash and satisfies a
descriptor only on exact SHA-256 match; a missing descriptor is `Unproven`
with the digest listed in `unresolved:`. `--dep` supplies dependency
bundles, which the checker re-verifies and links by digest and output-to-input
descriptor equality; dependencies may be supplied in any order and duplicates
are tolerated. `--max-bytes` bounds the top bundle and every dependency
bundle.

Status precedence is `Disproven > ResourceLimit > InvalidCertificate >
Unsupported > Unproven > Proven`. Exit codes reuse the Phase 9 vocabulary:
`0` Proven, `2` Disproven, `3` Unproven, `4` Unsupported, `5`
InvalidCertificate, `6` ResourceLimit; `1` is a CLI or I/O error. JSON output
carries `status`, `exit_code`, `checker_id`, `transformation`,
`spec_id`, `spec_sha256`, `input`, `output`, `producer_kind`,
`generator_trusted` (always `false`), the per-check list, `dependencies`,
`unresolved`, `trusted_components` and `detail`. Verification is
deterministic and bounded by the default limits in `TVLimits`.

## 11. Qualification status and explicit limits.

- **Tested evidence (Windows x64 `RelWithDebInfo`):** 34 TV kernel unit tests;
  58 standalone CLI fixtures built directly in Python; 69 compiler-output tests
  that compile `nve_runtime_guard_pass`, `nve_reject_contracts_trust`,
  `nve_capability_runtime_allow` and
  `nve_runtime_standalone_reject_pass` and prove all six boundaries for each;
  20 adversarial sweep checks (648 checker invocations) covering byte flips,
  prefix truncations, JSON/text parity, determinism, resource-limit
  boundaries, duplicate/missing dependencies and oversized inputs; 381/381
  `nve_` integration cases; 61 Phase 9 proof unit tests and 15 proof CLI
  tests as unchanged-kernel regression.
- **Tightened check:** the pre-optimization LLVM module is normally
  target-neutral; if it does declare `target triple` or
  `nrqoba.target.triple` metadata, that value must equal the post-optimization
  target, otherwise `llvm-optimize` fails `target-abi` (`Disproven`).
- **Manifest contract scope:** for `tir-to-mlir` the integrity contract is the
  decoded obligation record set and equality of the unlowered and lowered
  manifest strings; the `NVE-MANIFEST-V5` header hash is not recomputed by
  TV. For `mlir-to-llvm-raw` and `llvm-optimize` the full manifest string
  is compared between stages. Tampering with obligation records or with one
  stage's manifest is rejected.
- **Unsupported / fail-closed areas:** aggregate/drop-heavy programs whose
  lowered helper inventory leaves the supported subset, non-default calling
  conventions such as `fastcc`, generic/import/capability constructs outside
  the subset, and unimplemented parser constructs are `Unsupported` or
  `Disproven`; they are never treated as proof. The `adt_cdmm_drop_walk`
  fixture is expected to fail closed because MLIR emits planned helpers that
  later lower with `fastcc`. The dead-slot-clear helper is not validated in
  isolation; the `drop-lowering` check covers recorded release callees.
- **Boundary granularity:** there is no separately serialized Sema artifact in
  this version, so AST to Sema to TIR is validated as one `ast-to-tir`
  boundary; TIR transforms have no separate before/after serialized artifacts,
  so their observable contract is validated at `tir-to-mlir` and downstream.
  No fully verified compiler claim is made: this is translation validation of
  listed transformations against this design's supported subset and explicit
  TCB, not a proof of the compiler implementation, source-language semantics or
  target hardware.

### S11 pipeline per-function checks (`1.287-beta`)

In addition to the TV checks above, `CompilationPipeline` compares each
function's `nirqoba.nve_obligations` record against the static engine's
expected record after MLIR translation, after the MLIR optimization pipeline
(`--emit=mlir`) and after the MLIR lowering pipeline. The comparison rejects
missing, changed or unexpected functions as well as malformed, empty,
mixed-function or duplicate attributes, failing compilation with `NRQ3053`.
This is a runtime-pipeline integrity check over the existing attributes, not a
second translation validation and not a formal proof of the compiler.
