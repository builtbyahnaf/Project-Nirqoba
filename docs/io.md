# Standard I/O and Process Execution Foundations

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This document covers the V2 Micro-Phase 6 additions (`1.014-beta`): explicit
standard-stream output (`import io;`), the structured one-shot process API
(`import process;`), the process-module distribution discrepancy and its root
cause, and the Altair integration contract.

## 1. Explicit standard-stream output (`import io;`)

```nirqoba
module io;

public bool function write_stdout(string text);
public bool function write_stderr(string text);
```

`lib/std/io.nrqba` calls runtime declarations `nrq_io_write_stdout` and
`nrq_io_write_stderr` from `runtime/include/nirqoba/runtime/io.h`, implemented
for Windows in `runtime/src/io_windows.cpp`.

### 1.1 Exact semantics

- `write_stdout(text)` and `write_stderr(text)` write the exact bytes of
  `text` (its byte length) to the process's current standard output/standard
  error handle. They add no prefix, suffix, newline, or encoding conversion.
- An empty string returns `true` as a successful no-op, even if the stream
  handle is closed or invalid.
- A non-empty write returns `true` only after every requested byte has been
  written. If any write fails, including after a partial write, the function
  returns `false`; the failure is never silently discarded and the function
  never panics or terminates the process.
- The text is never interpreted as a shell command, path, or environment
  expression. No shell is invoked and no intermediate command string exists.
- Interactive terminals, redirected files, shell pipes, and captured test
  pipes all use the same direct-handle path.
- The current `io` standard-stream path writes directly with `WriteFile` to
  the handle returned by `GetStdHandle` on each call. There is no user-space
  buffer in the runtime, so there is no explicit flush API; a successful return
  means all bytes have been handed to the operating system (the OS, console, or
  filesystem may retain its own buffering, as with any write).
- `WriteFile` may complete only part of a request on pipes or large buffers;
  the runtime loops until the whole request is written. A successful call with
  zero bytes of progress is treated as `ERROR_WRITE_FAULT` instead of looping
  forever. Lengths larger than `0x7fffffff` bytes are split into chunks.
- A negative byte count or non-null pointer check failure (`data == nullptr`
  with positive length) is an invalid-parameter failure. A closed or invalid
  standard handle returns failure for a non-empty write.
- Closed or redirected streams: if the process starts with a valid redirected
  file or pipe handle, output reaches that destination. If a standard handle
  is `NULL`/`INVALID_HANDLE_VALUE`, non-empty writes return `false` and empty
  writes still return `true`. If a downstream pipe reader closes, the write
  failure propagates as `false`; the process is not terminated by the `io`
  API.

### 1.2 Buffering, flushing, and concurrency

- The standard-stream runtime helper uses no userspace buffering. The benchmark records
  `io_stdout_unbuffered_direct_writes=1` and
  `io_stderr_unbuffered_direct_writes=1`.
- Each stream has its own runtime mutex. Calls to `write_stdout` are serialized
  with other `write_stdout` calls, and calls to `write_stderr` with other
  `write_stderr` calls, so the bytes of one call are contiguous rather than
  interleaved with another call's bytes.
- Stdout and stderr have separate mutexes and do not block each other.
- The order between calls racing from different threads is unspecified. The
  built-in `print`, `panic`, and assertion output paths are not serialized with
  `io.write_stdout`/`io.write_stderr`.

### 1.3 Platform notes and limitations

- **Windows**: implemented in `runtime/src/io_windows.cpp` using Win32
  `GetStdHandle` + `WriteFile` complete-write loops and per-stream
  `std::mutex`. Unit tests `IoTest.*` verify exact bytes (including embedded NUL
  and Unicode), empty strings, invalid handles, 1 MiB slow-reader pipe writes,
  and serialized concurrent writes to a file.
