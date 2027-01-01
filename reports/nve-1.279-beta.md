# NVE S9 Runtime Resilience and Fault Tolerance Qualification (`1.279-beta`)

## Release identity and repository integrity

- **Baseline:** `4d883c8c2f5b70cea80342ba4292736e7b3268c8` (`1.276-beta`, S8 complete and verified before S9 changes).
- **Commit range:** `4d883c8c2f5b70cea80342ba4292736e7b3268c8..HEAD`; **52 conventional atomic commits including this report commit** (51 commits before it; the last metadata commit before this report is `979e7b19`). All commits are on parent `main`, stage explicit paths only, and contain no AI attribution or `Co-authored-by` trailers. No push, tag, publish or release was performed.
- **Version label:** `1.276-beta` -> `1.279-beta` in `CMakeLists.txt` line 11 only; numeric project version remains `0.431.0`.
- **Working tree preservation:** all pre-existing unrelated dirty/untracked work was left untouched. The baseline 38 porcelain entries remain, including pre-existing modified/deleted files and untracked `.kilo/`, `tools/` and `project_context/SECURITY_ENGINEERING_REVISED.md`. Only explicit S9 paths were staged; `git add -A` was never used.
- **Confidentiality:** no threat model, attack matrix, vulnerability inventory, exploit note, attack-path analysis or equivalent document was created, copied, staged or committed in the Nirqoba repository during S9. Such material remains only in the external private workpaper location outside the project tree and is not part of any commit or release deliverable. This report gives only that external location category and a high-level status.

## Starting state and completed `tmr<T>` work

At the S8 baseline, `lib/std/resource.nrqba` defined `tmr<T>` only with `value`, `ok` and `status`, exposed `tmr_ok`, `tmr_exhausted`, `tmr_is_ok`, `tmr_status` and `tmr_unwrap_or`, and documented statuses `0..6`. It had no explicit state, failure category, cancellation reason, error code, cancellation/timeout constructors, task-state bridge or propagation helper.

S9 preserves statuses `0..6` and adds status `7` (cancelled) and `8` (failed). `tmr<T>` now carries explicit `state`, `category`, `cancel_reason` and `error_code`, plus active/completed/failed/cancelled/timed-out constructors, `tmr_from_task`, predicates/accessors and `tmr_propagate`. Only completed results expose `value`; `tmr_unwrap_or` returns its fallback whenever `ok` is false. The standard-library wrappers in `lib/std/resilience.nrqba` bind deadlines, scopes, task status, supervision, admission, bounded queues, recovery and authority checks with Drop cleanup. The `nve_resilience_tmr` integration fixture exercises these semantics.

## Delivered architecture and API

S9 extends the existing coroutine scheduler tasks, native cancel tokens, timers and S2/S3/S4/S5/S7/S8 runtime authority layers rather than adding a parallel task or policy framework. The public C ABI is `runtime/include/nirqoba/runtime/resilience.h`; implementation is in `runtime/src/resilience_{deadline,cancel,task,supervisor,admission,queue,recovery}.cpp`, with shared audit/label helpers in `runtime/src/resilience_internal.h` and scheduler-side task deadline/cancellation integration in `runtime/src/scheduler.cpp`.

