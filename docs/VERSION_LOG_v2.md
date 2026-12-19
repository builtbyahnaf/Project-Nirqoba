# Nirqoba Version Log

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

I, Muhammad Tahmid Ahnaf (@builtbyahnaf), am the sole author and owner of Nirqoba and
hold sole authority over its direction, architecture, language design, and every
technical or project decision. No change to the language, compiler, runtime, toolchain,
documentation, or process is authorized without my explicit approval, and every release
recorded below is made under that authority.

> Note: The changes before `Version 1.0` are recorded in a separate file, so they were intentionally left out here.

---

## Version 1.011-beta

### Summary of Changes (since `1.008-beta`)

Release label `1.008-beta` -> `1.011-beta`. Project Nirqoba V2 Micro-Phase 4:
pure-Nirqoba archive and compression foundations plus compile-time unqualified
import resolution. Altair is intentionally not part of this release. The
numeric CMake project version is unchanged.

#### Archive Module

- **`lib/std/archive.nrqba`** - pure-Nirqoba ZIP (stored and DEFLATE with data descriptors via the central directory) and TAR (ustar, checksum, prefix and PAX-free name handling) readers and writers in one standard module.
- **Writer API** - `ArchiveWriter.create_zip` / `create_tar`, `add_file`, `add_file_with_time`, `add_directory`, `add_directory_with_time`, `set_option`, `to_bytes`, duplicate/path validation, deterministic cleanup, and metadata (DOS/Unix timestamps, external attributes).
- **Reader API** - `open_archive_bytes` / `open_archive_file`, `open_zip_bytes` / `open_tar_bytes`, `entries`, `entry_count`, `find_entry`, `has_entry`, `entry_at`, `read_entry_bytes`, `read_entry_text`, `extract_to`, and `to_bytes` for parsed containers.
- **Defensive extraction** - preflight validates all names before writing: rejects traversal (`..`), absolute paths, drive letters, UNC paths, backslash-separated names, reserved Windows device names, symlinks/hardlinks, duplicate names (case-insensitive), file/directory prefix conflicts, destination/reparse-point escapes, overwrite-policy violations and configurable size/ratio/count limits before output is created. CRC-32 is verified before extraction writes; failures roll back newly created files and directories. Overwritten pre-existing files cannot be restored and are documented.
- **Limits and options** - extraction options include overwrite policy, maximum entries, maximum total uncompressed bytes, maximum single entry, maximum compression ratio and destination policy; writer options cover compression method and ZIP/TAR metadata. Unsupported combinations return `ERR_UNSUPPORTED`.
- **Memory model** - read-only loop access uses shallow `list_get`, owned copies use `copy_entry_at`, and string results use string-builder copies; sidecar memory-model fixtures verify deterministic cleanup.

#### Compression Module

- **`lib/std/compression.nrqba`** - pure-Nirqoba CRC-32, raw DEFLATE inflate (stored, fixed Huffman, dynamic Huffman), LZ77/fixed-Huffman DEFLATE compress with stored fallback, and GZIP (`gzip_compress`, `gzip_decompress`) in a single module with no external dependency.
- **GZIP behavior** - single and concatenated members, optional header fields (FEXTRA, FNAME, FCOMMENT, FHCRC), header and payload CRC checks, ISIZE verification, bounded header parsing and explicit error codes.
- **Streaming files** - `gzip_compress_file`, `gzip_compress_file_with_buffer`, `gunzip_file`, `gunzip_file_with_buffer`; streaming compression emits one GZIP member per input chunk with a bounded memory footprint. The decompression helper loads and expands the file as a whole buffer, documented as a limitation.
- **Error handling** - stable error codes `1`-`6` for invalid input/header/CRC/truncation/limit failures as documented in `docs/compression.md`.

#### Import Resolution

- **Unqualified imports** - `import module;` exposes that module's public exports unqualified in the importing module at compile-time; qualified access (`module.name`) remains available.
- **Selective imports** - `import module.item;` brings only named public items into unqualified scope; aliases (`import module as alias;`) continue to bind the qualified alias.
- **Resolution priority** - locals/parameters, current-module declarations, selective imports, then non-selective whole-module imports (aliased imports also participate), then root fallback. Struct field types resolve in the declaring module context.
- **Ambiguity diagnostic** - deterministic `NRQ3042` (`kAmbiguousImport`) reports competing modules sorted and deduplicated, and suggests selective or qualified access.
- **Compatibility** - no new runtime module lookup; generated code binds directly to resolved declarations. Existing qualified access, aliases, and selective imports are preserved.

#### Tests, Benchmarks and Documentation

- **Integration fixtures** - positive and negative fixtures for imports (`import_unqualified_basic`, `import_unqualified_alias`, `import_unqualified_selective_priority`, `import_unqualified_ambiguous_qualified_ok`, `import_unqualified_ambiguous`, `import_unqualified_ambiguous_function`, `import_unqualified_missing_symbol`, `import_unqualified_private`) and archives (`std_archive_roundtrip`, `std_archive_external`, `std_archive_negative`, `std_archive_reparse`, `std_archive_interop`), plus compression fixtures and Python fixture generator `tests/tools/generate_archive_fixtures.py`.
- **Memory-model fixtures** - added `std_archive_cleanup` and `std_compression_cleanup`.
- **Independent interoperability** - Python `zipfile`/`tarfile` generate fixtures and verify Nirqoba-written `interop.zip`/`interop.tar` including names, content, timestamps and compression methods.
- **Benchmarks** - added `benchmarks/archive_compression/` with fixed payloads, checksum validation against Python `zlib`, 4 KiB/64 KiB DEFLATE/GZIP, ZIP/TAR create/parse/extract, a two-directory four-file ZIP workload, streaming versus whole-buffer GZIP, and compile-time import comparison; baseline documented in `benchmarks/archive_compression/README.md` and raw results in `results.json`.
- **Documentation** - added `docs/archive.md`, `docs/compression.md` and `docs/imports.md`; linked them from `README.md`, `docs/CODING_AGENTS.md`, `docs/SYNTAX_GUIDELINES.md` and the memory-model test index; recorded `NRQ3042` in the diagnostic catalog.
- **Compatibility** - no Altair implementation, no language syntax change beyond import resolution, and no C++ runtime change.

