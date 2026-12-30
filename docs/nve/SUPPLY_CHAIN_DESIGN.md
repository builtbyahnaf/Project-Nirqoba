# Nirqoba Supply Chain Trust Design (S6, `1.262-beta`)

This document describes the supply-chain evidence kernel, the
`NIRQOBA-*` canonical document formats, signature and trust-store rules,
verification policy, authenticated rollback state, the dependency lockfile,
compiler CLI usage (`lock`, `sign`, `verify`, and the build evidence options),
compiler audit integration, and the explicit failure and trust limits of the
implementation in `1.262-beta`.

Related documents: [CLI reference](supply-chain-cli.md),
[toolchain integrity](../compiler/toolchain-integrity.md),
[installer integrity](../compiler/installer-integrity.md),
[audit subsystem](../stdlib/audit.md), and the qualification report
`reports/nve-1.262-beta.md`.

## 1. Trust distinctions

The supply-chain layer keeps five properties separate. Each one is backed by
a different mechanism, and none of them implies the others:

| Property | Mechanism | What it shows | What it does not show |
|---|---|---|---|
| Integrity | SHA-256 digest, canonical `integrity_sha256` footer, artifact and tree digests | The bytes are the bytes that were hashed; accidental corruption or unsigned edits are detected | That the bytes came from a trusted party |
| Provenance | `NIRQOBA-PROVENANCE-V1` record | How the artifact was produced: compiler identity, source revision state, build configuration, inputs, tools, allowlisted environment value hashes and dependency tree digests | That the record is authentic, complete or truthful, or that the build was safe |
| Authenticity | `NIRQOBA-SIGNATURE-V1` envelope verified against an explicit `NIRQOBA-TRUST-V1` trust store | The signer held the HMAC secret or RSA private key for the exact signed bytes, according to the store's active/revoked state | That the signer is trustworthy or the artifact is safe |
| Reproducibility | Provenance `reproducibility` field | Currently always `not-verified`; the COFF timestamp makes byte-identical rebuilds unverified | That two builds produce identical bytes |
| Software safety | Not claimed by any supply-chain document | Nothing | This milestone makes no claim that an artifact is free of vulnerabilities or malicious behaviour |

Integrity footers and digests can be recomputed by anyone. Signatures bind
bytes to a key, not to correctness. Hashing the output of a compromised
compiler records which bytes that compiler produced; it does not make the
result safe. Provenance records are integrity-checked but are not
authenticated until they are signed or bound by a signed attestation.

## 2. Canonical evidence encoding

Every supply-chain document uses the same versioned canonical encoding:

1. The first line is the format header, for example `NIRQOBA-PROVENANCE-V1`.
2. Body lines are `key=value`, one per line, with LF line endings only.
3. Keys are not percent-encoded; values use uppercase percent-encoding with
   `A-Za-z0-9-._~` left unreserved. Raw `|` is the composite delimiter:
   composite values are built by encoding each component and joining them
   with `|`, so empty components are preserved unambiguously.
4. The last line is `integrity_sha256=<hex>`, the SHA-256 of the header line
   and body lines (including the final LF before the footer line).

Parsing fails closed on: CR or NUL bytes, missing or wrong header, missing or
mismatched footer, malformed or non-canonical percent-encoding (for example
lowercase hex or an encoded unreserved character), duplicate scalar fields,
unknown fields, malformed composite field arity, non-canonical integer
tokens, and any document that does not re-serialize byte-for-byte to the
input. Bound checks reject documents over 8 MiB, over 131072 lines, lines
over 16384 bytes, or more than 200000 fields. The footer detects corruption
and unsigned edits; it is not a signature.

## 3. Evidence document catalogue

