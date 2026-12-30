# NVE S6 Build, Supply-Chain and Artifact Security Qualification (`1.262-beta`)

## Release identity and repository integrity

- **Baseline:** `2e9d4b7d` (`1.254-beta`, S5 complete and verified before
  changes).
- **Commit range:** `2e9d4b7d..HEAD`; **46 commits including this report
  commit** (45 commits before it), starting at `7f0f59f7` and ending at
  `7feae959` before this report. All commits are conventional atomic commits
  on parent `main` with explicit staged paths and no AI attribution or
  co-author trailers. No push, tag or release was performed.
- **Nested installer repositories:** `windows_installer/` HEAD `68f31c2`
  (four S6 commits after its prior head `e05b579`), `linux_installer/` HEAD
  `9e051ed` (four S6 commits after `4537740`). Both are ignored by the parent
  repository; their changes are committed inside each nested repository and
  were not pushed. The parent tracks only
  `tests/unit/installer_safety_test.cpp` for Windows installer helper tests.
- **Version label:** `1.254-beta` -> `1.262-beta` (`CMakeLists.txt` line 11
  only); numeric project version remains `0.431.0`.
- **Working tree preservation:** all pre-existing unrelated dirty/untracked
  work was left untouched (38 porcelain entries remain, including pre-existing
  modified/deleted files and untracked `.kilo/`, `tools/` and
  `project_context/SECURITY_ENGINEERING_REVISED.md`). Only explicit S6 paths
  were staged; `git add -A` was never used.
- **Confidentiality:** no threat model, attack matrix, vulnerability
  inventory, exploit note, attack-path analysis, security workpaper or
  equivalent document was created, copied, staged or committed inside the
  Nirqoba repository during S6. Any such material remains only in the private
  external workpaper directory outside the repository and is not part of the
  repository, commits or release deliverable.

## Delivered architecture and API

### Supply-chain evidence kernel

`compiler/include/nirqoba/SupplyChain/*.h` and
`compiler/lib/SupplyChain/*.cpp` add the zero-LLVM static library
`nirqoba_supply_chain_kernel` linking `nirqoba_proof_kernel`; S4 runtime
crypto symbols resolve at final executable/test link through
`nirqoba_runtime`/`nirqoba_runtime_debug` and tests also link
`nirqoba_dep_trust_kernel`.

All documents share one canonical encoding: a format header line, LF-only
percent-encoded `key=value` body lines with raw `|` as composite delimiter,
and an `integrity_sha256=<hex>` footer over the header and body. Parsing
fails closed on CR/NUL, missing/wrong header, missing/mismatched footer,
malformed or non-canonical encoding, duplicate scalar fields, unknown fields,
wrong composite arity, non-canonical integers, or failure to re-serialize
byte-for-byte. Explicit bounds are 8 MiB, 131072 lines, 16384 bytes/line and
200000 fields per document; `EvidenceIO` enforces per-document bounds
(policy 64 KiB, trust store 1 MiB, signature 16 KiB, provenance 4 MiB,
attestation 64 KiB, lockfile 16 MiB, rollback 8 KiB, HMAC key 16..64 bytes),
rejects symlinks/reparse points and never includes file contents or key bytes
in errors.

Document catalogue: `NIRQOBA-PROVENANCE-V1`, `NIRQOBA-ATTESTATION-V1`,
`NIRQOBA-SIGNATURE-V1`, `NIRQOBA-TRUST-V1`, `NIRQOBA-POLICY-V1`,
`NIRQOBA-LOCK-V1`, `NIRQOBA-ROLLBACK-V1` and
`NIRQOBA-ARTIFACT-MANIFEST-V1`. Provenance covers compiler identity/digest,
source revision and worktree state, build target/optimization/IPO/PGO/fast-math/
debug/runtime settings, sorted capabilities/cfgs/link arguments, resolved
inputs and tools (with SHA-256/size where readable), allowlisted environment
value hashes, dependency tree digests and artifact digests. Attestation binds
artifact name/digest/size to provenance digest/size. `reproducibility` is
always emitted as `not-verified` because the COFF `TimeDateStamp` at PE offset
128 (one-second resolution) is not normalized.

### Signatures, trust store, policy and rollback state

