# Nirqoba Supply Chain CLI Reference (S6, `1.262-beta`)

This page documents the supply-chain commands and build/verify options added
in `1.262-beta`. Formats, trust model and rollback semantics are described in
[SUPPLY_CHAIN_DESIGN.md](../nve/SUPPLY_CHAIN_DESIGN.md).

## `nirqoba lock`

`nirqoba lock [options]` writes a deterministic `NIRQOBA-LOCK-V1` lockfile for
the project in the current directory (which must contain `Nirqoba.toml`). It
records the content tree digest of the root project and every path dependency.

| Option | Meaning |
|---|---|
| `--lockfile <path>` | Write to `<path>` instead of `Nirqoba.lock`. |
| `--policy <path>` | Load a `NIRQOBA-POLICY-V1` policy so `require_audit` is honoured for the command's audit delivery. |
| `--message-format=<fmt>` | Diagnostic format: `human` (default) or `json`. |
| `--verbose` | Verbose output. |

The command fails closed when the manifest is missing or invalid, when a
symlink or reparse point is found inside a covered tree, when the file-count
bound (100000) or depth bound (32) is exceeded, or when the lockfile cannot be
written atomically.

## `nirqoba sign`

`nirqoba sign <payload> -o <signature> --key-file <key>` signs one payload
file with HMAC-SHA256 using the S4 runtime crypto ABI and writes a canonical
`NIRQOBA-SIGNATURE-V1` envelope.

| Option | Meaning |
|---|---|
| `-o <path>` | Output signature envelope path (required). |
| `--key-file <path>` | Raw HMAC key file, 16..64 bytes (required). Key bytes are never printed or stored in the envelope. |
| `--message-format=<fmt>` | Diagnostic format: `human` (default) or `json`. |
| `--verbose` | Verbose output. |

RSA-PSS/SHA-256 signatures produced externally over the exact payload bytes can
be verified by `nirqoba verify` when the trust store supplies the public key;
the CLI does not sign with RSA in this milestone.

## `nirqoba verify`

`nirqoba verify <artifact> [options]` verifies an artifact against the supplied
evidence. Every requested check, and every check required by `--policy`, is
enforced; absence of required evidence fails closed. Verification is offline
and reads local files only.

| Option | Meaning |
|---|---|
| `--provenance <path>` | Provenance document bound to the artifact. |
| `--attestation <path>` | Attestation to verify (requires `--provenance`). |
| `--signature <path>` | Signature envelope over the provenance (requires `--provenance` and `--trust-store`). |
| `--trust-store <path>` | Trust store for signature verification. |
| `--key-file <path>` | Raw HMAC key file (for HMAC signature verification or rollback state verification). |
| `--policy <path>` | `NIRQOBA-POLICY-V1` policy to enforce. |
| `--lockfile <path>` | Lockfile to check. Without this option, `./Nirqoba.lock` is checked only when both `Nirqoba.toml` and `Nirqoba.lock` exist in the current directory. |
| `--require-lockfile` | Fail (`NRQ5019`) when no lockfile can be checked. |
| `--rollback-state <path>` | Authenticated rollback state to check (requires `--key-file`). Verify only checks; it never updates the state. |
| `--product <name>` | Rollback product name (default `nirqoba`). |
| `--version <version>` | Rollback candidate version (default: `provenance.compiler_version` when provenance is supplied, otherwise the compiler release label `1.262-beta`). |
| `--message-format=<fmt>` | Diagnostic format: `human` (default) or `json`. |
| `--verbose` | Verbose output. |

A successful verification prints `verified <artifact>` with `--verbose` and
emits `compiler.artifact_verified` when an audit sink is configured. Failures
are reported with `NRQ5018` (verification failure), `NRQ5017` (policy
violation), `NRQ5019` (lockfile mismatch), `NRQ5020` (rollback rejected) or
`NRQ5022` (audit delivery failed) and exit non-zero.

Example workflow (key file `key.bin` contains 16..64 raw bytes):

