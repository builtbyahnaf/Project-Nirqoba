# Phase 06 Report — Standard Stream I/O and One-Shot Process Execution

## 1. Phase Overview

- **Phase identifier:** Phase 6 (V2 Micro-Phase 6)
- **Phase title:** Explicit standard-stream writes, structured one-shot process execution, and process-module distribution fix
- **Implementation date:** 2026-12-19
- **Status:** PASS (Windows validated; Linux/macOS gaps recorded in `TODO.md`)
- **Release label:** `1.011-beta` -> `1.014-beta` (numeric CMake project version unchanged at `0.431.0`)
- **Objective:** Add portable explicit stdout/stderr writing (`io.write_stdout`/`io.write_stderr`), add a complete one-shot `process.run`/`Command.run()` API over the existing process runtime, resolve and document why the Altair environment reported `error[NRQ3028]: module 'process' not found`, validate/tests/benchmark/document the result without modifying Altair, and leave an accurate record of remaining platform and packaging limitations.
- **Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

## 2. Scope

### Features required

- Explicit, platform-neutral standard-stream writing without `print` newline/formatting behavior, without shell interpretation, with exact bytes, success/failure reporting, and documented buffering/concurrency/error semantics.
- Complete one-shot process execution API with captured stdout/stderr, exit code propagation, structured startup errors, working directory and environment support, deadlock-safe simultaneous output capture, stdin isolation, and deterministic cleanup.
- Preserve and reuse the existing process runtime rather than duplicating process code or adding a second process subsystem.
- Investigate and resolve the packaged-distribution cause of Altair's `NRQ3028` for `import process;`; do not modify Altair, but document the integration contract for `src/platform/console.nrqba` and `src/platform/process.nrqba`.
- Windows primary-platform validation; record missing Linux/macOS runtime backends and validation work honestly in `TODO.md` instead of claiming cross-platform support.
- Unit, integration, independent Python verification, memory-model cleanup tests, reproducible benchmark, documentation, version log, phase report, and final release-label bump with unchanged numeric project version.
- Preserve existing Phase 4 archive/compression/import work and unrelated uncommitted work.

### Features implemented

- `lib/std/io.nrqba`: `write_stdout` / `write_stderr` over new runtime C ABI `nrq_io_write_stdout` / `nrq_io_write_stderr` implemented in `runtime/src/io_windows.cpp`.
- `lib/std/process.nrqba`: added `SpawnError`, `Output`, startup-error classification, `Command.run()`, and free `process.run(borrow ptr Command)` over the existing `CreateProcessW` runtime and concurrent pipe-reading `Process` implementation.
- Stale distribution root-caused and regenerated: staged package, `payload.bin`, and custom UI installer rebuilt and verified against the current compiler.
- 3 new unit tests, 3 positive integration fixtures (one with an independent Python verifier), 1 memory-model cleanup fixture, benchmark harness/baseline, user docs, `TODO.md`, version log entry, and this report.

### Features intentionally excluded

- Altair implementation or modifications to any Altair repository files; only the future integration contract is documented.
- POSIX/Linux/macOS runtime backends; the repository runtime is Windows-only and the missing implementation/validation requirements are recorded in `TODO.md`.
- New shell abstraction, command-string execution, build graph, scheduler, or process-task integration; `run()` executes explicit argv directly and does not invoke a shell.
- Exact binary output including embedded NUL bytes through `process.run()`; text fields naturally stop at NUL because Nirqoba string boundaries are NUL-terminated. Exact bytes remain available through existing `Process.stdout_bytes()`/`stderr_bytes()` after `Command.spawn()` and are documented.
- Inno Setup installer rebuild (`ISCC.exe` is not installed in this environment); the custom UI installer path was rebuilt and verified instead, and the Inno gap is recorded in `TODO.md`.

## 3. Architecture and Design

### Design decisions

