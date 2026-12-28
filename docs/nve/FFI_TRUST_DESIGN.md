# NVE Phase 12 — FFI, Dependencies & Ecosystem Trust Design (`1.226-beta`)

**Baseline:** `1.221-beta` (`3ab43f54`)
**Target:** `1.226-beta`
**Roadmap scope:** Section 15 (Phase 12 only)

## 1. Objective and Core Principle

Phase 12 extends NVE guarantees across foreign-function interfaces (`extern`
declarations), external dependencies, and third-party libraries without
silently trusting code outside Nirqoba's verification boundary.

Core rule: **Every external function and dependency remains untrusted unless an
explicit project policy and supported evidence establish its classification.**
A package signature, checksum, registry claim, or author assertion is never
equated with proof of correctness.

## 2. Five Explicit Trust Levels

Every dependency or external boundary carries one project-selectable trust level:

| Level | Canonical Name | Rank | Is Verification? | Evidence Required | Failure Behavior |
|---|---|---|---|---|---|
| 1 | `independently_verified` | 4 | Yes | Independently checked evidence bundle (`proof_bundle` or `tv_bundle`) with kernel verification | Fail closed (`NRQ3069`) if missing, unverified, or invalid |
| 2 | `contract_verified` | 3 | Contract only | Valid canonical `NVE-FFI-CONTRACT-V1` contract checked for ABI, layout, ownership, aliasing, lifetime, and effects | Fail closed (`NRQ3068`/`NRQ3069`) on mismatch or missing contract |
| 3 | `runtime_enforced` | 2 | Dynamic only | Explicitly selected runtime-enforcement harness (`runtime_harness`) covering supported conditions | Fail closed (`NRQ3069`) when runtime enforcement is unavailable |
| 4 | `explicitly_trusted` | 1 | **No** | Explicit project-owner decision in manifest or CLI | Emits prominent advisory (`NRQ4116`/`NRQ4117`) with AI-agent directive; rejected under strict policy if below `min_level` |
| 5 | `prohibited` | 0 | **No** | Explicit prohibition or policy default under strict mode | Always rejected (`NRQ3069`) |

Transitions obey strict non-escalation: a dependency or boundary may never be
silently promoted to a stronger trust level. Only verified evidence for the
target level authorizes a promotion.

## 3. Foreign-Function Contracts (`NVE-FFI-CONTRACT-V1`)

Contracts are canonical, LF-terminated, versioned records binding:
- Contract version (`NVE-FFI-CONTRACT-V1`), symbol, dependency identity, ABI
  string, calling convention, platform constraints, variadic/fixed parameter
  counts.
- Parameter contracts: type descriptor, size, alignment, ownership mode
  (`borrow`, `borrow_mut`, `transfer_in`, `transfer_out`, `retain`, `release`,
  `copy`, `unknown`), pointer validity (`non_null`, `nullable`, `valid_read`,
  `valid_write`, `caller_alloc`, `callee_alloc`, `unknown`), aliasing rule
  (`no_alias`, `may_alias`, `shared`, `exclusive`, `unknown`), lifetime rule
  (`call_duration`, `static`, `owned_by_callee`, `owned_by_caller`,
  `borrowed_from_arg`, `unknown`), release rule, mutability, out-parameter flag,
  retention flag, and provenance tags.
- Return contract: type descriptor, size, alignment, ownership, pointer
  validity, release rule, tainted/secret return flags, and provenance tags.
- Callback contracts: parameter index, calling convention, declared effect mask,
  retention/reentrancy flags, and conservative provenance transfer.
- Explicit external effect bitmask: `filesystem`, `network`, `process`,
  `environment`, `memory`, `secret`, `capability`, `global_state`, `io`.
- Integrity footer (`integrity_sha256`) computed over all preceding canonical
  bytes.

## 4. Dependency Verification Metadata (`NVE-DEP-META-V1`)

Canonical, LF-terminated, versioned records binding:
- Exact dependency identity, version, content SHA-256, content byte size.
- Contract format version, target ABI triple, pointer size, default calling
  convention.
- Sorted unique exported contract references (`symbol`, `contract_version`,
  `contract_sha256`).
- Sorted evidence entries (`kind`, `digest_sha256`, `verifier_version`,
  `verified_by_kernel`).
- Sorted unique transitive dependency pins (`id`, `version`, `content_sha256`).
- Requested trust level and `integrity_sha256` footer.

Non-proof evidence kinds (`checksum`, `signature`, `registry_claim`) always have
`verified_by_kernel = false` and cannot satisfy `independently_verified`.

## 5. Policy Precedence and Toolchain Integration

- Precedence: **CLI > manifest > default**.
- CLI flags: `--nve-trust-policy=<advisory|strict>`, `--nve-strict-trust`,
  `--nve-trust-min=<level>`, `--nve-ffi-metadata=<path>`.
- Manifest sections: `[nve.trust]` (`mode`, `min_level`, `metadata`) and
  optional dependency fields `trust`, `version`, `sha256`, `metadata`.
- `--ignore-warnings` remains presentation-only and never suppresses errors or
  strict trust rejections.
- Standalone kernel library `nirqoba_dep_trust_kernel` and CLI tool
  `nirqoba-dep-check` run independently of the compiler and LLVM/MLIR.

## 6. Diagnostics

| Code | Severity | Meaning |
|---|---|---|
| `NRQ3068` | Error | FFI contract, ABI, layout, calling convention, ownership, aliasing, or lifetime violation |
| `NRQ3069` | Error | Prohibited boundary, strict-policy trust rejection, missing required evidence, or escalation attempt |
| `NRQ3070` | Error | Malformed, stale, mismatched, or integrity-invalid dependency verification metadata |
| `NRQ4116` | Warning | Advisory FFI boundary crossing, missing contract, conservative provenance taint, or external effect |
| `NRQ4117` | Warning | Advisory dependency trust classification or non-proof integrity claim |

## 7. Explicit Non-Claims

- External contracts do not prove the external implementation itself correct.
- Phase 12 does not claim universal FFI safety, dependency security, or
  supply-chain immunity.
- Ordinary code with no `extern` calls or strict trust policy incurs no
  unrequested runtime instrumentation or metadata overhead.
- Native Linux qualification remains deferred; Windows x64 `RelWithDebInfo` is
  the qualified platform in this milestone.