| Format header | Purpose | Key fields |
|---|---|---|
| `NIRQOBA-PROVENANCE-V1` | Build provenance | `format_version`, `compiler_name`, `compiler_version`, `compiler_digest_state` (+ `compiler_sha256` when `present`), `source_revision_state` (+ `source_revision` when `commit`), `source_worktree_state`, `build_target`, `build_optimization`, `build_ipo`, `build_pgo`, `build_fast_math`, `build_debug_info`, `build_debug_runtime`, `build_runtime`, `reproducibility`; sorted repeated `capability`, `cfg`, `link_lib`, `link_arg`; composite `input` (`role|path|sha256|size`), `tool` (`role|path|state|sha256|size`, state `present` or `unavailable`), `env` (`name|value_sha256`, allowlisted names only), `dependency` (`name|version|tree_sha256`), and `artifact` (`role|sha256|size`; the object is emitted as a second `artifact` entry when present) |
| `NIRQOBA-ATTESTATION-V1` | Binds one artifact digest and size to the exact provenance text | `format_version`, `artifact_name`, `artifact_sha256`, `artifact_size`, `provenance_sha256`, `provenance_size`, `tool_name`, `tool_version`, `reproducibility` |
| `NIRQOBA-SIGNATURE-V1` | Signature envelope over a payload (provenance bytes for the CLI) | `format_version` (must be `1`), `algorithm` (`hmac-sha256-v1` or `rsa-pss-sha256-v1`), `key_id`, `payload_sha256`, `payload_size`, `signature` (hex: 64 hex chars for HMAC, at least 512 for RSA-PSS) |
| `NIRQOBA-TRUST-V1` | Trusted verification keys and revocation state | `format_version` (must be `1`), sorted repeated composite `key` (`key_id|algorithm|state|material`); `state` is `active` or `revoked`; for HMAC the material component must be empty; for RSA-PSS it is hex-encoded DER SubjectPublicKeyInfo up to 8192 bytes |
| `NIRQOBA-POLICY-V1` | Required evidence and allowed algorithms | `format_version`, `require_provenance`, `require_attestation`, `require_signature`, `require_lockfile`, `require_audit` (`true`/`false`), `rollback_mode` (`off` or `enforce`), sorted repeated `allowed_algorithm` |
| `NIRQOBA-LOCK-V1` | Deterministic project and path-dependency tree digests | `format_version`, `root_name`, `root_version`, `root_tree_sha256`, sorted repeated composite `dependency` (`name|version|tree_sha256`) |
| `NIRQOBA-ROLLBACK-V1` | Authenticated highest accepted artifact version per product | `format_version`, `product`, `version`, `epoch`, `artifact_sha256`, `state_mac` |
| `NIRQOBA-ARTIFACT-MANIFEST-V1` | Distribution manifest of files under a root | `format_version`, sorted repeated composite `entry` (`role|relative_path|sha256|size`) |

Evidence readers in `compiler/lib/SupplyChain/EvidenceIO.cpp` apply explicit
document bounds before parsing: policy 64 KiB, trust store 1 MiB, signature
16 KiB, provenance 4 MiB, attestation 64 KiB, lockfile 16 MiB, rollback state
8 KiB, and HMAC key files 16..64 raw bytes. Readers reject symbolic links and
reparse points; error messages carry paths and format reasons only and never
file contents or key bytes.

## 4. Signatures and trust store

Signatures use the S4 runtime crypto ABI (`nrq_crypto_hmac_sha256` and the
RSA-PSS verification entry point), not a parallel crypto implementation.

- `hmac-sha256-v1` is the only algorithm the CLI signs with (`nirqoba sign`,
  and build `--signature` with `--key-file`). The key is a raw 16..64 byte
  file supplied out of band; key bytes are never printed, stored in an
  envelope or included in errors.
- `rsa-pss-sha256-v1` verification is supported for externally produced
  signatures. The public key is stored in the trust store as DER SPKI hex.
  This milestone does not generate RSA keys or sign with RSA.
- Key identifiers are `<prefix>-` plus the first 16 lowercase hex characters
  of SHA-256(key material), with prefix `hmac` for symmetric keys and `rsa`
  for SPKI DER. For example, the ASCII key `0123456789abcdef0123456789abcdef`
  has key id `hmac-3eb1bd439947eb76`.
- Verification requires an explicit trust store and the signed payload bytes.
  Unknown key ids, revoked keys, an algorithm not permitted by the trust entry
  or policy, a key id whose shape does not match the algorithm, a payload
  digest or size mismatch, or a bad signature all fail closed.

A trust store proves only that the listed key material is accepted for a key
id. An attacker who can rewrite both the evidence and the trust store controls
the decision; the trust store must come from a trusted channel. HMAC
verification additionally requires the verifier to obtain the shared secret
through a separate trusted channel, and anyone holding that secret can sign.

## 5. Verification policy

`NIRQOBA-POLICY-V1` tells `nirqoba build` and `nirqoba verify` which evidence
must be present. `require_provenance`, `require_attestation`,
`require_signature`, `require_lockfile` and `require_audit` gate the matching
checks; `require_signature` requires at least one `allowed_algorithm`.
`rollback_mode` may be `off` or `enforce`. Unknown fields, unsupported
algorithm names, non-canonical encoding or a spoofed footer fail closed before
any check runs. When a policy requires evidence the command did not receive,
the operation fails with `NRQ5017`; the policy never weakens an explicitly
requested check. A policy document is a statement of requirements, not itself
an authenticated object; an attacker who can replace the policy with a weaker
one changes what is checked, so keep policy files under trusted control.

