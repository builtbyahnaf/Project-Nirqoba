# Nirqoba Version Log

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

I, Muhammad Tahmid Ahnaf (@builtbyahnaf), am the sole author and owner of Nirqoba and
hold sole authority over its direction, architecture, language design, and every
technical or project decision. No change to the language, compiler, runtime, toolchain,
documentation, or process is authorized without my explicit approval, and every release
recorded below is made under that authority.

> Note: The changes before `Version 1.0` are recorded in a separate file, so they were intentionally left out here.

---

## Version 1.003-beta

### Summary of Changes (since `1.0-stable`)

Release label `1.0-stable` -> `1.003-beta`. Project Nirqoba V2 Micro-Phase 1:
mature Windows system-programming foundations in the standard library, runtime,
tests, benchmarks and documentation. Altair is intentionally not part of this
release.

#### Environment

- **`runtime/src/env_windows.cpp`, `runtime/include/nirqoba/runtime/env.h`** - Windows environment backend over the UTF-16 Win32 environment APIs, with a UTF-8 boundary in the runtime and explicit error mapping (missing variable `203`).
- **`lib/std/env.nrqba`** - expanded read, exists, set, remove and enumerate APIs; Unicode names and values; process-scoped semantics.

#### Filesystem

- **`runtime/src/fs.cpp`, `runtime/include/nirqoba/runtime/fs_ops.h`** - filesystem runtime migrated to Unicode Win32 APIs; copy, move, rename, append, delete, recursive tree removal, metadata, read-only control, reparse-point attribute queries, safe temporary file and directory creation, error text, and streaming file handles with explicit lifecycle.
- **`runtime/src/file_windows.cpp`** - legacy file builtins migrated to Unicode paths.
- **`lib/std/fs.nrqba`** - expanded existence, create, read, write, append, copy, move, rename, delete, directory, list, metadata, size, mtime, type, read-only, temporary, recursive walk, overwrite and streaming APIs; explicit handles and documented errors.

#### Paths

- **`lib/std/path.nrqba`** - join, normalize, absolute, relative, parent, filename, extension, stem, with_extension and is_absolute; drive roots, UNC paths, separators, `.`/`..`, spaces and Unicode; lexical normalization is documented separately from canonicalization.

#### Globbing

- **`runtime/src/glob_windows.cpp`, `runtime/include/nirqoba/runtime/glob.h`** - Windows glob matching and shared traversal engine supporting `*`, `?`, `**`, exclusions, deterministic ordering, de-duplication, hidden-entry policy and Unicode; literal path components match hidden entries.
- **`lib/std/glob.nrqba`** - glob matching and multi-pattern traversal API over the shared engine (`*.nrqba`, `*.cpp`, `src/*.nrqba`, `src/**/*.nrqba`, `assets/*`, `**/*.txt`).

#### Process Execution

- **`runtime/src/process_windows.cpp`, `runtime/include/nirqoba/runtime/process.h`** - Windows process runtime using `CreateProcessW` with safe argv quoting, working directory, inherited/replaced/modified environment, independent stdout/stderr pipes drained by reader threads, stdin redirection, wait, exit status, running check, termination and cleanup without pipe deadlocks.
- **`runtime/src/args_windows.cpp`, `compiler/lib/Lowering/TirToMlir.cpp`** - entry wrapper now builds arguments from `GetCommandLineW()` with Windows argv rules into owned UTF-8, preserving Unicode process arguments; legacy `nrq_args_build(argc, argv)` remains for ABI and tests.
- **`lib/std/process.nrqba`** - `Command` builder (`new`, `arg`, `args`, `working_directory`, `inherit_environment`, `set_env`, `remove_env`, `set_stdio`, `spawn`, `Drop`), `Process` (`wait`, `is_running`, `exit_status`, `terminate`, `write_stdin`, `write_stdin_text`, `close_stdin`, `stdout_text`, `stderr_text`, `stdout_bytes`, `stderr_bytes`, `close`, `Drop`), `current_executable` and `error_message`.
- **Process status rules** - `exit_status` returns `Err(259)` while running; a terminated child reports code `1` with `success=false`, `abnormal=false`; abnormal termination is the Windows high-bit exception status (for example `0xC0000005`).

#### Compiler, Ownership and Tests

- **`compiler/lib/TIR/Builder.cpp`** - consuming `switch` pattern bindings now register user `Drop` and nested destructor cleanup for the owned payload, matching local binding destruction; covered by the `drop_switch_pattern` fixture.
- **Ownership** - public std APIs use explicit owners and cleanup; `Process` and `Command` implement `Drop` and release runtime resources; no public API exposes Windows implementation details.
- **Unit tests** - `739/739` passed, including new env, filesystem, Unicode, streaming, glob, process runtime and Unicode argv suites.
- **Integration tests** - `1,108/1,108` passed (0 failed, 0 skipped), including `std_env_api`, `std_fs_api`, `std_path_api`, `std_glob_api`, `std_process_api` and `drop_switch_pattern`; the runner now decodes subprocess output as UTF-8.
- **Benchmarks** - added `benchmarks/system_foundations/` with streamed versus whole-file I/O, tree walk, single and multi-pattern globbing, shared traversal rounds, and path normalization measurements recorded in `results.json`.
- **Documentation** - added `docs/system-programming.md` with all APIs, signatures, parameters, returns, errors, ownership, examples, Windows limits and future cross-platform contracts; updated `docs/CODING_AGENTS.md`, `docs/compiler/cli.md` and `docs/SYNTAX_GUIDELINES.md`; split older history into `docs/VERSION_LOG_v1.md`.
- **Compatibility** - HMMM/CDMM ownership and cleanup behavior preserved; no Altair functionality was added in this release.
