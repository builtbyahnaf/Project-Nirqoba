# NVE S7 Execution Isolation and Process Boundary Security Qualification (`1.268-beta`)

## Release identity and repository integrity

- **Baseline:** `315995b0` (`1.262-beta`, S6 complete and verified before
  S7 changes).
- **Commit range:** `315995b0..HEAD`; **50 commits including this report
  commit** (49 commits before it), starting at `70f3085c` and ending at
  `d5b7f402` before this report. All commits are conventional atomic commits on
  parent `main` with explicit staged paths and no AI attribution or
  co-author trailers. No push, tag, publish or release was performed.
- **Version label:** `1.262-beta` -> `1.268-beta` (`CMakeLists.txt` line 11
  only); numeric project version remains `0.431.0`.
- **Working tree preservation:** all pre-existing unrelated dirty/untracked
  work was left untouched (the same 38 porcelain entries remain, including
  pre-existing modified/deleted files and untracked `.kilo/`, `tools/` and
  `project_context/SECURITY_ENGINEERING_REVISED.md`). Only explicit S7 paths
  were staged; `git add -A` was never used.
- **Confidentiality:** no threat model, attack matrix, vulnerability
  inventory, exploit note, attack-path analysis, security workpaper or
  equivalent document was created, copied, staged or committed inside the
  Nirqoba repository during S7. Any such material remains only in the private
  external workpaper directory outside the repository and is not part of the
  repository, commits or release deliverable. This report gives only its
  external location category and high-level status; it contains no sensitive
  analysis.

## Delivered architecture and API

### Execution isolation policy and model

The public ABI is in `runtime/include/nirqoba/runtime/isolation.h`; shared
model, validation and audit bridging are in `runtime/src/isolation_common.cpp`
and `runtime/src/isolation_internal.h`. An opaque `NrqIsolationPolicy` is
created and freed by the caller, validated before launch, and copied at spawn
time. Secure defaults clear the child environment, allow one process, cap each
output stream at 16 MiB, allow network, apply no wall/memory/CPU limit and add
no filesystem launch roots. Explicit network DENY fails closed with
`-NRQ_ISO_ERR_UNSUPPORTED` on both Windows x64 and the Linux mirror rather
than silently weakening the boundary. Guarantee bits, availability queries,
boundary information and termination-reason constants are exposed for callers
that need to inspect what was actually applied.

The boundary is opt-in: ordinary `nrq_process_spawn` / `nrq_process_run` and
stdlib `process.Command.spawn` / `run` retain their historical behaviour.
Only `nrq_process_spawn_isolated`, the stdlib isolated wrappers and the
capability-mediated isolated runner apply a policy. No hidden overhead is
imposed on the ordinary path.

### Platform enforcement

- **Windows x86_64 (qualified):** each isolated child receives a per-child Job
  Object with kill-on-close, explicit handle-list inheritance that excludes
  unrelated inheritable parent handles, suspended create/assign/resume,
  active-process limit, process and job memory limits, process/job user-time
  limits, UI restrictions, a runtime wall-clock watchdog, independent
  per-stream output caps with truncation evidence, launch-root checks with
  reparse-point rejection, audit emission and a revocation termination hook.
  Job CPU-limit termination (`STATUS_QUOTA_EXCEEDED`, `0xC0000044`) is
  classified as `NRQ_ISO_REASON_CPU_LIMIT` only when a CPU limit was
  requested.
- **Linux x86_64 source mirror (unqualified):** `runtime/src/process_linux.cpp`
  mirrors policy validation and the enforcement shape using `setsid`,
  `PR_SET_PDEATHSIG` / `PR_SET_NO_NEW_PRIVS`, `setrlimit`,
  process-group termination, watchdog, output caps, launch-root checks, audit
  events and boundary information. It was not compiled or run on the Windows
  host and is not a qualified guarantee.
- **Not implemented:** namespaces, seccomp, cgroups or container isolation are
  not claimed.

### Filesystem, network and FFI/native semantics

Filesystem launch roots constrain launch inputs only: executable read, working
directory read, and output-redirection write when the write bit is present.
Lexical `..` traversal is rejected, paths are normalized, prefix boundaries
are checked, and symlink/reparse-point components are rejected. Roots are not
an OS filesystem jail for the running child. Explicit network deny fails
closed; network allow leaves the child with its own OS network authority.
FFI and native code remain trusted in-process code; verification does not
contain untrusted native code, and process isolation is the boundary.

