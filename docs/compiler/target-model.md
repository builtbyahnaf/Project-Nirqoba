# Target Model

**Status:** implemented in `1.134-beta`; extended in `1.138-beta` with new
`@cfg` predicates, configuration symbols and portable platform overlays.
Validated on Windows x64. Native Linux x86_64 validation of this design is
deferred (see `TODO_FOR_LINUX.md`) and no Linux validation is claimed here.

Nirqoba keeps three related ideas separate so portable code never has to guess
what the compiler is doing:

| Concept | Answers | Where it lives |
|---|---|---|
| Target configuration | Which triple, CPU and features the backend emits for | `TargetConfiguration` in `compiler/include/nirqoba/Backend/TargetInfo.h` |
| Target platform | What the program may assume about the target at compile time: OS, architecture, ABI, byte order, pointer width, triple vendor/environment and capabilities | `TargetPlatform` in `compiler/include/nirqoba/Platform/TargetPlatform.h` |
| Configuration symbols | Extra compile-time on/off inputs from `--cfg-symbol=<name>` | `TargetPlatform::cfg_symbols`, `@cfg(config("..."))` |
| Host platform | The machine running the compiler | The `host_*` fields and builtins |

The host is never folded into the target. `os("...")`, `arch("...")`,
`abi("...")`, `endian("...")`, `pointer_bits(64)`, `vendor("...")`,
`environment("...")` and `triple("...")` in `@cfg(...)` ask about the
compilation target; `host_os("...")`, `host_arch("...")` and
`host_abi("...")` ask about the build machine. The platform builtins expose
the same split for OS, architecture and triple (`target_*` versus
`host_*`), plus `target_is_host` and `target_is_cross` to tell when the two
agree. `@cfg(host_abi("..."))` is available in conditional compilation, but
there is no `host_abi()` runtime builtin. `config("...")` is a separate
compile-time input that never changes the target identity.

## Target Profiles

The profile is resolved once at the start of every `build`, `run`, `check`,
`target` and `test` invocation, before any module is loaded.

| Profile | Triple | CPU / features | How to select |
|---|---|---|---|
| `portable` (default) | The triple the compiler was built for (`NIRQOBA_DEFAULT_TARGET_TRIPLE`: `x86_64-pc-windows-msvc` on Windows, `x86_64-unknown-linux-gnu` on Linux x86_64, `aarch64-unknown-linux-gnu` on Linux arm64) | Generic target CPU | default, or `--target-profile=portable` |
| `native` | Host triple from LLVM (`getDefaultTargetTriple()`) | Host CPU and host features | `--target-profile=native` or `--native` |
| `explicit` | `--target <triple>` (or `--target-triple`), otherwise the default triple | `--target-cpu`, `--target-features` | `--target-profile=explicit` |

Rules enforced by the driver:

- `--target`, `--target-triple`, `--target-cpu` and `--target-features`
  require `--target-profile=explicit`; `portable` rejects them.
- `--native` is shorthand for `native` and rejects an explicit triple, CPU or
  features (host values are derived). Unknown CPUs and feature strings are
  rejected.
- Unsupported triples and non-64-bit triples are rejected by target
  resolution (`NRQ5xxx`) before compilation starts.
- A target that differs from the host in OS, architecture or ABI sets
  `target_is_cross` and disables executable linking. See
  [cross-compilation.md](cross-compilation.md).

Both the target triple and the host triple are converted into a
`TargetPlatform` by `build_target_platform()`. An LLVM target triple is
mapped to canonical enum values so tests and diagnostics use stable spellings:

| Field | Values |
|---|---|
| `os` | `windows`, `linux`, `macos`, `freebsd`, `other`, `unknown` |
| `arch` | `x86_64`, `aarch64`, `x86`, `arm`, `riscv64`, `other`, `unknown` |
| `abi` | `msvc`, `gnu`, `musl`, `android`, `macos`, `other`, `unknown` |
| `endian` | `little`, `big` |
| `pointer_bits` | `32` or `64` |
| `vendor`, `environment` | The triple's vendor and environment strings (for example `pc` and `msvc`) |
| `triple`, `host_triple` | Full triple strings |

## Compile-Time Queries

### Platform builtins

The compiler knows these zero-argument builtins, plus one builtin that takes a
string literal:

| Builtin | Result type | Meaning |
|---|---|---|
| `target_os()` | `string` | Target OS name |
| `target_arch()` | `string` | Target architecture name |
| `target_abi()` | `string` | Target ABI name |
| `target_triple()` | `string` | Full target triple |
| `target_vendor()` | `string` | Target vendor component |
| `target_environment()` | `string` | Target environment component |
| `target_endian()` | `string` | `little` or `big` |
| `target_pointer_bits()` | `int` | Pointer width in bits |
| `target_is_host()` | `bool` | Target equals host |
| `target_is_cross()` | `bool` | Target differs from host |
| `host_os()` | `string` | Host OS name |
| `host_arch()` | `string` | Host architecture name |
| `host_triple()` | `string` | Full host triple |
| `has_capability("name")` | `bool` | Whether the target's compile-time capability set contains `name` |

Every builtin folds to a constant. It can be used in `const` initializers,
`static_assert`, `comptime` functions, `@cfg` (through the corresponding
predicates) and ordinary runtime expressions, where it is replaced by the
folded value. `has_capability` requires a string literal naming a known
capability; an unknown capability is `NRQ3047`, a non-literal argument is
`NRQ3015`, and wrong arity is `NRQ3018` (or the dedicated arity message for
`has_capability`). A `comptime` function that calls a builtin cannot be called
at run time (`NRQ3015`).

```nirqoba
static_assert(target_os() == "windows", "Windows target");
static_assert(target_pointer_bits() == 64, "64-bit pointers");
static_assert(has_capability("filesystem"), "hosted target");

int function main() {
    print(target_triple());
    print(target_is_cross());
    return 0;
}
```

### `platform` standard module

`import platform;` provides `comptime` wrappers over the builtins for
`const`, `static_assert` and comptime code: `current_os()`, `current_arch()`,
`current_abi()`, `current_vendor()`, `current_environment()`,
`current_endian()`, `is_windows()`, `is_linux()`, `is_host_target()`,
`is_cross_target()`, `supports_terminal()`, `pointer_bits()`,
`path_separator()` and `line_ending()`. See [docs/runtime/platform.md](../runtime/platform.md).

## Inspecting the Resolved Target

`nirqoba target [options]` prints the resolved platform without compiling a
source file:

```text
> nirqoba target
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

It accepts the same target flags as `build`/`run`/`check`, the
`--capability` override and repeatable `--cfg-symbol=<name>` options, rejects
source-file arguments, and exits with code 2 on target, capability, config
symbol or override errors. When configuration symbols are present, an extra
line `cfg-symbols: a, b` is printed after `capabilities:`; without symbols
that line is omitted. `nirqoba help target` lists the options.

## Relationship to the Pipeline

1. The CLI parses target flags, capability overrides and configuration
   symbols (`--cfg-symbol`).
2. `resolve_target_configuration()` produces the backend's
   `TargetConfiguration` and optimization options.
3. `build_target_platform(target, host)` builds the `TargetPlatform`;
   capability overrides and configuration symbols are applied.
4. Cross-target executable builds are rejected (`NRQ5015`, exit 2) unless the
   emit kind is an object or IR stage.
5. The parser, resolver and type checker all receive the same
   `TargetPlatform`, so `@cfg(...)`, `static_assert`, `const` folding and
   later lowering agree on one target for `check`, `build`, `run` and object
   emission.
6. The Windows-only `lib/win32` search path is added only when the target OS
   is Windows, so a cross-target build cannot accidentally pull in Win32
   modules.
7. Before compiling, the pipeline discovers platform overlay directories
   under `lib/platform/<selector>/` along the module search roots and hands
   those overlays to the resolver. Module loading uses only the selected
   target's overlays; see [platform-abstraction.md](platform-abstraction.md).

## Current Limits

- The only validated executable target is Windows x64 on a Windows host.
- Native Linux support exists in the runtime and stdlib, but this milestone
  did not build or run tests on a Linux host. Linux-specific results are
  recorded as deferred in `TODO_FOR_LINUX.md`.
- macOS, FreeBSD and 32-bit targets parse into platform enums but are not
  supported release targets and cannot be linked.
- Cross-target builds stop at object or IR emission because the packaged
  runtime archive is host-built.
- Configuration symbols are per-invocation CLI inputs; there is no project
  manifest or environment-variable configuration layer.
- `host_abi()`/`host_abi("...")` report the host ABI; there are no host
  `endian`, `pointer_bits`, `vendor` or `environment` predicates.
