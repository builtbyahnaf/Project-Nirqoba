# Nirqoba Version Log

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

I, Muhammad Tahmid Ahnaf (@builtbyahnaf), am the sole author and owner of Nirqoba and
hold sole authority over its direction, architecture, language design, and every
technical or project decision. No change to the language, compiler, runtime, toolchain,
documentation, or process is authorized without my explicit approval, and every release
recorded below is made under that authority.

> Note: The changes before `Version 1.0` are recorded in a separate file, so they were intentionally left out here.

---

## Version 1.004-beta

### Summary of Changes (since `1.003-beta`)

Release label `1.003-beta` -> `1.004-beta`. Project Nirqoba V2 Micro-Phase 2:
structured-data interchange foundations in the standard library, tests,
benchmarks and documentation. Altair is intentionally not part of this release,
and no compiler or runtime C++ changes were needed.

#### TOML 1.0.0

- **`lib/std/toml.nrqba`** - pure-Nirqoba TOML 1.0.0 parser, CDMM-safe flat node-pool `TomlDocument`, `TomlError` with line/byte-column positions, and `TomlDateTime` calendar value.
- **Parsing** - basic, literal, multiline basic and multiline literal strings; all TOML escapes including `\uXXXX` and `\UXXXXXXXX`; decimal, hexadecimal, octal and binary integers with underscores and signed 64-bit range checks; floats including `inf`/`nan`; booleans; offset date-time, local date-time, local date and local time; arrays with comments and trailing commas; inline tables; standard/nested tables; arrays of tables; dotted and quoted keys.
- **TOML rules** - duplicate-key rejection, explicit/implicit/dotted/inline table definition rules, immutable inline tables, array-of-tables nesting, UTF-8 validation, optional BOM, depth limit (default 128, configurable with `parse_with_depth`).
- **API** - `parse`, `parse_with_depth`, `parse_file`, `TomlDocument` builders (`make_string`, `make_integer`, `make_float`, `make_bool`, `make_datetime_text`, `make_array`, `make_aot_array`, `make_table`), mutation (`array_push`, `table_set`, `insert_key`, `table_remove`), accessors (`get`, `has_key`, `at`, `key_at`, `len`, kind/type checks, `as_string`, `as_integer`, `as_float`, `as_bool`, `as_datetime`, `text_of`) and deterministic serialization (`stringify`, `try_stringify`).

#### JSON (RFC 8259)

- **`lib/std/json.nrqba`** - exact `int64` JSON integer storage alongside double numbers, `is_integer` and `as_int` preserving values above 2^53; `make_int` unchanged in signature.
- **Parsing** - UTF-8 input validation (rejects overlong, surrogate and out-of-range byte forms), strict number grammar, escape and surrogate-pair handling, configurable depth limit via `parse_with_depth`, and `parse_file` over `fs.read_text`; all errors retain line/byte-column positions.
- **Mutation and serialization** - added `object_remove`; compact and pretty serializers escape controls correctly, emit exact integers, keep insertion order and remain valid RFC 8259 output. Non-finite numbers serialize as `null` in plain `stringify`; `try_stringify` rejects non-finite numbers and invalid UTF-8 strings/keys. Plain serializers replace invalid UTF-8 bytes with U+FFFD.

#### Shared infrastructure

- **`lib/std/text_codec.nrqba`** - internal shared helpers for UTF-8 validation/sequence checks, U+FFFD sanitization, UTF-8 code-point append, byte-table append and hexadecimal escapes; used by both `toml` and `json` without coupling their public models.
- **Ownership** - both document classes own flat node pools and release all nodes, strings and backing lists with CDMM scope cleanup; no recursive value layouts, explicit handle validity rules, borrowed string views and owned serialization results documented.

#### Tests, Benchmarks and Documentation

- **Integration fixtures** - added `std_toml_api`, `std_toml_conformance` (82 valid/invalid checks), `std_toml_altair_manifest` (realistic package manifest, dependencies, profiles, target and environment tables), `std_toml_serializer`, `std_json_api`, `std_json_conformance` (64 valid/invalid checks) and `std_serialization_utf8`.
- **Fixes during conformance** - TOML 1.0 now rejects signs on non-decimal integers and second values above 59; JSON rejects `\u0000` explicitly instead of silently dropping NUL, which Nirqoba strings cannot store. Both rules are documented as limits.
- **Integration and memory-model tests** - `1,115/1,115` passed, including all new serialization fixtures and existing compiler/runtime/memory-model suites. Unit tests remain `739/739`.
- **Benchmarks** - added `benchmarks/serialization/` with separate TOML/JSON nested, numeric-heavy, string-heavy, realistic TOML manifest and JSON application-config parse and serialize workloads, fixed generated inputs, checksums and `results.json`; measured baseline recorded on this machine.
- **Documentation** - added `docs/serialization.md` covering all public APIs, signatures, parameters, returns, errors, ownership, examples, limits, Windows notes and cross-platform contracts; linked it from `README.md` and `docs/CODING_AGENTS.md`; updated `docs/SYNTAX_GUIDELINES.md` verification counts.
- **Compatibility** - no compiler or runtime changes, no new language syntax, HMMM/CDMM preserved, and no Altair implementation in this release.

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