```text
nirqoba lock
nirqoba build --provenance out/app.prov --attestation out/app.att \
              --key-file key.bin --signature out/app.sig \
              --lockfile Nirqoba.lock --rollback-state state/rollback.txt \
              --product myapp --version 1.262-beta
nirqoba verify out/app.exe --provenance out/app.prov \
              --attestation out/app.att --signature out/app.sig \
              --trust-store trust.txt --key-file key.bin \
              --rollback-state state/rollback.txt --product myapp \
              --version 1.262-beta --lockfile Nirqoba.lock \
              --policy policy.txt
```

A trust store that accepts HMAC key id `hmac-3eb1bd439947eb76` for the ASCII
key `0123456789abcdef0123456789abcdef`, with an allowed HMAC algorithm, is:

```text
NIRQOBA-TRUST-V1
format_version=1
key=hmac-3eb1bd439947eb76|hmac-sha256-v1|active|
integrity_sha256=<sha256 of the lines above>
```

## Build evidence options

`nirqoba build` accepts the same evidence options plus the evidence outputs:

| Option | Meaning |
|---|---|
| `--provenance <path>` | Write canonical build provenance after success. |
| `--attestation <path>` | Write an attestation bound to provenance (requires `--provenance`). |
| `--signature <path>` | Write an HMAC-SHA256 signature over the provenance text (requires `--provenance` and `--key-file`). |
| `--key-file <path>` | Raw HMAC key file, 16..64 bytes. |
| `--policy <path>` | Enforce a `NIRQOBA-POLICY-V1` policy. |
| `--lockfile <path>` | Verify this lockfile (default: `Nirqoba.lock` in project mode). |
| `--require-lockfile` | Require a lockfile for project builds. |
| `--rollback-state <path>` | Check and update authenticated rollback state. |
| `--product <name>` | Rollback product name (default `nirqoba`). |
| `--version <version>` | Rollback candidate version (default `NIRQOBA_VERSION_LABEL`, currently `1.262-beta`). |

With `--policy`, the `require_provenance`, `require_attestation`,
`require_signature`, `require_lockfile`, `require_audit` and `rollback_mode`
fields are enforced; a required evidence output that was not requested on the
command line fails with `NRQ5017` before staging. Evidence is staged in the
same `ArtifactTransaction` as the object and executable, so publication is
all-or-nothing and an audit refusal discards the staged files.

## Diagnostics

| Code | Meaning |
|---|---|
| `NRQ3077` | Dependency pin violation: a declared dependency version or tree digest pin disagrees with the actual dependency, or two paths pin the same dependency inconsistently. |
| `NRQ5017` | Supply-chain policy violation: required evidence, signature or algorithm is missing or not permitted. |
| `NRQ5018` | Supply-chain verification failed: malformed canonical document, tampered footer, unknown/revoked key, or artifact/provenance mismatch. |
| `NRQ5019` | Lockfile mismatch: the recorded `Nirqoba.lock` does not match the current project tree or dependency pins, or a required lockfile is missing. |
| `NRQ5020` | Rollback rejected: lower version, same-version different digest, missing/invalid/tampered state, or wrong key/product. |
| `NRQ5021` | Evidence write failed: provenance, attestation, signature, lockfile or rollback state could not be written atomically. |
| `NRQ5022` | Audit failed: a configured audit sink rejected a supply-chain decision, or `require_audit` was set with no sink; the operation fails closed. |

Usage errors for the new commands (missing arguments, a signature without
provenance or trust store, a rollback state without a key file, arguments
after `--` for `lock`/`verify`) report `NRQ5002` and exit `2`. Verification
and evidence failures report the codes above on stderr (or as JSON with
`--message-format=json`) and exit `1`.

## Audit environment

When `NIRQOBA_AUDIT_PATH` and `NIRQOBA_AUDIT_KEY` are set for the compiler
process, the first compiler-origin audit emit configures the runtime sink,
records `audit.init`, and then records the supply-chain event. `NIRQOBA_AUDIT_KEY`
is a 64-character hex key; neither the key nor its environment value is
written to the log or diagnostic messages. Without these variables, compiler
events are not recorded and the ABI returns `NRQ_AUDIT_ERR_NOT_CONFIGURED`;
with `require_audit` in the policy the operation fails with `NRQ5022`.
