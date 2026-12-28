# NVE Phase 9 Proof System & Independent Verification Design (`1.212-beta`)

Target baseline: `1.212-beta`. Target platform: Windows x64
(`x86_64-pc-windows-msvc`). This document defines the contracted proof model,
certificate format, trusted computing base (TCB), trust-boundary reporting,
standalone verification workflow, security hardening, and explicit limits for
NVE Phase 9. Qualification evidence and measured results are in
`reports/nve-1.212-beta.md`; the milestone builds on the Phase 8.4
`1.207-beta` baseline (`8b4d65eb`).

## 1. Overview and philosophy

Phase 9 adds an independently checkable proof layer on top of NVE's existing
static verification, contracts, rejection policy, memory-safety checks,
capabilities, secret handling, and resource guarantees.

Proof **production** is untrusted; proof **checking** is small, standalone,
and deterministic.

> **The checker is the authority. The certificate is the evidence. The
> specification defines what is being proven.**

- Every certificate is treated as untrusted input, whether it was written by
  hand, emitted by the compiler, produced by an external solver, or generated
  by an AI system.
- The checker re-validates every inference step, proposition hash, premise
  reference, assumption/axiom declaration, dependency reference, and resource
  bound. Generator claims are never accepted as evidence.
- Unknown or malformed input fails closed. There is no heuristic downgrade,
  best-effort parse, or silent fallback.
- Verification runs without the compiler, generator, or AI model through the
  standalone `nirqoba-proof-check` executable, which links only the small
  `nirqoba_proof_kernel` static library.

## 2. Six distinct proof states

Every check resolves to exactly one state. States are never collapsed into a
binary pass/fail result.

| State | Exit code | Meaning |
|---|---:|---|
| `Proven` | `0` | A syntactically valid, integrity-checked certificate derives the exact target proposition from supported rules and explicit premises/dependencies. The result remains conditional on reported assumptions/axioms. |
| `Disproven` | `2` | The kernel established a refutation of the target proposition: either a final conclusion `Not(target)` was proved, or the final step is a ground integer comparison equal to the target that evaluates to false. |
| `Unproven` | `3` | The input is well-formed and in supported scope, but a required dependency is missing or its verified state is `Unproven`. Absence of proof is not disproof. |
| `Unsupported` | `4` | The obligation or a step uses a represented logic class outside the kernel (`ForAll`/`Exists` quantifiers or `Iff`), or a dependency's state is `Unsupported`. |
| `InvalidCertificate` | `5` | Version, binding, canonical syntax, UTF-8/percent-encoding, integer range, integrity SHA-256, structure, rule signature, assumption/axiom authorization, hash, or dependency-consistency checks failed. |
| `ResourceLimit` | `6` | A deterministic safety bound (bytes, steps, proposition depth, premises, dependency count/depth) was exceeded. |

Exit code `1` is reserved for CLI usage and file-I/O errors and is not a proof
state. In particular, `ResourceLimit` is never reported as `Proven`, and
`InvalidCertificate` is never softened to `Unproven`.

## 3. Proof obligation representation

`nirq::nve::proof::ProofObligation` (`ProofIR.h`) has these fields:

- **`obligation_id`** — stable content-derived identifier. For compiler NVE
  obligations, `obligation_from_nve` (`ProofGenerator.cpp`) builds a
  length-prefixed canonical specification payload from the origin kind, NVE
  obligation kind, function/contract metadata, control-flow context, source
  file/line/column, source text, type information, `static_bound`, and the
  canonical proposition SHA-256. It excludes compiler numeric IDs, pointers,
  and transient addresses. `obligation_id` is
  `obl-<sha256("NVE-OBL-ID-V1" payload)>`; `spec_sha256` is the digest of that
  payload. Moving an obligation to a different source location changes its
  identity and therefore invalidates stale proofs (safe by construction).
- **`proposition`** — typed `Proposition` tree over:
  `BoolConst`, `IntConst` (64-bit signed), `Var`, `Not`, `And`, `Or`,
  `Implies`, `Iff`, `Eq`, `Ne`, `Lt`, `Le`, `Gt`, `Ge`, `InRange`, plus
  representable-but-unsupported `ForAll`/`Exists` markers.
- **Source reference** — `source_file`, `source_line`, `source_column`.
- **`origin_kind`** — e.g. `nve-contract`, `nve-memory`, `nve-resource`,
  `manual`.