`hmac-sha256-v1` uses the S4 `nrq_crypto_hmac_sha256` ABI and is the only
algorithm the CLI signs with; raw keys are 16..64 bytes and are never printed,
stored in envelopes or included in errors. `rsa-pss-sha256-v1` is verify-only
for externally produced signatures, with the public key stored as hex DER
SubjectPublicKeyInfo (at most 8192 bytes). Key ids are `<prefix>-` plus the
first 16 lowercase hex characters of SHA-256 of the key material; the ASCII
key `0123456789abcdef0123456789abcdef` maps to `hmac-3eb1bd439947eb76`. Trust
store entries carry `active` or `revoked` state and are matched by key id and
algorithm; unknown, revoked, algorithm-disallowed or shape-mismatched keys,
payload digest/size mismatches and bad signatures fail closed.

Policy (`NIRQOBA-POLICY-V1`) gates required provenance, attestation, signature,
lockfile and audit, allowed algorithms and rollback mode (`off`/`enforce`).
Missing required evidence reports `NRQ5017`. A policy is a requirements
document, not an authenticated object; protecting it is the operator's
responsibility.

`NIRQOBA-ROLLBACK-V1` records the highest accepted artifact version per
product with an HMAC-SHA256 `state_mac` over the canonical header and body
(excluding the MAC). Build treats missing state as epoch 1 and atomically
updates state on success; verify only checks and rejects missing state.
Higher versions are accepted and increment the epoch only when the version
increases; same version and digest leave state untouched; lower versions and
same-version different-digest replacements are rejected (`NRQ5020`), as are
invalid, tampered, wrong-product or wrong-key states. Explicit limitation: an
attacker who restores an older still-authentic state file within the same
trust domain is not detected, and there is no cross-process lock around the
final rename.

### Lockfile, dependency pins, CLI and build evidence

`nirqoba lock` writes `NIRQOBA-LOCK-V1` with deterministic content tree
digests covering `Nirqoba.toml` and every regular file under `src/` and `lib/`,
sorted by normalized relative path, for the root project and each path
dependency. It fails closed on symlinks/reparse points, duplicate
dependencies, more than 100000 files or depth over 32. `build` auto-checks
`Nirqoba.lock` in project mode when present; `verify` auto-checks only when
both `Nirqoba.toml` and `Nirqoba.lock` are in the current directory; explicit
`--lockfile`, `--require-lockfile` and policy `require_lockfile` are
supported. Manifest dependency version and SHA-256 pins are enforced during
project load and report `NRQ3077`.

New commands: `nirqoba lock`, `nirqoba sign <payload> -o <signature>
--key-file <key>` and `nirqoba verify <artifact> [options]`. `build` and
`verify` accept `--provenance`, `--attestation`, `--signature`, `--key-file`,
`--trust-store`, `--policy`, `--lockfile`, `--require-lockfile`,
`--rollback-state`, `--product` and `--version`. Build evidence is written
atomically and staged in the same `ArtifactTransaction` as the object and
executable, so failed builds, evidence-write failures (`NRQ5021`) or audit
refusals publish nothing. Diagnostics: `NRQ3077` dependency pin violation,
`NRQ5017` policy violation, `NRQ5018` verification failed, `NRQ5019` lockfile
mismatch, `NRQ5020` rollback rejected, `NRQ5021` evidence write failed,
`NRQ5022` audit failed; new-command usage errors report `NRQ5002` and exit
`2`, failures exit `1`. Verification is offline and reads local files only;
no package registry or update service was added.

### Compiler audit integration

`runtime/include/nirqoba/runtime/audit.h` adds
`nrq_audit_emit_compiler_event(event, outcome, reason, operation, resource,
correlation, detail)`. It fixes origin/component/category to `compiler`,
accepts only exact catalog `compiler.*` names, SHA-256-hashes the resource,
and auto-configures the sink from `NIRQOBA_AUDIT_PATH` and
`NIRQOBA_AUDIT_KEY` on the first emit (recording `audit.init`). Malformed
configuration fails before auto-configuration, an unconfigured sink returns
`NRQ_AUDIT_ERR_NOT_CONFIGURED`, and a configured failure surfaces as
`NRQ5022`; audit failure never silently becomes a successful security
decision. Eleven events are emitted (`provenance_recorded`,
`attestation_verified`, `signature_verified`, `signature_verification_failure`,
`lockfile_verified`, `lockfile_mismatch`, `rollback_rejected`,
`artifact_verified`, `artifact_verification_failure`,
`dependency_pin_failure`, `toolchain_identity_recorded`); the four earlier
catalog names remain reserved and are not claimed. On build success,
`toolchain_identity_recorded`/`provenance_recorded`,
`attestation_verified`, `signature_verified`, `artifact_verified`
(`build_evidence_ready`) and `lockfile_verified` are emitted before
publication; refusal discards leases and publishes nothing. Raw keys, private
keys, credentials and environment values never enter audit records or errors.

