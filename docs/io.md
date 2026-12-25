# Standard I/O and Process Execution Foundations

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This document covers explicit standard-stream output (`import io;`), the process
execution API (`import process;`), the portable process I/O and child-process
control additions from V2 Micro-Phase 18 (`1.075-beta`), backend status, and the
Altair integration contract. The process surface was introduced in Micro-Phase 1
and extended with one-shot execution in Micro-Phase 6 (`1.014-beta`).

## 1. Explicit standard-stream output (`import io;`)

```nirqoba
module io;

public bool function write_stdout(string text);
public bool function write_stderr(string text);
```

`lib/std/io.nrqba` calls runtime declarations `nrq_io_write_stdout` and
`nrq_io_write_stderr` from `runtime/include/nirqoba/runtime/io.h`. The Windows
implementation is `runtime/src/io_windows.cpp`; the POSIX implementation is
`runtime/src/io_linux.cpp`.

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
- The runtime keeps no user-space buffer for standard-stream writes, so there
  is no explicit flush API; a successful return means all bytes have been
  handed to the operating system (the OS, console, or filesystem may retain its
  own buffering, as with any write).
- Partial writes are completed by a loop. On Windows, a successful call with
  zero bytes of progress is treated as `ERROR_WRITE_FAULT` instead of looping
  forever; lengths larger than `0x7fffffff` bytes are split into chunks.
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

- Standard-stream writes issue direct OS writes. The benchmark records
  `io_stdout_unbuffered_direct_writes=1` and
  `io_stderr_unbuffered_direct_writes=1`.
- Each stream has its own runtime lock. Calls to `write_stdout` are serialized
  with other `write_stdout` calls, and calls to `write_stderr` with other
  `write_stderr` calls, so the bytes of one call are contiguous rather than
  interleaved with another call's bytes.
- Stdout and stderr have separate locks and do not block each other.
- The built-in `print`/`nrq_print_*` helpers, the input prompt, and the raw
  stdout writer share the stdout lock: a print's payload and trailing newline
  are written as one unit and cannot interleave with another print or
  `io.write_stdout`. The Windows stdout handle is resolved on every call, so
  redirecting stdout with `SetStdHandle` takes effect immediately; all print
  paths use the same chunked complete-write loop as `write_stdout`.
- The order between calls racing from different threads is unspecified.

### 1.3 Platform notes and limitations

- **Windows**: implemented in `runtime/src/io_windows.cpp` using Win32
  `GetStdHandle` + `WriteFile` complete-write loops and per-stream mutexes.
  Unit tests `IoTest.*` verify exact bytes (including embedded NUL and
  Unicode), empty strings, invalid handles, 1 MiB slow-reader pipe writes, and
  serialized concurrent writes to a file.
- **Linux**: `runtime/src/io_linux.cpp` implements the same public module
  contract with `write(2)`, `EINTR`/partial-write handling, and per-stream
  mutexes. Linux validation for this phase was not run as part of the
  Micro-Phase 18 Windows validation; see `TODO.md` for the platform validation
  record.
- **macOS**: no Darwin backend exists in this repository.

## 2. Process execution (`import process;`)

`Command`, `Process`, `ExitStatus`, `StreamChunk`, `current_executable`,
`error_message`, and the stdio/stream constants are all backed by one runtime
process implementation; no second process abstraction was added. The public
API is:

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

public class StreamChunk {
    public list.List<uint8> bytes;
    public bool eof;
    public int function length();
    public uint8 function byte_at(int index);
}

// methods on Command:
public result.Result<Output, SpawnError> function run();
public result.Result<bool, int> function set_output_file(int stream, string path);
public result.Result<bool, int> function redirect_stdout(string path);
public result.Result<bool, int> function redirect_stderr(string path);

// methods on Process:
public result.Result<StreamChunk, int> function read_stream_bytes(
    int stream, int max_bytes, bool nonblocking);
public result.Result<StreamChunk, int> function read_stdout_bytes(
    int max_bytes, bool nonblocking);
public result.Result<StreamChunk, int> function read_stderr_bytes(
    int max_bytes, bool nonblocking);