- **Thin standard module over runtime ABI:** `lib/std/io.nrqba` only declares the runtime functions and wraps status codes as `bool`. All OS behavior lives in `runtime/src/io_windows.cpp`, keeping OS-specific handles out of public modules and enabling a future POSIX backend behind the same declarations.
- **No userspace buffering:** each call obtains the standard handle and writes all bytes through `WriteFile` before returning. There is no flush API because there is no user-space buffer; each successful call has handed all bytes to the OS (the OS/console/filesystem may retain its own buffering).
- **Complete-write loop with zero-progress guard:** partial `WriteFile` completions on pipes/large buffers are retried until all bytes are written; zero progress returns `ERROR_WRITE_FAULT` instead of looping forever; lengths above `0x7fffffff` are split into chunks; `len < 0` or null data with positive length returns `ERROR_INVALID_PARAMETER`; empty writes return success before handle validation.
- **Per-stream serialization:** each standard stream has its own runtime `std::mutex` so one call's bytes are contiguous, stdout and stderr do not block each other, and racing call order is unspecified. Built-in `print`/`panic`/assert paths are not serialized with these locks and this is documented.
- **One-shot API layered on existing runtime:** `Command.run()` configures stdin null and stdout/stderr pipes on the existing builder, calls existing `spawn()`, `wait()`, `exit_status()`, `stdout_text()` and `stderr_text()`. No new process runtime symbols or duplicate reader-thread machinery were introduced; the existing concurrent reader-thread drain prevents large simultaneous-output deadlock.
- **Structured startup errors:** `SpawnError` classifies Win32 runtime codes 2/3 as `ProgramNotFound`, 5 as `PermissionDenied`, 267 as `InvalidWorkingDirectory`, and reports all other startup/pipe/wait failures as `IoError(code)`. Non-zero child exit codes are successful executions (`Ok(Output)` with the actual code).
- **Owned output strings:** `Output.stdout` and `Output.stderr` are `string_owned`; normal CDMM scope cleanup releases them. The runtime captures raw bytes without UTF-8 transcoding; invalid UTF-8 is preserved, while text accessors truncate at embedded NUL.
- **Distribution diagnosis over code changes:** the `NRQ3028` report came from a stale staged package, not a compiler module-resolution bug. The existing `stage_package.ps1` already copies all of `lib/std` recursively, so the fix was regenerating the distribution and strengthening verification, not duplicating or registering the process module.

### Relevant interfaces

- `io.write_stdout(string text) -> bool`, `io.write_stderr(string text) -> bool`.
- Runtime: `nrq_io_write_stdout(const char* data, int64_t len)`, `nrq_io_write_stderr(const char* data, int64_t len)` in `runtime/include/nirqoba/runtime/io.h`.
- `process.SpawnError { ProgramNotFound, PermissionDenied, InvalidWorkingDirectory, IoError(int) }`.
- `process.Output { int exit_code; string_owned stdout; string_owned stderr; }`.
- `process.Command.run() -> Result<Output, SpawnError>` and free `process.run(borrow ptr Command) -> Result<Output, SpawnError>`.
- Existing `process.Command.spawn()`, `Process`, `ExitStatus`, stdio constants, and `Command`/`Process` methods remain compatible.

### Compiler/runtime interactions

- `runtime/src/io_windows.cpp` adds the new standard-stream entry points alongside existing print/input runtime functions. `runtime/src/runtime_buffers.cpp` or other runtime buffers are not involved in `io` writes; bytes go directly to `WriteFile`.
- `process` additions are pure Nirqoba wrapper code; the underlying `process_windows.cpp` runtime was not changed in this phase.
- `tests/run_tests.py` needed no changes; the new fixtures use the existing auto-discovery and `"cwd"` support.

### Architecture changes and justification

- New runtime C ABI pair for explicit standard streams and a new thin `io` standard module. This keeps platform logic isolated and allows POSIX implementations later without changing public modules.
- New structured types and wrapper methods in `process.nrqba`. Existing low-level streaming API remains untouched for callers needing stdin pipes, incremental snapshots, termination, or byte-exact capture.

## 4. Implementation Details

### Standard-stream runtime (`io.h`, `io_windows.cpp`)

