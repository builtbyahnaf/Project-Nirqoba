# Execution Isolation Policies (`isolation`)

This document describes the standard-library module `lib/std/isolation.nrqba`
and the isolated-run wrappers in `lib/std/process.nrqba`. The underlying C ABI
and platform qualification are described in
`docs/nve/EXECUTION_ISOLATION_DESIGN.md`.

Isolation is **opt-in**. Importing the module or creating a `Policy` does not
affect ordinary `process.Command.spawn` / `run` calls. Only commands launched
through `spawn_isolated` or `run_isolated` apply a policy.

## 1. Constants

| Function | Value | Meaning |
| --- | --- | --- |
| `env_clear()` | `0` | Do not inherit parent environment variables (default) |
| `env_inherit()` | `1` | Inherit parent environment |
| `network_allow()` | `0` | Leave network access to the child's own OS authority (default) |
| `network_deny()` | `1` | Require an enforceable network deny primitive; fails closed if unavailable |
| `fs_read()` | `1` | Read launch-root access bit |
| `fs_write()` | `2` | Write launch-root access bit |

Termination reasons for `IsolationBoundaryInfo.termination_reason`:
`reason_none()`, `reason_exited()`, `reason_wall_timeout()`,
`reason_cpu_limit()`, `reason_memory_limit()`, `reason_process_limit()`,
`reason_terminated()`, `reason_capability_revoked()`,
`reason_output_truncated()`.

Boundary flags for `IsolationBoundaryInfo.flags`:
`info_isolated()`, `info_env_cleared()`, `info_network_denied()`,
`info_fs_roots()`, `info_output_truncated()`, `info_wall_timed_out()`,
`info_hard_limits()`, `info_revoked()`. Use
`info_has(flags, mask)` to test that every bit in `mask` is set; masks can be
combined with `|`.

Guarantee bits for `guarantees()`:
`guarantee_job_object()`, `guarantee_handle_inheritance()`,
`guarantee_memory_limit()`, `guarantee_cpu_limit()`,
`guarantee_process_limit()`, `guarantee_wall_timeout()`,
`guarantee_output_limit()`, `guarantee_environment_control()`,
`guarantee_fs_launch_roots()`, `guarantee_network_deny()`,
`guarantee_process_group()`, `guarantee_rlimit()`.

## 2. Runtime queries

- `available() -> bool`: true when this runtime build has an isolation
  implementation. It does not imply every optional control is supported.
- `guarantees() -> uint32`: bitmask of controls enforced by this build.
  Windows x64 reports Job Object, handle inheritance, memory, CPU, process,
  wall timeout, output limit, environment control and filesystem launch roots.
  Linux reports process group, rlimit and the shared controls but is
  **source-mirrored and unqualified** in `1.268-beta`.

## 3. `isolation.Policy`

`Policy` is an opaque class with a private native handle. Create it with
`Policy.new()` and release it with `Drop`. The policy is copied when a process
is spawned, so mutating or dropping it afterwards does not change an already
running boundary.

Defaults: environment cleared, at most `1` process, 16 MiB per-stream output
cap, network allowed, no wall/memory/CPU limit, no filesystem launch roots.

| Method | Returns | Notes |
| --- | --- | --- |
| `Policy.new()` | `Result<Policy, int>` | Creates a policy with defaults |
| `limits(wall_timeout_ms, memory_bytes, cpu_time_ms, max_processes, max_output_bytes)` | `Result<bool, int>` | `0` disables a limit except `max_processes`, which must be at least `1` |
| `environment(mode)` | `Result<bool, int>` | `env_clear()` or `env_inherit()` |
| `network(mode)` | `Result<bool, int>` | `network_allow()` or `network_deny()` |
| `add_fs_root(path, access_mode)` | `Result<bool, int>` | Adds a launch root with `fs_read()`, `fs_write()` or both |
| `clear_fs_roots()` | `Result<bool, int>` | Removes all launch roots |
| `validate()` | `Result<bool, int>` | Validates against the current platform without launching |
| `runtime_handle()` | `ptr void` | Raw bridge used by `process` wrappers |