// free convenience functions:
public result.Result<Output, SpawnError> function run(borrow ptr Command command);
public int function stdio_stream(); // value 3
```

### 2.1 Standard-stream modes

`Command.set_stdio(stream, mode)` configures each of the three streams
independently. `stream` is `stream_stdin()` (0), `stream_stdout()` (1), or
`stream_stderr()` (2).

| Mode function | Value | Valid streams | Runtime behavior |
|---|---:|---|---|
| `stdio_inherit()` | 0 | stdin, stdout, stderr | Inherit the parent's stream (default). If the parent has no usable stream, the null device is used. |
| `stdio_pipe()` | 1 | stdin, stdout, stderr | Create a pipe controlled by `Process`. On output streams, a reader thread drains the pipe into an in-memory buffer exposed by `stdout_text`/`stdout_bytes` (and the stderr equivalents). On stdin, feed with `write_stdin` and end with `close_stdin`. |
| `stdio_null()` | 2 | stdin, stdout, stderr | Redirect to the null device (`NUL` on Windows). |
| `stdio_stream()` | 3 | stdout, stderr only | Spooled pipe: a reader thread drains the pipe into bounded-memory storage, spilling unread bytes to a temporary file. Read incrementally with `read_stream_bytes`. Rejected on stdin with `Err(87)`. |
| output file | 4 | stdout, stderr only | Set only through `set_output_file`/`redirect_stdout`/`redirect_stderr`. The child writes directly to the file; no bytes pass through the parent. `set_stdio` rejects mode 4 directly. |

`Command.set_output_file(stream, path)`:

- `stream` must be stdout or stderr and `path` must be non-empty; otherwise it
  returns `Err(87)` (`ERROR_INVALID_PARAMETER` on Windows). Calling it for
  stdin is rejected.
- The output file is created or truncated when `spawn()` opens it, before the
  child is created.
- A relative path resolves against the parent process's current directory,
  not against the configured child working directory.
- If the file cannot be opened, `spawn()` fails and returns the native error
  code; no process is launched.
- Calling `set_stdio` for a stream clears any output-file redirection previously
  set for that stream. Calling `set_output_file` again for the same stream
  replaces the path. The builder retains the configuration across multiple
  `spawn()` calls; each spawn reopens/truncates the file.
- `redirect_stdout(path)` and `redirect_stderr(path)` are equivalents for
  `set_output_file(stream_stdout(), path)` and
  `set_output_file(stream_stderr(), path)`.
- `run()` overrides stdin to null and both output streams to mode-1 pipes,
  which also clears any configured file redirects before spawning.

### 2.2 Streaming output and bounded memory

Mode 3 exists so a parent can consume large or long-running child output with
bounded memory instead of accumulating the whole stream in RAM.

- The runtime reader thread drains stdout/stderr concurrently, so a child that
  fills stdout and stderr at the same time cannot deadlock the parent.
- Unread bytes that do not fit the bounded in-memory window spill to a
  temporary file owned by the process handle. Bytes are reclaimed from the
  spool as they are consumed; the spool and temporary file are released on
  `close()`/`Drop`.
- `Process.read_stream_bytes(stream, max_bytes, nonblocking)` reads from a
  stdout/stderr stream opened in mode 3:
  - `max_bytes` must be greater than zero.
  - `nonblocking == false` waits until at least one byte is available or the
    stream reaches end of file. `nonblocking == true` returns immediately with
    an empty chunk when nothing is pending.
  - Returns `Ok(StreamChunk)` where `chunk.bytes` contains up to `max_bytes`
    bytes verbatim (binary-safe, including embedded NUL). `chunk.eof` is true
    once the reader reached end of file and every buffered byte has been
    returned. At end of file with no remaining bytes, `bytes` is empty and
    `eof` is true.
  - `chunk.length()` returns the byte count; `chunk.byte_at(index)` returns the
    byte, or `0` when out of bounds.
  - Returns `Err(6)` (`ERROR_INVALID_HANDLE`) if the stream was not opened in
    mode 3, and `Err(87)` for an invalid stream selector, size, or output
    pointer.
- `read_stdout_bytes` and `read_stderr_bytes` are conveniences for
  `read_stream_bytes` on the corresponding stream.
- Mode 1 output capture remains available and unchanged; it keeps captured
  bytes in memory until the process releases them. Mode 4 avoids passing bytes
  through the parent at all and is the lowest-memory option when a consumer can
  read a file after the child exits.
- `Process.stdout_text`/`stderr_text` and `stdout_bytes`/`stderr_bytes` remain
  mode-1 snapshot APIs; they are not used to drain a mode-3 stream.

### 2.3 stdin, EOF, broken pipes, and cancellation

- Piped stdin is written with `write_stdin(data)` / `write_stdin_text(text)` and
  ended with `close_stdin()` so a child reading to EOF can finish. Calls on a
  non-piped stdin return `Err(6)`; `close_stdin()` is an idempotent no-op when
  stdin is not piped or already closed.
- A write to a pipe whose child has already closed its read end fails with
  `Err(109)` (broken pipe). On Windows, native `ERROR_NO_DATA` and
  `ERROR_PIPE_NOT_CONNECTED` are normalized to `ERROR_BROKEN_PIPE` (109) so the
  result matches the Linux/POSIX error value.
- `write_stdin` blocks if the child does not read and the pipe buffer fills.
  Stdio locks are separated from the status/close path, so from another thread
  `terminate()`, `wait()`, or `exit_status()` can reap the child and close its
  stdin pipe to unblock the writer.
- Process execution is synchronous OS work and is not integrated with the
  async task scheduler or cancellation tokens. There is no process-level
  cancel token: a blocking `wait()` or `read_stream_bytes()` is not interrupted
  by task cancellation. Use `spawn()` plus `is_running()`/`exit_status()` for
  polling, and `terminate()`/`wait()` from another execution context when a
  running child must be stopped. Cancellation remains an explicit future
  integration decision.

### 2.4 Arguments, environment, working directory, and launch model

- Executables launch directly with an explicit argv (Windows:
  `CreateProcessW` with argv quoting; no shell is invoked). Arguments with
  spaces, tabs, quotes, trailing backslashes, empty strings, Unicode, and shell
  metacharacters are preserved literally. `Command.new("cmd.exe")` or another
  shell is an explicit caller choice, and arguments are still passed as
  separate argv entries, never as a pre-joined shell command string.
- On Windows only the three configured stdio handles are inherited, through an
  explicit handle list (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`), so unrelated
  inheritable handles do not leak into the child.