### Installers and toolchain/CI integrity

- **Windows installer (`windows_installer/`):**
  `build_scripts/generate_payload_header.ps1` computes payload SHA-256 and byte
  length into `installer_payload_generated.h` (`NIRQOBA_PAYLOAD_SHA256`,
  `NIRQOBA_PAYLOAD_SIZE`), rejecting non-NRQB input. `LoadPayloadBuffer`
  verifies embedded and `--payload` buffers before extraction. Release-label
  parsing/comparison and per-scope `DisplayVersion` policy reject downgrades
  and malformed labels with administrator bypass; reinstall, upgrade and
  uninstall-then-older are allowed. Integrity/local policy only, not code
  signing. Full installer rebuild and UI run were not part of S6.
- **Linux installer (`linux_installer/`):** `NRQBPKG2` 56-byte footer (magic,
  payload offset and length as u64 LE, 32-byte SHA-256) is validated and the
  payload digest recomputed before exposure; malformed/truncated footers and
  legacy `NRQBPKG1` fail closed. `.nirqoba-installed-version` is a bounded
  80-byte record; policy is checked before extraction and again before commit;
  metadata is committed atomically with the staging tree and removed by the
  uninstaller. Per-root policy, no cross-process rename lock.
- **Toolchain and CI:** `toolchain/versions.lock.json` pins `llvm_linux`
  (`llvm-mlir_llvmorg-23.1.4_x86_64-unknown-linux-gnu_noassert.tar.zst`,
  SHA-256 `653baa5d...`, 289170902 bytes, install dir
  `toolchain/llvm-23.1.4-linux`). `scripts/fetch_llvm_linux.sh` verifies byte
  size and SHA-256 fail-closed and extracts with staging cleanup.
  `scripts/bootstrap.ps1` records locally observed `inputDigests`
  (`mlir-tblgen`, MLIRConfig.cmake, LLVMConfig.cmake, `cl.exe`, `lld-link`) in
  gitignored `toolchain/toolchain.json`. `scripts/verify_toolchain.ps1` checks
  lock/schema, version, resolved paths, required files, minimum tool versions
  and every digest; `scripts/build.ps1` refuses unverified toolchains (exit
  `4`). Workflows add top-level `permissions: contents: read`,
  `persist-credentials: false`, the Linux fetch script and an explicit verify
  step. Actions remain major-tag referenced and apt/pip inputs are not
  hash-pinned; no hermetic or reproducible CI claim is made.

## Validation results (Windows x64 `RelWithDebInfo`)

| Check | Result |
|---|---|
| `SupplyChain` unit filter (canonical, evidence, lockfile, rollback, signature) | **29/29 passed** |
| `CliTest` (supply-chain parsing, policy/trust/signature validation, commands) | **32/32 passed** |
| Standalone `nirqoba_supply_chain_cli_test.exe` end-to-end workflow | **12 scenarios passed** (lock, sign, verify, trust revocation, policy, rollback, audit refusal, offline/failure paths) |
| `nirqoba_audit_env_test.exe` (compiler audit environment auto-configuration, malformed values, redaction) | **passed** |
| `InstallerSafetyTest` (Windows payload pin header parsing and version policy helpers) | **9/9 passed** |
| Linux installer Python tooling suite | **13/13 passed** |
| Linux installer C++ `Sha256` vs Python `hashlib` | **15/15 vectors matched** |
| Linux installer version-policy section compiled/run under MinGW g++ on Windows | **all checks passed** |
| Toolchain bootstrap + verify | `verify-toolchain: LLVM/MLIR 23.1.4, MSVC toolset 14.51.36231, SDK 10.0.26100.0, 5 input digests match` |
| Toolchain tamper fixtures | 5/5 exited `1` with specific errors (digest drift, short size, missing `inputDigests`, version mismatch, prefix mismatch) |
| Linux SDK fetch script mirror tests | wrong SHA-256 exited `1`; matching SHA-256 on garbage archive verified then failed extraction with exit `2` and no staging/SDK left; `bash -n` OK |
| Build integration | `scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba_supply_chain_kernel` verified toolchain then built successfully (exit `0`) |
| Workflow and script syntax | YAML parsed with Python `yaml` (permissions/checkout/fetch/verify assertions); PowerShell parser OK for `bootstrap.ps1`, `build.ps1`, `verify_toolchain.ps1` |
| Windows installer checks | PowerShell parse OK; generated-header script produced expected SHA-256/size for a temporary payload and rejected non-NRQB input (exit `1`); `installer_main.cpp` MSVC `/c` compile check exit `0` |

