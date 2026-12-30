# Execution Isolation Design (S7, `1.268-beta`)

This document describes the execution-isolation boundary added in NVE Phase S7.
It covers the trust model, the policy ABI, the Windows and Linux
implementations, the guarantee bits and the explicit non-claims. User-facing API
reference lives in `docs/stdlib/isolation.md` and `docs/runtime/execution-isolation.md`.

## 1. Trust model

Process isolation is a boundary between the parent runtime and a child process
tree. It is **opt-in**: only commands launched through
`nrq_process_spawn_isolated` (or the stdlib `spawn_isolated` /
`run_isolated` wrappers) receive a policy. Ordinary `nrq_process_*` launches
keep their historical behaviour and incur no isolation work.

Code running inside the child is not trusted to cooperate. Enforcement that is
claimed as OS-enforced is applied by the operating system (Job Objects on
Windows; rlimits and process groups where qualified on Linux). Runtime-enforced
controls such as wall-clock watchdogs and per-stream output caps are applied
by the parent runtime. The policy is copied when the child is spawned; mutating
or freeing the policy afterwards does not change an existing boundary.

FFI and native code remain trusted in-process code. The NVE verifier does not
contain untrusted native code, and native code inside the parent can bypass any
runtime API. Process isolation is the boundary that contains code running in
the child; it is not a sandbox for the parent process itself.

Isolation does not replace S2 runtime capabilities. Capabilities mediate whether
an operation may be performed; isolation constrains the launched process tree.

## 2. Policy model

`nrq_isolation_policy_create` returns an opaque policy with secure defaults:

| Control | Default | Notes |
| --- | --- | --- |
| Environment | cleared (`NRQ_ISO_ENV_CLEAR`) | child receives no parent environment variables unless `NRQ_ISO_ENV_INHERIT` is set |
| Process limit | `1` | root process only; `0` is rejected |
| Output cap | 16 MiB per stream | each captured/spooled stream is capped independently |
| Network | allowed (`NRQ_ISO_NETWORK_ALLOW`) | explicit deny must be supported or launch fails closed |
| Wall / memory / CPU | disabled (`0`) | enabled explicitly through `nrq_isolation_policy_set_limits` |
| Filesystem roots | none | no launch-root restriction unless roots are added |

`nrq_isolation_policy_add_fs_root` accepts UTF-8 absolute paths (relative paths
are resolved against the parent working directory) with `NRQ_ISO_FS_READ`
and/or `NRQ_ISO_FS_WRITE`. Empty paths, NUL bytes, `..` traversal components
and overlong roots are rejected. On Windows, reparse-point components on the
configured launch inputs are rejected at validation time. Roots constrain the
launch inputs the runtime validates: the executable path, the working directory
and redirection output files. They are explicitly **not** an operating-system
filesystem jail for arbitrary child access after launch.

`nrq_isolation_policy_validate` checks policy shape for the current platform
without launching. A control that the platform cannot enforce fails closed:

- `NRQ_ISO_NETWORK_DENY` returns `-NRQ_ISO_ERR_UNSUPPORTED` and the spawn
  fails with the same code before any child is created.
- Invalid limits, modes, roots or null handles return negative
  `-NRQ_ISO_ERR_*` values (`INVALID`, `POLICY`, `UNSUPPORTED`).

## 3. Platform qualification

Platforms are qualified independently. A guarantee bit describes what the
current runtime build enforces, not what other platforms might implement.

| Platform | Status | Guarantee bits reported |
| --- | --- | --- |
| Windows x64 | **Qualified** in `1.268-beta` | Job Object, handle inheritance, memory limit, CPU limit, process limit, wall timeout, output limit, environment control, filesystem launch roots |
| Linux | **Source-mirrored, unqualified** | process group, rlimit, memory limit, CPU limit, wall timeout, output limit, environment control, filesystem launch roots (compile/runtime validation on a Linux host is still required) |
| Other | `nrq_isolation_available() == 0` | none |

Network deny is not in either platform's guarantee mask. Both Windows and
Linux therefore reject `NRQ_ISO_NETWORK_DENY` fail-closed rather than claiming a
weaker mechanism. S2 network capability mediation remains a separate layer.

### 3.1 Windows x64 implementation

Each isolated child is created suspended with an explicit handle-inheritance
list (stdio pipes only; unrelated inheritable parent handles are excluded),
assigned to a per-child Job Object, and resumed:

- `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` ties the process tree to the job handle.
- `ActiveProcessLimit` enforces `max_processes`.
- `ProcessMemoryLimit` and `JobMemoryLimit` enforce `memory_bytes`.
- `PerProcessUserTimeLimit` / job user-time limits enforce `cpu_time_ms`;
  job CPU-limit termination is surfaced with `STATUS_QUOTA_EXCEEDED`
  (`0xC0000044`) and classified as `NRQ_ISO_REASON_CPU_LIMIT` when a CPU limit
  was requested.
- Job UI restrictions are applied.
- A parent-side watchdog enforces `wall_timeout_ms` and terminates the job.
- Captured stdout/stderr are bounded independently to `max_output_bytes`;
  truncation sets `NRQ_ISO_INFO_OUTPUT_TRUNCATED` and reports
  `NRQ_ISO_REASON_OUTPUT_TRUNCATED`.
- Boundary information is available through `nrq_isolation_process_info`;
  ordinary (non-isolated) process handles return `-NRQ_ISO_ERR_INVALID`.

The policy is copied at spawn time. If launch fails, no child is left running
and the policy remains usable.

### 3.2 Linux source mirror

