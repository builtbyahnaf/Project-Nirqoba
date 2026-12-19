# Phase 04 Report — Archive, Compression and Import Resolution

## 1. Phase Overview

- **Phase identifier:** Phase 4 (V2 Micro-Phase 4)
- **Phase title:** Pure-Nirqoba archive/compression foundations and compile-time unqualified import resolution
- **Implementation date:** 2026-12-19
- **Status:** PASS
- **Release label:** `1.008-beta` -> `1.011-beta` (numeric CMake project version unchanged at `0.431.0`)
- **Objective:** Add pure-Nirqoba ZIP/TAR archive and CRC-32/DEFLATE/GZIP compression foundations with defensive extraction, add compile-time unqualified import resolution with deterministic ambiguity diagnostics, verify interoperability and ownership cleanup, and document/benchmark the result without implementing Altair.
- **Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

## 2. Scope

### Features required

- Evaluate and implement ZIP, TAR and GZIP support; pure-Nirqoba preferred with native APIs only if justified.
- Archive creation, opening, listing, extraction, metadata, existence checks, overwrite policy, error codes and deterministic cleanup.
- Defensive extraction against traversal, absolute paths, drive letters, UNC, symlinks/reparse points, overwrite abuse, decompression bombs, size/count/ratio limits, malformed and truncated data.
- Compile-time unqualified import resolution: `import module;` exposes public exports unqualified; aliases, selective imports and multiple imports remain supported; deterministic `NRQ3042` ambiguity diagnostic; qualified access remains intact.
- Archive/compression tests including independent Python-generated fixtures and Nirqoba-to-Python interoperability; memory-model cleanup tests; import positive/negative/runtime tests; reproducible benchmarks; documentation; `VERSION_LOG_v2.md`; phase report; label bumped last to `1.011-beta`.

### Features implemented

- `lib/std/compression.nrqba`: pure-Nirqoba CRC-32, raw DEFLATE (stored/fixed/dynamic decode and LZ77/fixed-Huffman encode with stored fallback), GZIP single/multi-member containers and streaming GZIP file compression.
- `lib/std/archive.nrqba`: pure-Nirqoba ZIP (stored/DEFLATE, central directory, data descriptors) and POSIX ustar TAR reader/writer, metadata, existence/duplicate checks and two-phase defensive extraction with rollback of newly created paths.
- Semantic analysis support for unqualified imports, selective import priority, alias participation, deterministic `NRQ3042`, and declaring-module resolution of struct field types.
- 20 new integration/memory-model fixtures, a Python fixture generator, Python interoperability verification, reproducible benchmark harness and recorded baseline, three new user docs, updated syntax/agent/release docs, and this phase report.

### Features intentionally excluded

- Altair implementation (explicitly out of scope for this phase).
- Runtime C++ archive/compression libraries or new external dependencies; all format logic is pure Nirqoba except host filesystem/process APIs already present.
- ZIP64, multi-disk ZIP, encrypted archives, compression methods other than stored/DEFLATE, TAR GNU/PAX long-name decoding, hard-link/symlink preservation, permission/ownership restoration, and streaming archive extraction.
- Compression encoder dynamic-Huffman trees (the encoder uses greedy LZ77 with fixed Huffman and stored fallback).
- Streaming GZIP decompression (the file helper loads and expands in memory; bounded decoding APIs exist for untrusted data).

## 3. Architecture and Design

### Design decisions

- **Pure standard-library formats:** `compression` and `archive` are ordinary `.nrqba` modules using `list`, `string`, `string_builder`, `fs`, `path`, `result` and `option` APIs. No native zip/tar/zlib binding was added because pure Nirqoba meets the requirement and keeps behavior identical across hosts.
- **Layered compression/archive dependency:** `archive` reuses the pure CRC-32 and raw DEFLATE implementation in `compression`; GZIP remains a stream container rather than an archive format.
- **Two-phase extraction:** all option, destination, path, kind, duplicate, conflict, limit and payload CRC checks run before filesystem writes. This prevents partially written malicious archives from leaving output, with rollback for newly created directories/files on later I/O failure.
- **Compile-time-only imports:** unqualified names bind to canonical declarations during semantic analysis; no runtime symbol table or module lookup is introduced.
- **Deterministic resolution priority:** locals/parameters -> current module -> explicit selective imports -> non-selective whole-module public exports (including aliased imports) -> existing root/qualified fallback.
- **Diagnostics deduplication and ordering:** competing modules are sorted and deduplicated; repeated probing of the same ambiguous name produces one `NRQ3042` per importing module/kind/name.

