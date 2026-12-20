# Nirqoba TODOs and Known Limitations

This file records capabilities that are intentionally not complete in the
current checkout. It was created in V2 Micro-Phase 6 (`1.014-beta`) to record
the exact portability and validation gaps instead of claiming platform support
that has not been implemented or tested.

## Linux and macOS runtime backends (Micro-Phase 6 portability gap)

**Status:** not implemented and not validated. The compiler/runtime in this
checkout is Windows-only: runtime translation units use `_windows.cpp` names
and `#error` guards on non-Windows targets. The public standard modules
(`lib/std/io.nrqba`, `lib/std/process.nrqba`, and the existing system modules)
are written without Win32 handle types, but the runtime C ABI they call has no
POSIX implementation.

**Missing implementation:**

- **Standard streams (`runtime/include/nirqoba/runtime/io.h`)**:
  - Implement `nrq_io_write_stdout` and `nrq_io_write_stderr` for POSIX using
    `write(2)` on `STDOUT_FILENO`/`STDERR_FILENO`.
  - Loop until all bytes are written, handling partial writes and `EINTR`;
    report failures (including `EPIPE`) as non-zero status without terminating
    the process.
  - Preserve empty-string success as a no-op and define closed/invalid
    descriptor failure behavior consistent with Windows.
  - Serialize each stream with its own mutex so one call's bytes are contiguous
    and stdout/stderr do not block each other.
- **Process runtime (`runtime/include/nirqoba/runtime/process.h`,
  `runtime/src/process_windows.cpp` reference)**:
  - Implement command builder, argument vector storage, environment
    inherit/replace/overrides, working directory, stdio inherit/null/pipe
    modes, and direct execution without a shell (`fork`+`execvp`/`execve` or
    `posix_spawn` with explicit argv; never a shell command string).
  - Create independent stdout/stderr pipes and drain both concurrently without
    deadlock for large simultaneous output (reader threads or a proven
    event/poll loop), preserve exact output bytes, and support stdin pipe
    feed/close.
  - Waitpid/reap, map exit codes and abnormal/signal termination to
    `ExitStatus`, support running checks, explicit termination, and
    deterministic cleanup on every path including `Drop`.
  - Map native startup errors to the existing `SpawnError` categories
    (`ProgramNotFound`, `PermissionDenied`, `InvalidWorkingDirectory`,
    `IoError(code)`) with documented errno/status mappings, while keeping the
    existing `Command.spawn()` `Result<Process, int>` codes documented per
    backend.
  - Map `run()`'s NUL stdin behavior, argument/environment UTF-8 handling, and
    Unicode working directory semantics to POSIX equivalents.
- **Other system runtime primitives:** environment (`env_windows.cpp`),
  filesystem/streaming handles (`fs.cpp`, `file_windows.cpp`), globbing
  (`glob_windows.cpp`), entry argument parsing (`args_windows.cpp`), and
  low-level system calls need POSIX backends (or conditional compilation) for
  Linux/macOS builds of the compiler and runtime. `runtime/CMakeLists.txt`
  and `compiler/` build configuration must select those sources on non-Windows
  hosts.
- **Platform validation:** establish reproducible Windows, Linux, and macOS
  build/test procedures; add platform CI or documented local commands; run the
  unit suite, integration suite (including `std_io_api`, `std_io_redirect`,
  `std_process_run`, `std_process_api`), and memory-model suite on each claimed
  platform. None of the Linux/macOS checks have been run here.

**Affected public APIs:** `io.write_stdout`, `io.write_stderr`,
`process.Command` (`new`, `arg`, `args`, `working_directory`,
`inherit_environment`, `set_env`, `remove_env`, `set_stdio`, `spawn`, `run`),
`process.Process` (all methods), `process.Output`, `process.SpawnError`,
`process.run`, `process.current_executable`, `process.error_message`, and the
existing `env`/`fs`/`path`/`glob` system modules through their runtime calls.

**Validation requirements:** Windows validation is recorded in
`docs/io.md` and the Phase 6 report. Linux and macOS must not be reported as
supported or passed until the backends above exist, compile, and pass the
reproducible test procedures.

## Windows installer executable rebuild (packaging validation gap)

**Status:** the staged package, `payload.bin`, and the custom UI installer
(`build_installer_ui.bat` -> `NirqobaSetup.exe` / `NirqobaSetup_x86_64.exe`)
were regenerated and verified from the current `1.014-beta` compiler build. The
packed payload embeds the current compiler, runtime libraries,
`process.nrqba`, and `io.nrqba` byte-for-byte. The separate Inno Setup script
(`windows_installer/build_scripts/build_installer.bat` ->
`nirqoba-setup.exe`) was not rebuilt because `ISCC.exe` (Inno Setup 6) is not
installed in this environment; that script returns exit code 3 when `ISCC.exe`
is missing.

**Required validation:** install Inno Setup 6, run
`build_installer.bat` against the regenerated
`windows_installer/dist/package`, and verify the resulting Inno Setup installer
contains the current compiler, runtime libraries, and standard modules
including `process.nrqba` and `io.nrqba`.