`runtime/src/process_linux.cpp` mirrors the same policy surface for build
viability: `setsid` for a new process group, `PR_SET_PDEATHSIG` and
`PR_SET_NO_NEW_PRIVS`, `setrlimit` for address space, CPU, file size and
process count, process-group termination, a wall-clock watchdog, per-stream
output caps, launch-root validation, audit events and boundary info.

This source is **not compiled, run or qualified on the Windows validation host**
used for `1.268-beta`. Do not treat the Linux path as an enforced guarantee
until it is built and tested on a Linux host. Namespace/seccomp isolation is
not implemented in this milestone.

## 4. Capability integration

Runtime capabilities gain the operation `process.run.isolated`, mapped to the
`process.exec` capability. The mediated call
`nrq_cap_process_run_isolated(handle, program, policy, &exit_code, &stdout, &stderr)`
and the stdlib wrapper `process.run_isolated_runtime(authority, policy, program)`:

- bind authority to the exact program string at operation start;
- copy the isolation policy and launch through the isolated spawn path;
- poll the live authority lease while the child runs;
- on revoke, expiry or release during the run, terminate the isolated process
  tree through `nirq::isolation::terminate_for_revocation`, emit
  `runtime.isolation_capability_revoked`, and return the negative authority
  status;
- release captured output and status deterministically on failure.

The child does not inherit any capability handle. The authority covers only the
single mediated launch; it is not inherited by descendants.

## 5. Audit integration

Isolation emits trusted runtime audit events through the S5 audit sink:

| Event | When |
| --- | --- |
| `runtime.isolation_policy_denied` | policy validation/launch denied (for example unsupported network deny) |
| `runtime.isolation_launch` | launch transition and successful launch |
| `runtime.isolation_launch_failed` | launch failure |
| `runtime.isolation_limit_exceeded` | wall/output/CPU/memory/process limit termination classification |
| `runtime.isolation_capability_revoked` | capability revoke/expiry/release terminated the isolated tree |
| `runtime.isolation_cleanup` | process cleanup/teardown evidence |

`runtime.isolation_terminated` and `runtime.isolation_verification_failure`
are reserved catalog names without a current emitter.

When audit is configured in required mode and a pre-launch or post-launch
required event cannot be delivered, the isolated operation fails closed with
`-NRQ_ISO_ERR_AUDIT`. Audit records never include environment variable values
or secrets; `resource` identifies the isolated operation, not raw payloads.

## 6. Boundary information and reasons

`NrqIsolationBoundaryInfo` records `struct_size`, flags, root process id,
exit code, running state, termination reason and the applied limits. Reason
values are `NONE`, `EXITED`, `WALL_TIMEOUT`, `CPU_LIMIT`, `MEMORY_LIMIT`,
`PROCESS_LIMIT`, `TERMINATED`, `CAPABILITY_REVOKED` and
`OUTPUT_TRUNCATED`. Flags identify isolation, cleared environment, network deny,
filesystem roots, output truncation, wall timeout, hard limits and revocation.
Output truncation sets `output_truncated` when either stream was cut.

## 7. Limitations and non-claims

- Not a sandbox against hostile native code running in the parent process.
- Not an operating-system filesystem jail: launch roots only constrain
  executable, working directory and output redirection paths at launch.
- Network deny is fail-closed unsupported on Windows x64 and Linux in this
  milestone; network allow means the child keeps its own OS network authority.
- The Linux mirror is unqualified until validated on Linux. No namespace,
  seccomp, cgroup or container isolation is implemented.
- Memory, CPU and process limits are OS-enforced where the corresponding
  guarantee bit is reported (and rlimits on the unqualified Linux mirror).
  Wall timeout and output caps are runtime-enforced by the parent and depend on
  the parent remaining alive and scheduled.
- Capability mediation covers the single mediated isolated launch; descendants
  and unrelated child operations are governed by the isolation policy only.
- Environment inheritance is off by default; when enabled, the child can read
  whatever the parent environment contains.
- Auditing is evidence, not a policy engine. In non-required mode an audit
  failure does not by itself grant or deny the operation beyond the documented
  fail-closed required-mode path.

## 8. S8 secure IPC integration

S8 adds an opt-in local authenticated IPC layer documented in
`docs/nve/IPC_ARCHITECTURE.md`. Isolation and IPC are independent boundaries:
S7 constrains the launched process tree, while S8 authenticates a local peer
and protects message integrity. IPC authentication does not turn an
unrestricted process into a sandbox, and S7 isolation does not authenticate
peers by itself.

- An isolated child reaches a parent or another local endpoint only through an
  explicit `Trust` and, where policy requires it, an S2 authority for
  `ipc.connect` (endpoint API). No capability or IPC handle is inherited
  implicitly; S7 handle-list restrictions stay in force.
- The parent serves IPC sessions in its own process; no background IPC service
  is added to the isolated child boundary.
- When the parent terminates, the operating system closes its pipe/socket
  handles. The isolated child observes closure and fails closed. The parent's
  listening endpoint is released with the process, and session cleanup
  releases keys, delegations and wrapper handles.
- Server session and payload limits (`max_sessions`, session timeout and 64
  delegations per session) bound IPC resources per endpoint. S8 channels are
  local-only and do not weaken S7 network policy.
- S8 audit emits fifteen `runtime.ipc_*` events when configured; required-mode
  failure fails closed with `-NRQ_IPC_ERR_AUDIT`. The S7 isolation events and
  their required-mode behavior are unchanged.

Windows x64 `RelWithDebInfo` is the only qualified platform for S8; the Linux
IPC transport is a source-only mirror and unqualified. See
`reports/nve-1.276-beta.md` and `docs/nve/IPC_ARCHITECTURE.md`.
