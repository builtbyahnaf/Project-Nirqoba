# Nirqoba System Programming Guide (Windows)

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This guide documents the system-programming foundation added in Nirqoba V2
Micro-Phase 1 (`1.003-beta`) and extended in Micro-Phase 6 (`1.014-beta`):
process execution, environment variables, filesystem operations, lexical path
manipulation, wildcard globbing, and explicit standard-stream output.

The layers are:

| Layer | Public module | Runtime implementation |
|---|---|---|
| Standard streams | `lib/std/io.nrqba` | `runtime/src/io_windows.cpp` |
| Process execution | `lib/std/process.nrqba` | `runtime/src/process_windows.cpp` |
| Environment variables | `lib/std/env.nrqba` | `runtime/src/env_windows.cpp` |
| Filesystem and streaming handles | `lib/std/fs.nrqba` | `runtime/src/fs.cpp`, legacy `runtime/src/file_windows.cpp` |
| Paths and globbing | `lib/std/path.nrqba`, `lib/std/glob.nrqba` | pure Nirqoba path code, `runtime/src/glob_windows.cpp` |

Paths, environment names/values, captured output, and process arguments cross
the public boundary as UTF-8. The Windows runtime converts them to UTF-16 for
Win32 APIs. All Win32 error codes are returned unchanged as `int` values; use
the module's `error_message` helper for readable text. The process entry wrapper
parses the native UTF-16 command line, so `env.args()` preserves non-ASCII
arguments instead of losing them through the CRT narrow `argv` conversion.

The guide documents the Windows backend contract (validated on Windows x64 in
Micro-Phase 18, `1.075-beta`). Linux POSIX backend sources exist in
`runtime/src/*_linux.cpp` but are not validated by the Windows-only releases
recorded here. Cross-platform implementation contracts are listed at the end.

## 1. Process execution (`import process;`)

### 1.1 Model and guarantees

- `process.Command` is a builder. It stores the executable, arguments, working
  directory, environment operations, and stdio modes. It does not launch
  anything until `spawn()` is called, and one builder can spawn more than once.
- Executables launch directly through `CreateProcessW`. **No shell runs by
  default.** Passing `cmd.exe` or another shell as `program` is an explicit
  choice by the caller. Arguments are joined with Windows argv quoting rules
  (spaces, tabs, quotes, trailing backslashes, empty arguments, Unicode), so
  shell metacharacters such as `&`, `|`, `<`, `>`, `%`, and `;` reach the child
  literally when the child is not a shell.