- **Linux/macOS**: no POSIX runtime backend exists in this repository yet (all
  runtime backends are Windows-only and guarded with `#error` on non-Windows
  builds). The required work is recorded in `TODO.md`. The public `io` module
  is platform-neutral; a POSIX backend must implement the same complete-write,
  error-return, empty-no-op, and per-stream serialization contract using file
  descriptors and `write(2)`/`EINTR`/`EPIPE` handling.

## 2. Process execution (`import process;`)

The existing V2 Micro-Phase 1 process subsystem remains available and
compatible. Micro-Phase 6 preserves `Command`, `Process`, `ExitStatus`,
`current_executable`, `error_message`, and the stdio/stream constants, and adds
a structured one-shot execution layer on top of the same runtime:

```nirqoba
public enum SpawnError {
    ProgramNotFound,
    PermissionDenied,
    InvalidWorkingDirectory,
    IoError(int)
}

public struct Output {
    public int exit_code;
    public string_owned stdout;
    public string_owned stderr;
}

// method on Command:
public result.Result<Output, SpawnError> function run();

// free convenience function:
public result.Result<Output, SpawnError> function run(borrow ptr Command command);
```

The runtime implementation is still `runtime/src/process_windows.cpp`
(`CreateProcessW`, explicit argv quoting, `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`,
separate stdout/stderr reader threads, wait/exit status, cleanup). No duplicate
process subsystem was added.

### 2.1 `Command.run()` behavior

- `run()` configures stdin as the null device and stdout/stderr as separate
  captured pipes, overriding any previous `set_stdio` choices on that builder.
  It keeps arguments, working directory, environment inheritance/overrides,
  and environment removals configured before the call.
- It starts the program directly with an explicit argument vector, waits for
  completion, and returns `Ok(Output)` with the actual exit code and owned
  captured text. A process that starts and exits with a non-zero code is a
  successful execution result containing that code.
- Startup failures are returned as `Err(SpawnError)`:
  - `ProgramNotFound` for Win32 codes 2 (`ERROR_FILE_NOT_FOUND`) and 3
    (`ERROR_PATH_NOT_FOUND`).
  - `PermissionDenied` for code 5 (`ERROR_ACCESS_DENIED`), including trying to
    execute a directory as a program.
  - `InvalidWorkingDirectory` for code 267 (`ERROR_DIRECTORY`).
  - `IoError(code)` for all other startup/pipe/wait failures, preserving the
    Win32 error code.
- Pipe creation failure and wait/status failures are mapped to
  `IoError(code)` as well. The spawned `Process` is closed and dropped on every
  path, including failures after spawn; `wait()` reaps the child and joins both
  reader threads before output is copied.
- Because the existing `Process` reader threads drain stdout and stderr
  concurrently, large simultaneous output on both streams does not deadlock
  the caller.
- `process.run(&command)` is equivalent to `command.run()`.
- Existing `Command.spawn()` remains unchanged and returns raw Win32 error
  codes in `Result<Process, int>` for callers that need streaming stdin,
  incremental snapshots, termination, or custom stdio.
- `run()` uses `stdin_null()` explicitly; it cannot accidentally consume an
  interactive parent stdin. `Command.spawn()` still defaults stdin to
  `stdio_inherit()` for API compatibility; callers that do not want inherited
  stdin should set `stdio_null()` as the existing contract documents.

### 2.2 Arguments, environment, and working directory

- Arguments are passed as separate arguments using the existing Windows argv
  quoting rules. Spaces, tabs, quotes, trailing backslashes, empty strings,
  Unicode, and shell metacharacters are preserved literally because no shell is
  invoked. `Command.new("cmd.exe")` explicitly opt-ins to a shell; `run` still
  passes its arguments as separate argv entries, not a pre-joined command string.
- `working_directory` is applied to the child process creation. Missing or
  invalid directories fail startup with `InvalidWorkingDirectory`; spaces and
  Unicode paths are preserved.
- Environment inheritance is the default (`inherit_environment(true)` copies
  the parent environment). `set_env` and `remove_env` modify only the child
  copy in call order; parent environment is untouched. Unicode names/values and
  empty values follow the existing Windows environment rules.