- **`dependency_ids`** — declared prerequisite obligation IDs.
- **`spec_sha256`** — digest of the canonical specification payload (empty or
  lowercase 64-hex in manual/standalone obligations).

`Proposition::canonical_string()` is an unambiguous structural encoding using
kind tags and length-prefixed names; `Proposition::sha256()` hashes that
encoding. Structural equality compares all fields. The checker rejects
propositions carrying irrelevant fields for their kind so that hash equality
and structural equality cannot be made to disagree.

## 4. Certificate format (`NVE-PROOF-V1`)

### 4.1 Canonical line format

Certificates are deterministic ASCII/UTF-8 text with LF-terminated records:

```text
NVE-PROOF-V1
obligation_id=<percent-encoded>
generator_kind=<percent-encoded>
conclusion_step_id=<decimal>
declared_assumption_count=<decimal>
declared_assumption=<percent-encoded>   (repeated)
declared_axiom_count=<decimal>
declared_axiom=<percent-encoded>        (repeated)
dependency_count=<decimal>
dependency=<percent-encoded>            (repeated)
step_count=<decimal>
step=<id> <RuleName> <discharged_step_id> <label> <ref_sha256-or-> <premise_count>[ <premise_id>...] <proposition>
END-STEPS
integrity_sha256=<64 lowercase hex>
```

- Strings use canonical percent-encoding: bytes in `[A-Za-z0-9_.-]` are
  literal; every other byte is `%XX` with **uppercase** hex. Escaping an
  unreserved byte, lowercase hex, `%00`, control bytes, malformed escapes, or
  invalid UTF-8 after decoding are rejected. Unused percent-decoded fields
  must be empty where the grammar expects emptiness.
- Integers are decimal, canonical (no `+`, no leading zeros, no `-0`), and
  range-checked for signed 64-bit values or unsigned sizes.
- Step IDs are non-zero and unique. Premises must reference strictly earlier
  verified steps. `END-STEPS`, field order, counts, and all markers are exact.
- `serialize_bundle()` wraps an obligation and certificate in
  `NVE-PROOF-BUNDLE-V1` with `---OBLIGATION---`, `---CERTIFICATE---`, and
  `---END-BUNDLE---` delimiters for `nirqoba-proof-check verify`.

### 4.2 Integrity footer

The final certificate line is `integrity_sha256=<hex>` over the exact bytes of
all preceding lines, including their terminating LF. The parser verifies it
with constant-time comparison before the checker runs.

> **Cryptographic integrity is not mathematical validity.** A valid SHA-256
> footer establishes only that the bytes match the footer digest. It does not
> establish rule soundness, premise truth, or specification correctness.
> Mathematical validity is established solely by `ProofChecker` re-checking
> every step. Anyone can re-hash a forged certificate; the kernel still
> rejects invalid reasoning.

### 4.3 Parser hardening

The parser additionally rejects missing/trailing data, bare CR, unknown
version tags, unknown proposition/rule names, duplicate step IDs, duplicate
or empty list entries, out-of-order fields, counts/lengths that exceed the
remaining input or configured limits, non-canonical integers, malformed
quantifiers, and nesting beyond `min(limits.max_prop_depth, 1024)`.
Unsupported future format versions fail closed as `InvalidCertificate`.

## 5. Supported inference rules

Exact serialized rule names and signatures checked by `ProofChecker`:

1. **`Assumption`** (0 premises) — label must be non-empty and authorized by
   the certificate's `declared_assumptions` or a host-supplied
   `CheckerContext::allowed_assumptions`. Flow tracking marks it undischarged.
2. **`Axiom`** (0 premises) — same authorization model using
   `declared_axioms` / `allowed_axioms`; listed in `TrustReport`.
3. **`TrueIntro`** (0 premises) — concludes exactly `BoolConst(true)`.
4. **`Refl`** (0 premises) — concludes `Eq(a, a)`.
5. **`AndIntro`** (2 premises) — `A`, `B` concludes `And(A, B)`.
6. **`AndElimLeft` / `AndElimRight`** (1 premise) — extracts a conjunct.
7. **`OrIntroLeft` / `OrIntroRight`** (1 premise) — introduces `Or`.
8. **`OrElim`** (3 premises) — `Or(A, B)`, `Implies(A, C)`,
   `Implies(B, C)` concludes `C`.
9. **`ImpliesElim`** (2 premises) — premise 0 is `A`, premise 1 is
   `Implies(A, B)`; concludes `B`.