### Relevant interfaces

- `compression.crc32`, `compression.Crc32`, `compression.deflate`, `compression.inflate`, `compression.inflate_with_limit`.
- `compression.gzip_compress`, `compression.gzip_decompress`, `compression.gzip_decompress_with_limit`.
- `compression.gzip_compress_file`, `compression.gzip_compress_file_with_buffer`, `compression.gzip_decompress_file`, `compression.gzip_decompress_file_with_limit`.
- `archive.ArchiveWriter`, `archive.ArchiveReader`, `archive.ArchiveEntry`, `archive.ArchiveInfo`, `archive.ExtractOptions`, `archive.default_extract_options`.
- `archive.canonical_entry_name`, `archive.is_safe_entry_name`, free functions `open_archive`, `open_archive_bytes`, `list_archive_bytes`, `list_archive_file`, `extract_archive_bytes`, `extract_archive_file`.
- `TypeChecker` catalogs `module_unqualified_imports_`, `module_selective_names_`, `reported_import_ambiguities_`, and helper `find_imported_export`; diagnostic constant `kAmbiguousImport = "NRQ3042"`.

### Compiler/runtime interactions

- The only C++ change is semantic analysis in `compiler/lib/Sema/TypeChecker.cpp` and the diagnostic constant in `compiler/include/nirqoba/Diagnostics/Diagnostic.h`. Runtime C++ code and lowering/codegen were not changed.
- Generic arguments substituted across module boundaries can arrive with the defining module stripped (`List<T>` while instantiating in another module). The previous unique-suffix generic-type fallback was retained after the explicit import lookup so existing cross-module generic instantiations (for example `HashMap<string_owned, List<string_owned>>`) stay compiling; normal source-level ambiguity is still diagnosed by the import lookup first.
- `tests/run_tests.py` gained optional `"cwd"` support in `expect.json` so fixture-relative test inputs and outputs run inside the fixture directory rather than the repository root, matching direct fixture execution and keeping the working tree clean.

### Architecture changes and justification

- `lib/std/compression.nrqba` and `lib/std/archive.nrqba` are new standard modules.
- Import resolution adds per-module canonical import/selective tracking instead of relying on global bare-name suffix matching for explicit imports.
- Test runner `cwd` support is a test-infrastructure enhancement only; it does not change compiler or runtime behavior.

## 4. Implementation Details

### Compression

- **CRC-32:** IEEE 802.3 reversed polynomial `0xEDB88320`, incremental `Crc32` context and one-shot function; no global mutable lookup table.
- **DEFLATE decoder:** bit reader supporting stored blocks, fixed Huffman and dynamic Huffman trees; validates block types, code lengths, tree shapes, back-references, clean stream end and output limits (`DEFAULT_MAX_OUTPUT = 256 MiB` or explicit limit).
- **DEFLATE encoder:** greedy LZ77 with a 32 KiB distance window, match lengths 3..258 and a single-slot hash table; emits fixed Huffman codes when smaller, otherwise stored blocks. Deterministic output.
- **GZIP:** deterministic writer (`MTIME=0`, `OS=255`); reader supports concatenated members, optional `FEXTRA`/`FNAME`/`FCOMMENT`/`FHCRC`, method and reserved-flag checks, per-member CRC-32/ISIZE verification and trailing-garbage rejection.
- **Streaming file compression:** `gzip_compress_file_with_buffer` reads bounded chunks and emits one GZIP member per chunk; 4 KiB chunks produce a larger multi-member file (1,536 bytes for the 64 KiB benchmark payload) while 64 KiB chunks match the whole-buffer size (602 bytes).
- **Error codes:** `ERR_INVALID_ARGUMENT=1`, `ERR_TRUNCATED=2`, `ERR_MALFORMED=3`, `ERR_CHECKSUM=4`, `ERR_LIMIT=5`, `ERR_IO=6`.