## Process output text and embedded NUL bytes

**Status:** `Process.stdout_text()` / `stderr_text()` and `process.Output`
strings preserve invalid UTF-8 byte sequences (no transcoding), but Nirqoba's
string consumer boundary is NUL-terminated, so embedded NUL bytes truncate text
accessors. Exact binary output including NUL is available through
`Process.stdout_bytes()` / `Process.stderr_bytes()` after `Command.spawn()`;
`process.run()` currently returns text fields only. Documented in
`docs/io.md`; a future API addition could expose owned byte lists in
`Output` if callers need exact binary capture through the one-shot helper.

## Altair integration

**Status:** intentionally out of scope for this repository phase. The contract
for a separate Altair task is documented in `docs/io.md` section 4; Altair was
not modified, no build graph or shell engine was added, and Phase 4 archive,
compression, and import-resolution work was preserved.

## Networking, TLS, URL and HTTP (Micro-Phase 7 gaps and deferred work)

**Status:** implemented and tested on Windows x64 in `1.018-beta`. The items
below are not complete and must not be reported as supported.

### Platform coverage

- **Linux backend unvalidated:** `runtime/src/net_linux.cpp` implements POSIX
  DNS, TCP, listeners, UDP and the legacy socket ABI, but it was not compiled
  or run on this Windows-only host. Build and run the unit, integration
  (including all `std_http_*`, `std_net_api`, `std_tls_api`), memory-model and
  benchmark suites on Linux before claiming support. Verify CMake sources and
  `-lpthread`/POSIX feature flags as needed.
- **macOS backend missing:** no Darwin implementation of the portable network
  ABI exists, and the POSIX file has not been validated for macOS. Implement a
  native backend (and TLS via Secure Transport or another native facility with
  verification on by default) before claiming macOS support.
- **POSIX TLS unsupported:** `net_linux.cpp` returns `nrq_tls_supported() == 0`
  and `NRQ_NET_ERR_UNSUPPORTED` for TLS. Implement a native verified TLS backend
  (with system trust store and custom-CA-only mode, chain + hostname
  verification, TLS 1.2/1.3 minimum, no insecure toggle) and validate it with
  the existing TLS/HTTPS fixtures before enabling TLS on POSIX.

### Protocol and API limitations

- **Blocking-only, no cancellation:** all DNS, connect, read, write, TLS and
  HTTP operations are blocking. There is no async runtime integration or
  cancellation token. Add cancellation/async support only with a defined
  ownership and shutdown model.
- **DNS timeout granularity:** resolver calls are synchronous and bounded only
  by OS resolver behavior; connect/read/write timeouts do not cancel an
  in-progress DNS lookup. Add interruptible resolution or document a supported
  timeout strategy if required.
- **HTTP scope:** HTTP/1.1 only. No HTTP/2, HTTP/3, WebSocket upgrade, proxy
  support, authentication helpers, cookies, content decompression, or request
  transfer encoding (client chunked upload). Only `Connection: close`, one
  connection per request; no keep-alive reuse or connection pooling.
- **Interim responses:** 1xx responses (including `100 Continue`) are rejected
  as `ProtocolError`. Support or configurable handling is deferred.
- **TLS revocation and hardening:** the Windows chain policy does not enable
  online CRL/OCSP revocation checks; no certificate pinning or client
  certificates are supported. Add revocation policy and optional pinning only
  as explicit, verification-preserving APIs.
- **Default trust configuration:** system trust behavior is documented for
  Windows only. TLS `ClientConfig` contains owned `ca_pem` text and must be
  passed by borrow; copying it by value aliases the owned buffer.
- **UDP datagram limits:** best-effort only; no reliability/order guarantees.
  Oversized receive payload behavior differs by platform (Windows reports an
  I/O error). Document or normalize platform behavior if portable truncation
  reporting is needed.
- **HTTP limits/error detail:** `Request.create` currently returns
  `InvalidUrl(0)` rather than preserving the specific `url.UrlError`. Preserve
  detailed URL error codes in a future revision if callers need them.
- **Altair:** not implemented. Only the reusable HTTP/streaming/TLS foundation
  and integration contract in `docs/networking.md` are provided; registry,
  retries/resume, checksum/signature policy, concurrency and packaging remain
  future work.
- **Security assurance:** tests cover controlled local servers and malformed
  responses, but there is no fuzzing campaign, long-duration stress test, or
  third-party interoperability matrix yet. Add fuzzing for URL/HTTP parsers and
  broader negative tests before relying on the stack for hostile networks.
- **Benchmark validation:** loopback benchmark numbers are single-machine
  observations with Python test servers and show large run-to-run variance on
  this host (for example TCP large echo 685 vs 648 MiB/s across two
  `1.018-beta` runs, and an earlier idle-host run reported 1,045 MiB/s). Use
  repeated runs or medians and validate on other platforms before quoting
  performance claims.