- `write_standard_stream` validates length/pointer, takes the stream mutex, calls `GetStdHandle` on every call (so `SetStdHandle`/redirection changes are observed), rejects null/`INVALID_HANDLE_VALUE` with `ERROR_INVALID_HANDLE`, and loops over at most `0x7fffffff`-byte chunks using the existing `write_all` helper.
- `write_all` loops on `WriteFile`; on failure returns `GetLastError()`; when a successful call reports zero bytes written it returns `ERROR_WRITE_FAULT`.
- Empty strings return success before mutex/handle access, matching the documented no-op-on-closed-handle behavior.
- `lib/std/io.nrqba` passes `text` and `text.length as int64`; `text` is already passed as a byte pointer by the runtime FFI. Any non-zero status becomes `false`.

### One-shot process execution (`lib/std/process.nrqba`)

- `classify_spawn_error(int code)` maps runtime error codes to `SpawnError` variants.
- `Command.run()` sets stdio modes on `self` in order (stdin null, stdout pipe, stderr pipe), returning `Err(classify_spawn_error(...))` if configuration fails. It then calls `spawn()`; startup errors are classified. On success it calls `wait()`, reads `exit_status()`, reads `stdout_text()`/`stderr_text()`, and returns `Ok(Output)`.
- Failures during stdio configuration, spawn, wait or exit-status return structured errors; the spawned `Process` is a scope-owned value whose `Drop` releases handles and joins readers when leaving scope. The final fallback return satisfies compiler control-flow analysis and is unreachable after the exhaustive switch.
- `process.run(&command)` simply calls `command.run()`, preserving the same semantics.
- The builder keeps arguments, working directory, environment inheritance/overrides/removals set before `run()`. `run()` overrides any previous `set_stdio` choice because one-shot capture semantics require null stdin and separate pipes.
- Concurrent stdout/stderr draining is inherited from the existing `Process` reader threads and was exercised with simultaneous 153,600-byte-per-stream output in `std_process_run` and 512 KiB per stream in the benchmark.

### Distribution root-cause investigation and fix

- **Symptom reproduced:** `windows_installer/dist/package/bin/nirqoba.exe --version` reported `Nirqoba version 1.0-stable`; running `check` on a temporary program containing `import process;` from an unrelated directory produced `error[NRQ3028]: module 'process' not found in the project's 'src' tree or its path dependencies`. The development compiler `build/msvc-dev/bin/nirqoba.exe` resolved the same import.
- **Cause:** `windows_installer/dist/package` and `windows_installer/assets/nirqoba.exe` were last written on 2026-12-12 (compiler `1.0-stable`). The staged `lib/std` tree contained 16 modules and no `process.nrqba` (and lacked later modules such as `archive`, `compression`, `hash`, `glob`, `toml`, `io`). `stage_package.ps1` copies all of `lib/std` recursively and the compiler resolves modules from `<exe_dir>/../lib/std` plus `--module-path`; there was no missing registration or recursive-copy defect.
- **Fix and verification:** regenerated the staged package with `stage_package.ps1 -Configuration RelWithDebInfo`, refreshed `windows_installer/assets/nirqoba.exe` and runtime libraries, and rebuilt the payload/installer with `build_installer_ui.bat`. The first installer rebuild attempt was detected as still containing the stale compiler/runtime because staged files had not been refreshed; after refreshing the package assets directly and re-running the build script, the final payload contained 125 files (100.94 MB) and was parsed and byte-compared against the current build:
  - `bin\nirqoba.exe` equals `build/msvc-dev/bin/nirqoba.exe` (version `1.014-beta`);
  - `lib\nirqoba_runtime.lib` and `nirqoba_runtime_debug.lib` equal current build libraries;
  - `lib\std\process.nrqba` and `lib\std\io.nrqba` equal repository files;
  - the rebuilt `NirqobaSetup.exe` contains the payload bytes and was copied to `NirqobaSetup_x86_64.exe`.
- Running the packaged compiler from an unrelated temporary directory reported `1.014-beta` and compiled/ran a program importing `io` and `process`, producing `pkg-process=7` and `pkg-io-ok` (exit 0).
- The separate Inno Setup path (`build_installer.bat` / `nirqoba-setup.exe`) was not rebuilt because `ISCC.exe` is absent; recorded in `TODO.md`.

