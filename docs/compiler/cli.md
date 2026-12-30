# Nirqoba Compiler CLI Reference

**Current Release:** `1.134-beta`

## Commands

```text
nirqoba build [file.nrqba...] [options]
nirqoba run   [file.nrqba...] [options] [args...] [-- <args>...]
nirqoba check [file.nrqba...] [options]
nirqoba test  [options] [-- <args>...]
nirqoba target [options]
nirqoba new   <dir>
nirqoba lock  [options]
nirqoba sign  <payload> -o <signature> --key-file <key>
nirqoba verify <artifact> [options]
nirqoba version | --version
nirqoba help [command] | -h | --help
```

`nirqoba target` prints the resolved target and host platform without
compiling a source file (see [Platform and Target Report](#platform-and-target-report)).

### Key Options (`build` / `run`)

| Flag | Description |
|---|---|
| `-o <path>` | Output executable or object file path (`build`). |
| `--out-dir <dir>` | Directory for output or temporary build artifacts. |
| `--module-path <dir>` | Extra search directory for imported `.nrqba` modules (repeatable). |
| `--emit=<kind>` | Emit an intermediate stage and stop: `ast`, `layout`, `tir`, `mlir`, `llvm`, `llvm-raw`, `obj`. |
| `-O0`..`-O3`, `-Os`, `-Oz` | Optimization level (default: `-O2`; long form `--opt-level=<level>`). |
| `--ipo=<mode>` | Whole-program IPO policy: `standard` (default), `aggressive`, `minimal`. |
| `--pgo-generate` | Instrument binary to emit `default.profraw`. |
| `--pgo-use=<file>` | Optimize with a merged `.profdata` instrumentation profile. |
| `NIRQOBA_PROFILE_RUNTIME` (environment) | Optional path to a matching `clang_rt.profile-<arch>.lib`; if set, it must exist and is used without fallback. |
| `--pgo-sample=<file>` | Optimize with an LLVM sample profile. |
| `--pgo-cold=<mode>` | Cold-function optimization: `default`, `optsize`, `minsize`, `optnone`. |
| `--target-profile=<p>` | Target profile: `portable` (default), `native`, `explicit`. |
| `--native` | Shorthand for `--target-profile=native`. |
| `--target <triple>` | Explicit LLVM target triple (requires `explicit` profile). |
| `--target-triple <triple>` | Alias for `--target` (both `--target-triple T` and `--target-triple=T` are accepted). |
| `--target-cpu <cpu>` | Explicit CPU model or `native`. |
| `--target-features <f>` | Explicit LLVM target feature string (e.g. `+avx2`). |
| `--capability=<+\|->name` | Add (`+name`) or remove (`-name`) a compile-time capability for this invocation; repeatable; also accepted as `--capability <spec>` or `--capability + name`/`- name`. Affects `@cfg`, `has_capability(...)`, `platform.supports_terminal()` and `nirqoba target`; does not change the target triple/OS. |
| `--cfg-symbol=<name>` | Add a compile-time configuration symbol readable with `@cfg(config("name"))`; repeatable; also accepted as `--cfg-symbol <name>`. Names must start with a letter or `_` followed by letters, digits or `_`; invalid or missing values are `NRQ5002` exit 2. Does not change the target triple/OS/ABI/capabilities; shown as `cfg-symbols: ...` in `nirqoba target` when present. |
| `--fast-math` | Allow FP reassociation and FMA contraction. |
| `--remarks[=mode]` | Print LLVM optimization remarks (`all`, `missed`, or a pass name like `loop-vectorize`). |
| `--inspect-cdmm` | Print every automated CDMM memory strategy decision to stderr. |
| `--debug` | Emit verified LLVM debug metadata (`!dbg`, `DICompileUnit`, `DISubprogram`), preserve relocatable TIR/MLIR locations, and enable Rust-style diagnostics with `= help:` hints. Zero overhead when omitted. |
| `--debug-enabled` | Development configuration: link `nirqoba_runtime_debug.lib` and enable GC instrumentation/tags and Rust-style diagnostics. |
| `--keep-artifacts` | Keep generated `.obj` and `.exe` after `nirqoba run`. |
| `--link-lib <name>` | Link an additional native library (e.g., `user32`, `gdi32`, `vulkan-1`); repeatable. |
| `--link-search-path <dir>` | Add a directory to the linker's library search path (`/LIBPATH:` on Windows, `-L` on POSIX); repeatable. |
| `--link-arg <arg>` | Forward a custom argument or path flag to the native linker; repeatable. |
| `--warnings=<spec>` | Warning selection: comma-separated baseline keywords (`all`, `none`, `low`, `medium`, `high`) and codes (`NRQ4001`, `+NRQ4001`, `-NRQ4001`). A positive-code-only spec selects exactly those codes. Also accepted as two arguments (`--warnings high`). |
| `--warning-level=<l>` | Minimum displayed warning level: `low` (default), `medium`, `high`. |
| `--no-warnings` | Disable all warnings. |
| `--ignore-warnings` | Hide Warning-severity presentation on human stderr for this invocation only; analysis, recorded diagnostics, JSON output, errors and NVE enforcement stay active. |
| `--warning-confirm=<m>` | High-severity warning prompt policy: `auto` (default; prompt only on an interactive terminal), `always` (prompt even with redirected/closed stdin), `never` (never prompt). Also accepted as two arguments. |
| `--nve-policy=<mode>` | NVE provenance reporting policy: `advisory` (default; emit `NRQ4100`–`NRQ4109` security warnings) or `enforce` (fail compilation with `NRQ3060`). Also accepted as `--nve-policy <mode>`. Overrides root manifest `[nve] policy`; does not weaken explicit `verify`/`reject` clauses. |
| `--message-format=<fmt>` | Diagnostic format on stderr: `human` (default) or `json` (newline-delimited JSON). Also accepted as two arguments. |
| `--dep-info <path>` | Write the normalized absolute path of every source file read by module resolution to `<path>`, one per line. Also accepted as `--dep-info=<path>`. |
| `--verbose` | Print compilation stages and active optimization policies. |

Warning options are accepted by `build`, `run`, `check` and `test`; use
`nirqoba help warnings` for the catalog, examples and prompt behavior. Warning
codes are validated against the warning catalog and unknown codes are rejected
as usage errors. Warnings are non-fatal and separate from errors (see
[warnings.md](../stdlib/warnings.md)).

### Per-Invocation Warning Suppression (`--ignore-warnings`)

`--ignore-warnings` is accepted by `build`, `run`, `check` and `test` and takes
no value. The exact token hides Warning-severity diagnostics on human stderr
for that invocation only; it never consumes the next argument, duplicate uses
are idempotent, and `--ignore-warnings=<x>` is rejected as an unknown option
exit `2` (`NRQ5002`). It is not persisted and adds no manifest key or alias.

The option is presentation-only. NVE provenance analysis, warning recording and
exit codes are unchanged; `--message-format=json` output remains complete with
`NRQ4100`-`NRQ4109` `category`, `ai_agent_directive` and `limits` fields.
Errors, `NRQ3060` under enforce, explicit `verify`/`reject` failures, runtime
`NRQ3061` guards, the fixed `NRQ_NVE: Operation rejected.` message and build
failures are never hidden. Human High-warning confirmation is skipped because
no warning text is shown. The default policy summary triggered only by security
warnings is omitted; `--verbose` and explicit policy settings still report
`security_warnings=<n>`. See `docs/nve/WARNING_SUPPRESSION.md`.

### NVE Policy (`--nve-policy`)

Nirqoba Verified Execution (NVE) is opt-in: ordinary code needs no NVE
annotations, and there is no source-level `unchecked` scope. The compiler-only
policy applies only to compile-time provenance findings for modeled
source-to-sensitive-sink flows:

| Mode | Behavior |
|---|---|
| `advisory` (default) | Confirmed modeled flows are reported as `NRQ4100`–`NRQ4109` security warnings (category `security`, with risk/recommendation, limits and the AI-agent directive). Compilation continues unless a real error exists; no runtime guard, metadata or verification entry is added. |
| `enforce` | Confirmed modeled flows are `error[NRQ3060]` and compilation fails closed. No runtime guard is added by the policy. |

Precedence for the provenance reporting policy is: command-line
`--nve-policy=<mode>` (accepted by `build`, `run`, `check` and `test`) > root
project manifest `[nve] policy = "advisory" | "enforce"` > built-in default
`advisory`. Mode names are ASCII case-insensitive. Invalid values are usage
errors (exit `2`, `NRQ5002`): `invalid NVE policy '<x>'; expected advisory or
enforce`; a bare `--nve-policy` reports `missing mode after '--nve-policy'`.
An invalid manifest value fails with `NRQ5011` and the same invalid-policy
wording.

Policy and warning flags never weaken explicit source guarantees: explicit
`verify`/`reject` clauses remain enforced in all modes, `--no-warnings` never
suppresses `NRQ3060` under `enforce` and never converts a warning into an
error. Security warnings are excluded from interactive High-warning
confirmation. On a successful human build, stderr prints the policy summary
when the policy is non-default, `--verbose` is active, or security warnings
were emitted:

```text
nve-policy: mode=<advisory|enforce> source=<default|manifest|command-line> security_warnings=<n> verified_functions=<n> runtime_enforced=<n>
```

The summary is omitted from JSON output and on enforce failures; clean default
builds stay quiet. A clean advisory build is not a verification claim. See
`docs/nve/OPT_IN_POLICY.md` for the full contract, warning catalog and coverage
limits.

### Dependency Information (`--dep-info`)

`--dep-info <path>` (accepted by `build`, `run`, `check`, `test` and `target`)
writes the exact set of `.nrqba` files read by module resolution: the root
source files and every transitively imported module, including standard-library
and `--module-path` modules. The format is one absolute, lexically normalized,
forward-slash path per line (no header, no duplicates), sorted bytewise for
deterministic output; symlinks are not resolved. An empty file means resolution
read no source file.

The file is written as soon as module resolution finishes, even when resolution
or a later stage reports diagnostics, so callers can cache the input set for
failed builds too. If `<path>` cannot be created or written, the compiler
reports `error[NRQ5016]` and exits `1`.

### Machine-Readable Diagnostics (`--message-format=json`)

`--message-format=json` renders every diagnostic, including driver and
pipeline errors, as one JSON object per line on stderr. Human-readable caret
snippets are omitted. Each object always contains the same fields:

```json
{"severity":"error","code":"NRQ3011","file":"src/main.nrqba","line":2,"column":12,"message":"use of undeclared variable 'missing_name'","help":"","suggestion":""}
```

`severity` is one of `note`, `warning`, `error`, or `fatal`. `code` is the
stable diagnostic code (empty for the suppressed-error notice). `file`, `line`
and `column` identify the source location; diagnostics without a location use
`""`, `0`, `0`. `message`, `help` and `suggestion` are always present and may be
empty. Since `1.193-beta`, every object also carries `category`,
`ai_agent_directive` and `limits` (empty strings when not applicable); security
warnings (`NRQ4100`–`NRQ4109`) set `category` to `security` and populate the
directive and limits fields. The schema is stable within the `1.x` release
line.

### PGO Runtime Discovery

Both `--pgo-generate` and `--pgo-use` link a compiler-rt profile runtime that
matches the pinned LLVM 23 raw profile format. The driver resolves it in this
order:

1. `NIRQOBA_PROFILE_RUNTIME` if set; a missing file is an error and does not
   fall back.
2. The archive bundled next to the compiler: `../lib/clang_rt.profile-<arch>.lib`,
   `../../runtime/clang_rt.profile-<arch>.lib`, then the executable directory.
3. The packaged LLVM toolchain's matching runtime, if present.

The Windows runtime is built from vendored upstream LLVM `release/23.x`
compiler-rt profile sources in `runtime/third_party/compiler-rt/lib/profile/`
(`InstrProfilingPlatformWindows.c`, `WindowsMMap.c`, `WindowsMMap.h`) with
`COMPILER_RT_HAS_ATOMICS=1` and the static CRT, and installed as
`<build>/lib/clang_rt.profile-x86_64.lib`. On Linux the same vendored sources
build `nirqoba_pgo_profile_runtime` (`InstrProfilingPlatformLinux.c`, PIC,
`COMPILER_RT_HAS_ATOMICS=1`, `COMPILER_RT_HAS_FCNTL_LCK=1`,
`COMPILER_RT_HAS_FLOCK=1`, `COMPILER_RT_HAS_UNAME=1`) and install as
`<build>/lib/libclang_rt.profile-x86_64.a`. The pinned LLVM SDK does not ship
compiler-rt, and distribution runtimes can use a different raw profile version
that rejects the instrumentation LLVM 23 emits. The PGO round-trip fixtures
`pgo/profile_consumption_branch` and `pgo/profile_consumption_loop` run without
skips in the Windows x64 and native Linux x86_64 validation for `1.1-stable`.

### Platform and Target Report

`nirqoba target [target options] [--capability ...] [--cfg-symbol ...]` resolves
the target profile, triple, host triple, capability overrides and
configuration symbols exactly as `build` does, then prints:

```text
target: x86_64-pc-windows-msvc
host: x86_64-pc-windows-msvc
os: windows
arch: x86_64
abi: msvc
endian: little
pointer-bits: 64
vendor: pc
environment: msvc
target-is-host: yes
cross-compiling: no
executable-linking: supported
link-note: the target matches the host; the host runtime archive links this executable
capabilities: allocator, async, console, core, environment, ffi, filesystem, memory, network, process, terminal, threading, time, tls
```

- It accepts `--target-profile`, `--target`/`--target-triple`,
  `--target-cpu`, `--target-features`, `--native`, `--capability`,
  `--cfg-symbol` and `--verbose`; it takes no source files (`NRQ5002` exit
  2).
- When at least one `--cfg-symbol` is given, `cfg-symbols: a, b` is printed
  after the `capabilities:` line; without symbols that line is omitted.
- Target, capability or config-symbol errors (unsupported triple, malformed
  override, unknown capability, invalid config symbol) exit with code 2.
- Target profiles and platform builtins are documented in
  [target-model.md](target-model.md), `@cfg` in
  [conditional-compilation.md](conditional-compilation.md), capabilities in
  [capability-model.md](capability-model.md), and cross-target limits in
  [cross-compilation.md](cross-compilation.md).

Cross-target notes:

- `--target` requires `--target-profile=explicit`. Targeting a platform that
  differs from the host sets `cross-compiling: yes` and
  `executable-linking: unsupported`.
- Linking an executable in cross-target mode (including `nirqoba run`) is
  rejected before compilation with `NRQ5015` and exit code 2; use
  `--emit=obj` or an IR emit kind, or `nirqoba check`.
- `--capability` overrides apply in order and are validated against the
  capability catalog. Removal or addition does not alter the triple, OS,
  architecture or ABI.

```text
nirqoba target --target x86_64-unknown-linux-gnu --capability + terminal
nirqoba check --target-profile=explicit --target x86_64-unknown-linux-gnu main.nrqba
nirqoba build --emit=obj --target-profile=explicit --target x86_64-unknown-linux-gnu main.nrqba
nirqoba build --capability=-terminal main.nrqba
```

### Argument Forwarding (`run` and `test`)

- `nirqoba run script.nrqba arg1 arg2` forwards positional arguments after the `.nrqba` file to the executable (accessible via `import env; env.args()`).
- `nirqoba run script.nrqba -O2 -- --flag value` forwards everything after `--` verbatim.
- `nirqoba test -- <args>...` runs every test binary under the `Nirqoba.toml` project's `tests/` tree and forwards arguments after `--` to each test executable.

### Multi-File Projects (`Nirqoba.toml`)

Running `nirqoba new <dir>` scaffolds a project containing `Nirqoba.toml`, `src/main.nrqba`, `src/greeting.nrqba`, and `README.md`. Inside a project directory, `nirqoba build`, `nirqoba run`, `nirqoba check`, and `nirqoba test` resolve the project graph automatically.

For ad-hoc multi-file invocations, modules reached through `import` are searched in the importer's directory first, then `--module-path` directories, and then the compiler's `lib/std/`, `lib/win32/`, and `lib/vulkan/` directories (`<exe_dir>/../lib/` in installed packages). `lib/win32/` is included only when the resolved target OS is Windows, so cross-target builds cannot resolve Win32 modules by accident. For Vulkan builds linking `vulkan-1`, the driver automatically checks `%VULKAN_SDK%\Lib` and falls back to the bundled `lib/vulkan/vulkan-1.lib`.

Path imports support local aliases (`import "path/to/module" as alias;`) to disambiguate colliding filename stems, and companion libraries sharing a filename support `<dir>_<stem>` resolution (`import vulkan_types;`, `import win32_vulkan;`).

### Compiler Artifact Ownership

- `build` stages `.obj` and `.exe` at unique sibling paths and publishes both atomically via `ArtifactTransaction` with hard-link rollback backups (`NRQ5010` on publication failure).
- `run` deletes temporary artifacts on exit unless `--keep-artifacts` is passed.
- `new` stages the scaffold in a `TemporaryDirectory` and refuses non-empty target directories.

### Aggregate Layout Inspection (`--emit=layout`)

`--emit=layout` prints the byte size, alignment, interior padding, cache-line density, and field offsets chosen for every struct without generating code. Non-`@repr(C)` structs may reorder fields widest-alignment-first; `@repr(C)` structs preserve declaration order and C ABI layout.

### Standard Library Modules, Native Libraries & Built-ins

Standard libraries live under `lib/std/`, `lib/win32/`, and `lib/vulkan/` and are imported directly (`platform`, `list`, `hashmap`, `set`, `text_map`, `io`, `process`, `env`, `file`, `fs`, `path`, `glob`, `hash`, `compression`, `archive`, `json`, `tomlsupport`, `text_codec`, `net`, `tls`, `url`, `http`, `font`, `image`, `math`, `math3d`, `random`, `terminal`, `time`, `string`, `option`, `result`, plus Win32/Vulkan modules `types`, `user32`, `gdi32`, `graphics`, `audio`, `win32`, `win32_vulkan`, `vulkan_types`, `vulkan`, `swapchain`, `pipeline`). `platform` provides compile-time platform queries; `terminal` is guarded by `@cfg(capability("terminal"))` and is therefore empty where the capability is absent (see [platform.md](../runtime/platform.md)). Core intrinsics such as `print(...)`, `input()`, `math.*`, `time.now()`, `system.exit(int)`, `memory.*`, and the compile-time platform builtins (`target_os()`, `has_capability("...")`, and others) are compiler-known and require no import. See [SYNTAX_GUIDELINES.md](../SYNTAX_GUIDELINES.md), [system-programming.md](../runtime/system-programming.md), [io.md](../stdlib/io.md), [serialization.md](../stdlib/serialization.md), [platform.md](../runtime/platform.md), [hashing.md](../stdlib/hashing.md), [compression.md](../stdlib/compression.md), [archive.md](../stdlib/archive.md), [networking.md](../stdlib/networking.md), [win32-api-reference.md](../reference/win32-api-reference.md), and [vulkan-reference.md](../reference/vulkan-reference.md) for the complete API references.

### Supply Chain Commands and Evidence Options

`nirqoba lock`, `nirqoba sign` and `nirqoba verify` manage lockfiles, HMAC
signatures and evidence verification; `build` and `verify` accept
`--provenance`, `--attestation`, `--signature`, `--key-file`, `--policy`,
`--lockfile`, `--require-lockfile`, `--rollback-state`, `--product` and
`--version`. Formats, trust boundaries, rollback limits and the full option
reference are in [supply-chain-cli.md](supply-chain-cli.md) and
[SUPPLY_CHAIN_DESIGN.md](../nve/SUPPLY_CHAIN_DESIGN.md). Supply-chain
diagnostics are `NRQ3077` and `NRQ5017`-`NRQ5022`; failures exit `1` and usage
errors exit `2` (`NRQ5002`).

### Exit Codes

| Code | Meaning |
|---|---|
| `0` | Success |
| `1` | Compilation, linking or supply-chain verification failure (diagnostics on stderr) |
| `2` | Invalid command-line usage, including target/capability option errors (`NRQ5002`) and rejection of cross-target executable linking (`NRQ5015`) |
| `3` | Input / file I/O error |
| `4` | Environment / toolchain error |
| `5` | User aborted at a High-severity warning prompt (user-requested cancellation, not a source error; pass `--warning-confirm=never` or answer `Y` to continue) |

## Diagnostic Code Ranges

| Range | Stage |
|---|---|
| `NRQ1xxx` | Lexer errors (empty source, invalid escapes, unterminated literals, integer overflow) |
| `NRQ2xxx` | Parser errors (unexpected/missing tokens, unknown types, syntax errors) |
| `NRQ3xxx` | Semantic, type, generic, trait, visibility, ownership, and borrow-checker errors |
| `NRQ4xxx` | User-facing warnings (`NRQ4001`–`NRQ4003`, security advisories `NRQ4100`–`NRQ4109`, see [warnings.md](../stdlib/warnings.md)) and TIR verification / MLIR lowering internal/contract errors (error severity, `NRQ4001`–`NRQ4008`) |
| `NRQ5xxx` | Backend, optimization, PGO, target, object emission, linker, and artifact publication errors |

Warning codes (`warning[NRQ4001]`, `warning[NRQ4002]`, `warning[NRQ4003]`) are
validated against the warning catalog and filtered with the warning options;
internal TIR/MLIR contract failures remain `error[NRQ4xxx]` diagnostics and
cannot be disabled. See [SYNTAX_GUIDELINES.md](../SYNTAX_GUIDELINES.md) for the
complete diagnostic code table and fix patterns.