- **Deadlines:** monotonic absolute deadlines with `HAS`/no-deadline spelling, saturation at `INT64_MAX`, inheritance and narrowing that never extends a parent bound, remaining/expired queries, task deadline watcher arming with rollback on arm failure and fail-closed inherited-deadline arming during nested spawn.
- **Task lifecycle and diagnostics:** task identity, synchronized status snapshots safe during completion/cancellation, sticky reasoned cancellation request distinct from terminal state, completed-only result bits, deadline classification as `TIMED_OUT`/`DEADLINE`, and rejection of deadline operations on terminal tasks.
- **Cancellation scopes:** root/child scopes over existing cancel tokens with sticky first reason, parent-first propagation, children of requested parents starting requested, bound live tasks cancelled with reason and max 64 tasks per scope, idempotent duplicate bind, unbind/release ownership, parent detach and concurrent destroy memory safety.
- **Supervision and failure propagation:** validated policy bounds, bounded per-child/total idempotent restarts, containment cancelling siblings, explicit idempotency/factory requirements, exponential backoff with deferral/due/expiry behavior, factory-failure give-up, bounded shutdown cleanup/gather and registry temporary-reference lifetime. Restart counters are attempts, not verified recovery.
- **Admission and degraded states:** bounded inflight/pending slots, pending waiters, cancellation/timeout/degraded rejection accounting, explicit `NORMAL -> DEGRADED -> RECOVERING -> NORMAL` transitions, degradation waking waiters, destroy refusal while work is active and required-audit fail-closed transitions/rejections without changing state.
- **Bounded backpressure queue:** capacity `1..65536` FIFO of opaque 64-bit items, bounded wait slices, push timeout backpressure rejection with audit, cancellation accounting, balanced waiters, destroy refusal while waiters are active and concurrent producer/consumer safety.
- **Recovery and authority gates:** classification order for none/cancelled/security/started/non-transient/transient; never auto-retries started, partial, completed or unknown work or side-effecting/security-sensitive operations; live checks over S2 capability, S3 secret, S4 crypto key, S5 audit, S7 isolation and S8 IPC session state with mapped `NRQ_RESILIENCE_ERR_*` results. Successful checks emit nothing; denials emit hashed-resource evidence and fail closed if required audit delivery fails. Authority checks never grant, extend, restore or bypass authority, and restarted tasks must explicitly reacquire authority and secrets.
- **Audit integration:** `runtime/src/audit_schema.cpp` catalogs 16 `runtime.resilience_*` names. Fourteen are emitted through the trusted S5 runtime path with stable operation names and hashed opaque resources; `corruption_detected` and `cleanup` are reserved catalog-only names. No task payloads, queue values, handles, secrets or raw resources are logged.

## Validation and platform qualification

All checks below were executed on Windows x64 `RelWithDebInfo` after final source changes. `build/msvc-dev/bin/nirqoba.exe --version` reported `Nirqoba version 1.279-beta`.

| Check | Result |
| --- | --- |
| Compiler/runtime build (`scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba`) | Build succeeded; parity 502 invariant checks present in both configurations |
| Unit test target build | Build succeeded |
| Authority test target build | Build succeeded |
| Supply-chain CLI test target build | Build succeeded |
| `ResilienceDeadlineTest` | **7/7 passed**, exit 0 |
| `ResilienceTaskTest` | **10/10 passed**, exit 0 |
| `ResilienceCancelScopeTest` | **9/9 passed**, exit 0 |
| `ResilienceSupervisorTest` | **12/12 passed**, exit 0 |
| `ResilienceAdmissionTest` | **8/8 passed**, exit 0 |
| `ResilienceQueueTest` | **6/6 passed**, exit 0 |
| `ResilienceRecoveryTest` | **8/8 passed**, exit 0 |
| `nirqoba_resilience_authority_test.exe` | **9/9 passed**, exit 0 |
| `AuditSchemaTest` | **7/7 passed**, exit 0 |
| `AuditComponentsTest` | **11/11 passed**, exit 0 (including 3/3 S9 resilience emission tests) |
| `AuditRuntimeTest` (order-safe after fix) | **45/45 passed**, exit 0 |
| Integration `nve_resilience_tmr` (`tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --filter nve_resilience_tmr`) | **1/1 passed**, exit 0 |
| Regression `SchedulerTest` | **52/52 passed**, exit 0 |
| Regression `CancelTest` | **23/23 passed**, exit 0 |
| Regression `NveResource` | **23/23 passed**, exit 0 |
| Full unit executable (`build/msvc-dev/tests/nirqoba_unit_tests.exe`) | **1713/1713 passed**, exit 0 |
| Auxiliary CTest targets (`ctest --test-dir build/msvc-dev -E nirqoba_unit_tests --output-on-failure`) | **6/6 passed** (capability runtime, IPC runtime, IPC required audit, audit env, resilience authority, supply-chain CLI) |

The focused suites cover monotonic deadline arithmetic/overflow/inheritance and task timer arming, task status/cancel/deadline races, scope propagation and destroy safety, supervisor policy validation/containment/restart/backoff/give-up/shutdown/required-audit blocking, admission capacity/degradation/recovery/cancellation/audit failure, queue FIFO/backpressure/cancellation/concurrency/audit failure, recovery classification, live authority denial and redaction behavior, and audit catalog/emission evidence. The new audit emission tests verify task deadline/cancellation events, admission state/rejection events and queue backpressure rejection without leaking task or queue values.

