# Execution Isolation (Runtime Guide)

Nirqoba `1.268-beta` adds opt-in process execution isolation. This guide shows
how to launch an isolated command, inspect its boundary information, combine it
with runtime capabilities and audit, and what the boundary does not cover.
Design and platform qualification details are in
`docs/nve/EXECUTION_ISOLATION_DESIGN.md`.

## 1. Opt-in model

Ordinary process launches keep their historical behaviour:

```nrqba
let result.Result<process.Output, process.SpawnError> ordinary =
    command.run();
```

Isolation applies only when a policy is passed:

```nrqba
import isolation;
import process;
import result;

int function main() {
    let result.Result<isolation.Policy, int> made = isolation.Policy.new();
    switch (made) {
        case Result.Ok(isolation.Policy policy): {
            policy.limits(2000 as uint64, 0 as uint64, 0 as uint64,
                          2 as uint32, 65536 as uint64);
            let result.Result<process.Command, int> cmd =
                process.Command.new("cmd.exe");
            switch (cmd) {
                case Result.Ok(process.Command command): {
                    command.args(&["/d", "/c", "echo isolated"]);
                    let result.Result<process.Output, process.SpawnError> out =
                        command.run_isolated(&policy);
                    switch (out) {
                        case Result.Ok(process.Output output): {
                            print(output.stdout);
                        }
                        case Result.Err(process.SpawnError error): {
                            print("isolated run failed");
                        }
                    }
                }
                case Result.Err(int code): { print(code); }
            }
        }
        case Result.Err(int code): { print(code); }
    }
    return 0;
}
```

The policy is copied at spawn time. It can be mutated or dropped after the
child starts without changing the running boundary. On Windows x64, the child
receives only the stdio handles the runtime needs; unrelated inheritable parent
handles are excluded.

## 2. Policy controls

- `limits(wall_timeout_ms, memory_bytes, cpu_time_ms, max_processes, max_output_bytes)`:
  `0` disables wall, memory, CPU or output limits. `max_processes` must be at
  least `1`. Output caps apply independently to captured stdout and stderr.
- `environment(mode)`: `isolation.env_clear()` is the default. Use
  `isolation.env_inherit()` to pass the parent environment.
- `network(mode)`: default is `isolation.network_allow()`. On Windows x64 and
  the unqualified Linux mirror, `isolation.network_deny()` fails closed with
  `-NRQ_ISO_ERR_UNSUPPORTED` before launch rather than silently weakening the
  boundary.
- `add_fs_root(path, mode)` / `clear_fs_roots()`: constrain launch inputs.
  `isolation.fs_read()` covers the executable and working directory;
  `isolation.fs_write()` covers output redirection files. Roots reject
  `..` traversal and (on Windows) reparse-point components. They are not an
  OS filesystem jail for the child after launch.

Call `policy.validate()` to check a policy for the current platform without
launching. `isolation.available()` reports whether a build has an isolation
implementation; `isolation.guarantees()` reports the controls this build
enforces.

## 3. Boundary information

`process.Process.boundary_info()` (or `isolation.boundary_info(handle)`)
returns `Result<isolation.IsolationBoundaryInfo, int>`. The snapshot contains
the applied limits, root process id, running/exit state, termination reason and
flags such as `info_isolated()`, `info_env_cleared()`, `info_fs_roots()`,
`info_output_truncated()`, `info_wall_timed_out()`, `info_hard_limits()`
and `info_revoked()`. Use `isolation.info_has(info.flags, mask)` to test
bits. Ordinary non-isolated process handles return `-NRQ_ISO_ERR_INVALID`.

## 4. C ABI

The runtime ABI is declared in `runtime/include/nirqoba/runtime/isolation.h`
and follows the ordinary `nrq_process_*` lifecycle. A minimal call sequence:

```c
void* policy = NULL;
void* process = NULL;
if (nrq_isolation_policy_create(&policy) != 0) return 1;
if (nrq_isolation_policy_set_limits(policy, 2000, 0, 0, 2, 65536) != 0) return 1;
int32_t status = nrq_process_spawn_isolated(command, policy, &process);
if (status == 0 && process != NULL) {
  nrq_process_wait(process);
  NrqIsolationBoundaryInfo info;
  if (nrq_isolation_process_info(process, &info) == 0) {
    /* inspect info.termination_reason and info.flags */
  }
  nrq_process_free(process);
}
nrq_isolation_policy_free(policy);
```

Return convention: `0` or a positive platform/process status on success-shaped
calls; negative `-NRQ_ISO_ERR_*` values (`INVALID`, `UNSUPPORTED`, `POLICY`,
`AUDIT`, `STATE`, `DENIED`, `LIMIT`) for policy or isolation failures.
Failed launches leave no child running.

## 5. Capability-mediated isolated runs

`process.run_isolated_runtime(authority, &policy, program)` requires a
`capability.RuntimeCapability` bound to operation `process.run.isolated`
(capability `process.exec`) for the exact program string. While the child runs,
the runtime keeps polling the authority lease; revoke, release or expiry
terminates the isolated process tree and the call returns `IoError` with the
negative authority code. No capability handle is inherited by the child. See
`docs/nve/RUNTIME_CAPABILITY_API.md`.

## 6. Audit

When an audit sink is configured, isolated launches emit trusted
`runtime.isolation_*` events: `isolation_policy_denied`, `isolation_launch`,
`isolation_launch_failed`, `isolation_limit_exceeded`,
`isolation_capability_revoked` and `isolation_cleanup`. In required audit mode,
a pre-launch or post-launch required event delivery failure makes the isolated
operation fail closed with `-NRQ_ISO_ERR_AUDIT`. Audit records never contain
environment values or secrets. See `docs/stdlib/audit.md`.

## 7. Platform notes

- **Windows x64** is the qualified platform in `1.268-beta`. Limits are
  enforced through a per-child Job Object, handle-list inheritance, suspended
  create/assign/resume and parent-side wall/output watchdogs. CPU-limit
  termination can be reported by the OS some seconds after the limit is
  crossed.
- **Linux** has a source mirror (process group, `PR_SET_PDEATHSIG`,
  `PR_SET_NO_NEW_PRIVS`, rlimits, process-group termination, watchdog, output
  caps and launch roots) but it is **not compiled or qualified** on the Windows
  validation host. Treat Linux isolation as unverified until tested on Linux.
- **Other platforms** report `nrq_isolation_available() == 0`.

## 8. Limitations

- Not a sandbox for hostile native/FFI code running in the parent process.
- Launch roots constrain launch inputs, not arbitrary child filesystem access.
- Network deny is unsupported fail-closed on qualified Windows x64 and the
  Linux mirror; network allow leaves the child with its own OS network
  authority.
- No namespace, seccomp, cgroup or container isolation is implemented.
- Wall timeout and output caps are runtime-enforced by the parent and require
  the parent to stay alive and scheduled.