- `working_directory` configures the child's current directory. An empty string
  clears it so the child inherits the parent's directory. Missing or invalid
  directories fail at spawn; on Windows `run()` classifies the failure as
  `SpawnError.InvalidWorkingDirectory`.
- `inherit_environment(true)` is the default and copies the parent environment;
  `false` starts from an empty environment. `set_env`/`remove_env` modify only
  the child copy in call order and never mutate the parent process environment.

### 2.5 Lifecycle, ownership, and cleanup

- `Command` owns one runtime builder handle; `Drop` frees it. A builder can be
  spawned repeatedly.
- `Process` owns the OS process handle, pipe handles, reader threads, spool
  files, and captured-output buffers. `Drop` calls `nrq_process_close`
  (terminating and reaping a still-running child) and then frees the handle.
  After `close()`, status and captured output remain readable until the value
  is dropped.
- `wait()` blocks until exit, reaps the child, closes pipes, and joins reader
  threads; repeated calls are safe and return the stored result. `is_running()`
  is a non-blocking liveness probe. `exit_status()` is non-blocking and returns
  `Err(259)` while running, `Ok(ExitStatus)` after exit, including the success
  and abnormal flags. A child that legitimately exits with code 259 is reported
  as `Ok` because the runtime waits on the process object rather than probing
  `GetExitCodeProcess` for `STILL_ACTIVE`.
- `terminate()` requests forceful termination with exit code 1, returning
  `Ok(true)` when sent and `Ok(false)` when the child had already ended; it does
  not reap. A terminated child reports code 1 with `success=false` and
  `abnormal=false`.
- Partial-initialization and launch-failure paths release any already-created
  handles, pipes, threads, spool files, and output files before returning an
  error. If opening an output file fails during spawn, nothing is launched.
- Repeated spawn/stream/file/lifecycle rounds are covered by the memory-model
  fixtures and unit cleanup tests; owned strings and arrays return to zero live
  counts.

### 2.6 `Command.run()` and structured errors

- `run()` configures stdin as the null device and stdout/stderr as separate
  mode-1 captured pipes, overriding any previous `set_stdio` choices or
  output-file redirects on the builder. It keeps arguments, working directory,
  environment inheritance/overrides, and environment removals.
- It starts the program directly, waits for completion, and returns
  `Ok(Output)` with the actual exit code and owned captured text. A process
  that starts and exits with a non-zero code is a successful execution result
  containing that code. Non-zero exit is not a spawn failure.
- Startup failures are returned as `Err(SpawnError)`:
  - `ProgramNotFound` for Win32 codes 2 (`ERROR_FILE_NOT_FOUND`) and 3
    (`ERROR_PATH_NOT_FOUND`).
  - `PermissionDenied` for code 5 (`ERROR_ACCESS_DENIED`), including trying to
    execute a directory as a program.
  - `InvalidWorkingDirectory` for code 267 (`ERROR_DIRECTORY`).
  - `IoError(code)` for all other startup/pipe/wait failures, preserving the
    native error code.