### Archive

- **ZIP writer/reader:** local headers, central directory and end-of-central-directory parsing; stored (`0`) and DEFLATE (`8`); data descriptors resolved from the central directory with local header cross-checks; UTF-8 names, directories and metadata; rejection of ZIP64, multi-disk, encryption, patched data and unsupported methods/features.
- **TAR writer/reader:** POSIX ustar headers with prefix/name splitting, unsigned/signed checksum acceptance, regular files and directories; unsafe types (symlink, hard link, other) reported and refused at extraction; names exceeding ustar fields return `ERR_UNSUPPORTED`; TAR entry `crc32` is computed over the payload during parsing because TAR has no per-entry payload checksum.
- **Name validation:** canonicalization removes `.` components/duplicate separators and rejects empty/control/NUL/invalid UTF-8 names, leading slash or backslash, UNC, drive letters, colons, Windows-illegal characters, `..`, trailing dot/space components and Windows reserved device names.
- **Metadata and existence:** `ArchiveEntry` records name, size, compressed size, CRC-32, method, kind and modified time; `ArchiveWriter.exists` and duplicate checks are ASCII case-insensitive; `ArchiveReader.contains` ignores trailing separators.
- **Preflight extraction:** validates options, destination type/reparse state, path prefix reparse points, entry count/size/total/ratio limits, entry kinds, canonical names, duplicate/prefix conflicts, overwrite/readonly conflicts, then decodes and verifies every file's size and CRC before writing.
- **Rollback:** newly created files/directories are removed in reverse order if a later write fails. Pre-existing files replaced under overwrite cannot be restored and this limitation is documented.
- **Error codes:** `ERR_INVALID_ARGUMENT=1`, `ERR_UNSUPPORTED=2`, `ERR_MALFORMED=3`, `ERR_TRUNCATED=4`, `ERR_UNSAFE_PATH=5`, `ERR_UNSAFE_ENTRY=6`, `ERR_LIMIT=7`, `ERR_CHECKSUM=8`, `ERR_EXISTS=9`, `ERR_IO=10`, `ERR_NOT_FOUND=11`.

### Import resolution

- `module_unqualified_imports_` records canonical imported modules per importing module; every non-selective import participates, including aliased imports.
- `module_selective_names_` records names from `import module.item;` and is searched before whole-module exports.
- `find_imported_export` searches each declaration catalog (functions, structs/generic structs, classes, enums/generic enums, consts, type aliases, interfaces, ADTs) for public matches, returning one match or sorting/deduplicating competing modules and emitting `NRQ3042` without choosing a winner.
- Struct field type resolution temporarily switches to the declaring module context so cross-module field types resolve against their defining module.
- Locals/parameters and current-module declarations retain precedence; existing qualified access, aliases, selective imports and visibility errors (`NRQ3030`) remain intact.

### Data structures and ownership

- `ArchiveWriter` owns copied payload bytes and entry metadata internally; callers may release input buffers after adding entries. `to_bytes` returns a new owned byte list.
- `ArchiveReader` owns a copy of archive bytes and metadata lists. Read-only loops use shallow `list_get<ArchiveEntry>` views; owned copies use `copy_entry_at` through `string_builder`, avoiding double-free from copying owned fields into loop locals. String-returning helpers use string builders.
- `Crc32` has no owned fields. Compression functions return caller-owned `list.List<uint8>` values released by normal CDMM scope cleanup; partial outputs are dropped on error. File helpers close handles on success and failure paths.
- Memory-model fixtures `std_archive_cleanup` and `std_compression_cleanup` confirm owned text counts return to zero after repeated cycles.

