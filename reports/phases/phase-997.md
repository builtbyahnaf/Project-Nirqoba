# Phase 0.997-prerelease: Persistence, Core Stdlib & Media Foundation

Release label `0.996-prerelease` -> `0.997-prerelease`. Delivers the final batteries-included persistence, core standard library, and media foundation before `v1.0-stable` while upholding the zero-bloat invariant through opt-in static runtime archives.

## Zero-Bloat Opt-In Static Library Architecture

Third-party C libraries (`sqlite3`, `stb_image`, `stb_truetype`, `miniaudio`) are vendored under `third_party/` and compiled into four isolated static archives under `${CMAKE_BINARY_DIR}/lib`:

| Archive | Vendored Source | C Shim | Nirqoba Module | Manifest `link_libs` |
|---------|-----------------|--------|----------------|----------------------|
| `nirqoba_sqlite.lib` | `third_party/sqlite/sqlite3.{h,c}` | `runtime/src/sqlite_shim.cpp` | `lib/sqlite/sqlite.nrqba` | `["nirqoba_sqlite"]` |
| `nirqoba_image.lib` | `third_party/stb/stb_image.h` | `runtime/src/image_shim.cpp` | `lib/std/image/image.nrqba` | `["nirqoba_image"]` |
| `nirqoba_audio.lib` | `third_party/miniaudio/miniaudio.h` | `runtime/src/audio_shim.cpp` | `lib/audio/audio.nrqba` | `["nirqoba_audio", "ole32", "winmm"]` |
| `nirqoba_font.lib` | `third_party/stb/stb_truetype.h` | `runtime/src/font_shim.cpp` | `lib/std/font/font.nrqba` | `["nirqoba_font"]` |

Base `nirqoba_runtime.lib` and `nirqoba_runtime_debug.lib` only include pure-CRT runtime primitives (adding `runtime/src/time.cpp` and extended `runtime/src/fs.cpp` helpers) and contain zero third-party symbols. The compiler driver registers `/LIBPATH:<runtime_lib_dir>` so opt-in archives resolve automatically only when imported through their respective `Nirqoba.toml` manifests.

## What was delivered