10. **`ImpliesIntro`** (1 premise, optional `discharged_step_id`) — from `B`
    concludes `Implies(A, B)` where `A` is the conclusion of an earlier
    `Assumption` step; that assumption ID is removed from the open-assumption
    set.
11. **`NotIntro`** (1 premise) — from `Implies(A, BoolConst(false))` concludes
    `Not(A)`.
12. **`NotElim`** (2 premises) — from `Not(A)`, `A` concludes
    `BoolConst(false)`.
13. **`DoubleNegElim`** (1 premise) — from `Not(Not(A))` concludes `A`.
14. **`ExFalso`** (1 premise) — from `BoolConst(false)` concludes any
    well-formed supported proposition.
15. **`IntCompareEval`** (0 premises) — evaluates `Eq`, `Ne`, `Lt`, `Le`,
    `Gt`, or `Ge` over two `IntConst` values using exact signed 64-bit
    comparisons (no wrapping arithmetic). It may also conclude `Not(cmp)`
    when `cmp` is false. A false un-negated comparison cannot be verified as a
    step: when it is the final conclusion and equals the obligation target,
    the result is `Disproven`; otherwise the certificate is invalid.
16. **`IntervalEntails`** (1 premise) — from a valid `InRange(x,[lo,hi])`
    concludes `InRange(x,[lo2,hi2])` only when
    `[lo,hi] ⊆ [lo2,hi2]`.
17. **`IntervalCompare`** (1 premise) — from valid `InRange(x,[lo,hi])`
    concludes a comparison between `Var(x)` and an `IntConst` (either
    ordering) only when the comparison holds for every integer in the closed
    interval. Equality requires a singleton interval; disequality requires the
    interval to lie strictly outside the constant.
18. **`DependencyRef`** (0 premises) — label must be declared in the
    certificate's `dependencies` and present in `CheckerContext::dependencies`
    with matching `obligation_id`, `status == Proven`, a proposition SHA-256
    matching both the referenced dependency and the step conclusion, and an
    acyclic dependency graph within bounds. Every transitive dependency in the
    context must also be present, id-consistent, and `Proven` before reuse.
    Missing/unproven dependencies yield `Unproven`; unsupported dependencies
    yield `Unsupported`.

`Iff` is representable as data but has no introduction/elimination rule in
`NVE-PROOF-V1`; obligations or steps containing `Iff` are classified as
`Unsupported` rather than approximated. Unknown rule identifiers are rejected
as `InvalidCertificate`; there is no ad-hoc rule extension.

### 5.1 Explicitly unsupported proof classes

Well-formed `ForAll`/`Exists`/`Iff` proposition nodes are representable and
produce `Unsupported` (exit `4`) whenever they occur in an obligation or step.
Other classes outside the grammar — unbounded higher-order logic, dependent
types, reflection, general induction/coinduction/termination proofs,
non-linear real/floating-point arithmetic, transcendental functions, SMT
solvers, temporal/distributed model checking, and external solver certificates
— cannot be expressed in `NVE-PROOF-V1` and are rejected as malformed
(`InvalidCertificate`) rather than approximated or accepted.

## 6. Minimal trusted computing base (TCB)

The trusted verification kernel is the static library `nirqoba_proof_kernel`:

- `ProofCrypto` — SHA-256 and constant-time equality.
- `ProofIR` — propositions, statuses, canonical strings/hashes.
- `ProofSerializer` — deterministic serialization and hardened parsing.
- `ProofChecker` — rule checking, limits, dependency checks, `TrustReport`.

`nirqoba-proof-check` links only `nirqoba_proof_kernel` (no LLVM, MLIR, Sema,
`ProofGenerator`, AI code, network, or evaluation facilities). The standalone
CLI wrapper adds only argument/file handling and exit-code mapping.

Outside the TCB: `ProofGenerator` (`obligation_from_nve`,
`SimpleCertificateBuilder`, `AiCandidateAdapter`), `ProofCache`,
`DependencyGraph`, the benchmark harness, compiler integrations, and any
external/AI proof generator. A kernel audit in `reports/nve-1.212-beta.md`
records the soundness and hardening findings fixed during qualification.

## 7. Dependency tracking, incremental reuse, and cache integrity

- **Acyclic obligation dependencies:** the checker validates every declared
  dependency and its transitive context dependencies against
  `CheckerContext` using three-colour DFS with a hard depth bound. Each node
  must be present, id-consistent, and `Proven` before reuse; missing or
  unproven transitive nodes yield `Unproven` and are reported as unresolved,
  unsupported nodes yield `Unsupported`, and self-dependencies or cycles are
  rejected as `InvalidCertificate`. `DependencyGraph` performs the same
  acyclicity check iteratively for large graphs.