### Data structures, memory and ownership

- `Output` owns its `stdout` and `stderr` strings. `Command.run()` stores results returned from the process text accessors, which allocate owned copies; the `Process` and its runtime buffers are released after scope exit.
- Memory-model fixture `tests/memory_model/std_io_process_cleanup` runs 16 empty `io.write_stdout`/`io.write_stderr` rounds and 4 self-child `process.run()` rounds, then prints `file.text_live_count()` and expects `0`, verifying repeated cycles release owned output/intermediate strings.
- `io` writes do not allocate on the Nirqoba heap; runtime mutexes are static objects with process lifetime.
- Native handles: existing `Process` owns and closes process/pipe handles and joins reader threads; `run()` does not leak handles on success or failure paths.

### Limitations

- Linux/macOS POSIX backends for `io` and process runtime are not implemented or validated; requirements are detailed in `TODO.md`.
- `process.run()` returns text fields only; embedded NUL bytes truncate them. Use `Command.spawn()` plus `Process.stdout_bytes()`/`stderr_bytes()` for exact binary capture.
- Sitting in `run()` waits for completion; no timeout or cancellation parameter is provided (callers can use `Command.spawn()` + `Process.terminate()` for long-running control).
- Standard-stream writes do not coordinate with built-in `print`/`panic`/assert output and racing ordering between threads is unspecified.

## 5. Modified Files

### Created

- `lib/std/io.nrqba` — new standard module exposing explicit `write_stdout`/`write_stderr` with documented semantics, concurrency, buffering and platform contract; declares runtime FFI functions and maps status to `bool`.
- `docs/io.md` — full user and technical reference for `io` and `process.run`, memory/ownership rules, distribution root cause, Altair integration contract, validation summary, and limitations.
- `TODO.md` — explicit portability gaps (Linux/macOS runtime backends and validation), Inno Setup installer rebuild gap, embedded-NUL text limitation, and Altair out-of-scope note.
- `tests/unit/io_test.cpp` — GoogleTest coverage for exact bytes/embedded NUL/Unicode, empty/invalid/negative/null cases, 1 MiB slow-reader pipe complete-write loop, and per-stream concurrent serialization.
- `tests/integration/positive/std_io_api/{main.nrqba,expect.json}` — exact stdout/stderr bytes, empty writes, multiline, no-trailing-newline, Unicode, stream separation.
- `tests/integration/positive/std_io_redirect/{main.nrqba,expect.json,verify_redirect.py}` — redirected-file exact bytes, large simultaneous stdout/stderr source bytes, closed-handle behavior, task-concurrent writes; Python script independently verifies byte streams and contiguous blocks.
- `tests/integration/positive/std_process_run/{main.nrqba,expect.json}` — 63 correctness checks covering success/non-zero exit, structured spawn errors, argument boundaries, environment inheritance/overrides/removal, Unicode working directory, large simultaneous output, stdin EOF, invalid UTF-8 preservation, raw bytes through `spawn()`, repeated runs and cleanup.
- `tests/memory_model/std_io_process_cleanup/{main.nrqba,expect.json}` — repeated `io` empty writes and self-child `process.run()` cleanup fixture expecting `file.text_live_count() == 0`.
- `benchmarks/io_process/main.nrqba` — benchmark program with self-child modes for redirected stdout/stderr write phases and process startup/capture phases.
- `benchmarks/io_process/run_benchmark.py` — compiles with `-O2`, runs modes with measured stream redirected to files, validates all correctness/byte-count flags and writes `results.json`.
- `benchmarks/io_process/README.md` — workload, method, flags and interpretation notes.
- `benchmarks/io_process/results.json` — recorded baseline for `1.014-beta` on the current machine.
- `reports/phase-06-micro.md` — this report.

### Modified

