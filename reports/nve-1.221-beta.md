# NVE 1.221-beta Qualification Report — Phase 11: Concurrency, Termination & Advanced Guarantees

**Starting baseline:** `55f65368` (`1.217-beta`, NVE Phase 10 report)
**Target version:** `1.221-beta`
**Branch:** `main`
**Platform qualified:** Windows x64 (`x86_64-pc-windows-msvc`, `build/msvc-dev` RelWithDebInfo)
**Date:** 2026-12-28

## Summary

NVE Phase 11 adds three opt-in, annotation-gated compile-time analyses on top of the existing NVE pipeline:

- **`ConcurrencyVerifier` (`@concurrency`)**: models spawned closures/direct targets, `launch`/`launch_io`, async state machines, `task_scope`, frame-aware pointer/shared aliases, ownership transfer, mutex/rwlock/semaphore/condvar synchronization, atomic memory-order validation, non-blocking sync handle lifecycle operations, and interprocedural `@lock_order` cycle checks.
- **`ProgressVerifier` (`@terminates`, `@liveness("prop")`)**: checks structural termination for counted/induction loops and decreasing direct recursion, reuses Phase 8.4 `@budget`/`@deadline`/`@lock_order`, classifies non-blocking sync/atomic management calls as modeled builtins, and checks constant sleeps/timeouts against deadlines.
- **`ConstantTimeVerifier` (`@constant_time`)**: performs context-sensitive taint tracking from `secret.classify` (cleared at `declassify`/`redact`/`require_public`), detecting secret-dependent branches, indexing, loop bounds and timing-sensitive sinks, while reporting variable-latency arithmetic, unknown/external/indirect calls, async state machines and recursion as unproven.

Phase 11 is model-relative compile-time analysis, not universal proof of race freedom, deadlock freedom, termination, liveness, timing, or side-channel immunity.

## A. Version and verification summary

- **Executable version:** `Nirqoba version 1.221-beta` (`CMakeLists.txt` numeric version remains `0.431.0`).
- **Diagnostics:** errors `NRQ3065` (concurrency), `NRQ3066` (progress), `NRQ3067` (constant-time); advisories `NRQ4113`-`NRQ4115`.
- **Pipeline order:** provenance, memory, resource, concurrency, progress, constant-time.
- **Policy precedence:** CLI > root manifest `[nve] policy` > default (`advisory`).

## B. Tests executed (Windows x64 RelWithDebInfo)

| Suite | Command | Result |
|---|---|---|
| Phase 11 concurrency unit tests | `nirqoba_unit_tests.exe NveConcurrency` | **20/20 passed** |
| Phase 11 progress unit tests | `nirqoba_unit_tests.exe NveProgress` | **22/22 passed** |
| Phase 11 constant-time unit tests | `nirqoba_unit_tests.exe NveConstantTime` | **20/20 passed** |
| Full unit test suite | `nirqoba_unit_tests.exe` | **1470/1470 passed** |
| Phase 11 integration fixtures | `--filter "nve_(concurrency|progress|terminates|liveness|constant_time)"` | **33/33 passed** |
| Phase 11 policy precedence projects | `--filter "phase11|policy_precedence"` | **2/2 passed** |
| NVE integration regression | `--filter "nve_"` | **416/416 passed** |

## C. Performance and runtime impact

No Phase 11 runtime detector, guard, IR attribute, metadata, runtime call, manifest, guard ABI, or proof-certificate change is added. Unannotated code skips all three verifiers with zero hidden overhead.

## D. Limits and deferred coverage

- Unknown/indirect/external calls, unmodeled sync/atomics, non-constant memory orders/durations, dynamic lock keys/bounds, mutual recursion, async factory scheduling, and variable-latency secret operations are reported unproven (advisory by default, error under `enforce`).
- Native Linux qualification remains deferred and Debug builds remain unsupported by design.