### Limits and security notes

- Archive reader holds the whole archive in memory; extraction decodes entries into bounded in-memory buffers.
- Extraction uses check-then-open filesystem calls; a concurrent attacker able to modify the destination between preflight and write can race the checks. Private destination directories are recommended for untrusted archives.
- GZIP file decompression is whole-buffer; `inflate`/`gzip_decompress` enforce configurable output limits for untrusted data.
- GZIP/archive formats provide integrity checks, not encryption, authentication or signatures.
- ZIP timestamps have 2-second DOS resolution; extracted files do not receive restored permissions, ownership or timestamps.

## 5. Modified Files

### Created

- `lib/std/compression.nrqba` — pure CRC-32, DEFLATE and GZIP implementation plus streaming file helpers.
- `lib/std/archive.nrqba` — pure ZIP/TAR reader/writer, metadata, validation and defensive extraction.
- `docs/archive.md` — archive formats, full API inventory, safety model, limitations and tests.
- `docs/compression.md` — CRC/DEFLATE/GZIP API, error codes, ownership, limits and benchmark reference.
- `docs/imports.md` — unqualified/selective/alias import resolution model, priority and `NRQ3042`.
- `benchmarks/archive_compression/main.nrqba` — deterministic benchmark program (4 KiB/64 KiB payloads, CRC/DEFLATE/GZIP, ZIP/TAR, directory workload, streaming files).
- `benchmarks/archive_compression/run_benchmark.py` — compiles/runs benchmark, validates checksums/lengths, measures import compile time and writes `results.json`.
- `benchmarks/archive_compression/results.json` — recorded raw benchmark results for `1.011-beta`.
- `benchmarks/archive_compression/README.md` — methodology, environment, baseline tables and limitations.
- `tests/tools/generate_archive_fixtures.py` — deterministic Python generator for ZIP/TAR and compression fixtures.
- Integration fixtures:
  - `tests/integration/positive/import_unqualified_basic`, `import_unqualified_alias`, `import_unqualified_selective_priority`, `import_unqualified_ambiguous_qualified_ok`.
  - `tests/integration/negative/import_unqualified_ambiguous`, `import_unqualified_ambiguous_function`, `import_unqualified_missing_symbol`, `import_unqualified_private`.
  - `tests/integration/positive/std_archive_roundtrip`, `std_archive_external`, `std_archive_interop`, `std_archive_reparse`.
  - `tests/integration/negative/std_archive_negative`.
  - `tests/integration/positive/std_compression_crc32`, `std_compression_deflate`, `std_compression_gzip`, `std_compression_inflate`, `std_compression_stream`.
  - Python fixture files under the archive/compression fixtures and `tests/integration/positive/std_archive_interop/verify_interop.py`.
- `tests/memory_model/std_archive_cleanup/` — archive ownership cleanup fixture.
- `tests/memory_model/std_compression_cleanup/` — compression buffer cleanup fixture.
- `reports/phase-04.md` — this report.

### Modified

- `compiler/include/nirqoba/Diagnostics/Diagnostic.h` — added `kAmbiguousImport = "NRQ3042"`.
- `compiler/include/nirqoba/Sema/TypeChecker.h` — import-resolution state and helper declarations.
- `compiler/lib/Sema/TypeChecker.cpp` — unqualified/selective import resolution, ambiguity reporting, declaring-module struct field resolution, generic suffix compatibility fallback.
- `tests/run_tests.py` — optional `expect.json` `"cwd"` support.
- Archive/compression fixture `expect.json` files — added `"cwd": "."` for fixture-relative workloads.
- `tests/integration/positive/std_compression_stream/main.nrqba` — removes temporary GZIP/text outputs after checks.
- `docs/SYNTAX_GUIDELINES.md` — import rules, selective/ambiguity behavior, `NRQ3042` catalog row, `1.011-beta` verification counts.
- `docs/CODING_AGENTS.md` — companion links for archive, compression and imports.
- `docs/VERSION_LOG_v2.md` — added `1.011-beta` release section.
- `README.md` — repository structure, documentation index and verification counts.
- `tests/memory_model/README.md` — added cleanup fixture rows.
- `CMakeLists.txt` — release label changed to `1.011-beta` (numeric version unchanged).
- `benchmarks/archive_compression/README.md` and `results.json` — refreshed baseline after version bump/rebuild.