Errors are negative `NRQ_ISO_ERR_*` values: `INVALID` (`-1`), `UNSUPPORTED`
(`-2`), `POLICY` (`-3`), `AUDIT` (`-4`), `STATE` (`-5`), `DENIED` (`-6`),
`LIMIT` (`-7`). On Windows x64 and Linux, `network_deny()` makes validation
and spawn fail closed with `-2` (`UNSUPPORTED`).

Filesystem roots constrain launch inputs (executable, working directory,
output redirection) and reject `..` traversal and reparse-point components.
They are not an operating-system filesystem jail.

## 4. `IsolationBoundaryInfo`

Result type returned by `isolation.boundary_info(process_handle)` and
`process.Process.boundary_info()`:

```nrqba
public struct IsolationBoundaryInfo {
    public int flags;
    public int64 root_process_id;
    public int64 exit_code;
    public bool running;
    public int termination_reason;
    public int max_processes;
    public bool output_truncated;
    public int64 max_memory_bytes;
    public int64 max_cpu_time_ms;
    public int64 wall_timeout_ms;
    public int64 max_output_bytes;
}
```

Ordinary non-isolated process handles return `Err` with
`-NRQ_ISO_ERR_INVALID`.

## 5. Process wrappers

In `process`:

- `Command.spawn_isolated(policy) -> Result<Process, int>`: launches the
  configured command with the policy applied. Arguments, working directory,
  environment overrides and stdio selection configured on the builder are kept.
  Policy and launch failures are returned as `Err(code)` without leaving a
  child running.
- `Command.run_isolated(policy) -> Result<Output, SpawnError>`: runs to
  completion with stdin null and stdout/stderr captured separately, mirroring
  `Command.run()`. Non-zero child exit codes are successful executions.
- `process.run_isolated(&command, &policy)`: free-function equivalent of
  `command.run_isolated(policy)`.
- `process.run_isolated_runtime(authority, &policy, program) -> Result<Output, SpawnError>`:
  capability-mediated isolated launch. The authority must be bound to
  `process.run.isolated` for the exact program string; see
  `docs/nve/RUNTIME_CAPABILITY_API.md`. Revocation, expiry or release during
  the run terminates the isolated tree and returns `IoError` with the negative
  authority code.
- `Process.boundary_info() -> Result<IsolationBoundaryInfo, int>`: boundary and
  accounting snapshot for an isolated process handle.

## 6. Example

```nrqba
import isolation;
import process;
import result;

int function main() {
    if !isolation.available() {
        print("isolation unavailable");
        return 1;
    }

    let result.Result<isolation.Policy, int> made = isolation.Policy.new();
    switch (made) {
        case Result.Ok(isolation.Policy policy): {
            let result.Result<bool, int> limited = policy.limits(
                2000 as uint64, 0 as uint64, 0 as uint64, 2 as uint32,
                65536 as uint64);
            switch (limited) {
                case Result.Ok(bool ok): { }
                case Result.Err(int code): { print(code); return 1; }
            }

            let result.Result<process.Command, int> command_made =
                process.Command.new("cmd.exe");
            switch (command_made) {
                case Result.Ok(process.Command command): {
                    command.args(&["/d", "/c", "echo hello"]);
                    let result.Result<process.Output, process.SpawnError> run =
                        command.run_isolated(&policy);
                    switch (run) {
                        case Result.Ok(process.Output output): {
                            print(output.stdout);
                        }
                        case Result.Err(process.SpawnError error): {
                            print("isolated run failed");
                        }
                    }
                }
                case Result.Err(int code): { print(code); return 1; }
            }
        }
        case Result.Err(int code): { print(code); return 1; }
    }
    return 0;
}
```

This example targets Windows. On Linux, use an appropriate executable path.
Check `guarantees()` and `policy.validate()` rather than assuming every
control is enforced on every platform.