### Capability mediation

`runtime/src/capability_runtime.cpp` and
`runtime/include/nirqoba/runtime/capability.h` add operation
`process.run.isolated` mapped to `process.exec` and the synchronous helper
`nrq_cap_process_run_isolated(handle, program, policy, &exit_code, &stdout,
&stderr)`. The grant binds the exact program string; the call copies the
policy, keeps the authority lease live while the child runs, terminates the
isolated tree on revoke, release or expiry, returns the negative authority
status, and inherits no capability handle into the child.

### Audit integration

`runtime/src/audit_schema.cpp` adds eight `runtime.isolation_*` names. Six are
emitted on Windows/Linux: `isolation_policy_denied`, `isolation_launch`,
`isolation_launch_failed`, `isolation_limit_exceeded`,
`isolation_capability_revoked` and `isolation_cleanup`. Two remain
catalog-only/reserved: `isolation_terminated` and
`isolation_verification_failure`. Events go through
`nirq::isolation::emit_event` -> `nirq::audit::emit_trusted` as runtime
records. Required-mode audit delivery failure fails closed with
`-NRQ_ISO_ERR_AUDIT`; environment values and secrets are never logged.

### Stdlib integration

`lib/std/isolation.nrqba` provides `Policy`, `IsolationBoundaryInfo`,
constants, guarantee bits and flag helpers. `lib/std/process.nrqba` adds
`Command.spawn_isolated(policy)`, `Command.run_isolated(policy)`, the free
`process.run_isolated(&command, &policy)`, `process.run_isolated_runtime`
and `Process.boundary_info`. The stdlib smoke compilation and run passed with
`--module-path lib/std --module-path lib/std/collections`.

## Validation results (Windows x64 `RelWithDebInfo`)

| Check | Result |
|---|---|
| Build targets `nirqoba_unit_tests`, `nirqoba_capability_runtime_test`, `nirqoba_isolation_bench` | all built and exited `0` via `scripts/build.ps1 -Configuration RelWithDebInfo -Target ...` |
| `tests/unit/isolation_test.cpp` | **17/17 passed** |
| Runtime filter `nirqoba_unit_tests.exe IsolationTest.` | **19/19 passed**; the substring filter also runs two pre-existing `GcIsolationTest` tests, so the S7 count is 17 |
| `nirqoba_capability_runtime_test.exe CapabilityRuntimeTest.` | **29/29 passed** |
| Capability isolated subset (`CapabilityRuntimeTest.ProcessRunIsolated`) | **8/8 passed** (capture/binding, fail-closed invalid/unsupported, revoke termination, revocation audit, expiry, release, expired lease, wrong-resource denial) |
| `nirqoba_unit_tests.exe AuditComponentsTest.` | **8/8 passed** |
| Audit isolation evidence | **5/5 passed**: `AuditComponentsTest.Isolation` 3/3 (required-mode fail-closed, failed launch, limit/cleanup), `RuntimeIsolationEventsAvoidEnvironmentValues`, `OrdinarySpawnDoesNotEmitIsolationEvents` |
| Ordinary process regression (`ProcessRuntimeTest.`) | **17/17 passed** |
| Unit executable registered tests | 1642 tests registered; focused filters above ran clean |
| Stdlib smoke compile/run | passed earlier in S7 |
| Benchmark executable | **exit 0**; committed results in `benchmarks/isolation_runtime/results-1.268-beta.json` and confirmed by a final rerun |

Adversarial and boundary coverage includes invalid policy shapes, fail-closed
network deny, environment clearing/inheritance and explicit command overrides,
output cap and per-stream independence, wall timeout, process limit, CPU limit
classification, memory limit, launch roots (normal containment, write-bit
requirement, reparse-point rejection), boundary info rejection for ordinary
processes, policy copy semantics, unrelated handle exclusion, failed-launch
cleanup, ordinary-path preservation, capability revocation/expiry/release/
wrong-resource/expired-lease denial, and audit redaction, required-mode
failure, failed-launch, limit/cleanup and ordinary-spawn no-isolation evidence.

## Platform qualification

- **Windows x86_64 `RelWithDebInfo`:** qualified for the S7 opt-in isolation
  boundary, policy validation, Windows Job Object enforcement, filesystem launch
  roots, capability mediation, audit integration, stdlib wrappers and benchmark
  results above.
