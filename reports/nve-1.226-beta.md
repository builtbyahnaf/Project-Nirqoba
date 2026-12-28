# NVE 1.226-beta Qualification Report — Phase 12: FFI, Dependencies & Ecosystem Trust

**Starting baseline:** `3ab43f54` (`1.221-beta`, NVE Phase 11 qualification report)
**Target version:** `1.226-beta`
**Branch:** `main`
**Platform qualified:** Windows x64 (`x86_64-pc-windows-msvc`, `build/msvc-dev` RelWithDebInfo)
**Date:** 2026-12-28

## Summary

NVE Phase 12 extends NVE across foreign-function interfaces, external
dependencies, and third-party libraries without silently trusting code outside
Nirqoba's verification boundary.

- **Standalone trust kernel (`nirqoba_dep_trust_kernel`)**: `FfiTrust`,
  `FfiContract`, and `DependencyMetadata` (linked only to
  `nirqoba_proof_kernel`, no LLVM/MLIR or compiler internals).
- **Explicit, versioned FFI contracts (`NVE-FFI-CONTRACT-V1`)**: canonical
  LF-terminated format with SHA-256 integrity footer, ABI compatibility checks
  (calling convention, platform, parameter count, variadic flag, layout size,
  power-of-two alignment), ownership/pointer/aliasing/lifetime/release/callback
  validation, and explicit external effect masks.
- **Dependency verification metadata (`NVE-DEP-META-V1`)**: canonical
  LF-terminated format binding dependency identity, version, content SHA-256 and
  size, contract version, ABI triple, sorted unique contract references,
  evidence entries (rejecting `verified_by_kernel=1` on `checksum`, `signature`,
  and `registry_claim`), sorted unique transitive pins, and transitive cache
  invalidation.
- **Compiler integration**: `FfiTrustVerifier` runs after
  `ConstantTimeVerifier` in `TypeChecker::run_static_verification` when strict
  trust mode, metadata paths, or explicit overrides are configured (zero
  overhead for ordinary code).
- **Standalone CLI (`nirqoba-dep-check`)**: `verify-contract`, `verify-dep`,
  `invalidate`, and `hash` with deterministic text/JSON output.

## A. Five explicit trust levels

1. **`independently_verified`** (rank 4): requires kernel-verified proof/TV
   evidence (`proof_bundle` or `tv_bundle` with `verified_by_kernel=1`).
2. **`contract_verified`** (rank 3): checked against a complete canonical
   `NVE-FFI-CONTRACT-V1` contract; external implementation stays outside the
   proof boundary.
3. **`runtime_enforced`** (rank 2): dynamic checks covered by an explicitly
   selected `runtime_harness`.
4. **`explicitly_trusted`** (rank 1): project-owner risk acceptance only; emits
   `NRQ4116`/`NRQ4117` advisory warnings; never reported as verification.
5. **`prohibited`** (rank 0): rejected with `NRQ3069`.

No boundary or dependency is silently promoted to a stronger trust level.

## B. Tests executed (Windows x64 RelWithDebInfo)

| Suite | Command | Result |
|---|---|---|
| Phase 12 trust vocabulary & verifier | `nirqoba_unit_tests.exe NveFfiTrust` | **8/8 passed** (5 `NveFfiTrust` + 3 `NveFfiTrustVerifier`) |
| Phase 12 contract & ABI validation | `nirqoba_unit_tests.exe NveFfiContract` | **4/4 passed** |
| Phase 12 dependency metadata & invalidation | `nirqoba_unit_tests.exe NveDependencyMetadata` | **5/5 passed** |
| Full unit test suite | `nirqoba_unit_tests.exe` | **1487/1487 passed** |
| Standalone CLI fixtures | `python tests/dep/run_dep_cli_tests.py` | **14/14 passed** |
| Adversarial mutation sweeps | `python tests/dep/run_dep_adversarial_tests.py` | **8/8 passed** |
| NVE integration regression | `--filter "nve_"` | **416/416 passed** |

## C. Performance and runtime impact

Ordinary code with no strict trust policy, metadata files, or explicit
overrides does not run `FfiTrustVerifier` and incurs zero runtime or metadata
overhead.

## D. Limits and deferred coverage

- External contracts never prove the external implementation itself correct.
- Phase 12 does not claim universal FFI safety, dependency security, or
  supply-chain immunity.
- Native Linux qualification remains deferred and Debug builds remain
  unsupported by design.