- `runtime/include/nirqoba/runtime/io.h` — declared `nrq_io_write_stdout` / `nrq_io_write_stderr` with exact-byte, empty-no-op, error-return, unbuffered and per-stream serialization contract comments.
- `runtime/src/io_windows.cpp` — implemented standard-stream complete-write helpers, per-stream mutexes, handle validation and zero-progress guard.
- `lib/std/process.nrqba` — added `SpawnError`, `Output`, `classify_spawn_error`, `Command.run()`, and free `run(borrow ptr Command)`.
- `tests/CMakeLists.txt` — registered `unit/io_test.cpp` in `nirqoba_unit_tests`.
- `tests/memory_model/README.md` — added `std_io_process_cleanup` row.
- `docs/system-programming.md` — documented `io` layer, `run`/`Output`/`SpawnError`, runtime ABI additions, updated cross-platform contracts and validation/limitations.
- `docs/SYNTAX_GUIDELINES.md` — updated section 19.14 with `io` and new process APIs and refreshed verification status/counts to `1.014-beta`, 742 unit / 1,149 integration-memory.
- `docs/CODING_AGENTS.md` — added `docs/io.md` companion link.
- `docs/VERSION_LOG_v2.md` — added `1.014-beta` release section covering all Micro-Phase 6 changes, root cause and verification.
- `README.md` — updated repository tree (`io` module, test counts), quick-start test counts and documentation index (`io.md`, `TODO.md`, system-programming description).
- `CMakeLists.txt` — release label changed `1.011-beta` -> `1.014-beta` in the final release commit; numeric project version remains `0.431.0`.

### Deleted

- No project files deleted. Generated root directories `nrq_glob_tree_filters/` and `nrq_glob_tree_patterns/` produced by the pre-existing glob unit tests during validation were removed. Pre-existing untracked `project_context/SECURITY_ENGINEERING.md` was left untouched.

## 6. Language/API Changes

### New syntax

- No new keyword or grammar production. `import io;` uses the existing module import syntax.

### Changed syntax / semantics

- No change to existing `process.Command`/`Process` semantics. `Command.run()` intentionally overrides prior `set_stdio` selection on the builder to enforce stdin-null and separate stdout/stderr pipes.
- Standard-stream writes are explicit `io` function calls; built-in `print` behavior is unchanged.

### New APIs

- `lib/std/io.nrqba`: `write_stdout(string) -> bool`, `write_stderr(string) -> bool`, backed by runtime `nrq_io_write_stdout(const char*, int64_t)` and `nrq_io_write_stderr(const char*, int64_t)`.
- `lib/std/process.nrqba`: `enum SpawnError { ProgramNotFound, PermissionDenied, InvalidWorkingDirectory, IoError(int) }`; `struct Output { int exit_code; string_owned stdout; string_owned stderr; }`; `Command.run() -> Result<Output, SpawnError>`; free `run(borrow ptr Command) -> Result<Output, SpawnError>`.

### Changed APIs

- None of the existing APIs were removed, renamed or signature-changed. Existing `Command.spawn()` still returns `Result<Process, int>` with platform error codes and supports streaming/termination/binary output.

### Compatibility implications

- Existing programs importing `process` continue to compile and run; `std_process_api` remains green.
- Existing runtime C ABI is extended with two new symbols; previous symbols are unchanged.
- Release label changes to `1.014-beta`; numeric CMake version remains `0.431.0`.
- `process.run()` captures text fields; callers needing embedded NUL/full binary use `spawn()` bytes APIs (documented).
- No Altair files or language imports were changed; its future migration contract is documented in `docs/io.md` section 4.

## 7. Testing

### Test categories

- **Unit tests:** C++ GoogleTest (`IoTest.*` plus all existing runtime/compiler tests).
- **Integration positive fixtures:** `std_io_api`, `std_io_redirect`, `std_process_run`; existing `std_process_api` regression remains included.
- **Independent verification:** `std_io_redirect/verify_redirect.py` uses Python `subprocess` and binary comparisons to verify redirected stdout/stderr files, large simultaneous output streams, closed handle behavior, and contiguous concurrent blocks.
- **Memory-model fixtures:** `std_io_process_cleanup` plus existing ownership/borrow/GC suites.
- **Benchmark harness:** `benchmarks/io_process/run_benchmark.py` compiles with `-O2`, checks every write success and byte count, validates all flags, and records metrics.
- **Packaging validation:** payload parser script byte-compares embedded files against current build and runs packaged compiler from unrelated directory.