- **Linux x86_64:** source-mirrored and **unqualified**. No Linux compiler or
  runtime (and no WSL) was available on this host, so the Linux path was not
  built, run or tested.
- **Debug:** unsupported by design; not qualified.
- **Isolation class:** OS-enforced limits are provided where listed for Windows
  x64; wall timeout, output caps, cleanup and capability lease polling are
  runtime-enforced by the parent; filesystem launch roots and audit are
  runtime checks/evidence. No sandbox claim is made beyond these qualified
  guarantees.

## Performance measurements

Committed results in `benchmarks/isolation_runtime/results-1.268-beta.json`
(Windows x64, 120 samples per spawn case, 80 for capture):

| Case | min (ms) | p50 (ms) | p95 (ms) | p99 (ms) | max (ms) | mean (ms) |
|---|---:|---:|---:|---:|---:|---:|
| `ordinary_null` | 20.94 | 25.36 | 27.81 | 29.91 | 31.62 | 25.27 |
| `isolated_default_null` | 23.09 | 30.34 | 34.84 | 40.94 | 43.52 | 30.61 |
| `isolated_limits_null` | 23.59 | 28.65 | 31.70 | 41.30 | 45.88 | 28.99 |
| `isolated_default_capture` | 21.36 | 29.88 | 42.91 | 52.58 | 52.58 | 30.95 |

Policy create + validate + free mean: 0.000032 ms per iteration.

A final confirmation run on the same host recorded `ordinary_null` mean
26.46 ms, `isolated_default_null` mean 29.41 ms (delta 2.94 ms),
`isolated_limits_null` mean 29.42 ms, `isolated_default_capture` mean
30.44 ms and policy create+validate mean 0.000055 ms. Process startup
dominates; earlier repeat runs showed an isolated default delta of roughly
2.5-5.3 ms on this host. These are single-host observations, not portable
performance guarantees.

## Remaining limitations and explicit non-claims

- Qualified on Windows x86_64 `RelWithDebInfo` only. Linux is
  source-mirrored and unqualified. Debug is unsupported.
- No namespace, seccomp, cgroup, container or OS filesystem-jail isolation is
  implemented. Filesystem launch roots constrain launch inputs only.
- Explicit network deny is unsupported and fails closed on Windows x64 and the
  Linux mirror; network allow does not remove the child's own OS network
  authority.
- Isolation is not a sandbox against hostile native or FFI code running in the
  parent process; FFI/native code remains trusted in-process code.
- Wall timeout, output caps, cleanup and capability lease polling are
  runtime-enforced and depend on the parent remaining alive and scheduled.
  CPU-limit termination latency is OS-dependent (several seconds observed for
  a 200 ms limit on Windows). The memory-limit test accepts either spawn
  failure or child exit for a 1 MiB policy.
- Capability mediation covers the single mediated isolated launch only;
  descendants are governed by the isolation policy and inherited handles are
  excluded.
- Six of eight isolation audit names are emitted; two remain reserved
  catalog-only, and uninstrumented paths produce no events. Audit is evidence,
  not a policy engine.
- Benchmark numbers are single-host observations; process startup dominates
  and the measured delta is not a portable performance guarantee.

## Documentation and version-log updates

- `docs/nve/EXECUTION_ISOLATION_DESIGN.md`: execution boundary model,
  guarantees, platform qualification and non-claims.
- `docs/runtime/execution-isolation.md`: usage guide and limits.
- `docs/stdlib/isolation.md`: policy, boundary and helper API reference.
- `docs/stdlib/audit.md`: six emitted and two catalog-only
  `runtime.isolation_*` events.
- `docs/nve/RUNTIME_CAPABILITY_API.md`: `process.run.isolated` row and
  isolated mediation behavior.
- `docs/runtime/system-programming.md`: section 1.9 execution isolation.
- `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/VERIFICATION_MATRIX.md`:
  S7 status, limits, verification rows and final test counts.
- `docs/releases/VERSION_LOG_v2.md`: `1.268-beta` release entry.
- `benchmarks/isolation_runtime/README.md`: benchmark methodology, recorded
  results and limits.
- `reports/nve-1.268-beta.md`: this qualification report.

## External workpaper location and high-level status

Any related workpaper material is maintained only in the private external
workpaper directory outside the repository; it was not created, copied, staged
or committed in the Nirqoba repository during S7 and is not part of the
repository or release deliverable. Its high-level status is separate from the
implementation and qualification evidence in this report; no sensitive
contents are summarized here.