| # | Pillar | Key Deliverables | Where |
|---|--------|------------------|-------|
| 1 | Built-in SQLite Persistence | SQLite 3.55.0 (`SQLITE_THREADSAFE=1`, FTS5, JSON1, `SQLITE_DQS=0`), pure-CRT shim, RAII `Database` and `Statement` with `impl Drop`, parameter binding, transactions, `SqliteError` | `third_party/sqlite/`, `runtime/src/sqlite_shim.cpp`, `lib/sqlite/` |
| 2 | PRNG & Hashing | 256-bit Xoshiro256** `Rng` seeded via SplitMix64, `from_seed`, `from_entropy`, unbiased `next_int`, `next_float`, `next_float_range`, `next_double`, `next_bool`, `shuffle_ints`, generic `shuffle<T>`, `splitmix64`, `fnv1a_64`, `fnv1a_64_bytes` | `lib/std/random.nrqba` |
| 3 | Path, FS & String | Pure-Nirqoba `path` module (`join`, `normalize`, `dirname`, `basename`, `stem`, `extension`, `with_extension`, `is_absolute`), `fs` text/directory ops (`read_text`, `write_text`, `is_file`, `is_dir`, `create_dir`, `create_dir_all`, `remove_file`, `remove_dir`, `rename`, `list_dir`), `string` helpers (`trim_start`, `trim_end`, `index_of`, `substring`, strict `parse_int`/`parse_float`) | `lib/std/path.nrqba`, `lib/std/fs.nrqba`, `runtime/src/fs.cpp`, `lib/std/string.nrqba` |
| 4 | Wall-Clock & Monotonic Time | UTC `now_unix_sec`/`now_unix_ms`/`now_unix_us`, QPC monotonic `monotonic_ms`/`monotonic_us`, `sleep_ms`/`sleep_ms_u32`, `DateTime`, `from_unix_ms`, `format_iso8601` | `runtime/src/time.cpp`, `lib/std/time.nrqba` |
| 5 | Pure-Nirqoba JSON | CDMM-safe node-pool arena `JsonDocument` with `int32` handles, builders/mutators, strict RFC 8259 recursive-descent parser (escapes, `\uXXXX` + UTF-16 surrogates, depth limit 128, line/column errors), `stringify`/`stringify_pretty` | `lib/std/json.nrqba` |
| 6 | Image Decoding | `stb_image` RGBA8 decoder (`Image.load_file`, `load_bytes`, `from_rgba`, `width`, `height`, `channels`, `rgba_bytes`, `byte_at`, `get_pixel_rgba`, `get_pixel_argb`, `to_argb_pixels`) | `third_party/stb/stb_image.h`, `runtime/src/image_shim.cpp`, `lib/std/image/` |
| 7 | Polyphonic Game Audio | `miniaudio` polyphonic `AudioEngine` (`create`, `create_headless`, `set_master_volume`, `play_one_shot`, `load_sound`, `read_pcm_frames`, `impl Drop`) and `Sound` (`play`, `stop`, `set_looping`, `set_volume`, `set_pitch`, `set_pan`, `is_playing`, `impl Drop`) | `third_party/miniaudio/miniaudio.h`, `runtime/src/audio_shim.cpp`, `lib/audio/` |
| 8 | TrueType Font Rasterizer | `stb_truetype` `Font` (`load_file`, `load_bytes`, `metrics`, `measure_text`, `rasterize_glyph`, `bake_ascii_atlas`, `render_text_bitmap`, `impl Drop`) and `text_bitmap_to_argb` | `third_party/stb/stb_truetype.h`, `runtime/src/font_shim.cpp`, `lib/std/font/` |
| 9 | Compiler, Tests & Hygiene | Untracked accidentally committed `build/` and `.codeflow/` files via `.gitignore`, wired opt-in module search paths and `/LIBPATH`, guarded `fs.rename` intrinsic shadowing, fixed Sema owned-string return transfer, cross-module generic monomorphization scoping, and call-site `string_owned` borrows, added 6 C++ unit test suites and 8 integration fixtures | `.gitignore`, `compiler/lib/Driver/CompilationPipeline.cpp`, `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/Lowering/TirToMlir.cpp`, `tests/` |

## Verification & Zero-Bloat Audit

- **Compiler version:** `Nirqoba compiler version 0.997-prerelease (Phase 19)` (`LLVM/MLIR 23.1.4`, `x86_64-pc-windows-msvc`).
- **C++ unit tests (`build/msvc-dev/tests/nirqoba_unit_tests.exe`):** `620 / 620` passed (`0` failed), including `FsDirRuntimeTest`, `TimeWallClockTest`, `SqliteShimTest`, `ImageShimTest`, `AudioShimTest`, and `FontShimTest`.
- **Integration & memory-model suite (`python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe`):** `1,049 / 1,049` passed (`0` failed, `0` skipped), including all 8 new Phase 0.997 fixtures (`projects/sqlite_persistence`, `positive/std_random_hashing`, `positive/std_path_fs_string`, `positive/std_time_wallclock`, `positive/std_json_roundtrip`, `projects/std_image_decode`, `projects/audio_polyphonic_mix`, `projects/std_font_rasterize`).
- **Zero-bloat archive & binary audit:**
  - Opt-in static archives built under `build/msvc-dev/lib/`: `nirqoba_sqlite.lib` (6,791,746 B), `nirqoba_image.lib` (552,458 B), `nirqoba_audio.lib` (4,699,272 B), `nirqoba_font.lib` (386,788 B).
  - Base `nirqoba_runtime.lib` and `nirqoba_runtime_debug.lib` verified to contain zero `sqlite3_open`, `stbi_load`, `ma_engine_init`, or `stbtt_InitFont` symbols.
  - Minimal `hello.nrqba` executable linked at `103,424` bytes (`~101 KB`) with zero third-party C library symbols present.