Failure, adversarial, TOCTOU and offline coverage: oversized/empty/malformed/
non-canonical documents, tampered footers, duplicate and unknown fields,
symlink/reparse paths, missing/revoked keys, algorithm and key-id mismatches,
payload digest/size mismatches, policy violations, downgrade/replacement/
missing-state rollback, lockfile mismatch, evidence-write failures, configured
audit sink refusal (`NRQ5022`) and unconfigured (`NRQ_AUDIT_ERR_NOT_CONFIGURED`)
paths. Offline behavior was exercised by CLI scenarios that read only local
files. Path checks and reads, the lockfile tree walk and the rollback
state's check-then-rename update are not atomic against a local attacker
swapping files between operations; this is documented rather than claimed as
prevented.

## Platform qualification

- **Windows x86_64 `RelWithDebInfo`:** qualified for the supply-chain kernel,
  CLI commands/build integration, compiler audit emission, toolchain
  verification and Windows installer helper logic. All counts above come from
  this host configuration.
- **Linux x86_64:** the Linux installer Python tooling, SHA-256 parity and
  version-policy logic were exercised on Windows (Python and MinGW g++), but
  no Linux installer binary was built or run, and the full engine/UI selftest
  could not execute (no Linux runtime or WSL on the host). Linux installer
  runtime behavior remains **unqualified** pending a Linux run. The Linux LLVM
  SDK pin and fetch script were validated as above, but no Linux CI workflow
  run is claimed; GitHub runner behavior is unvalidated.
- **Debug:** unsupported by design; not qualified.
- **Nested installer repositories:** their S6 commits sit only in
  `windows_installer/` and `linux_installer/`; parent history does not contain
  those files. Installed end-to-end installer executables were not rebuilt or
  run.

## Remaining limitations and explicit non-claims

- No reproducible-build claim: `reproducibility` is `not-verified`; the COFF
  timestamp is not normalized.
- Integrity digests and footers detect corruption and unsigned edits, not
  origin; provenance is not authentic until signed or bound by a signed
  attestation; a signature binds bytes to a key, not correctness or safety.
- Hashing the output of a compromised compiler records what it produced; it
  does not make the result safe. Software safety is not claimed.
- Trust stores, policies and rollback state are only as protected as their
  distribution; an attacker who can rewrite evidence and trust store controls
  the decision. HMAC verification also requires obtaining the shared secret
  through a separate trusted channel.
- Anti-rollback cannot detect restoration of an older still-authentic state
  within the same trust domain or attackers controlling state storage; there
  is no per-product cross-state coordination or cross-process rename lock.
- Installer payload digests and version records are integrity/local policy
  checks, not code signing; the installers are not code signed, registry/
  install-root records can be altered by users who can write them, and an
  administrator can bypass the policy.
- Toolchain input digests are local observations covering only the listed
  files, are not signatures, and are not copied across machines; workflow
  actions and apt/pip packages are not hash-pinned, so CI is not hermetic.
- Audit coverage is limited to the eleven emitted `compiler.*` events and
  instrumented paths; the four reserved `compiler.*` names remain catalog-only
  and uninstrumented compiler paths produce no events.
- No package registry, update service, network verification or external
  anchoring was introduced; no threat-related document was created, copied,
  staged or committed in this repository during S6.