### Commands

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Configuration RelWithDebInfo
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts\test.ps1 -Configuration RelWithDebInfo -SkipBuild
& build\msvc-dev\tests\nirqoba_unit_tests.exe
python benchmarks\io_process\run_benchmark.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File windows_installer\build_scripts\stage_package.ps1 -Configuration RelWithDebInfo
cmd.exe /c "cd /d \"D:\Actual Project Files\Project Nirqoba\" && windows_installer\build_scripts\build_installer_ui.bat"
```

### Environment

- Windows `win32`, AMD64; PowerShell/MSVC C++20, `RelWithDebInfo`, LLVM/MLIR `23.1.4`.
- Compiler under test: `build/msvc-dev/bin/nirqoba.exe`, `Nirqoba version 1.014-beta`.
- Benchmark host: Intel64 Family 6 Model 154 Stepping 4, 12 logical CPUs; Python standard library used by verification/benchmark scripts.

### Expected and actual results

| Suite / Check | Expected | Actual | Status |
|---|---|---|---|
| Build (`RelWithDebInfo`) | success | succeeded; compiler reports `Nirqoba version 1.014-beta` | PASS |
| C++ unit tests | all pass | 742/742 passed, exit 0; ctest 1/1 Passed | PASS |
| Integration + memory-model suite | all pass | 1,149/1,149 passed, 0 failed, 0 skipped, exit 0 (`std_io_api`, `std_io_redirect`, `std_process_run`, `std_process_api`, `std_io_process_cleanup` all PASS) | PASS |
| `std_io_redirect` Python verification | `redirect_ok` | passed inside suite | PASS |
| Memory cleanup | `file.text_live_count() == 0` | expected `true`, `true`, `0`; passed | PASS |
| Benchmark harness | all flags 1/byte checks pass | all flags `1`, exit 0, `results.json` written | PASS |
| Packaged distribution | current compiler/modules included; imports work from unrelated cwd | payload 125 files byte-matched; packaged compiler reports `1.014-beta`, program imports `process`/`io` and runs exit 0 | PASS |
| Custom UI installer | rebuilt with current payload | `NirqobaSetup.exe` rebuilt, payload bytes embedded and copied to `NirqobaSetup_x86_64.exe` | PASS |
| Linux/macOS build/tests | not applicable (Windows-only runtime) | not run; missing implementation recorded in `TODO.md` | NOT RUN (documented) |

### Failed or skipped tests

- No test failures or skips in the final validation runs.
- During packaging validation, the pre-existing staged package was confirmed stale and reproduced `NRQ3028`; the first rebuilt installer attempt was caught still containing a stale package compiler/runtime, corrected by refreshing assets and rebuilding, and the final payload was byte-verified. The Inno Setup installer build was skipped because `ISCC.exe` is absent, and is recorded in `TODO.md`; Linux/macOS tests were not run because no POSIX backend exists.

## 8. Performance

### Benchmark methodology

- `python benchmarks\io_process\run_benchmark.py` compiles `benchmarks/io_process/main.nrqba` once with `--out-dir` and `-O2` using the development compiler, then executes the produced executable in three modes:
  - `io-write`: 20,000 writes of 16 bytes (320,000 bytes), 256 writes of 64 KiB (16,777,216 bytes), and 50,000 one-byte writes, with stdout redirected to a file and metrics emitted to stderr.
  - `io-stderr`: same workloads with stderr redirected to a file and metrics emitted to stdout.
  - `process`: 40 self-child runs exiting 17, 40 self-child runs capturing small stdout/stderr through `run()`, and 10 runs capturing 512 KiB on both stdout and stderr simultaneously (5,242,880 bytes per stream total).
- Small/large phases include an unmeasured warm-up. Every phase verifies write success and captured byte counts; metrics are wall-clock `time.monotonic_ms` integers and `results.json` records flags/byte counts alongside timings. Times round to milliseconds, so small-run throughput values are approximate.

### Hardware and software environment

- Compiler: `build/msvc-dev/bin/nirqoba.exe`, `Nirqoba version 1.014-beta`, `RelWithDebInfo` build, benchmark compile flag `-O2`.
- Platform: `win32`, AMD64; CPU: `Intel64 Family 6 Model 154 Stepping 4, GenuineIntel`, 12 logical CPUs.
- Run timestamp recorded in `results.json`: `2026-12-19T13:51:09.446931+00:00`.

### Results (recorded baseline)

| Workload | Calls / Runs | Bytes or payload | Time (ms) | Notes |
|---|---:|---:|---:|---|
| `io_stdout` small 16-byte writes | 20,000 | 320,000 | 34 | ~588k calls/s; ~9.4 MB/s |
| `io_stdout` large 64 KiB writes | 256 | 16,777,216 | 7 | ~2,285 MiB/s |
| `io_stdout` repeated one-byte writes | 50,000 | 50,000 | 83 | ~602 KB/s |
| `io_stderr` small writes | 20,000 | 320,000 | 32 | ~10.0 MB/s |
| `io_stderr` large writes | 256 | 16,777,216 | 7 | ~2,285 MiB/s |
| `io_stderr` repeated one-byte writes | 50,000 | 50,000 | 81 | ~617 KB/s |
| Process startup + exit 17 | 40 | - | 723 | ~18.1 ms/run |
| Process small capture via `run()` | 40 | - | 732 | ~18.3 ms/run |
| Process large simultaneous capture | 10 | 5,242,880 stdout + 5,242,880 stderr | 203 | ~20.3 ms/run |

Recorded flags: `io_stdout_unbuffered_direct_writes=1`, `io_stderr_unbuffered_direct_writes=1`, all `*_ok=1`, `process_stderr_separate_capture=1`.

### Comparison baseline and limitations

- This phase introduces its own baseline; there is no prior benchmark for `io`/`run` because the APIs are new. No claim of speedup versus native libraries or other languages is made.
- Results are machine-dependent and affected by filesystem, console/pipe buffering, antivirus filtering and process creation costs. `benchmarks/io_process/results.json` is the source of truth; see `benchmarks/io_process/README.md` for interpretation.

## 9. Known Issues

- **Linux/macOS backends absent:** `io` and process runtime have no POSIX implementations; repository runtime is Windows-only. Missing work and validation requirements are recorded in `TODO.md`.
- **Inno Setup installer not rebuilt:** `ISCC.exe` is unavailable; only the custom UI installer and staged package/payload were rebuilt and validated. Recorded in `TODO.md`.
- **Embedded NUL in `Output` text:** `process.run()` returns text strings that truncate at the first NUL; exact binary capture requires `Command.spawn()` + `Process.stdout_bytes()`/`stderr_bytes()`. Documented and recorded in `TODO.md`.
- **No timeout/cancellation on `run()`:** callers needing control must use `Command.spawn()` + `Process` methods.
- **Concurrency ordering/print coordination:** per-stream locks guarantee contiguous bytes per call, but cross-thread call order is unspecified and built-in `print` output is not serialized with `io` calls.
- **Altair remains unimplemented by design:** only the integration contract for future Altair work is documented.

## 10. Documentation Changes

- Created `docs/io.md`: API reference, exact semantics, buffering/flushing/concurrency, platform notes, process `run()` behavior/errors/output ownership, distribution root cause, Altair integration contract for `src/platform/console.nrqba` and `src/platform/process.nrqba`, validation summary and limitations.
- Created `TODO.md`: recorded Linux/macOS missing backends and validation requirements, Inno Setup rebuild gap, embedded-NUL limitation, and Altair out-of-scope status.
- Updated `docs/system-programming.md`: added `io` layer table row, `run`/`SpawnError`/`Output` signatures and behavior, runtime ABI entries, numbering-fixed cross-platform contracts, Micro-Phase 6 verification section, and benchmark reference.
- Updated `docs/SYNTAX_GUIDELINES.md`: section 19.14 lists `io` and new process APIs; header verification status now `1.014-beta`, 742 unit tests, 1,149 integration & memory-model tests.
- Updated `docs/CODING_AGENTS.md`: added `io.md` companion link.
- Updated `docs/VERSION_LOG_v2.md`: added `1.014-beta` release section with standard-stream, process, distribution root-cause, tests, benchmark and documentation changes.
- Updated `README.md`: added `io` to standard-library listing, refreshed test counts (`742` / `1,149`) in badges/tree/quick-start, added `io.md` and `TODO.md` documentation index entries.
- Updated `tests/memory_model/README.md`: added `std_io_process_cleanup` row.
- Created `benchmarks/io_process/README.md`: method, workloads, flags and interpretation notes.
- Created `reports/phase-06-micro.md` (this report).
- `project_context/AGENTS.md` was not modified; `project_context/SECURITY_ENGINEERING.md` was left untouched.

## 11. Acceptance Criteria

| Requirement | Status | Evidence |
|---|---|---|
| Explicit portable stdout/stderr write API with exact bytes, no shell, error return, documented buffering/concurrency | PASS | `lib/std/io.nrqba`, `io.h`, `io_windows.cpp`; `IoTest.*`, `std_io_api`, `std_io_redirect`+Python verifier |
| Complete one-shot process execution with captured stdout/stderr, exit code, structured errors, env/cwd/argv, deadlock-safe large output, cleanup | PASS | `SpawnError`, `Output`, `Command.run()`, `process.run`; `std_process_run` 63 checks, `std_process_api` regression, memory fixture |
| Reuse existing process runtime; no duplicate subsystem | PASS | No changes to `process_windows.cpp`; wrapper over existing `Command.spawn`/`Process` APIs |
| Resolve/report Altair `NRQ3028` module-not-found cause and fix distribution | PASS | Stale Dec 12 package root cause documented; package/payload/UI installer regenerated; packaged compiler imports `process`/`io` from unrelated cwd |
| Altair not modified; integration contract documented | PASS | No Altair files touched; `docs/io.md` section 4 contract for `console.nrqba` and `process.nrqba` |
| Windows build and validation | PASS | RelWithDebInfo build; `742/742` unit, `1,149/1,149` integration+memory, exit 0; compiler reports `1.014-beta` |
| Benchmark with recorded results | PASS | `benchmarks/io_process/` harness, README, `results.json`; all flags/correctness checks passed |
| Tests incl. negative/error/concurrency/memory cleanup | PASS | Unit/integration/memory fixtures; `std_io_process_cleanup` expects live text count 0 |
| Documentation, version log, phase report | PASS | `docs/io.md`, system-programming/syntax/agent/README/TODO, `VERSION_LOG_v2.md`, this report |
| Bump release label to `1.014-beta` last; numeric version unchanged | PASS | Final commit updates `CMakeLists.txt` label only; numeric project version remains `0.431.0` |
| Linux/macOS gaps documented rather than claimed | PASS | `TODO.md` lists exact missing backends, APIs and validation; report marks NOT RUN |
| Preserve Phase 4 work and unrelated user files | PASS | Full suite includes archive/compression/import; `project_context/SECURITY_ENGINEERING.md` untouched; Phase 4 code unchanged |
| Atomic commits, author identity, no AI trailers, no push, clean tree | PASS | 18 focused commits on `main` using configured author; no trailers; nothing pushed; only unrelated untracked `project_context/SECURITY_ENGINEERING.md` remains |

## 12. Final Verdict

**PASS**

The final tree builds with MSVC `RelWithDebInfo`, reports `Nirqoba version 1.014-beta`, passes `742/742` C++ unit tests and `1,149/1,149` integration and memory-model tests with zero failures or skips, and passes the reproducible `benchmarks/io_process` harness with all correctness flags and byte counts verified. The distribution discrepancy was root-caused to a stale staged package and fixed by regenerating, repacking and byte-verifying the staged package, payload and custom UI installer, with the packaged compiler resolving and running `import process;` and `import io;` from an unrelated directory. All requested Micro-Phase 6 capabilities are implemented and documented. Linux/macOS runtime backends and the Inno Setup installer rebuild remain explicitly unimplemented/unvalidated and are recorded in `TODO.md`; Altair was not modified.