---

## Version 1.008-beta

### Summary of Changes (since `1.004-beta`)

Release label `1.004-beta` -> `1.008-beta`. Project Nirqoba V2 Micro-Phase 3:
cryptographic hashing foundations in the standard library, tests, benchmarks
and documentation. Altair is intentionally not part of this release, and no
compiler or runtime C++ changes were needed.

#### Hashing Module

- **`lib/std/hash.nrqba`** - pure-Nirqoba cryptographic hashing with no external dependencies: FIPS 180-4 SHA-256 as the primary algorithm and SHA-512 as the secondary algorithm.
- **Core behavior** - byte input over arbitrary `list.List<uint8>` values, UTF-8 string input, incremental updates (`update`, `update_string`, `update_byte`), explicit `reset`, finalize-and-reset semantics, block-boundary padding, and deterministic big-endian word assembly.
- **SHA-256** - 32-bit words stored in `uint64` with explicit masking, 64-bit bit-length padding, one-shot `sha256` / `sha256_string`, and streaming `sha256_file` / `sha256_file_with_buffer`.
- **SHA-512** - native 64-bit wrapping arithmetic, tracked two-word input counter with full 128-bit bit-length padding, one-shot `sha512` / `sha512_string`, and streaming `sha512_file` / `sha512_file_with_buffer`.
- **File streaming** - 64 KiB default read buffer, caller-selected buffer size clamped to at least 1, bounded memory independent of file size, and filesystem error codes returned in `Result<HashDigest, int>`.

#### Digest Representation and Utilities

- **`HashDigest`** - value struct holding eight state words in big-endian byte order plus `byte_length` (32 or 64). It has no heap-owned fields, so copies are independent and returned digests need no scope cleanup.
- **Utilities** - `digest_hex`, `digest_length`, `digest_hex_length`, `digest_bytes`, `digest_compare`, `digest_matches_hex` (case-insensitive expected hex), `hex_encode`, and `hex_decode` (`Err(1)` odd length, `Err(2)` invalid digit).
- **Ownership** - context classes own their block and schedule buffers and release them once through CDMM scope cleanup; `digest_hex`, `hex_encode`, `digest_bytes` and `hex_decode` return owned results released by caller scopes; borrowed inputs stay with the caller.

#### Security Limits and Documentation

- **Limits documented** - hashing is not encryption, authentication or password hashing; no HMAC, signatures, encryption or password-hashing function is included; MD5 and SHA-1 are not provided or recommended.
- **Comparison limits** - `digest_compare` and `digest_matches_hex` are ordinary early-exit comparisons, not constant-time; no constant-time or side-channel-hardening claim is made.
- **Hardware acceleration investigation** - the existing runtime exposes only SSE2/AVX/AVX2 feature bits and no SHA-NI detection or crypto runtime dependency; no accelerated backend was added. The portable scalar baseline remains the reference, and the SHA-NI dispatch path is recorded as future work.
- **Documentation** - added `docs/hashing.md` with standards, full public API inventory, finalization and reset rules, ownership, errors, limits, security notes, cross-platform contracts, hardware acceleration findings, benchmark baseline and fixture coverage; linked it from `README.md` and `docs/CODING_AGENTS.md`; updated `docs/SYNTAX_GUIDELINES.md` verification counts.

#### Tests, Benchmarks and Compatibility

- **Integration fixtures** - added `std_hash_sha256_conformance`, `std_hash_sha512_conformance`, `std_hash_digest_utils`, `std_hash_incremental`, `std_hash_lifecycle`, `std_hash_file`, `std_hash_boundaries`, `std_hash_binary` and `std_hash_altair_integrity`.
- **Conformance coverage** - FIPS 180-4 empty, `abc`, quick-brown-fox, NIST multi-block, UTF-8, bytes `0..255`, repeated inputs, zero and high-byte patterns, block-boundary lengths, one million `a` bytes, uneven incremental splits, byte-by-byte updates, large files, odd buffer sizes, Unicode paths and filesystem errors.
- **Memory-model fixture** - added `tests/memory_model/hash_context_cleanup` covering returned digest value ownership and repeated context create/finalize/destroy cleanup.
- **Integration and memory-model tests** - `1,125/1,125` passed, including all new hashing fixtures and existing compiler/runtime/memory-model suites. Unit tests remain `739/739`.
- **Benchmarks** - added `benchmarks/hashing/` with fixed generated input, one-shot small/medium/large, incremental, and file-buffer workloads for SHA-256 and SHA-512, independent Python `hashlib` digest checks, checksum validation, raw `results.json` timings/throughput, separated filesystem overhead and a README baseline.
- **Compatibility** - no compiler or runtime changes, no new language syntax, HMMM/CDMM ownership preserved, and no Altair implementation in this release.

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
