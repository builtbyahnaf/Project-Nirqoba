<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/header/nirqoba-banner-dark.svg">
  <img src="assets/header/nirqoba-banner-light.svg" alt="NIRQOBA" width="100%">
</picture>

<p align="center">
  <strong>A modern programming language built for computation, creativity, and control.</strong>
</p>

<p align="center">
  <em>One language. Multiple domains. No unnecessary compromises.</em>
</p>

<p align="center">
  <strong>Current Release:</strong> <code>1.155-beta</code> &nbsp;|&nbsp;
  <strong>Backend:</strong> MLIR + LLVM 23.1.4 &nbsp;|&nbsp;
  <strong>Verification:</strong> Windows x64: 172/172 Targeted Unit (7 filters) &middot; 33/33 Targeted Integration &middot; 28/28 Cleanup Memory-Model; Linux x86_64 native validation of 1.155-beta deferred (1.1-stable historical: 1,010/1,010 Unit &middot; 1,504/1,520 Integration &amp; Memory-Model, 16 platform/Vulkan skips)
</p>

<p align="center">
  <a href="https://www.youtube.com/watch?v=XoM8OK_03I0">Official Reveal Trailer</a> &nbsp;|&nbsp;
  <a href="https://youtu.be/YZkSTKLfK98">What landed in Version 1.0-stable</a> &nbsp;|&nbsp;
  <a href="https://github.com/builtbyahnaf/Nirqoba-Project-Examples">Example Projects</a> &nbsp;|&nbsp;
  <a href="https://github.com/builtbyahnaf/altair">Altair</a>: The official build system for Nirqoba <strong>(In Development)</strong> &nbsp;|&nbsp;
  <strong>VS Code Extensions:</strong> (In Development)
</p>

---

## Overview