## 6. Rollback state and anti-rollback limits

`NIRQOBA-ROLLBACK-V1` records the highest accepted artifact version for one
product and is authenticated with HMAC-SHA256 over the canonical header and
body fields (excluding `state_mac`). The key must be 16..64 bytes. Verification
recomputes the MAC in constant time and fails closed on tampering, a wrong key,
or malformed fields.

Version comparison uses the numeric dotted prefix before `-` or `+` (1 to 4
canonical decimal components, no leading zeros), padding shorter vectors with
zero. Behaviour:

- Missing state on `build`: treated as epoch 1 and written after a successful
  build. Missing state on `verify` with `--rollback-state`: rejected
  (`NRQ5020`) because there is nothing to check against.
- Same version and same artifact digest: allowed; the state is left untouched.
- Higher version: allowed; the state is updated with the new version, epoch
  incremented only when the version increases, and the new artifact digest.
- Lower version: rejected as a downgrade (`NRQ5020`).
- Same version with a different artifact digest: rejected as a replacement
  (`NRQ5020`). Rebuilding the same version therefore requires either a new
  version or explicit handling of the state.
- Invalid or tampered state, wrong product, wrong key, or an unparseable
  candidate version: rejected (`NRQ5020`).

Build checks and updates the state; `verify` only checks. The state update is
atomic (sibling temporary file plus rename). `--product` defaults to
`nirqoba`; on build the candidate version defaults to `NIRQOBA_VERSION_LABEL`
(`1.262-beta`), and on verify it defaults to `provenance.compiler_version`
when provenance is supplied, otherwise the label.

LIMITATION: the local authenticated record cannot detect an attacker who
restores an older state file that is still genuinely authenticated within the
same trust domain (for example a snapshot of the previous state and the
previous artifact). Anti-rollback against that attacker requires the state to
live outside attacker-writable storage or to be anchored externally. This
milestone does not claim protection against arbitrary state-file rollback,
per-product cross-state coordination, or concurrent writers racing the final
rename.

## 7. Dependency lockfile

`nirqoba lock` writes `Nirqoba.lock` (`NIRQOBA-LOCK-V1`) for the project in
the current directory, which must contain `Nirqoba.toml`. The lockfile records
a deterministic content tree digest for the root project and every path
dependency. The tree digest covers `Nirqoba.toml` plus every plain regular
file under `src/` and `lib/`, sorted by normalized relative path, so any
source, manifest or library change invalidates the entry. It fails closed on
symbolic links or reparse points inside covered trees, on a missing
`Nirqoba.toml`, on duplicate dependencies, and when the file-count bound
(100000 files) or directory-depth bound (32) is exceeded.

Comparison against a recorded lockfile reports the first mismatch: a missing
or extra dependency, a version mismatch, or a tree digest mismatch
(`NRQ5019`). Automatic checks:

- `build` in project mode automatically checks `Nirqoba.lock` when it exists
  next to the project manifest; `--lockfile <path>` names one explicitly;
  `--require-lockfile` or policy `require_lockfile` makes absence an error.
- `verify` checks `--lockfile <path>` when given; otherwise it auto-checks
  only when the current directory contains both `Nirqoba.toml` and
  `Nirqoba.lock`. `--require-lockfile` or policy `require_lockfile` fails
  when no lockfile can be checked.

The tree digest is an integrity identifier, not an authenticity proof. A
lockfile can be updated by anyone who can write the project; signing it is a
separate step (`nirqoba sign`). Dependency version and digest pins declared in
the manifest are checked while loading the project graph; a mismatch is
`NRQ3077` and emits `compiler.dependency_pin_failure` when an audit sink is
configured.

## 8. Build integration and evidence staging