### Deleted

- No project files deleted. Temporary benchmark outputs and generated fixture output files were cleaned up; `project_context/SECURITY_ENGINEERING.md` remains pre-existing untracked and untouched.

## 6. Language/API Changes

### New syntax

- No new keyword or grammar production was added. Existing `import module;` and `import module.item;` syntax now resolve public exports unqualified at compile time; `import module as alias;` remains supported and still participates in unqualified resolution.

### Changed syntax / semantics

- Unqualified identifier lookup now considers public exports of imported modules per the deterministic priority order.
- Locals/parameters shadow current-module declarations, which shadow selective imports, which shadow whole-module imports.
- Multiple same-priority matches emit deterministic `NRQ3042` instead of arbitrary selection; sorted competing modules are shown.
- Private declarations remain inaccessible unqualified/qualified (`NRQ3030`).
- Struct field types resolve in the declaring module context.
- Cross-module generic type arguments preserve the historical suffix fallback only after explicit import lookup, keeping existing generic code compiling.

### New APIs

- `lib/std/compression.nrqba`: constants `ERR_INVALID_ARGUMENT`..`ERR_IO`, `DEFAULT_MAX_OUTPUT`; `Crc32.create/reset/update_byte/update/finalize`, `crc32`; `deflate`, `inflate`, `inflate_with_limit`; `gzip_compress`, `gzip_decompress`, `gzip_decompress_with_limit`; `gzip_compress_file`, `gzip_compress_file_with_buffer`, `gzip_decompress_file`, `gzip_decompress_file_with_limit`.
- `lib/std/archive.nrqba`: error/format/method/entry constants; `ArchiveEntry`, `ArchiveInfo`, `ExtractOptions`, `default_extract_options`; `canonical_entry_name`, `is_safe_entry_name`; `ArchiveWriter` create/add/exists/format/entry_count/to_bytes/write helpers; `ArchiveReader` open/from_bytes/format/entry_count/entry_at/names/contains/info/read_entry/extract_to; free functions `open_archive`, `open_archive_bytes`, `list_archive_bytes`, `list_archive_file`, `extract_archive_bytes`, `extract_archive_file`.
- `NRQ3042` (`kAmbiguousImport`) diagnostic.

### Changed APIs

- None of the existing standard-library APIs were removed or renamed. Existing import aliasing, qualified access and selective-import behavior are preserved.

### Compatibility implications

- Programs that relied on an unqualified name being resolved by accidental global suffix choice may now get `NRQ3042` when multiple imported modules export it; selective imports, aliases or qualified access resolve the ambiguity deterministically.
- Existing multi-module generic collections and standard-library fixtures continue to compile and pass.
- Current numeric CMake project version stays `0.431.0`; only the release label changes to `1.011-beta`.
- No runtime ABI or C++ runtime change; no Altair implementation was added.

## 7. Testing

### Test categories

- **Unit tests:** C++ GoogleTest suite (`nirqoba_unit_tests.exe`).
- **Integration positive/negative fixtures:** import resolution positive/negative fixtures, archive roundtrip/external/Python interoperability/reparse, archive negative security/limits, compression CRC/DEFLATE/GZIP/streaming fixtures.
- **Independent fixtures:** Python standard-library `zipfile`, `tarfile`, `gzip`, `zlib` generate external inputs and validate Nirqoba outputs; benchmark harness checks payload CRC with Python `zlib`.
- **Memory-model fixtures:** `std_archive_cleanup`, `std_compression_cleanup` plus existing ownership/borrow/GC suites.
- **Standalone benchmark:** `benchmarks/archive_compression/run_benchmark.py` validates checksums/lengths and import compile timing.