- `Output.stdout` and `Output.stderr` are owned CDMM strings and are released
  when the returned value leaves scope. Captured bytes are not transcoded;
  invalid UTF-8 is preserved, but text consumers stop at the first embedded NUL.
  Use mode-3 `read_stream_bytes` or mode-1 `stdout_bytes()`/`stderr_bytes()`
  when exact binary output including NUL is required.
- `run()` uses the concurrent pipe-draining `Process` implementation, so large
  simultaneous stdout/stderr output does not deadlock. It still accumulates
  full captures in memory; use mode 3 or mode 4 when output size is unbounded.
- `process.run(&command)` is equivalent to `command.run()`.
- `Command.spawn()` returns raw native error codes in `Result<Process, int>`
  (for example Windows 2, 3, 5, 87, 109, 193, 267); output-file open failures
  from `spawn()` are returned as those native codes rather than a new
  `SpawnError` variant, preserving exhaustive matches on `SpawnError`.

### 2.7 Platform status and backend architecture

The public module and runtime ABI are shared; platform behavior lives behind
`runtime/src/process_windows.cpp` and `runtime/src/process_linux.cpp`:

- **Shared ABI:** `runtime/include/nirqoba/runtime/process.h` declares the
  command builder, stdio modes 0-4, `set_output_file`, `read_stream`, stdin
  writes, status/wait/terminate, output snapshots, and cleanup. Mode 3/4
  semantics and error codes are defined by this header for every backend.
- **Windows:** complete and validated in this phase on Windows x64. The backend
  implements mode-3 spooling with a temporary file, explicit overlapped pipe
  I/O for incremental reads, output-file redirection (create/truncate at spawn,
  inherited handle list), separate stdin/status locking, continuation-safe
  cleanup, and broken-pipe normalization to 109.
- **Linux:** `runtime/src/process_linux.cpp` mirrors the mode-3 spool
  (`mkstemp` + immediate unlink + `FD_CLOEXEC`, `pread`/`pwrite`/`ftruncate`),
  output-file redirection (`open(O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC, 0666)`),
  separate stdin locking, and POSIX spawn/pipe/reader-thread behavior. It was
  not built or validated as part of this Windows-only phase; Linux validation
  belongs to the separate Linux/networking workstream. Do not treat the POSIX
  source as validated until that suite passes.
- **macOS:** no backend exists and no macOS support is claimed.

## 3. Process-module availability discrepancy (historical root cause)

Altair previously reported `error[NRQ3028]: module 'process' not found` while
the repository contained `lib/std/process.nrqba`. The development checkout and
staged package script (`windows_installer/build_scripts/stage_package.ps1`,
which copies all of `lib/std/` recursively) were correct; the packaged
distribution directory and `windows_installer/assets/nirqoba.exe` were stale
from before the process module existed. Regenerating the staged package,
payload, and custom UI installer fixed the packaged compiler. No duplicate
process module was needed. The Inno Setup executable was not rebuilt because
`ISCC.exe` was unavailable; `TODO.md` tracks that packaging gap.

## 4. Altair integration contract and orchestration fixture

Altair itself was not modified in this phase. The Nirqoba process API is the
only process surface Altair modules should depend on; OS policy stays behind
`src/platform/process.nrqba`.

### 4.1 `src/platform/console.nrqba`

- Keep public `write_stdout` and `write_stderr` signatures.
- Implement them with `import io;` and call `io.write_stdout(text)` /
  `io.write_stderr(text)`, mapping the boolean result to the existing return
  type. No other Altair module needs to change for standard-stream migration.

### 4.2 `src/platform/process.nrqba`

- For one-shot compiler/linker/test invocations use
  `process.Command.new(program)`, `arg`/`args`, `working_directory`,
  `set_env`/`remove_env`, and `command.run()`. Read `Output.exit_code`,
  `Output.stdout`, and `Output.stderr`; map `SpawnError.ProgramNotFound`,
  `PermissionDenied`, and `InvalidWorkingDirectory` to Altair diagnostics, and
  include `IoError(code)` as a structured platform error.