### 2.3 Output representation and ownership

- `Output.stdout` and `Output.stderr` are owned CDMM strings and are released
  when the returned value leaves scope; memory-model fixture
  `tests/memory_model/std_io_process_cleanup` verifies repeated `run()` rounds
  return `file.text_live_count()` to `0`.
- Text output preserves arbitrary byte values, including invalid UTF-8: the
  runtime captures bytes and does not transcode them. Nirqoba strings are
  NUL-terminated at their consumer boundary, so text accessors truncate at the
  first embedded NUL byte. For exact binary output including embedded NUL bytes,
  use the existing `Process.stdout_bytes()` / `Process.stderr_bytes()` APIs
  after `Command.spawn()` with piped streams (tested with bytes `FF FE 6F 6B`).
- There is no unbounded hidden capture policy: `run()` and piped `Process`
  capture all bytes the child writes until `wait()` joins its reader threads.
  Peak memory is proportional to captured output, and `Output` owns the copied
  result.
- Process and pipe handles are released deterministically by `Process`'s `Drop`
  after `run()` completes; `wait()` closes pipes and joins reader threads and
  `Drop` frees the process handle. Repeated `run()` calls reuse a builder and
  clean up each child; the memory fixture and integration tests cover repeated
  execution and failure paths.

## 3. Process-module availability discrepancy (root cause)

Altair reported `error[NRQ3028]: module 'process' not found` while the
repository checkout contains `lib/std/process.nrqba`. Investigation found:

1. The development checkout and current build include
   `lib/std/process.nrqba`; `windows_installer/build_scripts/stage_package.ps1`
   copies all of `lib/std/` recursively, including subdirectories, and the
   compiler resolves modules from `<exe_dir>/../lib/std` plus configured
   `--module-path` entries. There was no missing module registration or
   recursive-copy bug in the script.
2. The staged distribution directory `windows_installer/dist/package` and the
   packaged compiler `windows_installer/assets/nirqoba.exe` were stale from
   December 12, 2026 (package compiler reported `1.0-stable`). Its staged
   `lib/std` predated the December 17 process module: it contained only
   `collections`, `env`, `file`, `font`, `fs`, `image`, `json`, `math`,
   `math3d`, `option`, `path`, `random`, `result`, `string`, `terminal`, and
   `time`, and no `process.nrqba` (and also lacked later standard modules such
   as archive/compression/hash/glob/toml/io).
3. Reproducing with the packaged compiler running `check` on a program with
   `import process;` produced `error[NRQ3028]: module 'process' not found`;
   the development compiler resolved the same import.
4. The `payload.bin` next to the staged package had the same stale timestamp,
   and the earlier packaged-only report was accurate for that stale
   distribution even though the development tree was correct.

**Fix:** regenerate the staged package from the current build with
`windows_installer/build_scripts/stage_package.ps1` (which copies the current
compiler, runtime libraries, all `lib/std`, docs, examples, and toolchain
metadata), refresh `windows_installer/assets/nirqoba.exe` and the runtime
libraries, repack `payload.bin` with `pack_payload.py`, and rebuild the custom
UI installer with `windows_installer/build_scripts/build_installer_ui.bat`
(`NirqobaSetup.exe`, also copied to `NirqobaSetup_x86_64.exe`). The rebuilt
payload (125 files) was verified to embed the current compiler, runtime
libraries, `process.nrqba`, and `io.nrqba` byte-for-byte, and the packaged
compiler was verified from an unrelated working directory to report
`1.014-beta` and compile/run a program importing `process` and `io`. There was
no need to duplicate the process module. Inno Setup (`ISCC.exe`) was not
installed in this environment, so the separate Inno Setup script
(`build_installer.bat` / `nirqoba-setup.exe`) was not rebuilt or validated;
`TODO.md` records that remaining installer-build requirement.