- **Incremental cache key:** `ProofCacheKey` commits to
  `obligation_id`, `prop_sha256`, `cert_sha256`,
  `dep_fingerprint_sha256`, and `format_version`. `ProofCacheKey::digest()`
  hashes a length-prefixed encoding of all fields. A cache entry is usable
  only for an exact key match.
- **Dependency fingerprints:** `DependencyGraph::dependency_fingerprint(id)`
  hashes the node's own artifact fingerprint plus all transitively reachable
  dependency IDs and fingerprints in deterministic sorted order. Changing a
  dependency changes its fingerprint and therefore every dependent's
  fingerprint and cache key.
- **Selective invalidation:**
  `ProofCache::invalidate_with_dependents(graph, changed_id)` erases the
  changed entry and all transitive dependents; unrelated entries remain.
- **Cache-entry integrity:** entries store SHA-256 over key digest, status,
  and `checker_id`. `store()` accepts only complete valid content hashes,
  cacheable statuses (not `InvalidCertificate`/`ResourceLimit`), and
  `ProofChecker::kCheckerId`. `lookup()` revalidates key equality, key digest,
  checker ID, status, and integrity; `strict_recheck=true` always bypasses
  the cache. Deserialization rejects oversized input (4 MiB), more than 4096
  entries, duplicate/incomplete fields, malformed hashes, unknown checker
  IDs, non-cacheable statuses, duplicate entries, count mismatches, and bad
  entry integrity without mutating existing state.
- **Correctness before cache performance:** the standalone checker never
  consults `ProofCache`; every CLI verification re-parses and re-checks the
  certificate. A compiler-side cache hit is a memoization of an earlier
  kernel verification for byte-identical evidence, proposition, and
  dependency fingerprints under the same kernel/format version — never a
  substitute for the first independent check or for strict revalidation when
  required.

## 8. Trust-boundary reporting (`TrustReport`)

Every verification produces a deterministic `TrustReport` (`format_text()`
and `format_json()`) containing:

- `status` (one of the six states), `checker_id`, `detail`.
- `obligation_id`, canonical `proposition`, `origin_kind`, `spec_sha256`.
- `generator_kind` and `generator_trusted` (always `false`).
- `trusted_assumptions` / `trusted_axioms` — only the undischarged assumption
  labels and axiom labels that flow into the final conclusion step.
- `dependencies_used` — declared dependency labels actually used by the
  conclusion step and verified against context.
- `unresolved_obligations` — missing/unproven dependency labels, including
  transitive dependencies.
- `tcb_components` — `ProofCrypto`, `ProofIR`, `ProofSerializer`,
  `ProofChecker`.
- `spec_validity_note` — explicit statement that proof validity does not
  establish specification correctness.

> **Proof validity is distinct from specification correctness.** A valid proof
> shows that the conclusion follows from premises and kernel rules. It cannot
> show that the intended real-world property was specified, that an assumption
> is true, or that unmodeled FFI/OS/hardware behavior matches the model.

## 9. AI-assisted proof generation boundary

AI and other external generators are strictly outside the TCB.
`AiCandidateAdapter::sanitize_candidate`:

- Forces `generator_kind` to `untrusted-ai` (or a sanitized
  `untrusted-*` tag of bounded safe characters).
- Ignores `claimed_proven`, `confidence_score`, and `requested_assumptions`.
- Clears **all** candidate-declared assumptions and axioms. An AI candidate
  can never authorize its own premises; only a host-supplied
  `CheckerContext::allowed_assumptions` / `allowed_axioms` allowlist (for
  example via `--strict-assumptions`/`--strict-axioms` with explicit host
  configuration) can authorize a premise, and it is still reported in
  `TrustReport`.
- Clears any pre-existing integrity digest.

`AiCandidateAdapter::is_trusted_generator` always returns `false`. Candidate
counterexamples (`CandidateCounterexample`) start with `validated = false`;
no adapter code marks them verified, and they require independent validation
before use. AI systems may also propose candidate specifications or
invariants, but only as untrusted input outside the TCB: there is no adapter
path that converts such a proposal directly into a trusted obligation or
marks it validated. A host/compiler must explicitly construct a
`ProofObligation` (for example through `obligation_from_nve` or a manual
obligation with a recorded source reference and `spec_sha256`) before a
certificate can be checked, and specification adequacy remains a separate
specification-validity judgment. The kernel and standalone checker contain no
AI model, confidence logic, or generator dependency and remain fully
functional without AI tooling.