`nirqoba build` accepts `--provenance <path>`, `--attestation <path>` (requires
`--provenance`), `--signature <path>` (requires `--provenance` and
`--key-file`), `--key-file <path>`, `--policy <path>`, `--lockfile <path>`,
`--require-lockfile`, `--rollback-state <path>`, `--product <name>` and
`--version <version>`. Evidence files are written atomically, staged in the
same `ArtifactTransaction` as the object and executable, and published on
success; a failed or refused build leaves the previous outputs and evidence
untouched (`NRQ5021` when an evidence write fails). The signature covers the
exact canonical provenance bytes; the attestation binds the primary artifact
digest and size to those bytes. Provenance records the compiler's own digest
when it can read its executable, the source revision state from `.git`
metadata (`unavailable` when missing or malformed, never a build failure),
the source worktree state, resolved inputs and tools, allowlisted environment
value hashes (names only in the allowlist; values are hashed and never
stored), and dependency tree digests. `reproducibility` is always emitted as
`not-verified`: the COFF `TimeDateStamp` at PE offset 128 has one-second
resolution and is not normalized, so identical rebuilds are not claimed.

On a successful build with an audit sink configured, success events are
emitted before the artifacts are published: `compiler.toolchain_identity_recorded`
and `compiler.provenance_recorded` when provenance is recorded,
`compiler.attestation_verified` when an attestation is written,
`compiler.signature_verified` when a signature is written, and
`compiler.artifact_verified` (`build_evidence_ready`) for the build itself;
`compiler.lockfile_verified` is emitted when a lockfile was checked. If the
configured sink rejects a record, the operation fails with `NRQ5022`, leases
are discarded and nothing is published; an unconfigured sink is accepted
unless the policy sets `require_audit`, in which case delivery failure also
fails closed.

## 9. Compiler audit integration

The runtime audit ABI adds `nrq_audit_emit_compiler_event(event, outcome,
reason, operation, resource, correlation, detail)` in
`runtime/include/nirqoba/runtime/audit.h`. It fixes origin, component and
category to `compiler`, accepts only exact catalog `compiler.*` event names,
hashes the `resource` argument with SHA-256 before persistence, and carries no
runtime authority field. Eleven compiler events are emitted by the S6 code:
`compiler.provenance_recorded`, `compiler.attestation_verified`,
`compiler.signature_verified`, `compiler.signature_verification_failure`,
`compiler.lockfile_verified`, `compiler.lockfile_mismatch`,
`compiler.rollback_rejected`, `compiler.artifact_verified`,
`compiler.artifact_verification_failure`, `compiler.dependency_pin_failure`
and `compiler.toolchain_identity_recorded`.

When `NIRQOBA_AUDIT_PATH` and `NIRQOBA_AUDIT_KEY` are set, the first compiler
emit auto-configures the sink and emits `audit.init` followed by the compiler
event. Malformed values fail the operation before auto-configuration. With no
configuration the ABI returns `NRQ_AUDIT_ERR_NOT_CONFIGURED` and records no
event; a configured sink failure is returned to the caller and surfaces as
`NRQ5022`. Audit failure never silently becomes a successful security
decision. Raw keys, private keys, credentials and environment values never
enter audit records or error messages. The four earlier `compiler.*` catalog
names (`compiler.verification_failure`, `compiler.security_policy_violation`,
`compiler.ffi_trust_failure`, `compiler.dependency_trust_failure`) remain
catalog-only and are not claimed as emitted.

## 10. Failure handling, TOCTOU and resource bounds

- Every evidence reader and writer uses explicit bounds; oversized, empty,
  malformed or non-canonical input fails closed with a specific error.
- Evidence reads reject symbolic links and reparse points before opening.
  The check and the read are separate filesystem operations, so a local
  attacker able to replace a path between them is not fully excluded by the
  path check alone; keep evidence files in directories the attacker cannot
  write. The same applies to the lockfile tree walk and to the rollback
  state's check-then-rename update.
- Evidence writes go through a sibling temporary file and an atomic replace;
  failures leave the previous file untouched.
- Build evidence is staged in the artifact transaction so that a failed
  publish or audit refusal does not leave partial evidence or publish an
  artifact without the requested evidence.
- Verification is offline: it reads local files only and makes no network
  requests, contacts no registry and starts no update service.

## 11. Explicit non-claims

- No claim of reproducible builds; `reproducibility` is `not-verified`.
- No claim that signatures, provenance or attestations make an artifact safe
  or that a hashed compiler produces trustworthy output.
- No claim of anti-rollback against an attacker controlling the state file's
  storage or able to restore a complete older authentic state.
- No claim that local trust stores, policies or HMAC keys are protected from
  an attacker who can rewrite them; their integrity depends on how they are
  distributed.
- No claim of coverage for uninstrumented compiler paths in the audit log.
- Qualified on Windows x86_64 `RelWithDebInfo` only; Linux and Debug builds
  are not claimed for the compiler CLI and kernel.