## 4. Altair integration contract (future Altair task; not done here)

Altair is not modified by this phase. A separate Altair task can integrate
these foundations without spreading OS-specific details across Altair:

### 4.1 `src/platform/console.nrqba`

- Public functions remain `write_stdout` and `write_stderr` with their existing
  Altair signatures.
- Replace the internal Win32 FFI implementation with `import io;` and call
  `io.write_stdout(text)` / `io.write_stderr(text)`.
- If the existing Altair functions return `bool`, return the `io` result
  directly. If they return `void`, call the `io` function and ignore the
  boolean to preserve signatures; diagnostics for write failures, if needed,
  should be added inside the platform module without changing public callers.
- No other Altair module needs to change for the standard-stream migration.

### 4.2 `src/platform/process.nrqba`

- Keep OS-specific policy isolated behind `src/platform/process.nrqba`.
- For one-shot tool invocations (compilers, linkers, test executables) use
  `process.Command.new(program)`, `arg(...)`/`args(...)`,
  `working_directory(...)`, `set_env`/`remove_env`, and `command.run()` (or
  `process.run(&command)`). Read `Output.exit_code`, `Output.stdout`,
  `Output.stderr`; map `SpawnError.ProgramNotFound`, `PermissionDenied`, and
  `InvalidWorkingDirectory` to Altair diagnostics, and include `IoError(code)`
  as a structured platform error.
- For streaming stdin, long-running children, incremental output, or explicit
  termination, use `Command.spawn()` with `Process` and the existing
  `write_stdin`/`close_stdin`/`wait`/`terminate`/`stdout_bytes` APIs.
- Do not construct shell command strings or invoke `cmd.exe`/`sh` for ordinary
  tool execution; pass arguments separately. Do not add temporary mock process
  execution to production paths.
- Preserve Altair-facing function signatures where practical; the Nirqoba
  process API is the only process surface Altair modules should depend on.

## 5. Tests, benchmark, and validation summary

- Unit tests: `tests/unit/io_test.cpp` (`IoTest.*`) cover exact stdout/stderr
  bytes including embedded NUL and Unicode, empty/invalid streams, a 1 MiB
  slow-reader pipe partial-write loop, and serialized concurrent writes.
- Integration fixtures:
  - `tests/integration/positive/std_io_api` — exact raw stdout/stderr bytes,
    empty strings, multiline, trailing newline/no newline, Unicode, and stream
    separation.
  - `tests/integration/positive/std_io_redirect` — independent Python
    `verify_redirect.py` verifies file redirection of stdout/stderr, exact
    large simultaneous source bytes, closed-handle behavior, and concurrent
    call serialization from `task_scope`/`launch_io`.
  - `tests/integration/positive/std_process_run` — successful execution,
    missing program, permission denied (directory as executable), invalid
    working directory, nonzero exit code, exact argument boundaries including
    spaces/quotes/empty/Unicode/metacharacters, environment inheritance and
    overrides/removal, Unicode working directory, large simultaneous output,
    stdin EOF behavior, invalid UTF-8 preservation, raw byte capture, repeated
    execution, and cleanup.
  - Existing `tests/integration/positive/std_process_api` remains unchanged and
    passes, preserving the original `Command`/`Process` contract.
- Memory-model fixture:
  `tests/memory_model/std_io_process_cleanup` checks repeated empty `io` writes
  and repeated self-child `process.run()` rounds release captured owned strings
  (`file.text_live_count() == 0`).
- Benchmark: `benchmarks/io_process/` measures redirected stdout/stderr small,
  large, and repeated writes, process startup/exit propagation, small capture
  overhead, and large simultaneous stdout/stderr capture; results are recorded
  in `benchmarks/io_process/results.json` (see its README for workload details).
- Windows build and all tests were run on this machine. Linux and macOS builds
  and tests were **not** run because the repository has no POSIX runtime
  backend; this is recorded as missing implementation/validation in `TODO.md`.