**Repeated-run note:** the full-suite qualification initially exposed two test-maintenance issues, both fixed before final validation: `AuditRuntimeTest.CompilerEmitUnconfiguredAndInvalidInput` assumed a never-shut-down sink (a started process correctly reports `CLOSED` after a prior shutdown), and the S6 supply-chain CLI scenario hardcoded `1.262-beta`. A full-suite run also saw the existing S7 timing test `IsolationTest.MemoryLimitAppliesToChildJob` fail under cumulative load; it passed in isolation, passed the full `IsolationTest` suite 19/19, and the final full unit executable run passed 1713/1713. Debug, optional stress, PGO, installer rebuild and Linux execution were not run for S9.

### Platform qualification

- **Qualified:** Windows x86_64 `RelWithDebInfo` only, using LLVM/MLIR 23.1.4, MSVC toolset 14.51.36231 and Windows SDK 10.0.26100.0, for the runtime ABI, stdlib wrappers, `tmr<T>` semantics, audit integration and focused/regression suites listed above.
- **Unqualified source-only:** the seven resilience sources and Linux build-list entries are mirrored but were not compiled or executed on Linux for this milestone. No Linux enforcement, timing, interoperability or performance claim is made.
- **Debug:** not qualified for S9. Release was not separately re-run in this S9 validation cycle.

## Performance measurements and limits

No new S9 benchmark was added or measured, so this report claims no latency, throughput, CPU or memory benchmark numbers. Cancellation, deadlines, admission and queue waits are cooperative and use bounded coordination slices (10 ms in admission and queue waits); they do not preempt arbitrary code, threads, FFI or OS scheduling and provide no hard real-time latency guarantee.

Enforced per-instance/finite limits are: admission inflight and pending slots up to 65536; queue capacity up to 65536; supervisor up to 256 children, 64 restarts per child, 4096 total restarts and 600000 ms backoff maximum; cancellation scope up to 64 bound tasks. Memory exhaustion from unrelated allocations is not bounded by these controls. Recovery plans are classification only and do not measure or prove successful recovery.

## Known limitations and unsupported guarantees

- **Cooperative cancellation and deadlines:** a task or operation that never reaches a cancellation point or terminal transition may remain active after a request. Deadline observation does not preempt arbitrary execution.
- **No automatic recovery of side effects:** started, partial, completed, unknown, non-idempotent or security-sensitive work is never auto-retried. Restarts are attempts, not verified recovery, and must explicitly reacquire authority and secrets.
- **Authority boundaries:** checks inspect current S2/S4/S5/S8 state only; S3 secrets and S7 isolation report unsupported because they have no runtime authority handle/auto-restart contract. No protection is claimed against a compromised host, key, process memory, runtime binary, administrator or `LocalSystem`.
- **Audit boundaries:** audit is evidence, not authorization. Unconfigured sinks do not persist events; required-mode failures block only documented protected operations; non-required delivery failures do not broaden authority. Reserved catalog-only names have no fake emitters.
- **No distributed or application-state recovery:** S9 adds no update/deployment system, authorization redesign, application-state persistence/recovery, distributed orchestration, shared memory/zero-copy or replacement for S7 isolation/S8 IPC.
- **Platform:** Linux and Debug are unqualified; no hard real-time, universal termination, liveness or universal memory-bounding claim is made.

## Documentation and version updates

S9 documentation is in `docs/runtime/resilience.md` (ABI, architecture, lifecycle, limits), `docs/stdlib/resilience.md` (wrappers and `tmr<T>` semantics), `docs/stdlib/audit.md` (resilience catalog/emission coverage and reserved names), `docs/nve/RESOURCE_GUARANTEES_DESIGN.md` (`tmr<T>` cross-reference), `docs/nve/IMPLEMENTATION_STATUS.md` (S9 status and final counts), `docs/nve/VERIFICATION_MATRIX.md` (S9 verification rows), `docs/releases/VERSION_LOG_v2.md` (`Version 1.279-beta` entry) and this report. `CMakeLists.txt` sets the release label to `1.279-beta`; no unrelated S8 version references were changed.

## External private workpaper

The external private workpaper location remains outside the Nirqoba repository in the private workpaper store (not in the project tree and not part of any commit or release deliverable). High-level status: separate private material only; no threat-related document was created, copied, staged or committed inside this repository.