- For long-running tools, streaming diagnostics, incremental output, large
  output with bounded memory, explicit stdout/stderr files, stdin protocols, or
  explicit termination, use `Command.spawn()` with `Process`,
  `set_output_file`/`redirect_stdout`/`redirect_stderr`, `stdio_stream()` +
  `read_stream_bytes`, `write_stdin`/`close_stdin`, `wait`, and `terminate`.
- Do not construct shell command strings or invoke `cmd.exe`/`sh` for ordinary
  tool execution; pass arguments separately. Do not add temporary mock process
  execution to production paths.
- Preserve Altair-facing signatures where practical.

### 4.3 Nirqoba-only orchestration fixture

`tests/integration/positive/std_process_altair_orchestration/` is a
Nirqoba-only process orchestration fixture modelled on external compiler and
build-tool use, without modifying the Altair repository:

- Self-dispatches a child executable in `compiler`, `compiler-warn`,
  `compiler-fail`, and `stalled` modes.
- Invokes an external compiler-style child with explicit argv
  (`compiler`, `main.nrqba`, `artifact.txt`), a `working_directory(build)`,
  environment override `NIRQOBA_PROCESS_PROFILE=release`, and separate
  stdout/stderr compiler pipes.
- Verifies the artifact file is created with expected content in the build
  directory, warning-only compile returns exit code 0, and a failed compile
  returns exit code 2 with stderr diagnostics through `run()`.
- Verifies a missing compiler executable maps to
  `SpawnError.ProgramNotFound`, streams stderr diagnostics incrementally with
  `stdio_stream()` + `read_stream_bytes`, terminates a stalled compiler child,
  and removes the temporary build directory with `fs.exists(root) == false`.

## 5. Tests, benchmarks, and validation summary

### 5.1 Unit, integration, and memory-model coverage

- Unit tests: `tests/unit/process_test.cpp` covers mode 3/4 stream behavior,
  already-exited status, partial-init cleanup, terminate, non-blocking reads,
  EOF, broken-pipe normalization, output-file redirection and validation,
  `set_stdio` clearing redirects, and blocked stdin writers terminated from
  another thread. `tests/unit/io_test.cpp` covers the `io` standard-stream
  contract.
- Integration fixtures:
  - `tests/integration/positive/std_process_run` – one-shot `run()` behavior,
    missing program, permission denied, invalid working directory, nonzero exit,
    argument/environment/working-directory boundaries, large simultaneous
    output, stdin EOF, binary capture, repeated runs, cleanup.
  - `tests/integration/positive/std_process_api` – original `Command`/`Process`
    contract unchanged.
  - `tests/integration/positive/std_process_io` – mode 3 incremental reads with
    simultaneous large stdout/stderr (100 lines × 1024 bytes per stream),
    binary bytes `FF FE` including NUL-free payloads, mixed stream modes
    (inherit/pipe/null/stream/file), non-blocking empty read, delayed output,
    stdout/stderr file redirects, missing-directory spawn failure, validation
    errors (`87`), `set_stdio` clearing a file redirect, `run()` overriding
    redirects, and temp cleanup.
  - `tests/integration/positive/std_process_altair_orchestration` – Altair-style
    compiler orchestration described in section 4.3.
  - `tests/integration/negative/std_process_errors` – negative contract checks:
    empty executable name (`87`), invalid output-file/mode arguments (`87`),
    missing executable (`ProgramNotFound`), invalid working directory
    (`InvalidWorkingDirectory`), output-file launch failure without launching,
    non-piped stdin write (`6`), reading a non-mode-3 stream (`6`), and invalid
    mode-3 read arguments (`87`).
- Memory-model fixture:
  `tests/memory_model/std_process_stream_cleanup` runs 4 mode-3 stream rounds,
  4 output-file redirect rounds with size checks, 3 terminate rounds, and 3
  drop rounds; it checks owned-string and byte-array live counts return to
  `0`, `0`.
- Existing `tests/memory_model/std_io_process_cleanup` continues to check
  repeated `io` writes and `process.run()` cleanup.

### 5.2 Benchmark

`benchmarks/io_process/` measures standard-stream writes, process startup,
one-shot capture, and the new memory modes. Each memory mode runs 6 repeats of
a child producing 2 MiB per stream (12,582,912 bytes per stream total), and the
Python runner records the benchmark process's peak working set on Windows:

- `capture-memory`: repeated `Command.run()` captures (all output held in
  memory per run).
- `stream-memory`: repeated mode-3 `stdio_stream()` reads drained with
  `read_stream_bytes`.
- `file-memory`: repeated `redirect_stdout`/`redirect_stderr` to files with no
  parent-side output buffering.