## 10. Security hardening checklist (implemented)

- **Parser:** bounded bytes; iterative proposition parsing; hard depth cap;
  canonical percent-encoding/UTF-8/integer validation; duplicate/empty list
  rejection; count-versus-remaining-input checks before reservation;
  exact version/marker/field checks; trailing-garbage rejection.
- **Kernel:** total rule dispatch; strict structural equality and hash checks;
  canonical proposition-field validation; explicit assumption/axiom
  authorization; conclusion-scoped trust lists; iterative cycle DFS with
  hard depth bound; limits checked before dispatch; no silent status
  conversions.
- **Arithmetic:** signed 64-bit parsing via `std::from_chars` with range
  checks; no arithmetic transforms that can overflow; closed-interval bounds
  checked directly; `lo > hi` rejected.
- **Memory safety:** value semantics, bounds-checked containers, iterative
  traversals for adversarial proposition/graph depth, bounded reservations,
  no raw pointer arithmetic, eval, dynamic loading, or shell execution in the
  TCB.
- **Resource exhaustion:** default limits `max_steps=4096`,
  `max_prop_depth=64`, `max_cert_bytes=1 MiB`, `max_dependencies=256`,
  `max_dep_depth=32` (hard proposition depth 1024, hard dependency depth 256,
  cache input 4 MiB / 4096 entries). Exceeding a bound returns
  `ResourceLimit` deterministically.
- **Serialization/cache integrity:** canonical serialization round-trips
  byte-for-byte; tampering, stale keys, unknown kernel IDs, malformed hashes,
  and corrupted entries are rejected fail-closed.

## 11. Standalone verification workflow

```text
nirqoba-proof-check verify <bundle.nveproof> [--json]
  [--max-steps N] [--max-depth N] [--max-bytes N]
  [--strict-assumptions] [--strict-axioms]
nirqoba-proof-check hash <file>
```

The verifier reads a serialized bundle, checks its integrity footer, parses
canonical data, and invokes `ProofChecker`. It does not require the compiler,
generator, source files, or AI model. Two executions on identical bytes
produce identical reports. Strict flags reject any assumption/axiom that is
not authorized by a non-empty host allowlist (the CLI has no allowlist
option, so strict mode rejects all assumption/axiom steps).

Reproducible qualification fixtures are generated without the compiler or
proof generator by `tests/proof/run_proof_cli_tests.py`, which invokes the
standalone executable in a separate process and checks exit codes, JSON
reports, deterministic output, strict modes, and malformed inputs.

## 12. Known limitations and non-claims

- **Small decidable kernel:** no general theorem prover, quantifier
  instantiation, induction, termination, concurrency/temporal reasoning, SMT,
  or real/non-linear arithmetic. Unsupported forms fail closed.
- **No automatic compiler certificate generation in this milestone:** the
  compiler bridge produces stable `ProofObligation` objects from NVE
  obligations; certificates are built by the untrusted convenience builder or
  external tools. Existing compiler NVE analysis/enforcement behavior is
  unchanged.
- **Specification trust gap:** the kernel checks derivation against the
  canonical proposition and reported `spec_sha256`; it does not prove that the
  specification captures the intended requirement.
- **Assumption/axiom risk:** a `Proven` result with non-empty
  `trusted_assumptions`/`trusted_axioms` is conditional. An assumption or
  axiom declared in a certificate is visible, not automatically true; AI
  candidates cannot declare their own (host allowlist required).
- **Integrity vs authenticity:** SHA-256 detects corruption and un-rehashed
  edits, not adversarial rewriting of both payload and hash. Soundness comes
  from kernel re-checking, not from the footer.
- **Cache trust:** cache entries are keyed by content digests and a known
  kernel ID, but their integrity hashes are not signatures. Treat cache files
  as untrusted optimization data; the standalone verifier always re-checks.
- **No runtime/FFI proof:** arbitrary FFI bodies, OS behavior, hardware
  faults, and side channels are outside the model.
- **Platform:** Windows x64 `RelWithDebInfo` qualified; native Linux
  qualification remains deferred in `TODO_FOR_LINUX.md`; Debug is unsupported
  by design for NVE qualification.