### Commands

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba
build\msvc-dev\tests\nirqoba_unit_tests.exe
python tests\run_tests.py --compiler build\msvc-dev\bin\nirqoba.exe --configuration RelWithDebInfo
python benchmarks\archive_compression\run_benchmark.py
```

### Environment

- Windows `win32` AMD64, Git Bash + PowerShell build wrapper.
- MSVC C++20, `RelWithDebInfo`, LLVM/MLIR `23.1.4`.
- Benchmark host: Intel64 Family 6 Model 154 Stepping 4, 12 logical CPUs; compiler reported `Nirqoba version 1.011-beta`.
- Python standard library used by fixtures and benchmark harness.

### Expected and actual results

| Suite | Expected | Actual | Status |
|---|---:|---:|---|
| C++ unit tests | 739 pass | 739/739 passed, exit 0 | PASS |
| Integration + memory-model suite | all pass | 1,145/1,145 passed, 0 failed, 0 skipped, exit 0 | PASS |
| New import fixtures | 4 positive + 4 negative pass | passed in full suite | PASS |
| New archive fixtures | 4 positive + 1 negative pass | passed in full suite | PASS |
| New compression fixtures | 5 positive pass | passed in full suite | PASS |
| New memory-model fixtures | 2 pass | passed in full suite | PASS |
| Python interop fixture | Python verifies ZIP/TAR | passed | PASS |
| Reparse fixture | Windows junctions refused | passed on current host | PASS |

Expected fixture markers verified by the full suite: archive roundtrip 88 `true` + `archive_ok`; external 77 `true` + `external_ok`; archive negative 50 `true` + `negative_ok`; reparse 16 `true` + `reparse_ok`; interop 3 `true` + `interop_ok`; memory archive 6 `true` + `0`; memory compression 4 `true` + `0`; compression suite markers `deflate_ok`, `gzip_ok`, `inflate_ok`, `stream_ok`; import fixtures expect compile/runtime success or exact `NRQ3042`/diagnostic text.

### Failed or skipped tests

- No skipped tests in the final run.
- During the first full-suite run, 9 failures were found and fixed before the final pass:
  - 8 archive/compression fixtures read/wrote fixture-relative paths while `tests/run_tests.py` ran them from the repository root; added `"cwd": "."` support to the runner and marked those fixtures, then cleaned temporary GZIP outputs in `std_compression_stream`.
  - `memory_model/collections_owning_drop_walk` failed with unknown generic type `List` after the import lookup removed the historical generic suffix fallback; restored the fallback after explicit import resolution and rebuilt.
- The final full-suite rerun after those fixes passed `1,145/1,145`; the cleaned `std_compression_stream` fixture was also run standalone and passed.

## 8. Performance

### Benchmark methodology

- `python benchmarks/archive_compression/run_benchmark.py` compiles `main.nrqba` with `-O2`, runs it, validates metric/checksum expectations against independent Python `zlib.crc32`, verifies streaming GZIP file round trips, generates 24 modules with 3 public functions each and measures `nirqoba check` five times for unqualified versus qualified alias imports using medians, then writes `results.json`.
- Payloads: deterministic 65,536-byte phrase-pattern payload and a 4,096-byte subset; directory workload: 4 files of 4,096 bytes across `alpha/` and `beta/`.
- Throughput uses MiB/s (`1 MiB = 1,048,576 bytes`); archive/directory throughput counts expanded input bytes. Extraction includes filesystem and preflight overhead.

### Hardware and software environment

- Compiler: `build/msvc-dev/bin/nirqoba.exe`, `Nirqoba version 1.011-beta`, configuration `RelWithDebInfo`, benchmark compile flag `-O2`.
- Platform: `win32`, AMD64; CPU: `Intel64 Family 6 Model 154 Stepping 4, GenuineIntel`, 12 logical CPUs.
- Run timestamp recorded in `results.json`: `2026-12-19T08:26:31Z`.

### Results (latest recorded baseline)

64 KiB in-memory and archive workload:

| Workload | Iterations | Time (us) | Time/op (us) | Throughput (MiB/s) | Size (bytes) |
|---|---:|---:|---:|---:|---:|
| CRC-32 | 50 | 6,977 | 139.54 | 447.90 | - |
| DEFLATE compress | 20 | 2,772 | 138.60 | 450.94 | 584 |
| DEFLATE inflate | 20 | 1,779 | 88.95 | 702.64 | - |
| GZIP compress | 10 | 3,850 | 385.00 | 162.34 | 602 |
| GZIP decompress | 10 | 2,252 | 225.20 | 277.53 | - |
| ZIP create | 5 | 2,075 | 415.00 | 150.60 | 716 |
| ZIP parse/read | 10 | 2,293 | 229.30 | 272.57 | - |
| ZIP extract | 3 | 3,405 | 1,135.00 | 55.07 | - |
| TAR create | 10 | 3,400 | 340.00 | 183.82 | 67,072 |
| TAR parse/read | 20 | 7,990 | 399.50 | 156.45 | - |
| TAR extract | 5 | 5,971 | 1,194.20 | 52.34 | - |

Compression ratios: 4,096-byte payload -> 78 bytes DEFLATE (52.5:1), 96 bytes GZIP (42.7:1); 65,536-byte payload -> 584 bytes DEFLATE (112.2:1), 602 bytes GZIP (108.9:1).

4 KiB baseline: DEFLATE compress 480 us / 162.76 MiB/s, inflate 102 us / 765.93 MiB/s, GZIP compress 1,020 us / 38.30 MiB/s, GZIP decompress 122 us / 320.18 MiB/s.

Directory workload: ZIP create 806 us / 38.77 MiB/s, archive 738 bytes; ZIP extract 6,173 us / 5.06 MiB/s.

Streaming versus whole-buffer GZIP: whole-buffer 385.00 us/op (602 bytes); 4 KiB streaming chunks 11,106.33 us/op (1,536 bytes, 16 members); 64 KiB streaming chunks 1,077.33 us/op (602 bytes); file decompression 569.00 us/op (109.84 MiB/s).

Import compile: 24 modules/72 exports, 5 runs each; unqualified median 34.560 ms (min 33.073 ms, first cold sample 169.858 ms); qualified alias median 33.115 ms (min 31.888 ms); ratio 1.044, median overhead 1.445 ms. An earlier recorded run measured ratio 0.972; the result is within run-to-run variance and no compile-time speedup is claimed.

### Comparison baseline and limitations

- The prior phase baseline is the Phase 3 hashing benchmark and Phase 3 docs; this phase introduces its own archive/compression/import baseline rather than comparing to native zlib/zip libraries.
- Run-to-run variance on the shared host changed individual timings noticeably between runs; `results.json` is the recorded source of truth.
- Memory consumption is not profiled; bounded-memory properties are structural (streaming compression chunks, output limits) and documented.
- Raw benchmark output and methodology are in `benchmarks/archive_compression/README.md`.

## 9. Known Issues

- Import compile-time overhead is small and within run-to-run noise; no speedup is claimed.
- The archive reader loads the whole archive and decodes entries into memory; there is no streaming archive extractor.
- Extraction check-then-open filesystem operations are not race-free against a concurrent attacker modifying the destination; use a private destination for untrusted archives.
- Rollback removes newly created paths but cannot restore pre-existing files overwritten under `overwrite=true`.
- ZIP64, multi-disk, encryption, unsupported compression methods, TAR GNU/PAX long names and link preservation are unsupported and documented.
- TAR metadata/permission/ownership/timestamp restoration on extraction is not performed; ZIP DOS timestamps have 2-second resolution and UTC conversion.
- `write_new_file` is a cooperative existence check, not an atomic lock.
- GZIP decompression file helpers are whole-buffer; `inflate`/`gzip_decompress` limits should be used for untrusted data.
- The pure DEFLATE encoder is a simple baseline (no dynamic Huffman trees) and does not target native-library speed/ratio.
- Generic cross-module instantiation retains a unique-suffix fallback for stripped type arguments; source-level ambiguity is checked before the fallback, but the fallback itself is a compatibility path rather than a fully canonical type identity mechanism.
- Altair remains unimplemented by design.

## 10. Documentation Changes

- Created `docs/archive.md`, `docs/compression.md`, `docs/imports.md`.
- Updated `docs/SYNTAX_GUIDELINES.md`: import unqualified/selective/alias semantics, priority, `NRQ3042` row in diagnostics catalog, `1.011-beta` verification status and counts.
- Updated `docs/CODING_AGENTS.md`: companion links for archive, compression and imports.
- Updated `docs/VERSION_LOG_v2.md`: added `1.011-beta` release section covering all Phase 4 changes.
- Updated `README.md`: repository structure entries for archive/compression modules, benchmark and docs; documentation index links; test counts `739` unit and `1,145` integration/memory-model.
- Updated `tests/memory_model/README.md`: added `std_archive_cleanup` and `std_compression_cleanup` rows.
- Created `benchmarks/archive_compression/README.md` with methodology, baseline and limitations.
- Created `reports/phase-04.md` (this report).
- `project_context/AGENTS.md` was not modified. `project_context/SECURITY_ENGINEERING.md` was left untouched.

## 11. Acceptance Criteria

| Requirement | Status | Evidence |
|---|---|---|
| Pure-Nirqoba archive/compression implementation with justified format scope | PASS | `lib/std/compression.nrqba`, `lib/std/archive.nrqba`; no external compression dependency |
| ZIP/TAR/GZIP evaluation and implementation | PASS | ZIP stored/DEFLATE/data-descriptor, TAR ustar, GZIP single/multi-member; docs/archive.md and docs/compression.md |
| Archive create/open/list/extract/metadata/existence/overwrite/errors/cleanup | PASS | ArchiveWriter/Reader API, negative/positive fixtures, memory cleanup fixture |
| Defensive extraction security controls | PASS | Preflight/rollback, path/kind/duplicate/prefix/reparse/limit/CRC checks; `std_archive_negative`, `std_archive_reparse` |
| Import unqualified resolution, aliases, selective imports, priority, qualified preservation | PASS | `TypeChecker` changes; 8 import fixtures and existing full suite |
| Deterministic `NRQ3042` ambiguity diagnostic | PASS | Negative import fixtures; sorted/deduplicated module list; documented |
| Independent Python fixtures and interoperability | PASS | `std_archive_external`, `std_archive_interop`, `std_compression_gzip`, generate script, benchmark zlib validation |
| Memory-model cleanup verification | PASS | `std_archive_cleanup`, `std_compression_cleanup`; full suite 1,145/1,145 |
| Reproducible benchmark with recorded results | PASS | `benchmarks/archive_compression/` harness, README, `results.json` |
| Documentation, version log, report | PASS | New docs, syntax/agent/README/memory updates, `VERSION_LOG_v2.md`, this report |
| Bump release label to `1.011-beta` last, numeric CMake version unchanged | PASS | Commit `f05fb771`; `CMakeLists.txt` label `1.011-beta`; numeric project version still `0.431.0` |
| No Altair implementation | PASS | No Altair code added |
| Protected files untouched, no AI trailers, no push | PASS | `project_context/AGENTS.md` unchanged; commits use author Muhammad Tahmid Ahnaf; no trailers; nothing pushed |

## 12. Final Verdict

**PASS**

The final tree builds with MSVC `RelWithDebInfo`, reports `Nirqoba version 1.011-beta`, passes `739/739` C++ unit tests and `1,145/1,145` integration/memory-model tests with zero failures/skips, and passes the reproducible archive/compression/import benchmark harness checks. The initial full-suite failures were root-caused and fixed with a clean rerun. All Phase 4 requested capabilities are implemented and tested, known limitations are documented, and Altair was intentionally not implemented.