- Only the three configured stdio handles are inherited. The runtime uses an
  explicit handle list (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`), so unrelated
  inheritable handles in the parent do not leak into the child.
- `stdio_pipe()` on stdout and stderr starts dedicated runtime reader threads.
  Each stream has its own buffer, so reading both streams concurrently or
  writing more than a pipe buffer's worth of output does not deadlock the
  parent. `stdout_text()` / `stderr_text()` may be called while the child runs
  to snapshot the bytes read so far; `wait()` joins the readers and makes the
  full captured output final.
- `stdio_stream()` on stdout and stderr is the bounded-memory pipe mode: the
  reader thread continues draining the pipe concurrently, but unread bytes
  spill to a runtime-owned temporary file instead of growing memory without
  bound. Consume them incrementally with `read_stream_bytes` (or the stdout /
  stderr convenience methods); bytes are binary-safe and reclaimed from the
  spool as they are read. `stdio_stream()` is rejected on stdin.
- `set_output_file(stream, path)` (or `redirect_stdout` / `redirect_stderr`)
  sends a child output stream directly to a file created or truncated at
  `spawn()`. No bytes pass through the parent. A relative path resolves against
  the parent's current directory; a failed open is returned by `spawn()` as a
  native error code. `set_stdio` on a stream clears any file redirect for that
  stream; `run()`'s stdio override also clears redirects.
- `stdio_pipe()` on stdin opens a writable parent pipe. Feed it with
  `write_stdin` / `write_stdin_text` and call `close_stdin()` so a child reading
  to EOF can exit. Writing more than the child consumes can block until the
  child reads or the pipe is closed/terminated. Writing after the child closed
  its read end fails with `Err(109)` (broken pipe; Windows normalizes
  `ERROR_NO_DATA` and `ERROR_PIPE_NOT_CONNECTED` to `ERROR_BROKEN_PIPE`).
- Process calls are synchronous OS operations and are not connected to the
  async task scheduler or cancellation tokens; there is no process-level
  cancel token. From another thread, `terminate()`, `wait()`, or
  `exit_status()` can reap a child and close its stdin pipe to unblock a stuck
  `write_stdin`.
- There is no unsafe pseudo-asynchronous API in this phase. Execution is
  synchronous at the Nirqoba level: `spawn()` returns immediately, and callers
  use non-blocking `is_running()` / `exit_status()` plus `wait()` when ready.
  True concurrency would require a language-level task/process integration and
  is future work.
- A child that exits normally has a code with the high bit clear. `abnormal` is
  true when the 32-bit exit code has bit 31 set (for example `0xC0000005` for an
  access violation). `success` is true only for code `0`.

### 1.2 `process.ExitStatus`

```nirqoba
public struct ExitStatus {
    public int64 code;      // OS exit code widened to 64 bits (low 32 bits carry the Win32 code)
    public bool success;    // code == 0
    public bool abnormal;   // (code & 0x80000000) != 0
}
```

### 1.3 Stdio and stream constants

Signatures: `int function stdio_inherit()`, `stdio_pipe()`, `stdio_null()`,
`stdio_stream()`; `int function stream_stdin()`, `stream_stdout()`,
`stream_stderr()`.

| Function | Value | Meaning |
|---|---:|---|
| `stdio_inherit()` | 0 | Inherit the parent's stream (default for all three streams). If the parent has no usable stream, NUL is used. |
| `stdio_pipe()` | 1 | Create a pipe captured/controlled by `Process` (in-memory capture for output streams; writable stdin pipe for stdin). |
| `stdio_null()` | 2 | Redirect to the Windows `NUL` device. |
| `stdio_stream()` | 3 | Output streams only: spooled pipe read incrementally with `read_stream_bytes`; unread bytes spill to a temporary file for bounded memory. Rejected on stdin. |
| output file | 4 | Output streams only: created via `set_output_file` / `redirect_stdout` / `redirect_stderr`; not accepted directly by `set_stdio`. |
| `stream_stdin()` | 0 | Selector for stdin. |
| `stream_stdout()` | 1 | Selector for stdout. |
| `stream_stderr()` | 2 | Selector for stderr. |

### 1.4 `process.Command`

Ownership: `Command` owns one runtime builder handle. `Drop` frees it. You can
spawn multiple processes from one builder.

```nirqoba
public class Command {
    public static function new(string program) -> result.Result<Command, int>;
    public result.Result<bool, int> function arg(string argument);
    public result.Result<bool, int> function args(borrow ptr list.List<string_owned> values);
    public result.Result<bool, int> function working_directory(string directory);
    public void function inherit_environment(bool inherit);
    public result.Result<bool, int> function set_env(string name, string value);
    public result.Result<bool, int> function remove_env(string name);
    public result.Result<bool, int> function set_stdio(int stream, int mode);
    public result.Result<bool, int> function set_output_file(int stream, string path);
    public result.Result<bool, int> function redirect_stdout(string path);
    public result.Result<bool, int> function redirect_stderr(string path);
    public result.Result<Process, int> function spawn();
    public result.Result<Output, SpawnError> function run();
}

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
```

- **`new(program)`**: `program` may be an absolute path, a relative path with a
  separator, or a bare executable name resolved by Windows' standard search
  order (application directory, current directory, System32, Windows, `PATH`).
  Empty or invalid input returns `Err(87)`. Allocation failure returns `Err(8)`.
- **`arg(argument)`**: Appends one argument. Empty strings, spaces, tabs,
  embedded quotes, trailing spaces, and Unicode are preserved. Returns `Err(87)`
  for a null internal argument and `Err(8)` on allocation failure.
- **`args(values)`**: Appends every owned string in list order; borrowed, so the
  caller keeps ownership. Stops at the first failure and returns its error.
- **`working_directory(directory)`**: Sets the child's current directory. An
  empty string clears the setting so the child inherits the parent's current
  directory. Accepts `/` and `\` and Unicode; runtime error occurs at `spawn()`
  if the directory is missing or invalid.
- **`inherit_environment(inherit)`**: `true` (default) copies the parent
  environment as the base; `false` starts from an empty environment. Set/remove
  operations are applied in call order on top of that base. Case-insensitive
  matching follows Windows environment rules; later operations replace earlier
  operations with the same name.
- **`set_env(name, value)`**: Adds/overrides one child-only variable. The parent
  process environment is never changed. Names must be non-empty and must not
  contain `=`; invalid names return `Err(87)`. Values may be empty or Unicode.
- **`remove_env(name)`**: Removes a variable from the child copy. Removing a
  name that is not present succeeds. Invalid names return `Err(87)`.
- **`set_stdio(stream, mode)`**: Sets stdin/stdout/stderr independently. Modes
  are `stdio_inherit()` (0), `stdio_pipe()` (1), `stdio_null()` (2), and, for
  stdout/stderr only, `stdio_stream()` (3). Returns `Err(87)` for an invalid
  selector or mode, for mode 3 on stdin, or for an attempt to set mode 4
  directly. Calling it for a stream clears any output-file redirection set for
  that stream.
- **`set_output_file(stream, path)` / `redirect_stdout(path)` /
  `redirect_stderr(path)`**: Redirect stdout or stderr directly to `path`.
  Returns `Err(87)` for an empty path, stdin, or an invalid stream selector.
  The file is created or truncated at `spawn()` before the child starts; a
  relative path resolves against the parent's current directory. If opening the
  file fails, `spawn()` fails with that native error code and launches nothing.
- **`spawn()`**: Creates the process and returns `Ok(Process)` without waiting.
  Failure returns the Win32 error from `CreateProcessW` or output-file setup,
  for example `2` (`ERROR_FILE_NOT_FOUND`), `3` (`ERROR_PATH_NOT_FOUND`), `267`
  (`ERROR_DIRECTORY`), `193` (`ERROR_BAD_EXE_FORMAT`), or `5`
  (`ERROR_ACCESS_DENIED`).
- **`run()`**: One-shot execution with stdin set to the null device and stdout/stderr captured on separate in-memory pipes, overriding previous stdio choices and clearing output-file redirects on this builder. Waits for exit and returns `Ok(Output)` for any started process (including non-zero exit codes) or `Err(SpawnError)` for startup/pipe/wait failures. Arguments, working directory, and environment configuration are preserved. See `docs/stdlib/io.md` for error classification, ownership, and NUL/UTF-8 output details.

`process.run(&command)` is a free convenience function equivalent to
`command.run()`. `SpawnError` classifies Win32 startup failures as
`ProgramNotFound` (2/3), `PermissionDenied` (5), `InvalidWorkingDirectory`
(267), or `IoError(code)` for other failures. `Output` owns its captured text
fields; drop releases them. `run()` uses the existing concurrent pipe-draining
`Process` implementation, so large simultaneous output cannot deadlock.

### 1.5 `process.Process`

Ownership: `Process` owns the OS process handle, pipe handles, reader threads,
and captured-output buffers. `Drop` calls `nrq_process_close` (terminating and
reaping a still-running child) and then frees the handle. After `close()`,
status and captured output remain readable until the value is dropped.

```nirqoba
public class Process {
    public result.Result<bool, int> function wait();
    public bool function is_running();
    public result.Result<ExitStatus, int> function exit_status();
    public result.Result<bool, int> function terminate();
    public result.Result<int, int> function write_stdin(borrow ptr list.List<uint8> data);
    public result.Result<int, int> function write_stdin_text(string text);
    public result.Result<bool, int> function close_stdin();
    public string_owned function stdout_text();
    public string_owned function stderr_text();
    public result.Result<StreamChunk, int> function read_stream_bytes(int stream, int max_bytes, bool nonblocking);
    public result.Result<StreamChunk, int> function read_stdout_bytes(int max_bytes, bool nonblocking);
    public result.Result<StreamChunk, int> function read_stderr_bytes(int max_bytes, bool nonblocking);
    public result.Result<list.List<uint8>, int> function stdout_bytes();
    public result.Result<list.List<uint8>, int> function stderr_bytes();
    public result.Result<bool, int> function close();
}

public class StreamChunk {
    public list.List<uint8> bytes;
    public bool eof;
    public int function length();
    public uint8 function byte_at(int index);
}
```

- **`wait()`**: Blocks until exit, reaps the process, closes pipes and joins
  reader threads. Returns `Ok(true)` or `Err(code)`. Safe to call repeatedly;
  repeated calls return the same stored result.
- **`is_running()`**: Non-blocking. Returns true while running, false after exit
  or close.
- **`exit_status()`**: Non-blocking. Returns `Err(259)` while the child is still
  running, or `Ok(ExitStatus)` after exit. A process that legitimately exits
  with code 259 is reported as `Ok` because the runtime waits on the process
  object rather than probing `GetExitCodeProcess` for `STILL_ACTIVE`.
- **`terminate()`**: Requests termination with `TerminateProcess(..., 1)`.
  Returns `Ok(true)` when the request was sent and `Ok(false)` if the child
  already ended. It does not wait; call `wait()` to reap. Terminated children
  report code 1 with `success=false` and `abnormal=false`.
- **`write_stdin(data)` / `write_stdin_text(text)`**: Writes all bytes to a
  piped stdin and returns the number of bytes written. Returns `Err(6)`
  (`ERROR_INVALID_HANDLE`) when stdin is not a pipe. An empty write to a valid
  pipe succeeds. A child that closed its read end yields `Err(109)`
  (`ERROR_BROKEN_PIPE`). A write can block on a full pipe; another thread can
  reap/close the child through `terminate()`/`wait()`/`exit_status()` to unblock
  it because stdin locking is separate from status cleanup.
- **`close_stdin()`**: Closes the stdin pipe so the child sees EOF. Idempotent;
  succeeds as a no-op when stdin is not piped or already closed.
- **`stdout_text()` / `stderr_text()`**: Return owned UTF-8 copies of captured
  mode-1 bytes (up to the current snapshot point). Empty when there is no
  output or when allocation fails. Embedded NUL truncates the text view.
- **`read_stream_bytes(stream, max_bytes, nonblocking)`**: Reads up to
  `max_bytes` (> 0) from a stdout/stderr stream opened with `stdio_stream()`.
  Returns `Ok(StreamChunk)`. `chunk.bytes` is binary-safe; `chunk.length()` and
  `chunk.byte_at(index)` (0 when out of range) access it. Blocking mode waits
  for at least one byte or EOF; non-blocking mode returns an empty chunk when
  nothing is pending. `chunk.eof` is true once the reader reached EOF and all
  buffered bytes were returned; at EOF with no bytes the chunk is empty with
  `eof == true`. Returns `Err(6)` when the stream was not opened with mode 3
  and `Err(87)` for a bad stream/size/pointer. Unread bytes are spooled to a
  temporary file and reclaimed as consumed; the spool is freed on close/drop.
  `read_stdout_bytes` / `read_stderr_bytes` select the stream automatically.
- **`stdout_bytes()` / `stderr_bytes()`**: Return owned `List<uint8>` copies of
  mode-1 captured output, or `Err(code)` when allocation/copying fails. Empty
  capture returns an empty list.
- **`close()`**: Terminates and reaps a running child, closes OS resources
  (including mode-3 spool files), and keeps status/output readable. Idempotent.

### 1.6 Module helpers

```nirqoba
public result.Result<string_owned, int> function current_executable();
public string_owned function error_message(int code);
```

- **`current_executable()`**: Returns the absolute path of the running image
  (UTF-8 owned) or `Err(code)` if Windows cannot report it.
- **`error_message(code)`**: Returns a readable message for a Win32 error code,
  or `"Unknown process error"` if allocation fails.

### 1.7 Process example

```nirqoba
import list;
import process;
import result;
import string;

int function main() {
    let result.Result<process.Command, int> made = process.Command.new("findstr.exe");
    switch (made) {
        case Result.Ok(process.Command command): {
            let list.List<string_owned> find_args = string.split("/n|alpha", "|");
            command.args(&find_args);
            command.set_stdio(process.stream_stdin(), process.stdio_pipe());
            command.set_stdio(process.stream_stdout(), process.stdio_pipe());
            command.set_stdio(process.stream_stderr(), process.stdio_pipe());
            let result.Result<process.Process, int> spawned = command.spawn();
            switch (spawned) {
                case Result.Ok(process.Process child): {
                    child.write_stdin_text("alpha\nbeta\n");
                    child.close_stdin();
                    child.wait();
                    print(child.stdout_text());          // "1:alpha\n"
                    print(child.is_running());           // false
                    let result.Result<process.ExitStatus, int> status = child.exit_status();
                    switch (status) {
                        case Result.Ok(process.ExitStatus done): {
                            print(done.success);         // true
                        }
                        case Result.Err(int code): { print(code); }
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

### 1.8 Windows limitations and notes

- `CreateProcessW` receives an argv-style command line; the child's own runtime
  or CRT decides how it parses that line. Non-Windows command-line conventions
  (single quotes, glob expansion by a shell) are not applied because no shell is
  involved.
- Standard handles use `STARTF_USESTDHANDLES`. A child that expects a console
  (for interactive input or console APIs) needs inherited stdio or a console
  allocation; piped streams are anonymous pipes, not consoles.
- `terminate()` is forceful (`TerminateProcess`) and does not run child
  destructors or flush the child's buffers. Graceful shutdown requires an
  application protocol through stdin/signals as supported by the child.
- If a grandchild inherits a captured pipe handle and keeps it open after the
  direct child exits, `wait()` cannot finish joining the reader thread until
  the handle closes. Children that break away should not inherit capture pipes.
- `write_stdin` blocks if the child does not read and the pipe buffer fills.
  Keep readers active or close/terminate from another thread.
- Mode 3 spools unread output to a temporary file in the system temp directory:
  RAM stays bounded, but outstanding unread bytes consume disk space until they
  are drained or the process closes, and spool I/O failures surface as native
  I/O errors.
- Mode 1 (`stdio_pipe`) and `run()` still capture all output in memory.
- Process calls are synchronous and independent of the async scheduler and
  cancellation tokens; there is no process cancel token. Poll with
  `is_running()`/`exit_status()` or terminate from another thread.
- Exit code 1 from `TerminateProcess` is indistinguishable from a child that
  voluntarily exited with code 1.
- Environment variable ordering uses Windows's case-insensitive environment
  block rules; the block is UTF-16 and supports Unicode names and values.
- Runtime errors are Win32 codes; the future non-Windows backend must map its
  native codes into the same `Result<_, int>` surface and document them.

### 1.9 Execution isolation (opt-in, `1.268-beta`)

Ordinary `process.Command.spawn` / `run` calls are unchanged. To launch under
an execution-isolation policy, import `isolation`, create an
`isolation.Policy`, configure any limits/roots, and use
`command.spawn_isolated(&policy)` or `command.run_isolated(&policy)` (or the
free `process.run_isolated(&command, &policy)`). The policy is copied at spawn
time. Defaults clear the child environment, allow one process, cap each output
stream at 16 MiB, allow network and apply no wall/memory/CPU limit.

`command.spawn_isolated` returns `Result<process.Process, int>` with negative
`NRQ_ISO_ERR_*` codes on policy/launch failure; the process then uses the
ordinary lifecycle and `child.boundary_info()` reports the applied limits,
flags and termination reason. `run_isolated` mirrors `run()` with null stdin
and separate captured stdout/stderr. A capability-mediated launch uses
`process.run_isolated_runtime(authority, &policy, program)` with a grant bound
to `process.run.isolated`.

On Windows x64 the runtime uses a per-child Job Object, explicit handle
inheritance, suspended create/assign/resume and parent-side wall/output
watchdogs; that platform is qualified in `1.268-beta`. The Linux source mirror
is uncompiled and unqualified on the Windows host. Explicit network deny fails
closed with `-NRQ_ISO_ERR_UNSUPPORTED`; filesystem launch roots constrain the
executable, working directory and output redirection only and are not an OS
filesystem jail. See `docs/runtime/execution-isolation.md` and
`docs/nve/EXECUTION_ISOLATION_DESIGN.md`.

## 2. Environment variables (`import env;`)

### 2.1 Scope and semantics

- The environment surface operates on the **current process's** environment
  block. `env.set` and `env.remove` mutate process-wide state and are visible to
  later `env.exists`, `env.var`, `env.entries`, and child processes that inherit
  the environment. There is no thread synchronization guarantee in this phase.
- Child processes receive an isolated copy configured through `process.Command`;
  a child cannot mutate its parent's environment, and changing a child's
  environment does not mutate the parent.
- Names are case-insensitive on Windows. Values are arbitrary UTF-8 strings
  including the empty string. A defined empty value is distinct from a missing
  variable.
- Missing variables report `Err(203)` (`ERROR_ENVVAR_NOT_FOUND`).
- Enumeration hides Windows drive pseudo-variables (`=C:=...`), sorts entries by
  name (Windows case-insensitive name order), and returns owned copies that do
  not alias live environment storage.

### 2.2 Public API

```nirqoba
public struct Entry {
    public string_owned name;
    public string_owned value;
}

public void function exit(int code);
public list.List<string_owned> function args();
public bool function exists(string name);
public result.Result<string_owned, int> function var(string name);
public result.Result<bool, int> function set(string name, string value);
public result.Result<bool, int> function remove(string name);
public result.Result<list.List<Entry>, int> function entries();
```

- **`exit(code)`**: Terminates the process immediately with the OS exit code
  after flushing standard streams. Destructors do not run.
- **`args()`**: Returns every command-line argument after the executable path,
  in order, as owned strings. Parsed from the UTF-16 process command line so
  Unicode is preserved. The list and every string are owned by the caller.
- **`exists(name)`**: True if `name` is defined, including when its value is
  empty. Returns false for missing names (and treats an invalid null name as
  absent).
- **`var(name)`**: `Ok(value)` with an owned copy, `Err(203)` when unset, or
  `Err(87)` for an invalid name (for example containing `=`).
- **`set(name, value)`**: Sets or creates a variable in the current process.
  Returns `Ok(true)` or `Err(code)`. Invalid names (empty or containing `=`)
  return `Err(87)`. An empty value is allowed and defines the variable.
- **`remove(name)`**: Removes a defined variable and returns `Ok(true)`. A
  missing variable returns `Err(203)`, not silent success. Invalid names return
  `Err(87)`.
- **`entries()`**: Returns a sorted snapshot of `Entry` values, or `Err(8)` when
  the snapshot cannot be allocated. The list owns all names and values.

### 2.3 Environment example

```nirqoba
import env;
import result;

int function main() {
    let result.Result<bool, int> set_result = env.set("NRQ_BUILD_MODE", "release");
    print(set_result.is_ok());             // true
    print(env.exists("NRQ_BUILD_MODE"));   // true

    let result.Result<string_owned, int> mode = env.var("NRQ_BUILD_MODE");
    switch (mode) {
        case Result.Ok(string_owned value): { print(value); }  // release
        case Result.Err(int code): { print(code); }
    }

    let result.Result<string_owned, int> missing = env.var("NRQ_NOT_SET");
    switch (missing) {
        case Result.Ok(string_owned value): { print("unexpected"); }
        case Result.Err(int code): { print(code); }            // 203
    }
    print(env.remove("NRQ_BUILD_MODE").is_ok());               // true
    return 0;
}
```

## 3. Filesystem (`import fs;`)

### 3.1 Common rules

- Paths are UTF-8 and converted to UTF-16, so Unicode filenames and directories
  work losslessly. `/` is accepted as a separator by runtime path APIs.
- Every fallible function returns `Result<T, int>` with a Win32 error code on
  failure (`0` is never an error value). `fs.error_message(code)` converts a
  code to readable text.
- Directory listings (`list_dir`) and recursive walks (`walk`) are sorted by
  UTF-8 byte order for deterministic results. `walk` excludes the root itself,
  reports directory reparse points, and **does not descend** into them, avoiding
  symlink/junction cycles.
- Overwrite policies are explicit on `copy_file` and `move_file`; `rename`
  replaces an existing target file where Windows allows it.
- Ownership: returned strings and lists are owned by the caller and released at
  scope end. `fs.File` owns one OS handle; `Drop` closes it if `close()` was not
  called. Runtime allocations copied out of C buffers are always freed by the
  wrapper after copying.
- Read-only files are not deleted by `remove_file`; clear the attribute with
  `set_readonly(path, false)` first. `remove_dir_all` clears read-only
  attributes for entries it removes and does not traverse directory reparse
  points.

### 3.2 Types and constants

```nirqoba
public struct FileMetadata {
    public int64 size;
    public int64 modified_time_ms;   // Unix milliseconds (UTC)
    public int64 created_time_ms;    // Unix milliseconds (UTC)
    public int attributes;           // portable bit mask
}

public struct WalkEntry {
    public string_owned path;
    public int kind;                 // type_file() or type_directory()
}
```

Constant functions:

- File kinds: `type_file() = 1`, `type_directory() = 2`.
- Metadata attribute bits: `attribute_readonly() = 1`, `attribute_hidden() = 2`,
  `attribute_system() = 4`, `attribute_directory() = 8`,
  `attribute_archive() = 16`, `attribute_reparse_point() = 32`.
- Open-mode flags for `File.open` (bitwise OR): `open_read() = 1`,
  `open_write() = 2`, `open_append() = 4`, `open_create() = 8`,
  `open_truncate() = 16`, `open_exclusive() = 32`, `open_secure() = 64`. At
  least one access flag (read/write/append) is required; `open_create()` opens
  an existing file without truncating it or makes a new file;
  `open_exclusive()` with create fails if the path exists; `open_secure()` is
  the handle-anchored secure-open hint described in section 3.6 (since
  `1.098-psi`).
- Seek origins: `seek_begin() = 0`, `seek_current() = 1`, `seek_end() = 2`.

### 3.3 Whole-file and directory API

```nirqoba
public result.Result<list.List<uint8>, int> function read_bytes(string path);
public result.Result<int, int> function write_bytes(string path, borrow ptr list.List<uint8> data);
public bool function exists(string path);
public result.Result<int64, int> function file_size(string path);
public result.Result<string_owned, int> function read_text(string path);
public result.Result<bool, int> function write_text(string path, string content);
public result.Result<bool, int> function append_text(string path, string content);
public result.Result<int, int> function append_bytes(string path, borrow ptr list.List<uint8> data);
public bool function is_file(string path);
public bool function is_dir(string path);
public result.Result<bool, int> function create_dir(string path);
public result.Result<bool, int> function create_dir_all(string path);
public result.Result<bool, int> function remove_file(string path);
public result.Result<bool, int> function remove_dir(string path);
public result.Result<bool, int> function remove_dir_all(string path);
public result.Result<bool, int> function rename(string src, string dst);
public result.Result<bool, int> function copy_file(string src, string dst, bool overwrite);
public result.Result<bool, int> function move_file(string src, string dst, bool overwrite);
public result.Result<FileMetadata, int> function metadata(string path);
public result.Result<int64, int> function modified_time_ms(string path);
public result.Result<bool, int> function set_readonly(string path, bool readonly);
public result.Result<int, int> function file_type(string path);
public string_owned function error_message(int code);
public result.Result<list.List<string_owned>, int> function list_dir(string path);
public result.Result<string_owned, int> function current_dir();
public result.Result<string_owned, int> function temp_dir();
public result.Result<string_owned, int> function create_temp_file(string prefix, string suffix);
public result.Result<string_owned, int> function create_temp_dir(string prefix);
public result.Result<list.List<WalkEntry>, int> function walk(string root);
```

- **`read_bytes(path)`**: Loads the whole file into an owned `List<uint8>`. Use
  `fs.File.read_chunk` for large files to avoid loading them into memory.
- **`write_bytes(path, data)`**: Creates or truncates `path` and writes all
  bytes; returns the count written. An empty list writes an empty file.
- **`exists` / `is_file` / `is_dir`**: Existence and type checks; do not follow
  reparse points differently than Win32 metadata does.
- **`file_size(path)`**: Exact byte size as `int64`.
- **`read_text` / `write_text` / `append_text`**: UTF-8 text helpers. `write_text`
  creates or truncates; `append_text` creates if absent and appends otherwise.
- **`append_bytes`**: Appends raw bytes, creating the file when absent.
- **`create_dir`**: Creates one directory; fails if parent is missing or path
  exists. **`create_dir_all`** creates missing parents and accepts existing
  directories; a file in the path is an error. Since `1.098-psi` these use the
  same pinned, non-reparse traversal as secure opens on Windows.
- **`remove_file`**: Deletes a file; read-only files fail. Since `1.098-psi`
  the target is opened/removed without following a final reparse point on
  Windows.
- **`remove_dir`**: Deletes an empty directory only. Since `1.098-psi` the
  directory is validated through pinned ancestor handles on Windows.
- **`remove_dir_all`**: Recursively deletes a directory tree, clearing
  read-only attributes and removing reparse points as links without descending.
  Since `1.098-psi` traversal uses the same secure path checks on Windows.
- **`rename(src, dst)`**: Renames or moves, replacing an existing destination
  file.
- **`copy_file` / `move_file`**: Explicit `overwrite` policy. With `false`, an
  existing destination is an error; with `true`, it is replaced. Missing source,
  locked destination, or read-only target failures return the Win32 code.
- **`metadata(path)`**: Size (0 for directories), modification/creation times as
  Unix milliseconds, and portable attribute bits.
- **`modified_time_ms(path)`**: Convenience for only the last-write time.
  Named `_ms` because older code may use the compiler intrinsic
  `fs.modified_time`, which is a raw `int64` and not this `Result` wrapper.
- **`set_readonly(path, readonly)`**: Sets or clears the read-only attribute.
- **`file_type(path)`**: `Ok(type_file())` or `Ok(type_directory())`, or
  `Err(code)` for a missing/inaccessible path.
- **`error_message(code)`**: Readable message; falls back to a generic string if
  the runtime cannot allocate it.
- **`list_dir(path)`**: Entry names only (no `.`/`..`), sorted by UTF-8 bytes.
  Each name is owned by the list.
- **`current_dir()` / `temp_dir()`**: Owned absolute process current directory
  and system temporary directory without a trailing separator.
- **`create_temp_file(prefix, suffix)` / `create_temp_dir(prefix)`**: Create a
  uniquely named file/directory in the system temporary directory using safe
  exclusive creation. The caller owns the path and must remove it. Prefix and
  suffix must not contain path separators or characters reserved in Windows
  filenames.
- **`walk(root)`**: Recursive depth-first sorted walk returning `WalkEntry`
  values; reparse-point directories are reported but not descended. Returns the
  first listing/metadata error.

### 3.4 Streaming handles (`fs.File`)

```nirqoba
public class File {
    public static function open(string path, int mode) -> result.Result<File, int>;
    public static function open_existing(string path) -> result.Result<File, int>;
    public bool function is_open();
    public result.Result<list.List<uint8>, int> function read_chunk(int max_bytes);
    public result.Result<int, int> function write_bytes(borrow ptr list.List<uint8> data);
    public result.Result<int, int> function write_text(string text);
    public result.Result<bool, int> function flush();
    public result.Result<int64, int> function seek(int64 offset, int origin);
    public result.Result<int64, int> function tell();
    public result.Result<int64, int> function size();
    public result.Result<bool, int> function close();
}
```

- **`open(path, mode)`**: Opens with the OR of `open_*` flags. **`open_existing`**
  is `open(path, open_read())`. With `open_secure()` on Windows, the runtime
  rejects `\\?\` and `\\.\` prefixes, pins the root and every strict ancestor
  directory with `FILE_FLAG_OPEN_REPARSE_POINT` handles without delete sharing,
  rejects any ancestor or target reparse point with Win32 error `1921`
  (`ERROR_CANT_RESOLVE_FILENAME`), and opens the target without following a
  final reparse point. Secure opens use `CREATE_NEW` for `open_create()` plus
  `open_exclusive()`, `OPEN_ALWAYS` for `open_create()`, and `OPEN_EXISTING`
  otherwise; truncation is applied only after the handle is validated, never
  via `CREATE_ALWAYS`/`TRUNCATE_EXISTING`. On platforms without
  handle-anchored opens the bit is ignored as an unknown mode bit.
- **`is_open()`**: True until `close()` or `Drop`.
- **`read_chunk(max_bytes)`**: Reads up to `max_bytes` bytes from the current
  position into an owned `List<uint8>`. An empty list means EOF. Chunked reads
  keep memory bounded for large files.
- **`write_bytes` / `write_text`**: Write all bytes/text at the current position
  (append handles write at the end) and return the count written.
- **`flush()`**: Flushes OS buffers for the handle.
- **`seek(offset, origin)`**: Moves the pointer using `seek_begin()`,
  `seek_current()` or `seek_end()` and returns the new absolute offset.
- **`tell()` / `size()`**: Current absolute position and current byte size.
- **`close()`**: Closes the handle. Calling it again returns `Ok(true)`; after
  close, other operations return `Err(6)` (invalid handle). `Drop` closes an
  unclosed handle. File failures such as sharing violations, read-only targets,
  and missing paths return their Win32 error codes.

### 3.5 Filesystem example

```nirqoba
import fs;
import result;

int function main() {
    let result.Result<string_owned, int> temp = fs.create_temp_dir("demo-");
    switch (temp) {
        case Result.Ok(string_owned dir): {
            let string_owned file = dir + "/notes.txt";
            print(fs.write_text(file, "hello").is_ok());   // true
            print(fs.append_text(file, " world").is_ok()); // true
            let result.Result<string_owned, int> text = fs.read_text(file);
            switch (text) {
                case Result.Ok(string_owned value): { print(value); }
                case Result.Err(int code): { print(fs.error_message(code)); }
            }
            fs.remove_dir_all(dir);
        }
        case Result.Err(int code): { print(code); }
    }
    return 0;
}
```

### 3.6 Windows limitations and notes

- Win32 error codes differ from POSIX `errno`; code such as `2`, `3`, `5`, `32`
  (sharing violation), `80` (file exists), `87`, `123`, and `267` keep their
  Windows meanings.
- File names that Win32 cannot represent (reserved device names, trailing dots
  or spaces, invalid characters) fail through the underlying Win32 call.
- No path length extension beyond Windows' handling is added in this phase;
  very long paths may need the `\\?\` prefix where supported.
- Reparse points are reported with `attribute_reparse_point()`; `walk` and
  `remove_dir_all` intentionally do not traverse directory links to prevent
  cycles or deleting another tree.
- Secure opens (`open_secure()`, and the secure traversal used by
  `create_dir*`/`remove_file`/`remove_dir*` since `1.098-psi`) reject
  `\\?\`/`\\.\` prefixes and any reparse point in an ancestor or target with
  error `1921`. Ordinary `rename`, `copy_file`, `move_file` and non-secure
  metadata/read helpers were not converted to the pinned traversal in this
  milestone. Secure-open validation was built and tested on Windows x64 only.
- There are no ACL/security APIs, file locking APIs, atomic multi-file
  transactions, or change notifications in this phase. Share modes follow the
  Win32 calls used by the runtime, so another process can lock or deny access,
  and those failures surface as error codes.
- `create_temp_file` creates an empty file; the caller owns cleanup.
- Timestamps are converted from FILETIME to Unix milliseconds (UTC); values
  before 1970 clamp to 0.

## 4. Path manipulation (`import path;`)

### 4.1 Lexical normalization versus canonicalization

`path.normalize` is **lexical only**. It maps separators to `/`, collapses
repeated separators, resolves `.` and `..` textually, preserves drive and UNC
roots, and keeps leading `..` on relative paths. It never touches the
filesystem, resolves symlinks/junctions, expands 8.3 short names, fixes case, or
checks existence. `path.absolute` additionally queries the process current
directory and normalizes the combination, but it is still not filesystem
canonicalization: obtaining a canonical path (links resolved, actual on-disk
casing and existence validated) requires dedicated filesystem APIs and is not
provided by this phase.

Both `/` and `\` are accepted on input. `normalize` emits `/`. Slice-returning
functions preserve the input's separator style where applicable. Text is UTF-8,
so spaces and Unicode pass through unchanged.

### 4.2 Public API

```nirqoba
public bool function is_unc(string p);
public bool function is_absolute(string p);
public string_owned function drive(string p);
public string_owned function join(string a, string b);
public string_owned function join_all(borrow ptr list.List<string_owned> parts);
public string_owned function normalize(string p);
public result.Result<string_owned, int> function absolute(string p);
public string_owned function dirname(string p);
public string_owned function basename(string p);
public string_owned function stem(string p);
public string_owned function extension(string p);
public string_owned function with_extension(string p, string ext);
public result.Result<string_owned, int> function relative(string path_value, string base);
```

- **`is_unc(p)`**: True for paths starting with `//server/share` (or `\\server\share`
  input), including `//server`; false otherwise.
- **`is_absolute(p)`**: True for UNC paths, drive-absolute paths (`C:\`/`C:/`),
  and paths starting with a separator (`\foo`, `/foo`). Drive-relative paths
  such as `C:foo` return false.
- **`drive(p)`**: Returns the two-character drive prefix (`C:`) preserving case,
  or `""` for UNC/root-relative/relative paths.
- **`join(a, b)`**: Joins with `/`; if `b` is rooted, returns a copy of `b`. An
  empty `a` or `b` does not add a separator.
- **`join_all(parts)`**: Left-to-right `join` over owned components; each rooted
  component resets the accumulated path, matching Windows path-combine rules.
- **`normalize(p)`**: Lexical normalization as described above. Empty input
  becomes `.`; drive roots become `C:/`; UNC roots keep `//server/share`.
- **`absolute(p)`**: Resolves `p` against the current directory and normalizes
  it. Rooted input is normalized without filesystem access; root-relative input
  attaches the current drive/UNC root; drive-relative `C:foo` attaches the
  current directory when the drive matches and otherwise returns `Err(87)`.
  Returns `Err(code)` only when the current directory cannot be queried or a
  drive-relative path names another drive.
- **`dirname(p)`**: Parent directory, or `.` when no directory prefix exists.
  Drive roots and UNC share roots return themselves; trailing separators are
  removed from ordinary results.
- **`basename(p)`**: Final component excluding trailing separators; roots return
  `""`.
- **`stem(p)`**: Basename without its final extension.
- **`extension(p)`**: Extension without the leading `.`; returns `""` when
  absent or a dotfile has no further dot. `with_extension(p, ext)` replaces the
  extension, strips a leading `.` from `ext`, and removes the extension when
  `ext` is empty.
- **`relative(path_value, base)`**: Lexical relative path from directory `base`
  to `path_value`. Both must be rooted and share the same drive or UNC root;
  otherwise returns `Err(87)`. Components compare ASCII case-insensitively
  without Unicode case folding. Result uses `/`; equal paths yield `.`. `base`
  is always treated as a directory.

### 4.3 Path example

```nirqoba
import path;

int function main() {
    print(path.is_absolute("C:/work/main.nrqba"));      // true
    print(path.is_absolute("src/main.nrqba"));          // false
    print(path.normalize("C:\\work\\src\\..\\main.nrqba")); // C:/work/main.nrqba
    let string_owned joined = path.join("C:/work", "src/app.nrqba");
    print(path.dirname(joined));                        // C:/work/src
    print(path.basename(joined));                       // app.nrqba
    print(path.stem(joined));                           // app
    print(path.extension(joined));                      // nrqba
    print(path.with_extension(joined, ".txt"));         // C:/work/src/app.txt
    return 0;
}
```

### 4.4 Windows limitations

- Lexical `..` handling cannot know whether a component is a link; it resolves
  textually only. Use `fs` to observe the filesystem.
- UNC normalization validates only the textual `//server/share` shape; it does
  not verify reachability.
- Case comparison in `relative` is ASCII-only; Unicode case folding is not
  applied.
- Extended-length `\\?\` paths are treated as text and not specially
  canonicalized.

## 5. Wildcard matching and globbing (`import glob;`)

### 5.1 Pattern grammar and rules

- Patterns accept `/` and `\` as equivalent separators. Patterns are relative
  unless they name a drive, UNC share, or explicit root.
- Inside one path component, `*` matches zero or more characters and `?` matches
  exactly one Unicode code point (not one UTF-8 byte).
- A component that is exactly `**` matches zero or more complete directory
  components. `src/**/*.nrqba` matches `src/app.nrqba`,
  `src/sub/nested.nrqba`, and `src/sub/deep/leaf.nrqba`. `**/*.txt` matches a
  root-level `a.txt` as well as nested files. `**` never crosses a drive/UNC
  root, and `src/**` matches everything below `src` at any depth.
- Literals match ASCII case-insensitively; non-ASCII text compares exactly.
  Character classes (`[a-z]`) are literal characters, not wildcards.
- Hidden entries are names beginning with `.` or carrying the Windows hidden
  attribute. Wildcard components (`*`, `?`) and `**` skip hidden entries unless
  `include_hidden` is true or the wildcard component itself begins with `.`
  (for example `.*` or `.hidden*`). A **literal** component that names an entry
  explicitly still matches a hidden entry, so absolute paths through directories
  such as `AppData` work.
- Results use `/` separators, are sorted by UTF-8 byte order, and are
  duplicate-free across overlapping patterns. Results keep the relative or
  absolute form of the pattern. Missing roots and unreadable directories produce
  no entries rather than an error. Relative exclusions match relative results
  directly and match a suffix of absolute results.
- Traversal is pattern-driven and shares one directory-listing cache across all
  patterns in a request, avoiding repeated walks of the same directories.
  Reparse-point directories are not descended into, preventing cycles.
- Errors: `Err(87)` for an empty or invalid pattern (including `..` components,
  drive-relative patterns such as `C:relative/*.txt`, and wildcards in a UNC
  server/share root) and `Err(8)` when a request cannot be allocated.
  `nrq_glob_match` (backing `matches`) is a pure lexical match and returns false
  for an empty pattern or null path.

Required patterns covered by tests and integration fixtures: `*.nrqba`, `*.cpp`,
`src/*.nrqba`, `src/**/*.nrqba`, `assets/*`, `**/*.txt`.

### 5.2 Public API

```nirqoba
public bool function matches(string pattern, string path);
public result.Result<list.List<string_owned>, int> function glob(string pattern);
public result.Result<list.List<string_owned>, int> function glob_excluding(
    string pattern,
    borrow ptr list.List<string_owned> excludes
);
public result.Result<list.List<string_owned>, int> function glob_many(
    borrow ptr list.List<string_owned> patterns,
    borrow ptr list.List<string_owned> excludes,
    bool include_hidden
);
```

- **`matches(pattern, path)`**: Pure lexical match without touching the
  filesystem; follows the wildcard, `**`, separator, and dot-prefix hidden rules
  above. The Windows hidden attribute is not visible to a pure path match.
- **`glob(pattern)`**: Traverses the filesystem for one pattern. Returns owned
  result paths or `Err(code)`.
- **`glob_excluding(pattern, excludes)`**: Same as `glob` with exclusion
  patterns applied; excluded matches are removed from the result.
- **`glob_many(patterns, excludes, include_hidden)`**: Traverses once for all
  patterns with a shared listing cache, applies exclusions, optionally includes
  hidden entries, and returns a sorted duplicate-free owned list.
- **`glob.matches` naming**: the public function is named `matches` because
  `match` is a language keyword and cannot be used as a member name.
- Ownership: every returned path string is owned by the caller's list; `excludes`
  and `patterns` are borrowed. No runtime request handle survives the call.

### 5.3 Glob example

```nirqoba
import glob;
import list;
import result;
import string;

int function main() {
    let result.Result<list.List<string_owned>, int> files = glob.glob("src/**/*.nrqba");
    switch (files) {
        case Result.Ok(list.List<string_owned> entries): {
            var int i = 0;
            while (i < list.list_len<string_owned>(&entries)) {
                print(string.at(&entries, i));
                i = i + 1;
            }
        }
        case Result.Err(int code): { print(code); }
    }

    var list.List<string_owned> patterns = list.list_new<string_owned>(2);
    list.list_push<string_owned>(&patterns, "" + "**/*.nrqba");
    list.list_push<string_owned>(&patterns, "" + "**/*.cpp");
    var list.List<string_owned> excludes = list.list_new<string_owned>(1);
    list.list_push<string_owned>(&excludes, "" + "**/generated/**");
    let result.Result<list.List<string_owned>, int> all = glob.glob_many(
        &patterns, &excludes, false
    );
    switch (all) {
        case Result.Ok(list.List<string_owned> entries): { print(list.list_len<string_owned>(&entries)); }
        case Result.Err(int code): { print(code); }
    }
    return 0;
}
```

### 5.4 Windows limitations

- Matching is ASCII case-insensitive for literals; non-ASCII case-insensitive
  matching is not applied.
- Only `*`, `?`, and whole-component `**` are special. Brace expansion,
  character classes, negation syntax, and `..` pattern components are not
  supported.
- Hidden-attribute detection reads the entry's metadata during traversal; a
  pure `matches` call can only see dot-prefixed names.
- Unreadable directories are skipped silently by globbing (matching the
  "missing/unreadable roots produce no entries" contract), whereas `fs.walk`
  reports the first error.
- Reparse-point directories are listed only when a pattern names them as an
  entry; they are not traversed, so links are not followed.

## 6. Runtime ABI and architecture

- Public Nirqoba code imports only `lib/std/*.nrqba`. The public modules never
  expose Win32 handle values, `HANDLE` types, UTF-16 buffers, or Windows path
  prefixes.
- Runtime C ABI backends live in `runtime/src/*_windows.cpp` and are declared in
  `runtime/include/nirqoba/runtime/*.h`:
  - `env.h` / `env_windows.cpp`: UTF-16 environment reads, writes, removal,
    sorted enumeration, and exit.
  - `fs_ops.h` / `fs.cpp`: filesystem operations, metadata, streaming file
    handles, temp entries, and error text.
  - `glob.h` / `glob_windows.cpp`: pattern compiler, request handle, shared
    directory cache, and matching/traversal engine.
  - `io.h` / `io_windows.cpp`: `nrq_io_write_stdout` and
    `nrq_io_write_stderr` exact-byte complete-write loops with per-stream
    serialization, plus existing print/input runtime helpers.
  - `process.h` / `process_windows.cpp` (validated Windows backend) and
    `process_linux.cpp` (POSIX mirror, not validated by this Windows-only
    phase): command builder, direct executable launch (`CreateProcessW` /
    POSIX spawn), environment block construction, handle inheritance/close-on-exec
    setup, stdio pipes, mode-3 spooled streaming, mode-4 output-file
    redirection, reader threads, wait/status/terminate, and cleanup.
    Micro-Phase 6 added the Nirqoba-level `SpawnError`/`Output`/`run()` wrapper;
    Micro-Phase 18 added stream/output-file stdio modes and incremental reads
    to this same runtime. No duplicate process subsystem was added.
  - `io.h` / `io_windows.cpp` and `io_linux.cpp`: exact-byte standard-stream
    writes with per-stream serialization; Linux implementation is not
    validated by this Windows-only phase.
  - `args.h` / `args_windows.cpp`: entry-wrapper argument bridge; the wrapper
    calls `nrq_args_build_unicode`, which parses `GetCommandLineW()` into
    persistent UTF-8 storage. `nrq_args_build` remains for ABI compatibility and
    tests.
- Internal shared OS helpers live in `runtime/src/win32_utf.h`: UTF-8/UTF-16
  conversion, `/` to `\` path mapping, UTF-8 duplication, Win32 error text, and
  FILETIME to Unix millisecond conversion.
- Compiler/runtime changes in this phase are limited to the entry-wrapper
  argument call (`nrq_args_build_unicode`) and the runtime's UTF-16 command-line
  parser; HMMM/CDMM ownership and collection machinery are unchanged. Filesystem
  wrappers continue to release borrowed runtime buffers after copying into
  CDMM-owned values.
- The legacy file runtime (`runtime/src/file_windows.cpp`) was migrated to
  UTF-16 wide paths so older `file.*` builtins and `fs.write_text` preserve
  Unicode while keeping their existing ABI.

### 6.1 Cross-platform contracts for future backends

A non-Windows backend must preserve the public module contracts above. Linux
POSIX sources exist for the process and `io` runtime, but only Windows x64 is
validated by the Micro-Phase 18 release; Linux validation is tracked separately
in `TODO.md`, and macOS has no backend.

1. **Standard streams**: exact-byte writes with no newline/prefix/suffix; empty
   string success no-op even on invalid/closed handles; non-empty write returns
   false on failure without terminating the process; complete-write loop with
   partial-write and zero-progress handling; direct OS writes with documented
   buffering/flush; per-stream serialization with contiguous call bytes and
   independent stdout/stderr locks; no shell or environment interpretation.
2. **Process**: direct execution without a shell by default; argv-safe argument
   passing with spaces, quotes, Unicode, and metacharacters; explicit working
   directory; child environment inherit/replace/modify; independent stdout/stderr
   capture without deadlocks; stdin pipe feed/close with broken pipe reported as
   109; wait, non-blocking running check, exit status with normal/abnormal
   classification, explicit terminate, configurable stdio modes
   inherit(0)/pipe(1)/null(2)/spooled stream(3)/output file(4), incremental
   binary-safe stream reads with bounded memory and EOF reporting, validation
   errors 6 (not a stream-mode handle) and 87 (invalid argument), cleanup on
   drop, and no process/scheduler cancellation coupling. Error values are
   platform error codes, documented per backend; error code 259 for "still
   running" in `exit_status` is a public contract shared across platforms.
3. **Environment**: process-scoped read/exists/set/remove/enumerate; Unicode
   lossless; missing variable reports `Err(203)` or the documented portable
   mapping on other platforms; enumeration sorted and excluding platform-internal
   pseudo-variables; child isolation via `process.Command`; no silent global
   mutation in child setup.
4. **Filesystem**: existence/type checks; whole-file read/write/append; copy/move
   with explicit overwrite; rename/delete; single and recursive directory
   creation/removal; sorted listing and recursive walk without reparse/cycle
   descent; metadata with portable attribute bits; read-only control; temp file
   and directory creation; chunked streaming handles with explicit close/drop;
   deterministic error reporting and UTF-8 paths. Large-file paths must avoid
   unnecessary full-file copies when streaming.
5. **Path**: lexical normalization distinct from canonicalization; drive/root
   and UNC-equivalent roots handled; `/` output from normalize; parent/basename/
   stem/extension/with_extension; absolute/relative resolution; spaces and
   Unicode preserved; component comparison and case rules documented per
   platform.
6. **Glob**: `*`, `?`, whole-component `**`; exclusions; deterministic sorted
   duplicate-free results; hidden policy documented; UTF-8/code-point `?`;
   pattern-driven traversal with a shared directory listing cache; no following
   of link directories; errors for invalid patterns; missing roots yield empty
   results.
7. **Ownership**: all returned owned strings/lists/handles are released by the
   caller's scope or `Drop`; no runtime allocation outlives a call without an
   explicit free path; outputs stay valid until the owning value is dropped.

## 7. Known limitations and remaining Altair dependencies

Implemented and verified on Windows:

- Process execution, argument quoting, working directories, environment
  isolation, independent stdout/stderr pipes, stdin pipes, large concurrent
  output without deadlock, exit codes, abnormal exit detection, running checks,
  termination, and Drop cleanup.
- Environment read/exists/set/remove/enumerate with Unicode, empty values, and
  isolation in child process configuration.
- Filesystem whole-file, directory, metadata, attribute, temp, recursive walk,
  and streaming handle APIs with Unicode and read-only handling.
- Lexical path manipulation including UNC, drive roots, `.`/`..`, relative paths,
  extension handling, and Unicode.
- Glob matching and traversal for single, excluded, and multi-pattern requests
  with deterministic ordering, deduplication, hidden policy, and shared cache.

Micro-Phase 6 (`1.014-beta`) additions verified on Windows:

- `io.write_stdout` / `io.write_stderr` exact bytes, empty-string no-op,
  invalid/closed handle failure, redirected files, large partial pipe writes,
  and serialized concurrent calls (unit, integration, and Python verification).
- `process.Command.run()` / `process.run()` structured `Output` and
  `SpawnError` results, explicit argv boundaries, environment/working-directory
  behavior, separate stdout/stderr capture, deadlock-safe large output, exit
  codes, stdin-null behavior, invalid UTF-8 byte preservation, repeated runs,
  and deterministic cleanup.
- Process-module distribution discrepancy fixed by regenerating the staged
  package; see `docs/stdlib/io.md` section 3 for root cause and verification.

Micro-Phase 18 (`1.075-beta`) additions verified on Windows:

- `stdio_stream()` mode-3 spooled stdout/stderr with concurrent large dual
  output, binary-safe incremental reads (`StreamChunk`, `read_stream_bytes` /
  `read_stdout_bytes` / `read_stderr_bytes`), non-blocking empty reads, EOF
  reporting, argument validation (`6` / `87`), and bounded spool storage.
- `set_output_file` / `redirect_stdout` / `redirect_stderr` mode-4 direct file
  redirection, create/truncate at spawn, relative-path parent-cwd resolution,
  spawn open-failure propagation, and `set_stdio`/`run()` clearing redirects.
- Separate stdin locking so terminating/reaping a child with a blocked stdin
  writer unblocks the writer; broken-pipe normalization to `109`; partial-init
  and repeated stream/file/terminate/drop cleanup verified by unit and
  memory-model fixtures.
- Nirqoba-only Altair-style orchestration fixture
  (`std_process_altair_orchestration`) covering external compiler-style argv,
  working-directory and environment overrides, separate stdout/stderr, artifact
  creation, warning and failure diagnostics, missing executable classification,
  streamed stderr, termination, and temp cleanup.
- Negative process-contract fixture (`tests/integration/negative/std_process_errors`)
  covering empty executable names, invalid output-file/mode arguments, missing
  executable and invalid working-directory classification, output-file launch
  failure, non-piped stdin error `6`, non-mode-3 stream read error `6`, and
  invalid mode-3 read arguments error `87`.

Not in this phase / future work:

- Only Windows x64 was validated for Micro-Phase 18. Linux POSIX process/io
  backend sources exist but were not built or validated in this phase; Linux
  validation belongs to the separate Linux/networking workstream. macOS has no
  backend. See `TODO.md`; the contracts in section 6.1 are the design target.
- True asynchronous process I/O, process-task combinators, and process
  cancellation-token integration need a language/runtime integration decision
  beyond blocking `write_stdin`, reader threads, and polling.
- No ACL/permission APIs, file locking API, filesystem watcher, or canonical
  real-path API in this phase.
- Altair itself is not implemented. Remaining foundations Altair will build on:
  dependency/toolchain discovery via `env` and `path`, invoking compilers/tools
  via `process` with isolated environments, reading/writing build artifacts and
  incremental metadata via `fs` streaming handles, scanning source trees via
  globbing, and turning failures into readable diagnostics via the modules'
  `error_message` helpers. External compiler execution can begin now; a future
  build graph/scheduler can layer on top of the synchronous process API.

## 8. Benchmark baseline

`benchmarks/system_foundations/` contains a repeatable benchmark and
`results.json`. It measures 8 MiB streaming versus whole-file reads, recursive
walk over 300 files, single and multi-pattern globbing (shared cache versus
separate calls), and 20,000 path normalization calls. See its `README.md` for
method and interpretation. Measured values are machine-dependent; the important
trade-off is that streaming reads keep memory bounded while whole-file reads are
faster for small files, and `glob_many` avoids repeating directory traversal for
overlapping patterns.

`benchmarks/io_process/` measures the standard-stream and process facilities:
redirected stdout/stderr small, large and repeated write throughput, process
startup and exit-code propagation, small capture overhead, large simultaneous
stdout/stderr capture, and Micro-Phase 18 memory modes (`capture-memory`,
`stream-memory`, `file-memory`) with Windows peak working-set measurements. It
records correctness flags, byte counts, and timings in
`benchmarks/io_process/results.json`; see its `README.md` for workload and
interpretation details. The measured results are machine-dependent.

## 9. Platform Abstraction and Portable Code (1.134-beta)

The system modules above remain the portable runtime surface over the Windows
and POSIX backends. The `1.134-beta` platform architecture adds compile-time
tools for code that must adapt per target without giving up that surface:

- `@cfg(os("windows"))`, `@cfg(arch("..."))`, `@cfg(abi("..."))`,
  `@cfg(endian("..."))`, `@cfg(capability("..."))`, `host_os(...)`,
  `host_arch(...)`, `triple(...)` and the `all`/`any`/`not` combinators
  exclude declarations or imports from the AST before resolution. Use them to
  guard Win32 imports or declarations that only exist on one target. See
  [compiler/conditional-compilation.md](compiler/conditional-compilation.md).
- Platform builtins (`target_os()`, `host_os()`, `has_capability("...")`,
  ...) fold to constants in `const`, `static_assert`, comptime code and
  runtime expressions; `import platform;` wraps the common ones as `comptime`
  functions (`is_windows()`, `supports_terminal()`, `pointer_bits()`,
  `path_separator()`, `line_ending()`, ...). See
  [compiler/target-model.md](compiler/target-model.md) and
  [platform.md](platform.md).
- Capabilities describe what the target can provide independently of its OS
  identity. Windows targets advertise 14 capabilities including `terminal`;
  Linux targets advertise 13 and omit `terminal`
  (`lib/std/terminal.nrqba` is fully guarded with
  `@cfg(capability("terminal"))`). `--capability=+name`/`-name` adjusts the
  compile-time contract for one invocation without changing the target. See
  [compiler/capability-model.md](compiler/capability-model.md).
- `nirqoba target` prints the resolved target, host, capability set and
  whether executable linking is supported; `--target-profile=explicit
  --target x86_64-unknown-linux-gnu` lets a Windows host check Linux branches
  and emit Linux IR/ELF objects, while cross-target executable linking is
  rejected (`NRQ5015`). See
  [compiler/cross-compilation.md](compiler/cross-compilation.md).
- Win32 modules under `lib/win32/` stay OS-specific and are searched only for
  Windows targets; keep them behind a portable `@cfg` facade as shown in
  [compiler/platform-abstraction.md](compiler/platform-abstraction.md) and
  [portable-programming.md](portable-programming.md).

These facilities were validated on Windows x64 for `1.134-beta`. Linux native
validation is deferred and recorded in `TODO_FOR_LINUX.md`; the historical
Linux and Windows contract notes in this guide are unchanged.


## 7. `1.143-beta` Unicode, FFI, timing, I/O and cleanup foundations

`1.143-beta` added reusable system-programming foundations without turning
Nirqoba into a TUI framework:

- **Unicode (`import unicode;`)** — strict UTF-8 validation/decode/encode,
  UTF-16 surrogate-pair support, UAX #29 extended grapheme clusters (Unicode
  15.1.0, GB3–GB13 including GB9c), terminal display width and safe slicing.
  See [unicode.md](../stdlib/unicode.md).
- **Windows FFI/ABI** — `@repr(C)`, `__stdcall`/`__cdecl`, pointers and
  out-pointers, fixed-width integers, opaque handles, UTF-16 buffers,
  capture-free callbacks and native `GetLastError` retrieval validated through
  real compiled Windows x64 probes. See [ffi-abi.md](ffi-abi.md).
- **Timing (`import time;`)** — monotonic nanosecond clock, high-resolution
  `sleep_us`, overflow-saturating deadlines, remaining/elapsed helpers and
  timeout-aware `WaitForSingleObject`-backed handle waits. See
  [timing.md](timing.md).
- **I/O ordering** — `Terminal` ANSI helpers now share the unbuffered
  `io.write_stdout` path; see [io.md](../stdlib/io.md) section 6.
- **Cleanup** — audited `Drop`/`defer`/ownership guarantees, `Terminal` raw
  mode rollback and `Drop`, and native handle leak checks. See
  [cleanup.md](cleanup.md).
- **Terminal contracts and NirqoTUI** — Windows-only legacy terminal contract
  and framework boundary in [terminal-contracts.md](terminal-contracts.md) and
  [nirqotui-integration.md](nirqotui-integration.md). Linux terminal/POSIX
  backend work remains deferred in [TODO_FOR_LINUX.md](../TODO_FOR_LINUX.md).