Recorded `1.075-beta` snapshot in `benchmarks/io_process/results.json`
(Windows, single machine run):

| Metric | Value |
|---|---:|
| `process_startup_ms` (40 runs) | 1515 |
| `process_capture_small_ms` (40 runs) | 1476 |
| `process_capture_large_ms` (10 runs) | 429 |
| `process_capture_memory_ms` (6 runs) | 322 |
| `process_capture_memory_peak_working_set_bytes` | 22,618,112 |
| `process_stream_memory_ms` (6 runs) | 382 |
| `process_stream_memory_peak_working_set_bytes` | 11,997,184 |
| `process_file_memory_ms` (6 runs) | 275 |
| `process_file_memory_peak_working_set_bytes` | 11,866,112 |

All correctness flags and byte-count checks passed. The peak working-set
difference (~22.6 MiB for in-memory capture versus ~12.0 MiB for streamed and
~11.9 MiB for file redirect) demonstrates the bounded-memory claim for mode 3
and the no-parent-buffer path for mode 4. Numbers are machine-dependent;
re-run `python benchmarks/io_process/run_benchmark.py` and see its README for
workload details. Linux/macOS peak working-set metrics are not recorded by the
current runner.

### 5.3 Limitations

- Process execution is synchronous and not integrated with async task
  cancellation; see section 2.3.
- Mode 3 spools unread bytes to a temporary file in the system temporary
  directory. Disk space (not RAM) bounds outstanding unread output, and a
  failure to create/write the spool is surfaced as an I/O error. A reader must
  drain or close the stream for the temporary file to be released.
- Mode 1 (`stdio_pipe`) and `run()` captures remain unbounded in memory by
  design; use mode 3 or mode 4 for unbounded output.
- `write_stdin` can block on a full pipe; terminate/close from another thread
  is required to unblock a child that never reads.
- On Windows, `terminate()` is forceful (`TerminateProcess`) and does not run
  child destructors or flush child buffers. Exit code 1 from termination is
  indistinguishable from a voluntary exit with code 1.
- If a grandchild inherits a captured pipe handle and keeps it open after the
  direct child exits, `wait()` cannot finish joining the reader thread until
  that handle closes. Children that break away should not inherit capture pipes.
- Stdio pipes are anonymous pipes, not consoles; a child that requires console
  APIs needs inherited stdio or a console allocation.
- `OutputStream`/`run()` text fields still truncate at embedded NUL; exact
  binary output is available through mode 3 chunks or mode 1 byte snapshots.
- Only Windows x64 was built and validated for this phase. Linux process/io
  backends exist in source but were not validated here; macOS is unimplemented.


## 6. `1.143-beta` output ordering and frame batching contract

The `1.143-beta` audit verified the standard-stream path against the terminal
helpers and added regression coverage:

- `Terminal.write_ansi`, `clear_screen`, `move_cursor`, `set_fg_rgb`,
  `set_bg_rgb`, `reset_style`, `hide_cursor` and `show_cursor` now build their
  sequences and emit them through `io.write_stdout` instead of CRT
  `printf`/`fflush`. Mixing these helpers with `io.write_stdout` and `print`
  preserves call order on one thread; the old CRT-buffer reordering defect is
  removed.
- `Terminal.flush()` remains in the public API as a compatibility no-op. There
  is no user-space buffer to flush; a successful `write_stdout` has already
  handed every byte to the OS, which may retain its own console/filesystem
  buffering.
- `std_terminal_output_ordering` verifies exact bytes and ordering for
  `set_fg_rgb` -> `io.write_stdout("A")` -> `move_cursor` -> `reset_style` ->
  `io.write_stdout("B")` -> `write_ansi("C")` -> `print("D")` ->
  `clear_screen` -> direct writes. All output paths use the same per-stream
  mutex and complete-write loop.
- For frame output, compose the full frame (text and SGR/ANSI bytes) into one
  string and issue one `io.write_stdout(frame)` call, or one `WriteConsoleW`
  call through FFI. One call keeps the frame contiguous under the stream lock.
  NirqoTUI owns SGR serialization, color-depth fallback, alternate-screen
  handling, synchronized output and frame batching.
- Exact UTF-8 bytes, large buffers, partial-write completion, invalid-handle
  failure and embedded NUL behavior remain covered by `IoTest` (**7/7** unit
  tests passed on Windows x64 in this milestone) and the `std_io_*` fixtures.
  No complete ANSI/style serializer was added to `std/terminal`.