**Nirqoba** is an ambitious, statically typed, high-performance systems and scientific programming language built by Muhammad Tahmid Ahnaf ([@builtbyahnaf](https://github.com/builtbyahnaf)). It is designed to unify general-purpose software development, advanced security, numerical computing, artificial intelligence, graphics, and systems programming within a single coherent compiler and runtime ecosystem.

Rather than forcing developers to compromise between productive high-level syntax and low-level mechanical sympathy, Nirqoba pairs a clear, structured syntax with native machine code generation via MLIR and LLVM. It provides a hybrid memory model powered by **Compiler-Driven Memory Management (CDMM)**: **deterministic ownership and borrowing by default**, coupled with an **opt-in, generational, incremental garbage collector** for cyclic graphs and **explicit, configurable allocators** (`arena`, `pool`, `slab`, `stack`, `region`, `buddy`, `tlsf`) for systems-critical paths.

> **Writing Nirqoba code (Humans & AI Agents):**
> - Complete Language & Syntax Reference: [docs/SYNTAX_GUIDELINES.md](docs/SYNTAX_GUIDELINES.md)
> - Generic Programming Guide: [docs/generics.md](docs/generics.md)
> - Closures, Captures and Environment Lifetimes: [docs/closure.md](docs/closure.md)
> - Event-Driven Programming, Callback Contexts, Events & Timers: [docs/event-driven.md](docs/event-driven.md)
> - Drop-in AI Coding Agent Rules: [docs/CODING_AGENTS.md](docs/CODING_AGENTS.md)
> - 1.0-Stable Implementation & Operations for AI Agents: [docs/NIRQOBA_DOCUMENTATION_FOR_AGENTS.md](docs/NIRQOBA_DOCUMENTATION_FOR_AGENTS.md)
> - Native Win32 & 2D Game Engine Guide: [docs/win32-game-engine.md](docs/win32-game-engine.md)
> - Win32 API Reference: [docs/win32-api-reference.md](docs/win32-api-reference.md)
> - Vulkan 1.x 3D API Reference: [docs/vulkan-reference.md](docs/vulkan-reference.md)
> - GPU Layer Guides: [docs/gpu-architecture.md](docs/gpu-architecture.md), [docs/gpu-backends.md](docs/gpu-backends.md), [docs/gpu-ownership-and-lifetime.md](docs/gpu-ownership-and-lifetime.md), [docs/gpu-resources-and-descriptors.md](docs/gpu-resources-and-descriptors.md), [docs/gpu-render-graph.md](docs/gpu-render-graph.md), [docs/gpu-synchronization.md](docs/gpu-synchronization.md)
>
> **Coding-agent quick start:** To start coding with Nirqoba using coding agents,
> download the `FOR_AGENTS.zip` from
> [Releases](https://github.com/builtbyahnaf/Project-Nirqoba/releases), extract it in
> your project folder, and prompt your agent to follow the files.

The long-term goal is simple:

**Build a language that is comfortable for everyday programming without sacrificing the capabilities required for demanding computational workloads.**

---

## Vision

Nirqoba is developed around five fundamental principles:

- **Readability:** Expressive, predictable brace-delimited syntax with explicit types, statement semicolons, lexical scopes, and local type inference (`let` / `var` / `const` / `register`) without indentation-sensitive pitfalls.
- **Performance:** Native compilation via MLIR dialects and LLVM PassBuilder optimization pipelines (`-O0` through `-O3`, `-Os`, `-Oz`), whole-program IPO, PGO, hardware-targeted SIMD vectorization, `--fast-math` reductions, pure-SSA `register` bindings, and interprocedural escape analysis with stack promotion.
- **Control:** Deterministic ownership and borrow checking by default, CDMM automatic strategy selection (stack, arena, unique ownership, shared ref-counting, tracing GC), custom allocators, custom bit-width numerics (`int4`..`int64`, `float4`..`double`, ternary/quantized types), and direct C FFI (`extern "C"`, `@repr(C)`).
- **Safety & Ergonomics:** Structured error handling with `Result<T, E>`, `Option<T>`, and `attempt` blocks, exhaustive `switch` over algebraic data types, generic structs/enums/traits/`impl` blocks, OOP encapsulation (`public`/`private` fields & methods), and structured `async`/`await` concurrency with typed channels.
- **Consistency:** A unified compiler pipeline where high-level abstractions lower cleanly through Typed IR (TIR) and MLIR into verified LLVM IR with zero hidden runtime overhead on release paths.

---

## Current Architectural Reality (`1.1-stable`)

| Area | Current Status (`1.1-stable`) |
|---|---|
| **Language Surface** | Feature-complete stable release: advanced generic programming (multiple type/value parameters, constraints and compound bounds, inference, generic aliases, generic methods, conditional/generic-interface `impl` templates, deterministic overload/impl selection, generic compile-time templates), compile-time functions, lazy folded constants, `static_assert` and type introspection, interfaces, `impl` blocks, OOP encapsulation (`public`/`private`), cross-module structs/classes/type aliases, path import aliasing (`import "path/to/module" as alias;`) with same-stem disambiguation, algebraic data types (`enum` with payloads + exhaustive `switch`/`match`), closures, `attempt` error handling, explicit `propagate` with `Option` and `Into<T>` error conversion, `Result<T, E>`, `Option<T>`, `Drop` destructors, modules & multi-file projects (`Nirqoba.toml` with `[build] link_libs`). |
| **Numerics & HPC** | Full signed/unsigned integers (`int4`..`int64`, `uint4`..`uint64`), floating-point widths (`float4`, `float8`, `float12`, `float16`, `float24`, `float`, `double`), native 1.58-bit ternary and 4/8/16-bit quantization, and pure-SSA `register` bindings. |
| **Standard Library (`lib/std/`)** | `List<T>` (growable, with owning-element `Drop`), fixed-capacity open-addressed `HashMap<K, V>` and `Set<T>` (owning-element `Drop`) with `text_map` string-key helpers, `string_owned` (`string.nrqba`), `file` I/O (`file.nrqba`), binary asset I/O (`fs.nrqba` / `nrq_fs_read_bytes`), 2D game math & `Vec2` (`math.nrqba`), 3D Vulkan linear algebra & camera math (`Vec3`, `Vec4`, `Mat4`, `perspective_vk`, `look_at_vk` in `math3d.nrqba`), `env` (`args`, `var`, `exit`), `path` (join/normalize/stem/extension), directory & text filesystem ops (`fs`), string utilities (split/join/trim/replace/parse), wall-clock UTC & monotonic `time` (`DateTime`, ISO-8601), seedable Xoshiro256** `random.Rng` with FNV-1a/SplitMix64 hashing, TOML 1.0.0 `tomlsupport` parser (canonical module, `import tomlsupport;`), typed configuration access/diagnostics, explicit-path file loading with IO/parse error separation & deterministic serializer, RFC 8259 `json` parser & compact/pretty serializer with exact 64-bit integers, FIPS 180-4 `hash` (SHA-256 and SHA-512, incremental contexts, streaming file hashing and digest utilities), ANSI/TrueColor `terminal.Terminal`, `unicode` (Unicode 15.1.0 strict UTF-8/UTF-16, surrogate pairs, extended grapheme clusters, display width and grapheme-safe slicing added in `1.143-beta`), extended monotonic/deadline/timeout waiting `time` (added in `1.143-beta`), `Option<T>`, `Result<T, E>`. |
| **Opt-In Media & Persistence Libraries** | Linked only when imported via `[build] link_libs`, never into the base runtime: `lib/sqlite` (SQLite with FTS5/JSON1, `Database`/`Statement`), `lib/std/image` (PNG/JPEG/BMP decoding via `stb_image`), `lib/audio` (polyphonic `miniaudio` mixing, headless mode for CI), and `lib/std/font` (TrueType metrics, glyph rasterization, atlas baking via `stb_truetype`). |
| **Win32 & 2D Game Engine (`lib/win32/`)** | Native Windows x64 application & game engine foundation: `NativeWindow` & `window_proc` (`user32`), keyboard & mouse input (`WM_MOUSEMOVE`/`WM_LBUTTONDOWN`/`WM_LBUTTONUP`, `GetAsyncKeyState`), high-resolution QPC/QPF `Timer` (`kernel32`), CDMM-safe `PixelBuffer` with clipped ARGB `blit_alpha`, GDI `present`/`present_scaled`/`present_rect` (`SetDIBitsToDevice` / `StretchDIBits`), raw `data`/`data_mut` accessors (`gdi32`), async WAV playback (`audio` / `winmm`), and `VK_KHR_win32_surface` bridging (`win32/vulkan.nrqba`). |
| **Vulkan 3D Foundation (`lib/vulkan/`)** | Hardware-accelerated Vulkan 1.x bindings (`x86_64-pc-windows-msvc`): 46 exact x64 `@repr(C)` core structs, dynamic entry/instance/device dispatch tables (`VulkanGlobal`, `VulkanInstance`, `VulkanDevice` via `vkGetInstanceProcAddr` / `vkGetDeviceProcAddr`), `Swapchain` + image views (with `recreate` and minimized-window `0x0` handling, and rollback of partially created handles), SPIR-V `.spv` loader (`fs.read_bytes`), color render pass, `GraphicsPipeline` (64-byte `Mat4` push constants), framebuffers, and bundled `vulkan-1.lib` import library with automatic `VULKAN_SDK`/`lib/vulkan` discovery. |
| **Compiler Pipeline** | Multi-stage native compiler: Lexer (with `\e` & `\xNN` escapes) -> Parser -> AST -> Sema (TypeChecker + Generic Instantiation + Ownership/Borrow Checker) -> TIR -> MLIR (`nrq` dialect) -> LLVM IR (`LLVMEmitter`) -> Native Object -> Native Executable on Windows x64 and Linux x64. Imports resolve public symbols unqualified at compile time; canonical unqualified usage is enforced by a configurable Low/Medium/High warning system (`NRQ4001`–`NRQ4003`, `--warnings`, `--warning-level`, `--no-warnings`, `--warning-confirm`) with an interactive High-warning confirmation prompt and exit code `5` on abort. |
| **Linux Support** | Portable POSIX runtime backends for I/O, files, filesystem, glob, environment, allocator, mapping, processes and networking/TLS; compiler include/library mapping, SysV x86_64 aggregate lowering, 8-byte GC span alignment, and scheduler shutdown/cancellation fixes. The `1.1-stable` tree was validated natively on Linux x86_64 on Zorin OS 18.2 (Linux 7.0.0-44-generic, GCC 13.3.0, LLVM/MLIR 23.1.4): unit `1,010/1,010`, integration and memory-model `1,504/1,520` (`0` failed, `16` platform/Vulkan skips: `15` `win32`-target fixtures and `1` Vulkan ICD fixture, not counted as passes), repeated stress `3/3` (`3,030` passes, zero failures/timeouts), both PGO fixtures with the vendored compiler-rt runtime, and native Linux archive/compression plus paired runtime-concurrency benchmarks. Windows-only secure-open/archive-rollback/adversarial/same-path-alias/>4 GiB-probe fixtures were skipped on Linux; secure-open remains a hint on POSIX. `1.095-psi` remains the prior Linux validation milestone: unit `1008/1008`, integration and memory-model `1,481/1,492` (`11` skips), stress `3/3`, PGO `2/2` and deadline-aware DNS/TLS deadlines. `LNX-01` is fixed with an opened-file `execveat` launch path. The Linux installer lives in its own repository. |
| **Debug & Tooling** | Opt-in `--debug` flag emitting verified LLVM `DIBuilder` metadata (`DICompileUnit`, `DISubprogram`, `!dbg` `DILocation`) with the CodeView module flag so Windows debuggers can obtain a `.pdb`, relocatable paths and Rust-style debug diagnostics (`= help:` fix hints), `nirqoba --version` reporting release, copyright and license, with zero overhead on release builds. |
| **Audit & Soundness** | The whole-codebase audit (`reports/nirqoba_audit_report.md`) was worked through across the parser, Sema, TIR (borrow flow, lifetime analysis, verifier), MLIR lowering, GC and allocators, scheduler and channels, stdlib, and installer. Lowering now traps on division and shift counts LLVM treats as undefined, and the runtime attributes and tail-call/effect passes only claim what they can prove. |
| **Windows Installer** | Hardened installer and uninstaller: the uninstaller validates its target directory before elevating, never follows junctions or symlinks, and no longer shells out to `cmd.exe`; the installer bounds-checks its payload, blocks zip-slip paths, handles long paths, and never overwrites `PATH` after a failed registry read. |
| **Optimization Backend** | LLVM 23.1.4 PassBuilder (`-O0`–`-O3`, `-Os`, `-Oz`), whole-program IPO (`--ipo=standard\|aggressive\|minimal`), instrumentation & sample PGO (`--pgo-generate`, `--pgo-use`, `--pgo-sample`), SIMD vectorization, `--fast-math`, `--remarks`. |
| **Memory Model (CDMM)** | Hybrid: deterministic ownership & borrowing by default, interprocedural escape analysis & stack promotion, scoped arenas/pools, sharded atomic `shared` ref-counting, explicit `manual` allocators, and opt-in generational incremental GC (`H0`/`H8`/`H16` layouts, hardened TLABs). |
| **Concurrency** | Stackless coroutine state machines (`async`/`await`), `Task<T>`, `launch`, structured scopes, cooperative cancellation, typed channels, `await for` streams, coroutine-safe mutex/semaphore, `with_timeout`; native threads, mutex/rwlock/condvar/sem/barrier/once, atomics, futures, cancellation and task groups with work-stealing scheduler; Windows and Linux validated. |
| **FFI & Native ABI** | Direct C interoperability via `extern "C"` with calling-convention annotations (`__stdcall`, `__cdecl`, `__fastcall`, `__win64`, `__sysv64`, `__vectorcall`), per-call-site variadics, opaque unowned `ptr void` handles, `@repr(C)` structs, C function pointer callbacks, and `--link-lib`/`--link-arg` forwarding. |
| **Target Architecture** | Windows x64 MSVC primary (`x86_64-pc-windows-msvc`); `portable`, `native` (`--native`), and `explicit` target profiles (`--target`, `--target-cpu`, `--target-features`). |
| **Post-v1.0 Horizon** | Native PDB emission and richer debug info, first-class tensors & autodiff graphs, explicit GPU runtime & compute kernels, cross-platform Linux/macOS targets. |

---

## What Makes Nirqoba Different?

### 1. Compiler-Driven Hybrid Memory Management (CDMM)

Instead of forcing one memory model across an entire application, Nirqoba lets the compiler and developer select the exact lifetime strategy each allocation needs:

1. **Deterministic Ownership & Borrowing (Default):** Owned values, owned arrays (`memory.owned_array<T>(len)`), and standard collections (`List<T>`, `HashMap<K, V>`, `Set<T>`) transfer on move, support dynamic field reallocation, and run `Drop` destructors deterministically on scope exit. Borrowed views (`borrow array_view<T>`, `borrow mut ...`) are checked at compile time with zero runtime cost.
2. **Escape Analysis & Automatic Stack / Arena Promotion:** Non-escaping allocations are promoted to function-entry stack slots (`alloca_at_entry` with 16-byte SIMD alignment floors) or scoped arenas automatically. Use `--inspect-cdmm` to audit every compiler memory decision.
3. **Opt-in Generational & Incremental GC:** Disabled by default for ownership-only code (zero GC runtime calls or root frames emitted). When engaged for cyclic or dynamic graphs, the runtime provides young/old generations, hardened thread-local allocation buffers (TLABs), adaptive object headers (`H0` headerless, `H8` compact, `H16` extended/SoA), atomic safepoints, liveness-aware shadow-stack root frames, and sliced incremental marking/sweeping.
4. **Pluggable Explicit Allocators:** Per-operation or scoped `arena`, `pool`, `slab`, `stack`, `region`, `buddy`, and `tlsf` allocators with tracked lifetimes and provenance checking.

### 2. Predictable, High-Performance Code Generation

Nirqoba compiles directly to native machine code through MLIR and LLVM 23.1.4:
- **Zero-Overhead Release Path:** Debug metadata (`DIBuilder`, `!dbg`), TIR/MLIR source locations, and Rust-style diagnostic fix synthesis are gated strictly behind `--debug` / `--debug-enabled`, leaving production builds completely pristine.
- **`register` SSA Bindings & Custom Bit-Width Numerics:** `register` bindings forbid address-of (`&`) and escaping captures, guaranteeing pure SSA lowering. Arbitrary bit-width integers (`int4`..`int64`), floats (`float4`..`double`), and native quantized formats lower directly to LLVM IR.
- **Whole-Program Optimization:** All imported modules lower into a single merged LLVM module, enabling cross-module inlining, IPSCCP, Attributor memory-effect inference, SIMD loop vectorization, and PGO without a separate LTO link step.

### 3. Readable Syntax Without Hidden Costs

```nirqoba
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum FileError {
    FileDoesNotExist,
    AccessDenied,
    SecurityRejected
}

Result<int, FileError> function read_value(int mode) {
    if (mode == 0) {
        return Result<int, FileError>.Ok(41);
    }
    if (mode == 1) {
        return Result<int, FileError>.Err(FileError.AccessDenied);
    }
    return Result<int, FileError>.Err(FileError.FileDoesNotExist);
}

// The assignment is complete on every path: the Ok edge carries the payload, and
// each handled error edge yields a replacement through `fallback`.
int function resolve(int mode) {
    let int value = attempt read_value(mode) fetch_error {
        error_type FileDoesNotExist: fallback 7;
        error_type AccessDenied OR SecurityRejected: fallback 9;
    };
    return value;
}

int function main() {
    print(resolve(0));
    print(resolve(1));
    print(resolve(2));
    return 0;
}
```

### 4. Explicit Systems & Heterogeneous Computing Philosophy

Nirqoba follows a predictable, CPU-first model:
- No hidden background GC or scheduler threads unless explicitly invoked.
- Direct native interoperability with C ABIs (`extern "C"`, `@repr(C)`), Win32 I/O, and process environment primitives without heavy FFI marshaling layers.

---

## Compiler Architecture

```text
          Nirqoba Source (.nrqba) + lib/std/*.nrqba
                             │
                             ▼
                Lexer & Recursive-Descent Parser
                             │
                             ▼
                            AST
                             │
                             ▼
            Semantic Analysis & TypeChecker (Sema)
   (Generics, traits, OOP visibility, ownership, borrow checker)
                             │
                             ▼
           Typed Intermediate Representation (TIR)
    (CDMM strategy, escape/lifetime analysis, drop synthesis,
              root liveness, debug-only locations)
                             │
                             ▼
                   MLIR Dialects (`nrq`)
     (Canonicalization, CSE, SCCP, bounds guards, cleanup,
             optional DIScope pass under --debug)
                             │
                             ▼
                  LLVM IR (`LLVMEmitter`)
     (Direct release path OR verified DIBuilder !dbg path;
        PassBuilder -O0..-O3 / -Os / -Oz, IPO, PGO, SIMD)
                             │
                             ▼
            ObjectEmitter -> Native COFF (.obj)
                             │
                             ▼
      Linker (lld-link / link.exe) + nirqoba_runtime.lib
                             │
                             ▼
                 Native Executable (.exe)
```

---

## Development Status & Roadmap

Current release: **`1.155-beta`** - Reliability, Memory Safety & Limitation Mitigation. It hardens Windows process ownership (per-child Job Objects with kill-on-close, suspended create/assign/resume, descendant termination before reader joins, bounded reader join with `CancelSynchronousIo`, overlapped cancellable stdin), adds `wait_timeout`, `terminate_tree`, timed stdin writes and stream truncation flags, caps captured/spooled streams at 16 MiB per stream with explicit truncation/spool-failure reporting, bounds DNS resolver admission with explicit `Busy` errors, adds `fs.link_count` and archive hard-link overwrite refusal plus journaled extraction recovery (`archive.recover_extraction`), and retains only the non-regressing inline shrink precondition in the JSON removal path after paired testing cleared the `1.151-beta` accessor and mutation regressions (no speedup claimed). Windows x64 validation this milestone: targeted unit filters `172/172` (ProcessRuntimeTest 17, FsStreamRuntimeTest 8, BorrowFlowTest 14, OwnershipTest 46, NetTest 12, SyncTest 59, AsyncSyncTest 16), targeted integration `33/33`, cleanup/archive/process/networking memory-model selection `28/28`, all with `0` failed and `0` skipped; paired 6-session stdlib benchmark has all checksums matched and all medians within +/-3.3% (no confirmed win or regression). The full unit/integration/memory-model suite, stress, PGO, examples and installer were not rerun. Native Linux validation is deferred in the dedicated `1.155-beta` section of `TODO_FOR_LINUX.md`; macOS remains unsupported. Residual limits (cooperative archive recovery, preflight hard-link race, permanently stuck DNS workers, indirect async-sync acquisition, TIR/QA2-03/SC-02/SC-03, unintegrated process cancel tokens) remain documented in `docs/TODO.md`. See `docs/VERSION_LOG_v2.md` for the full record.

Previous stable release: **`1.1-stable`** — the stable milestone consolidating the audited `1.0-stable` language and toolchain with the V2 work and the `1.089-psi` through `1.098-psi` hardening passes. It includes speculative parser state/diagnostic restoration, TIR `dynamic_array` indexed lvalue and dereferenced aggregate ownership plus null-arena and nested owned-array element teardown, handle-anchored secure filesystem opens and archive extraction without check-then-open traversal, destination-local archive rollback backups, physical file-identity same-path GZIP rejection, GZIP file-helper write-count and empty-member fixes, the `read_owned_text` allocation-failure sentinel, JSON key-index and SHA-256 fast paths, a genuine `4 GiB + 8 KiB` sparse read probe, and a vendored compiler-rt Windows PGO profile runtime. Windows x64 validation: build parity `452`, unit `992/992`, integration and memory-model `1,520/1,520` with `0` skipped, and stress `3/3` (`2,973` passes on the earlier pre-follow-up tree; not rerun for the follow-ups). Native Linux x86_64 validation: unit `1,010/1,010`, integration and memory-model `1,504/1,520` (`0` failed, `16` platform/Vulkan skips not counted as passes), stress `3/3` (`3,030` passes), PGO `2/2`, and native archive/compression plus paired runtime-concurrency benchmarks. The real >4 GiB text destination allocation paths (`file.read_text`, `file.read_text_owned`, `nrq_fs_read_text_copy` behind `fs.read_text`, and `fs.read_text`) were executed with temporary Windows probes against a genuine `4,294,975,488`-byte sparse file; all boundary markers and the trailing NUL verified, and the temporary file was removed (the probes are not committed fixtures). No confirmed critical or high-severity release blocker remains in the audited scope; residual archive/TIR/performance limits and the lack of macOS validation are documented in `docs/KNOWN_DEFECTS.md`, `docs/TODO.md` and `TODO_FOR_LINUX.md`. See `docs/VERSION_LOG_v2.md` for the full release record. The `1.098-psi` release was the fifth stabilization milestone toward `1.1-stable`: speculative parser state/diagnostic restoration, TIR `dynamic_array` indexed lvalue and dereferenced aggregate overwrite release, handle-anchored Windows secure filesystem opens and archive extraction, GZIP file-helper write-count and empty-member fixes, the `4 GiB + 8 KiB` sparse read probe, and the vendored compiler-rt Windows PGO profile runtime; no language features were added and the only public API addition is `fs.open_secure() = 64`. The previous `1.097-psi` release was the fourth stabilization milestone: compiler and platform-neutral stdlib hardening for comptime integer/cast folding, pattern literal/range representability, `uint64` cast literal exemption scope, TOML/JSON builder tree invariants and TOML dotted-key/header depth limits, TOML table key index, strict DEFLATE trailing-data rejection, exact archive compression-ratio preflight, archive extraction collision/rollback recording, and Windows >4 GiB text reads; Windows x64 build parity `452`, unit `965/965`, integration and memory-model `1,497/1,499` with `2` PGO skips. The parallel `1.095-psi` release added native Linux validation, the `LNX-01` opened-file `execveat` process launch, process/environment/file/condvar/print hardening, deadline-aware DNS resolution, eager async-sync waiter pruning, complex-resource rollback capture, generation-safe tagged sync tokens and paired Linux runtime-concurrency benchmarks (Linux unit `1008/1008`, integration and memory-model `1,481/1,492` with `11` platform/Vulkan skips, stress `3/3`, PGO pass; Windows x64 was not validated for that milestone). The `1.093-psi` release was the third stabilization milestone: runtime/concurrency hardening for destroy races, shutdown waits, scheduler/timer/channel/async-sync races, thread registration, I/O stream serialization and `nrq_read_line` error propagation, plus a paired C ABI runtime benchmark; Windows x64 build parity `452`, unit `971/971`, integration and memory-model `1,488/1,490` with `2` PGO skips; see `docs/VERSION_LOG_v2.md`, `docs/TODO.md`, `benchmarks/runtime_concurrency/` and `TODO_FOR_LINUX.md`. The `1.091-psi` release was the second audit and hardening milestone (frontend range/diagnostic and nesting fixes, ownership/field-move/uninit/borrow-flow lifetime fixes, URL/archive/list standard-library hardening; see `docs/VERSION_LOG_v2.md`). The `1.089-psi` release was the first audit and hardening milestone (canonical unqualified imports, the `NRQ4001`-`NRQ4003` warning system and the Altair-oriented configuration foundation; see `docs/warnings.md` and `docs/imports.md`, plus the earlier `docs/serialization.md`, `docs/io.md`, `docs/system-programming.md`, `docs/networking.md`, `docs/concurrency.md`, `docs/closure.md`, `docs/propagation.md`, `docs/patterns.md`, `docs/generics.md`, `docs/comptime.md` and `docs/readonly.md`). The `1.0-stable` release was the first stable release: the language, runtime and toolchain as audited in `reports/nirqoba_audit_report.md`.

| Milestone | Scope | Status |
|---|---|---|
| **Phases 1–6** | Core pipeline, types, control flow, structs, modules, owned arrays, views | Completed |
| **PO 3.1–3.6 & GC 1.1–1.5** | PassBuilder, alias/escape analysis, root liveness, SIMD, generational incremental GC | Completed |
| **MMM Phases 1–9** | Ownership categories, moves, `Drop`, borrow CFG, arenas/pools, sharded `shared`, explicit GC, `manual`, zero-prefix allocation | Completed |
| **Phases 10–13** | Coroutines (`async`/`await`), `Task<T>`, `launch`, structured scopes, channels, streams, mutex/semaphore, `with_timeout` | Completed |
| **0.947–0.957-beta** | Generics, traits, `impl` blocks, dynamic field reallocation, owning collection `Drop` (`List`, `HashMap`, `Set`), CDMM runtime hardening (`KD-001` & `KD-002` resolved) | Completed |
| **0.961–0.963-beta** | Performance optimization pass, custom bit-width numerics (`int4`..`int64`, `float4`..`double`), quantization, `register` bindings | Completed |
| **0.965–0.987-beta** | ADTs & exhaustive `switch`, `attempt` error handling, `Result`/`Option`, closures, C FFI (`extern "C"`, `@repr(C)`), OOP encapsulation, stdlib (`string`, `file`, collections) | Completed |
| **0.989-beta** | `lib/std/env.nrqba` (`args`, `var`, `exit`), CLI arg forwarding, debug-only TIR/MLIR source locations, Rust-style debug diagnostics | Completed |
| **0.991-prerelease** | `--debug` LLVM `DIBuilder` translation (`DICompileUnit`, `DISubprogram`, `!dbg`), release-path isolation, Factory QA | Completed |
| **0.992–0.995-prerelease** | `lib/win32/` native windowing, `PixelBuffer` 2D software graphics & GDI blitting, `Timer`, `math`, `fs` binary I/O, `audio`, FFI calling conventions | Completed |
| **0.996-prerelease** | `lib/vulkan/` Vulkan 1.x 3D foundation, `math3d`, `win32_vulkan` surface bridge, `PixelBuffer.present_scaled`/`data_mut`, module import aliasing (`as alias`) | Completed |
| **0.997-prerelease** | SQLite, JSON, image decoding, polyphonic audio, TrueType fonts, path/fs/string/time/random stdlib, opt-in static libraries | Completed |
| **0.998-prerelease** | Whole-codebase audit correctness pass across parser, Sema, TIR, lowering, runtime, stdlib, installer, and Vulkan (hardened uninstaller/installer, Vulkan handle rollback and minimized-window swapchain recovery) | Completed |
| **1.0-stable** | Audit closure pass (borrow flow, verifier), 704 unit + 1,102 integration tests, Windows installer | **Released** |
| **V2 Micro-Phases 1-14 (1.003-1.055-beta)** | System/io, serialization, hashing, archive/compression/imports, GC hardening, networking/TLS/HTTP, Linux networking validation, native concurrency runtime/builtins, source-aware readonly, recursive pattern matching and destructuring, compile-time functions/evaluation and introspection, mature generic programming, advanced pattern matching (match statements, interval range coverage, reference-aware and compile-time patterns, cross-module visibility), explicit error propagation (`propagate` keyword, Result and Option early return, `Into<T>` error conversion, full cleanup/CDMM paths); Windows full-suite validated, Linux networking/TLS validated, Linux Phase 9 concurrency build-only | Completed |
| **1.061-beta** | Linux compatibility merge: portable POSIX runtime backends, SysV x86_64 aggregate lowering, driver library mapping/link ordering, 8-byte GC span alignment, await cancellation and scheduler shutdown fixes, portable Linux unit tests and CI dependencies; Linux unit and integration/memory-model suites validated | **Released** |
| **1.064-beta** | V2 Micro-Phase 16 closure capture and environment lifetimes: by-value owned/`Drop` capture transfer, shared capture retention, mutable capture cells with payload teardown, nested capture provenance, environment liveness words, compile-time escape rejection (`NRQ3043`/`NRQ3044`), exactly-once cleanup, memory-model fixtures and closure benchmark; Windows x64 full fixture suite validated | **Released** |
| **1.071-beta** | V2 Micro-Phase 17 Linux networking/TLS/HTTP and concurrency completion: POSIX close-wake and poll cancellation, OpenSSL init/error/partial-write/clean-close hardening, scheduler/cancellation/channel/atomic/sync lifecycle fixes, task timeout scope preservation, async sync cancellation rollback, filtered/timeout and stress tooling, concurrency benchmark runner; Linux unit `877/877`, integration and memory-model `1,375/1,386` (`11` skips), repeated stress and benchmarks validated; Windows x64 revalidation outstanding | **Released** |
| **1.075-beta** | V2 Micro-Phase 18 portable process I/O and child-process control: `stdio_stream()` mode-3 spooled incremental binary-safe reads with bounded memory, `set_output_file`/`redirect_*` mode-4 direct file redirection, separate stdin/status locking, broken-pipe normalization, process orchestration fixture, memory/lifecycle tests and memory benchmarks; merged with Phase 17 and Windows x64 validated | **Released** |
| **1.078-beta** | V2 Micro-Phase 19 TOML typed configuration access and diagnostics on the existing parser/node-pool model: `TomlSection`/`TomlLookup<T>`/`TomlDiagnostic`, optional and required typed lookups for every TOML kind with strict no-coercion checks and exact `int64`/date-time values, nested table and `[[target]]` traversal, strict allowed-key validation, consumer value errors and `path:line:column` formatting, `altair.toml` typed-consumption fixture, negative diagnostics and memory cleanup fixtures, repeated lookup/nested/diagnostic benchmark; Windows x64 build parity `440`, unit `880/880`, integration and memory-model `1,392/1,394` (`0` failed, `2` PGO skips) | **Released** |
| **1.082-beta** | V2 Micro-Phase 20 canonical `tomlsupport` TOML module and explicit-path file loading: `load_file`/`load_file_with_depth`, `TomlFileError` with separate IO/parse kinds and preserved path/line/column, `format_file_error`/`file_error_kind_name`, legacy `parse_file` preserved, zero-leak parse/load error paths, Nirqoba-only `altair.toml` disk loader fixture and example, Phase 20 tooling benchmark; compiler module resolver hardening with canonical path dedupe, deterministic load/topological order, deduplicated transitive/diamond imports, root-file dedupe, per-module visibility fixtures, mapping-conflict checks on loaded files and chain diagnostics for cyclic/missing modules; Windows x64 build parity `440`, unit `880/880`, integration and memory-model `1,401/1,403` (`0` failed, `2` PGO skips) | **Released** |
| **1.086-beta** | V2 Micro-Phase 21 canonical unqualified imports and warning system: unqualified resolution extended to multiple imports, nested/transitive modules, generics and cross-module references with preserved visibility, shadowing and ambiguity; High-severity `NRQ4001` redundant module qualification warning with source-position diagnostic, replacement suggestion and legitimate-qualification exemptions; configurable Low/Medium/High warning catalog (`NRQ4001`–`NRQ4003`), filtering (`--warnings`, `--warning-level`, `--no-warnings`) and interactive High-warning confirmation (`--warning-confirm=auto\|always\|never`, exact prompt, `Y` continues, `N`/EOF aborts with exit code `5`); standard library and examples migrated to canonical unqualified usage (619 redundant qualifications removed); Altair-oriented configuration foundation with manifest-relative lexical path resolution, value-validation diagnostics and Nirqoba-only `altair_manifest_foundation` fixture; new `docs/warnings.md`; Windows x64 build parity `440`, unit `887/887`, integration and memory-model `1,422/1,424` (`0` failed, `2` PGO skips) | **Released** |
| **1.089-psi** | First audit and hardening milestone toward `1.1-stable`: compiler lifetime fixes, backend 64-bit target rejection, standard-library security/validation fixes, QA runner/script hardening, condvar reliability, reproducible benchmarks; no new language features; Windows x64 build parity `440`, unit `896/896`, integration and memory-model `1,429/1,431` (`0` failed, `2` PGO skips); Linux validation deferred (LNX-01) | **Released** |
| **1.091-psi** | Second audit and hardening milestone toward `1.1-stable`: frontend literal/separator/NUL validation, parser/Sema/TIR depth limits and diagnostic caps, per-field Drop liveness and uninit guards, stored-view/assignment ownership fixes, path-aware borrow invalidation, URL/list/archive hardening, deep/nested/generic/loop/closure/error field-move fixtures, debug/release and benchmark checks; no new language features; Windows x64 build parity `440`, unit `902/902`, integration and memory-model `1,488/1,490` (`0` failed, `2` PGO skips); Linux validation still deferred (LNX-01) | **Released** |
| **1.093-psi** | Third stabilization milestone toward `1.1-stable`: runtime/concurrency hardening for sync destroy races and lost wakeups, in-flight future continuation/cancel callback waits, scheduler timer/shutdown/priority/group races, channel rendezvous and async-sync cancellation rollback, thread registration and construction windows, I/O stream serialization and read-error reporting, subprocess fatal test harness, repeated stress tests and paired C ABI runtime benchmark; no new language features; Windows x64 build parity `452`, unit `971/971`, integration and memory-model `1,488/1,490` (`0` failed, `2` PGO skips); Linux validation still deferred (LNX-01) | **Released** |
| **1.095-psi** | Fourth stabilization milestone toward `1.1-stable`: native Linux validation, `LNX-01` fixed via opened-file `execveat`, confirmed security-audit fixes (stream caps/truncation query, SIGPIPE-safe file writes, serialized env, EOF/error file reads, pending-SIGPIPE preservation, condvar publication-time timeout classification, print validation, Windows source parity), deadline-aware DNS resolution, eager async-sync waiter pruning and complex-resource rollback capture, generation-safe tagged sync tokens, PGO fixtures passing on Linux, and paired Linux runtime-concurrency benchmarks; Linux unit `1008/1008`, integration/memory-model `1,481/1,492` (`0` failed, `11` skips), stress `3/3`, PGO pass; Windows x64 unvalidated; platform-resolver worker limit documented | **Released** |
| **1.097-psi** | Fourth stabilization milestone toward `1.1-stable`: Windows-validated compiler and stdlib hardening for comptime integer wrapping/unsigned compares/width-correct shifts/literal suffixes/float-cast range checks, pattern literal and range representability, nested `uint64` cast literal scope, JSON/TOML builder tree invariants and TOML dotted-key/table-header depth limits, open-addressing TOML key index, strict DEFLATE trailing-data rejection, exact archive compression-ratio preflight, archive case-collision and rollback recording, and Windows >4 GiB text reads; security adversarial and regression fixtures added; no new language features; Windows x64 build parity `452`, unit `965/965`, integration and memory-model `1,497/1,499` (`0` failed, `2` PGO skips); Linux/macOS not validated for this milestone | **Released** |
| **1.098-psi** | Fifth stabilization milestone toward `1.1-stable`: speculative parser delimiter/diagnostic/token-split restoration, TIR `dynamic_array` indexed lvalue and dereferenced aggregate overwrite release, handle-anchored Windows secure filesystem opens and archive extraction without check-then-open traversal, GZIP file-helper write-count and empty-member fixes, genuine `4 GiB + 8 KiB` sparse read probe, and vendored compiler-rt Windows PGO profile runtime; regression/adversarial fixtures added; no new language features, only `fs.open_secure() = 64` added; Windows x64 build parity `452`, unit `965/965`, integration and memory-model `1,509/1,509` (`0` failed, `0` skipped); Linux/macOS not validated for this milestone | **Released** |
| **1.1-stable** | Stable release consolidating the audited `1.0-stable` language/toolchain with V2 work and the `1.089-psi`–`1.098-psi` hardening passes: parser speculative-state restoration, TIR ownership/teardown fixes (including null-arena and nested owned-array elements), handle-anchored secure filesystem opens and archive extraction, destination-local archive rollback backups, physical same-path GZIP rejection, GZIP file-helper fixes, `read_owned_text` OOM sentinel, JSON/SHA-256 fast paths, genuine `4 GiB + 8 KiB` sparse read probe, vendored compiler-rt PGO runtime, and real >4 GiB text-allocation probe verification; Windows x64 build parity `452`, unit `992/992`, integration and memory-model `1,520/1,520` (`0` skipped), stress `3/3` on the pre-follow-up tree; native Linux x86_64 unit `1,010/1,010`, integration and memory-model `1,504/1,520` (`16` platform/Vulkan skips), stress `3/3`, PGO `2/2`, and native benchmarks; macOS unvalidated | **Released** |
| **1.155-beta** | Reliability, Memory Safety & Limitation Mitigation: per-child Job Object process containment, suspended create/assign/resume, descendant termination before reader joins, bounded reader joins with `CancelSynchronousIo`, non-locking waits, overlapped cancellable stdin; new `wait_timeout`/`terminate_tree`/`write_stdin_timeout`/truncation APIs and 16 MiB stream caps; bounded DNS admission queue (32) with `NRQ_NET_ERR_BUSY`/`Busy` errors and debug hooks; `fs.link_count` and archive hard-link overwrite refusal; journaled extraction with size/CRC backup confirmation, `ERR_RECOVERY_REQUIRED`, retry-safe `archive.recover_extraction`; JSON removal shrink guard retained and regressive accessor inlining reverted after paired testing; TODO/Linux/concurrency/cleanup/io/networking/archive docs; Windows x64 targeted unit `172/172`, targeted integration `33/33`, memory-model selection `28/28`, paired stdlib all checksums matched and all deltas within +/-3.3% (no confirmed win/regression); full suite, stress, PGO, examples, installer not rerun; Linux/macOS not validated | **Released** |
| **1.151-beta** | Runtime Hardening & Peak Performance Model: opened-handle `File.same_file` / `File.truncate` (`nrq_fs_file_same`, `nrq_fs_file_truncate`) with handle-compared, non-truncating-open GZIP destination overwrite; `string_builder.append_range` compiler/lowering/runtime builtin used by JSON escaped/plain segment copying; slot-table `index_rehash`, 1024-slot shrink floor and 2500-key shrink fixture; conservative `may_be_unserializable` hint plus one-pass strict JSON serialization and validate-first fallback; HMMM + CDMM architecture/performance policy document; full TODO classification and deferred Linux checklist; paired stdlib results recording `hash_digest_hex_us` `+16.6%` (`6/6`) and `json_escaped_stringify_us` `+10.8%` (`5/6`) confirmed wins, with `json_at_us` (`-13.6%`, `0/6`) and `json_mutation_us` (`-5.8%`, `1/6`) explicitly recorded regressions; Windows x64 unit `1,110/1,110`, targeted integration `59/59` (`0` failed, `0` skipped), cleanup/archive/process memory-model `28/28` (`0` failed, `0` skipped); full suite, stress, PGO and examples not rerun; Linux native validation deferred in `TODO_FOR_LINUX.md`; no Linux/macOS performance or validation claim | **Released** |
| **1.134-beta** | WORA & platform-aware language architecture: target model with host/target split, `@cfg(...)` conditional compilation, compile-time platform builtins and folding, capability catalog and `--capability` overrides, `nirqoba target` command, `platform` stdlib module, capability-gated `terminal`, cross-target check/IR/ELF-object emission from Windows x64 (`NRQ5015` cross-link rejection), new platform docs/TODOs; Windows x64 build, full unit `1,044/1,044`, platform unit filters `73/73` (PlatformTest 10, CfgTest 25, PlatformBuiltinTest 15, CliTest 23), targeted integration filter `platform_\|target_profile\|target_triple` `52/52` (0 failed, 0 skipped; 38 new fixtures); Linux native validation deferred in `TODO_FOR_LINUX.md`; no GPU/Nirqoba-Graphics changes | **Released** |
| **1.138-beta** | Fine-grained conditional compilation & portable module architecture: nested `@cfg` on struct fields, class/interface/impl/trait members, enum variants and nested declarations; excluded members absent from semantics/layout/overloads/conformance/repr (`NRQ2017`/`NRQ2018`); new `vendor`/`environment`/`pointer_bits`/`host_abi`/`config` predicates and repeatable `--cfg-symbol`; target-specific `@repr(C)` layouts and enum representation; deterministic `lib/platform/<selector>/` portable module overlays with `NRQ2019`/`NRQ2020`; `platform` stdlib wrappers; `examples/portable/` eight-scenario tree; Windows x64 unit filters `99/99` (CfgTest 36, CfgSemanticsTest 4, PlatformTest 10, PlatformBuiltinTest 15, CliTest 24, TargetTest 10), integration filters `platform_` `69/69`, `cfg_` `37/37`, `target_profile` `12/12`, `import_\|module_` `37/37`; Linux native validation deferred in `TODO_FOR_LINUX.md`; no GPU/Nirqoba-Graphics changes | **Released** |
| **1.147-beta** | Event-Driven Programming & Callback Safety: explicit `ptr void` callback contexts with borrowed (`future.then_ctx`, `cancel.on_cancel_ctx`) and ownership-transferring (`future.then_owned`, `cancel.on_cancel_owned`) registrations, exactly-once release callbacks, `clear_then`/`clear_on_cancel` wait/reentrancy rules and install-loop replacement ordering; portable `event.*` builtins (manual/auto-reset, `is_set`, timed and monotonic-deadline waits, wait-any/wait-all, cancellation-aware variants, `native_handle`, `live_count`) over Win32 kernel events and `WaitForMultipleObjects` with an explicit Linux unsupported stub; cancellation native wait signal/lease and priority over auto-reset signals; `timer.*` drift-aware one-shot/repeating/absolute-deadline timers on one portable monotonic service thread with missed-period coalescing, overflow saturation and ≤10 ms cancellation-aware polling; deterministic timer → event → cancel → future shutdown drain order; compiler exposure with `event`/`timer` local-name shadow guards; nine Nirqoba-only `examples/events_callbacks/` examples, 11 positive fixtures (including 100-round stress and shadowing regression), 5 negative compile-diagnostic fixtures, new `docs/event-driven.md` and updated closure/FFI/concurrency/timing/cleanup/platform/portability/NirqoTUI docs; Windows x64 full unit `1,108/1,108`, targeted integration `20/20` (`0` failed, `0` skipped), stress `3/3` repeated and examples `9/9` (full integration/memory-model suite not rerun); Linux native validation deferred in `TODO_FOR_LINUX.md`; no TUI framework, event loop or GPU/Nirqoba-Graphics changes | **Released** |
| **1.143-beta** | Terminal, Unicode & System Programming Foundations (enablement for the separate NirqoTUI project; no TUI framework or POSIX backend): Unicode 15.1.0 runtime/stdlib (`import unicode;`) with strict UTF-8/UTF-16, surrogate pairs, UAX #29 extended grapheme clusters including GB9c, terminal display width distinct from code-point count, and safe slicing; reproducible UCD generator and official 1187-line grapheme fixture; monotonic nanoseconds, high-resolution sleep, overflow-safe deadlines and timeout-aware `WaitForSingleObject` handle waits exposed through opaque `ptr void` handles; legacy `terminal` ANSI helpers routed through unbuffered `io.write_stdout` to fix ordering, raw-mode rollback/idempotency and `Drop` restore, `flush()` documented no-op; real Windows x64 FFI/ABI probes for `ReadConsoleInputW`/`WriteConsoleInputW`/`WriteConsoleW`/`GetConsoleScreenBufferInfo`/`WaitForSingleObject`/`SetConsoleCtrlHandler`/`CreateEventW`/`CloseHandle`/`GetProcessHandleCount`/`GetLastError`; ten `examples/nirqotui/` integration probes and new Unicode/FFI/timing/cleanup/terminal-contract/NirqoTUI docs; missing language capabilities (C unions, bitfields, pointer casts, mutable callback context) recorded in `docs/TODO.md`; Windows x64 unit `UnicodeTest 4/4`, `TimeWallClockTest 4/4`, `IoTest 7/7`, focused integration `103/103` (0 skipped), cleanup memory-model `10/10`; Linux implementation/validation deferred in `TODO_FOR_LINUX.md`; no Nirqoba-Graphics duplication | **Released** |
| **Post-v1.0** | Native CodeView/PDB emission, tensors & autodiff graphs, GPU compute runtime, Linux/macOS targets | Planned |

---

## Repository Structure

```text
Project-Nirqoba/
├── CMakeLists.txt           # Root build configuration (version 1.1-stable)
├── compiler/                # Frontend, AST, Sema, TIR, MLIR lowering, LLVM codegen, CLI Driver
│   ├── include/nirqoba/     # Public compiler headers
│   └── lib/                 # Frontend, Sema, TIR, Lowering, Backend (LLVMEmitter, ObjectEmitter), Driver, CLI
├── runtime/                 # Native C++20 runtime library (nirqoba_runtime / nirqoba_runtime_debug)
│   ├── include/nirqoba/runtime/ # Public headers (gc.h, allocator.h, io.h, process.h, net.h, thread.h, sync.h, atomic.h, future.h, cancel.h, readonly.h, scheduler.h, version.h, ...)
│   └── src/                 # Platform I/O and POSIX/Linux backends, allocators, generational GC, TLABs, coroutine/thread/sync/atomic/future/cancel runtime, work-stealing scheduler, readonly handle runtime
├── lib/                     # Nirqoba libraries (.nrqba modules)
│   ├── std/                 # env, file, fs, glob, hash, io, json, tomlsupport, text_codec, archive, compression, math, math3d, option, path, process, random, result, string, terminal, time, net, tls, url, http, collections/, image/, font/
│   ├── sqlite/              # Opt-in SQLite persistence (Database, Statement)
│   ├── audio/               # Opt-in polyphonic game audio (AudioEngine, Sound)
│   ├── win32/               # Native Win32 windowing, GDI PixelBuffer, QPC Timer, audio, win32_vulkan bridge
│   └── vulkan/              # Vulkan 1.x types, dynamic loader, swapchain, SPIR-V pipeline, vulkan-1.lib
├── tests/                   # Test suites (C++ unit tests + integration & memory-model cases)
│   ├── unit/                # GoogleTest unit test suite
│   ├── integration/         # End-to-end positive, negative, MLIR, CLI, PGO, and project tests
│   ├── memory_model/        # Ownership, borrow, arena, pool, shared, manual, and GC contract tests
│   └── readiness/           # Historical Phase 6 readiness corpus and microbenchmarks
├── benchmarks/              # Comparative stress suites (vs C, C++, Rust, Java, Python, JS) and archive/compression/import baselines
├── docs/                    # Language reference, AI agent guide, Win32/Vulkan API refs, VERSION_LOG
│   ├── SYNTAX_GUIDELINES.md # Comprehensive human & AI language/syntax reference (~15,000 lines)
│   ├── CODING_AGENTS.md     # Drop-in coding guide for AI agents writing Nirqoba
│   ├── NIRQOBA_DOCUMENTATION_FOR_AGENTS.md # 1.0-stable implementation & operations reference for AI agents (V2 excluded)
│   ├── win32-game-engine.md # Native Win32 & 2D game engine walkthrough
│   ├── win32-api-reference.md # Complete lib/win32 FFI, types & PixelBuffer API reference
│   ├── vulkan-reference.md  # Complete lib/vulkan & math3d hardware 3D API reference
│   ├── readiness.md         # Prerelease readiness status & historical Phase 6 audit
│   ├── serialization.md     # TOML 1.0.0 typed access/diagnostics/file loading and JSON APIs (Phases 2, 19, 20)
│   ├── hashing.md           # SHA-256/SHA-512 APIs, limits and benchmark baseline (V2 Micro-Phase 3)
│   ├── archive.md           # ZIP/TAR API, defensive extraction and limits (V2 Micro-Phase 4)
│   ├── compression.md       # CRC-32, DEFLATE and GZIP APIs and limits (V2 Micro-Phase 4)
│   ├── imports.md           # Unqualified/selective/aliased imports, canonical migration and module dependency resolution (V2 Micro-Phases 4, 20, 21)
│   ├── warnings.md          # Warning catalog, levels, filtering flags and High-warning confirmation (V2 Micro-Phase 21)
│   ├── concurrency.md       # Native threads, sync, atomics, futures/cancellation and scheduler (V2 Micro-Phase 9)
│   ├── readonly.md          # Source-aware readonly borrows and tracked working values (V2 Micro-Phase 10)
│   ├── patterns.md          # Recursive pattern matching, destructuring, ownership rules and lowering (V2 Micro-Phase 11)
│   ├── comptime.md          # Compile-time functions, constants, static assertions, introspection, limits and lowering (V2 Micro-Phase 12)
│   ├── networking.md        # Network, TLS, URL and HTTP client APIs (V2 Micro-Phase 7/8)
│   ├── system-programming.md # Process, env, filesystem, path and glob APIs (V2 Micro-Phase 1/6)
│   ├── io.md                # Explicit stdout/stderr and one-shot process execution (V2 Micro-Phase 6)
│   ├── VERSION_LOG_v1.md    # Release log through 1.0-stable
│   └── VERSION_LOG_v2.md    # Complete chronological V2 changelog
├── reports/                 # Phase verification and performance engineering reports
└── scripts/                 # Bootstrap, build (build.ps1), and test (test.ps1) automation
```

---

## Getting Started

### Prerequisites (Windows x64)

- **Visual Studio 2022** (MSVC C++20 toolchain)
- **CMake 3.28+** and **Ninja**
- **LLVM & MLIR 23.1.4 SDK** (prebuilt tarball or local SDK)
- **Python 3.10+** (for test running and verification)

### Building and Testing

```powershell
# Bootstrap toolchain configuration (first time)
.\scripts\bootstrap.ps1

# Build compiler and runtime in RelWithDebInfo
.\scripts\build.ps1 -Configuration RelWithDebInfo

# Run the C++ unit tests and integration & memory-model tests
.\scripts\test.ps1 -Configuration RelWithDebInfo
```

### Compiler CLI Usage

```powershell
# Show version and target configuration
nirqoba --version

# Create a new multi-module project (Nirqoba.toml + src/main.nrqba)
nirqoba new my_app

# Check syntax and semantics (with optional Rust-style debug diagnostics)
nirqoba check main.nrqba --debug

# Warning controls: select levels/codes, disable warnings, or choose the
# High-warning confirmation policy (see 'nirqoba help warnings')
nirqoba check main.nrqba --warnings=high
nirqoba check main.nrqba --warnings=high,+NRQ4003,-NRQ4001
nirqoba check main.nrqba --warning-confirm=never

# Compile and run a source file directly, forwarding runtime arguments
nirqoba run main.nrqba arg1 arg2
nirqoba run main.nrqba -O2 -- --flag value

# Run all tests in a Nirqoba.toml project
nirqoba test -- --verbose

# Build with LLVM debug metadata (!dbg, DICompileUnit, DISubprogram)
nirqoba build main.nrqba --debug -O0 -o program_dbg.exe
nirqoba build main.nrqba --debug --emit=llvm

# Build a release executable with O3 optimizations and vectorization remarks
nirqoba build main.nrqba -O3 --remarks=loop-vectorize -o program.exe

# Tune for this machine or target an explicit CPU / triple
nirqoba build main.nrqba -O2 --native -o program.exe
nirqoba build main.nrqba -O2 --target-profile=explicit --target-cpu=x86-64-v3 -o program.exe

# Inspect CDMM automated memory decisions, struct layouts, TIR, MLIR, or LLVM IR
nirqoba build main.nrqba --inspect-cdmm
nirqoba build main.nrqba --emit=layout
nirqoba build main.nrqba --emit=tir
nirqoba build main.nrqba --emit=mlir
nirqoba build main.nrqba --emit=llvm

# Link the debug runtime for GC event/root instrumentation
nirqoba build main.nrqba -O2 --debug-enabled -o program.exe

# Interprocedural optimization (whole-program merged LLVM module)
nirqoba build main.nrqba -O2 --ipo=standard -o program.exe    # default
nirqoba build main.nrqba -O2 --ipo=aggressive -o program.exe  # deeper Attributor analysis
nirqoba build main.nrqba -O2 --ipo=minimal -o program.exe     # bounded compile time

# Profile-guided optimization (instrumentation or sample-based)
nirqoba build main.nrqba -O2 --pgo-generate -o app_instrumented.exe
.\app_instrumented.exe
llvm-profdata merge -o app.profdata default.profraw
nirqoba build main.nrqba -O2 --pgo-use=app.profdata -o program.exe
nirqoba build main.nrqba -O2 --pgo-sample=app.sample -o program.exe
```

Target profiles are resolved once before optimization and recorded as `nrqoba.target.*` module flags in `--emit=llvm` output (`portable`, `native`, `explicit`). IPO (`nrqoba.ipo.mode`, `nrqoba.ipo.strategy`) and PGO (`nrqoba.pgo.mode`, `nrqoba.pgo.cold`) policies are likewise recorded in LLVM module flags.

---

## Documentation Index

- **[docs/SYNTAX_GUIDELINES.md](docs/SYNTAX_GUIDELINES.md)**: Complete Nirqoba syntax, type system, memory model, stdlib, concurrency, FFI, and idioms reference for humans and AI agents.
- **[docs/CODING_AGENTS.md](docs/CODING_AGENTS.md)**: Concise drop-in instruction guide for AI coding agents generating Nirqoba code.
- **[docs/NIRQOBA_DOCUMENTATION_FOR_AGENTS.md](docs/NIRQOBA_DOCUMENTATION_FOR_AGENTS.md)**: Single-file, repository-derived reference for AI agents working on the `1.0-stable` compiler, runtime, memory model, stdlib, platform packages, diagnostics, tests and release process. Post-1.0 V2 development is intentionally excluded until the V2 documentation pass.
- **[docs/system-programming.md](docs/system-programming.md)**: Process, environment, filesystem, path and glob APIs added in V2 Micro-Phase 1, extended with `io`/`process.run` in Micro-Phase 6 and bounded stream reads/output-file redirection in Micro-Phase 18.
- **[docs/io.md](docs/io.md)**: Explicit stdout/stderr APIs, one-shot and streaming process execution (`Output`, `SpawnError`, `StreamChunk`, `stdio_stream`, `set_output_file`), process-module distribution root cause, Altair integration contract and orchestration fixture, backend status, and platform limitations from Micro-Phase 6/18.
- **[docs/networking.md](docs/networking.md)**: Native IPv4/IPv6 addressing, DNS, TCP, UDP, TLS client verification (Schannel), URL parsing, HTTP/1.1, streaming transfers, memory ownership, security limits, platform status and Altair contract added in V2 Micro-Phase 7/8.
- **[docs/concurrency.md](docs/concurrency.md)**: Native threads, synchronization primitives, atomics, futures and cancellation tokens, work-stealing pools, priorities and task groups added in V2 Micro-Phase 9, with Linux runtime fixes, filtered/timeout and stress tooling, and the concurrency benchmark runner (Windows and Linux validated; remaining limits in `docs/TODO.md`). Extended in `1.147-beta` with explicit callback contexts, `event.*` and monotonic `timer.*` builtins and updated runtime-shutdown ordering (Windows x64 validated; Linux deferred).
- **[docs/event-driven.md](docs/event-driven.md)**: Event-driven programming guide added in `1.147-beta`: explicit callback contexts and owned-release lifetime control (`future.then_ctx`/`then_owned`/`clear_then`, `cancel.on_cancel_ctx`/`on_cancel_owned`/`clear_on_cancel`), `event.*` manual/auto-reset handles, wait-any/wait-all, cancellation-aware and monotonic-deadline waits, cooperative cancellation priority, `timer.*` one-shot/repeating/deadline scheduling and precision, task coordination, cleanup guarantees, WORA/platform differences and the nine runnable `examples/events_callbacks/` examples (Windows x64 validated; Linux native validation deferred in `TODO_FOR_LINUX.md`).
- **[docs/serialization.md](docs/serialization.md)**: TOML 1.0.0 and RFC 8259 JSON parsing, document models, serializers, limits and cross-platform contracts added in V2 Micro-Phase 2, extended in V2 Micro-Phase 19 with schema-agnostic typed TOML configuration access, `TomlLookup<T>`/`TomlDiagnostic` semantics, strict allowed-key and value diagnostics, the `altair.toml` typed-consumption fixture and the typed-access benchmark, and in V2 Micro-Phase 20 with the canonical `tomlsupport` module, explicit-path `load_file`/`load_file_with_depth` IO/parse error classification, the `altair.toml` disk loader example/fixtures and the tooling benchmark.
- **[docs/hashing.md](docs/hashing.md)**: SHA-256 and SHA-512 hashing, incremental and streaming APIs, digest utilities, ownership, security limits, hardware-acceleration investigation and benchmark baseline added in V2 Micro-Phase 3.
- **[docs/readonly.md](docs/readonly.md)**: Source-aware `readonly T&` borrows and tracked working values (`T working = readonly source`) with lazy copy-on-write, conflict handling, detach, diagnostics, ownership, benchmarks and limitations added in V2 Micro-Phase 10.
- **[docs/patterns.md](docs/patterns.md)**: Recursive pattern matching and destructuring across `switch`, `match`, `is`, and declarations, with exhaustiveness/unreachable diagnostics, ownership-aware payload handling, TIR lowering, fixtures and benchmark baseline added in V2 Micro-Phase 11.
- **[docs/comptime.md](docs/comptime.md)**: Compile-time functions, lazy constants, aggregate folding, `static_assert`, type introspection builtins, compile-time/runtime separation, ownership behavior, limits, diagnostics, lowering, fixtures and benchmark baseline added in V2 Micro-Phase 12.
- **[docs/closure.md](docs/closure.md)**: Closure capture modes, environment ownership and liveness words, nested capture provenance, escape diagnostics (`NRQ3043`/`NRQ3044`), cleanup guarantees, lowering architecture, fixtures, closure benchmark and limitations added in V2 Micro-Phase 16. Extended in `1.147-beta` with capture-free native callback contexts and borrowed/owned lifetime rules.
- **[docs/archive.md](docs/archive.md)**: ZIP/TAR archive reader and writer APIs, metadata, defensive extraction, overwrite policy, limits and error codes added in V2 Micro-Phase 4.
- **[docs/compression.md](docs/compression.md)**: CRC-32, raw DEFLATE and GZIP compression APIs, streaming file helpers, error codes and limits added in V2 Micro-Phase 4.
- **[docs/imports.md](docs/imports.md)**: Unqualified, selective and aliased import resolution, priority order and `NRQ3042` ambiguity diagnostics added in V2 Micro-Phase 4, extended in V2 Micro-Phase 20 with canonical module identity, deterministic dependency ordering, transitive/diamond and root deduplication, per-module visibility and import-chain diagnostics for missing and cyclic modules, and in V2 Micro-Phase 21 with canonical unqualified usage, exact `NRQ4001` detection rules, multiple/nested/generic import fixtures and the repository migration to unqualified public symbols.
- **[docs/warnings.md](docs/warnings.md)**: Compiler warning system added in V2 Micro-Phase 21: `NRQ4001`–`NRQ4003` catalog, Low/Medium/High levels, `--warnings`/`--warning-level`/`--no-warnings`/`--warning-confirm` flags, warning rendering and suggestions, High-warning confirmation prompt and exit code `5`.
- **[docs/win32-game-engine.md](docs/win32-game-engine.md)**: Native Win32 application & 2D game engine walkthrough.
- **[docs/win32-api-reference.md](docs/win32-api-reference.md)**: Complete Win32 FFI bindings, `@repr(C)` structs, `NativeWindow`, `Timer`, and `PixelBuffer` API reference.
- **[docs/vulkan-reference.md](docs/vulkan-reference.md)**: Hardware-accelerated Vulkan 1.x 3D foundation, dynamic loader, swapchain, SPIR-V pipeline, and `math3d` API reference.
- **GPU layer guides:** [architecture](docs/gpu-architecture.md), [backends](docs/gpu-backends.md), [ownership and lifetime](docs/gpu-ownership-and-lifetime.md), [resources and descriptors](docs/gpu-resources-and-descriptors.md), [render graph](docs/gpu-render-graph.md), and [synchronization](docs/gpu-synchronization.md).
- **[docs/readiness.md](docs/readiness.md)**: Prerelease readiness status and historical Phase 6 audit.
- **[docs/compiler/cli.md](docs/compiler/cli.md)**: Full CLI reference, artifact ownership, and diagnostic codes, including the `target` command, `--capability` overrides added in `1.134-beta`, and repeatable `--cfg-symbol` configuration symbols added in `1.138-beta`.
- **[docs/compiler/target-model.md](docs/compiler/target-model.md)**: Target profiles (`portable`/`native`/`explicit`), the `TargetPlatform` model, host/target split, compile-time platform builtins added in `1.134-beta`, and new predicates, configuration symbols and overlay pipeline stages added in `1.138-beta`.
- **[docs/compiler/conditional-compilation.md](docs/compiler/conditional-compilation.md)**: `@cfg(...)` predicates, combinators, nested field/method/enum/interface/impl member filtering, configuration symbols, `NRQ2017`/`NRQ2018` diagnostics, and parse-time exclusion added in `1.134-beta` and extended in `1.138-beta`.
- **[docs/compiler/capability-model.md](docs/compiler/capability-model.md)**: Compile-time capability catalog, default capability sets, capability-vs-OS identity, `--capability` overrides, combined predicates and capability/config-symbol separation added from `1.134-beta` through `1.138-beta`.
- **[docs/compiler/platform-abstraction.md](docs/compiler/platform-abstraction.md)**: Layer boundaries, controlled abstractions for portable and OS-specific code, conditional interface/impl patterns and `lib/platform/<selector>/` overlay selection with `NRQ2019`/`NRQ2020` added in `1.134-beta` and `1.138-beta`.
- **[docs/compiler/cross-compilation.md](docs/compiler/cross-compilation.md)**: Cross-target resolution, conditional layout/member selection, overlays, configuration symbols, checking, IR/object emission verified on Windows x64, and unsupported cross-target linking (`NRQ5015`) added from `1.134-beta` through `1.138-beta`.
- **[docs/compiler/windows-support.md](docs/compiler/windows-support.md)** and **[docs/compiler/linux-support.md](docs/compiler/linux-support.md)**: Windows x64 support and limitations, and Linux support status with deferred validation for `1.138-beta`.
- **[docs/portable-programming.md](docs/portable-programming.md)**: Practical guide to compiling portable code with `@cfg`, nested members, configuration symbols, `lib/platform` overlays, capabilities and the `platform` module added in `1.134-beta` and extended in `1.138-beta`.
- **[docs/platform.md](docs/platform.md)**: `platform` standard module compile-time query reference, including the `current_abi()`, `current_vendor()`, `current_environment()` and `current_endian()` wrappers added in `1.138-beta`.
- **[examples/portable/](examples/portable/)**: One-source-tree Windows/Linux portable example covering conditional fields, interfaces/impls, conditional imports, Windows isolation, capability selection, ABI layout, cross-target checks and conflict/missing implementation diagnostics added in `1.138-beta`.
- **[docs/unicode.md](docs/unicode.md)**: Unicode 15.1.0 text foundations (`import unicode;`), strict UTF-8/UTF-16, surrogate pairs, UAX #29 grapheme clusters, display width, safe slicing, conformance fixture and scope limits added in `1.143-beta`.
- **[docs/ffi-abi.md](docs/ffi-abi.md)**: Windows x64 FFI and native ABI guide for `@repr(C)`, calling conventions, pointers/out-pointers, fixed-width integers, opaque handles, UTF-16 buffers, callbacks and `GetLastError`, including recorded missing language capabilities added in `1.143-beta`.
- **[docs/timing.md](docs/timing.md)**: Monotonic nanosecond clock, high-resolution sleep, overflow-safe deadlines, elapsed/remaining helpers and timeout-aware handle waiting added in `1.143-beta`.
- **[docs/cleanup.md](docs/cleanup.md)**: Deterministic cleanup guarantees and limits (`Drop`/`defer`, early return, propagated errors, partial initialization, handle ownership/transfer, callback lifetime, repeated cleanup, panic/termination limits) audited in `1.143-beta`.
- **[docs/terminal-contracts.md](docs/terminal-contracts.md)** and **[docs/nirqotui-integration.md](docs/nirqotui-integration.md)**: Windows-only legacy terminal capability/contracts, unbuffered output ordering and session boundaries, plus guidance for the separate NirqoTUI framework and its remaining responsibilities added in `1.143-beta`.
- **[docs/io.md](docs/io.md)**: Standard-stream I/O and section 6 on `1.143-beta` output ordering, flush semantics and single-batched-frame output guidance.
- **[docs/input.md](docs/input.md)**: Native keyboard, mouse, terminal and window input foundations added in `1.167-beta`: `import input;` sources and typed `Event` layout, canonical keys/modifiers/buttons, error model, 1024-event bounded queue with drop-newest overflow and sequence gaps, console raw mode, terminal UTF-8/VT parser coverage, Win32 console/window decoding, threading/ownership rules, examples/fixtures/benchmark links and platform status (Windows x64 validated; Linux source-level only with native validation deferred; macOS unsupported).
- **[examples/input/](examples/input/)**: Five runnable native input examples (portable terminal keyboard, terminal mouse/focus/resize, Windows console raw mode with injected records, Win32 window message decoding, and a framework event-loop boundary with batched reads and overflow gaps) pinned by `input_*` integration fixtures in `1.167-beta`.
- **[benchmarks/input/README.md](benchmarks/input/README.md)**: `1.167-beta` native input benchmark (terminal parser throughput, batched read throughput, single-event round trip, overflow drop cost, source lifecycle cost, Win32 window decoding, fixed event/queue footprint) with runner and recorded `results.json` baseline.
- **[examples/nirqotui/](examples/nirqotui/)**: Ten minimal NirqoTUI interoperability probes (UTF-8/UTF-16 round trips, surrogate pairs, graphemes, wide/emoji width, `ReadConsoleInputW`, `WriteConsoleW`, callback lifetime, monotonic deadlines, timeout-aware waiting, safe native-resource cleanup) added in `1.143-beta`.
- **[docs/architecture/00-overview.md](docs/architecture/00-overview.md)**: Compiler pipeline and stage boundaries.
- **[docs/memory-model/overview.md](docs/memory-model/overview.md)**: CDMM and hybrid memory model specification.
- **[docs/memory-model/hmmm-performance.md](docs/memory-model/hmmm-performance.md)**: HMMM (Hybrid Memory Management Model) lifetime policy implemented by CDMM, allocation/lifetime policies, strategy-selection rules, compiler/runtime responsibilities, ownership/cleanup/GC interaction and paired performance acceptance thresholds added in `1.151-beta`.
- **[benchmarks/stdlib_perf/README.md](benchmarks/stdlib_perf/README.md)**: Paired stdlib performance methodology, historical baselines and the `1.151-beta` Windows x64 paired results (`results-1.151-beta-windows-x64.json`) with confirmed wins, flat metrics and explicitly recorded regressions.
- **`1.151-beta` updated guides:** [compression](docs/compression.md) (handle-anchored GZIP destination flow), [serialization](docs/serialization.md) (JSON rehash/shrink floor, append-range copying, validated-document hint and strict serializer), [hashing](docs/hashing.md) (paired digest results and accepted SHA limits), [cleanup](docs/cleanup.md) (§5a TIR cleanup limit audit), [TODO](docs/TODO.md) (entry classification and evidence) and [TODO_FOR_LINUX.md](TODO_FOR_LINUX.md) (deferred native Linux validation).
- **[docs/KNOWN_DEFECTS.md](docs/KNOWN_DEFECTS.md)**: Defect tracker (including resolved `KD-001` and `KD-002`).
- **[docs/VERSION_LOG_v1.md](docs/VERSION_LOG_v1.md)** and **[docs/VERSION_LOG_v2.md](docs/VERSION_LOG_v2.md)**: Chronological release logs through `1.0-stable` and the Nirqoba V2 releases.
- **[docs/TODO.md](docs/TODO.md)**: Recorded macOS backend and validation gaps, installer-rebuild validation gap, process output text and Phase 18 process I/O limitations (including unvalidated Linux process/io mirror sources), async sync rollback and waiter-list limits, Phase 20 TOML file-loading/canonical-module/module-resolution validation limits, networking, concurrency, readonly, pattern-matching, compile-time programming and closure capture/escape limitations, `1.134-beta` platform/conditional-compilation/cross-compilation limits, `1.138-beta` fine-grained `@cfg`/overlay/config-symbol limits, `1.143-beta` Unicode/FFI/timing/terminal/cleanup limits and missing language capabilities (C unions, bitfields, pointer casts, mutable callback context), and Altair Phase 7 language/toolchain limitations (library artifact emission, library search directories, sandboxed script evaluation, `NRQ3037`, `NRQ3041`, dep-info/query APIs, process timeouts/tree termination, atomic replacement and file locking).
- **[TODO_FOR_LINUX.md](TODO_FOR_LINUX.md)**: Historical native Linux `1.1-stable` validation record and the deferred `1.134-beta`, `1.138-beta` and `1.143-beta` Linux checklists (native build, unit/integration validation, nested `@cfg` tests, overlay resolution, layout/ABI checks, POSIX/terminal backend gaps and future VM commands; `1.143-beta` adds POSIX terminal/`termios`/`ioctl`, timing/wait, UTF-8 I/O, FFI/ABI, Unicode/width, cleanup/signal and exact VM procedures).

---

## License & Ownership

- **Author & Technical Authority:** Muhammad Tahmid Ahnaf ([@builtbyahnaf](https://github.com/builtbyahnaf))
- **License:** See [LICENSE.md](LICENSE.md) for licensing terms.

---

<p align="center">
  <strong>Nirqoba</strong><br>
  <em>Designed to compute. Built to evolve.</em>
</p>
