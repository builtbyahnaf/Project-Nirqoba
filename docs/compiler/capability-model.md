# Compile-Time Capability Model

**Status:** implemented in `1.134-beta`, extended in `1.138-beta` with richer
`@cfg` combinations (`all`/`any`/`not` over capabilities, OS/arch/ABI/vendor/
environment/pointer width) and portable platform overlays. Validated on
Windows x64. Capability answers for Linux targets are derived from the shared
hosted set plus overrides; native Linux runtime validation of each capability
is deferred (`TODO_FOR_LINUX.md`).

A capability answers "can the program rely on this facility on the target?"
independently of which operating system the target runs. Capabilities are a
fixed, validated catalog. They are exposed to source through
`@cfg(capability("..."))` and `has_capability("...")`, and to the command line
through `nirqoba target` and the `--capability` override.

## Catalog

The catalog is sorted alphabetically and shared by `@cfg`, the platform
builtins, the `platform` standard module, diagnostics and the CLI:

| Capability | Meaning |
|---|---|
| `allocator` | General heap allocation through the runtime allocator |
| `async` | Async tasks, `launch`, awaiting and the scheduler |
| `console` | Standard console input/output (`print`, `input`, stream APIs) |
| `core` | Core language/runtime support; always present on every target |
| `environment` | Environment variables and process arguments |
| `ffi` | Calling `extern "C"` symbols and `@repr(C)` interop |
| `filesystem` | Files, directories, paths and globs |
| `memory` | Manual/arena/shared memory facilities and low-level memory builtins |
| `network` | Sockets, DNS, URLs and HTTP |
| `process` | Launching and controlling child processes |
| `terminal` | Terminal control through the `terminal` standard module |
| `threading` | Native threads, synchronization primitives and atomics |
| `time` | Clocks, timers and time APIs |
| `tls` | TLS connections |

## Default Capability Sets

The default set is derived from the target OS, not from the host:

| Target OS | Default capabilities |
|---|---|
| Windows | `core` plus the 12 shared hosted capabilities (`allocator`, `async`, `console`, `environment`, `ffi`, `filesystem`, `memory`, `network`, `process`, `threading`, `time`, `tls`) plus `terminal` (14 total) |
| Linux | `core` plus the same 12 shared hosted capabilities (13 total) |
| Any other target | `core` only |

`terminal` is deliberately Windows-only today: `lib/std/terminal.nrqba`
drives the Windows Console API, and Linux has no validated POSIX terminal
implementation yet. Every declaration in that module is guarded with
`@cfg(capability("terminal"))`, so on Linux (or with
`--capability=-terminal`) the module parses to an empty module and portable
code selects its fallback arm. When a Linux console backend is validated, the
default Linux set can add `terminal` in one place
(`fill_capabilities()` in `compiler/lib/Platform/TargetPlatform.cpp`).

A capability is a statement about the compile-time contract, not a guarantee
that every API behind it is equally mature on every target. Runtime
implementation gaps remain tracked in `TODO.md` and `TODO_FOR_LINUX.md`.

## Capability Identity vs OS Identity

Capability checks are distinct from OS checks:

```nirqoba
@cfg(os("linux"))
int function linux_specific() { return 1; }

@cfg(capability("terminal"))
int function terminal_specific() { return 2; }
```

`os(...)` answers where the code will run; `capability(...)` answers what it
may rely on. Code gated on `capability("terminal")` later works on any target
that opts into the capability without editing the source. Capability
predicates compose with `all(...)`, `any(...)` and `not(...)` and can be
combined with target identity predicates (`arch`, `abi`, `pointer_bits`,
`vendor`, `environment`, `triple`) or with `config("...")` configuration
symbols when choosing between implementations:

```nirqoba
@cfg(all(os("windows"), abi("msvc"), pointer_bits(64), environment("msvc")))
public int function native_handle_width() { return 8; }

@cfg(any(capability("terminal"), config("force_terminal")))
public int function diagnostic_mode() { return 1; }
```

Capability predicates describe the target's compile-time contract; they do
not select a different triple or alter the default capability set unless an
override is given. `config("...")` is a separate compile-time switch set by
`--cfg-symbol=<name>` and never changes the capability set, target identity,
linker or runtime availability.

## Overrides

`--capability` overrides the compile-time capability set for one invocation.
It never changes the target triple, OS, architecture or ABI. Three spellings
are accepted:

```text
nirqoba target --capability=-terminal
nirqoba target --capability=+terminal
nirqoba target --capability + terminal
nirqoba target --capability - terminal
```

Rules:

- A spec is `+name` or `-name`. A missing sign is `NRQ5002` with
  `malformed capability override '...'; expected '+name' or '-name'`; a
  missing spec after `--capability` is `NRQ5002` exit 2.
- `+name` adds a capability and `-name` removes one, including `core`.
- Overrides are applied in command-line order: `--capability=-terminal
  --capability=+terminal` leaves `terminal` present.
- Unknown names are rejected with `NRQ5002` listing the catalog.
- Overrides affect `@cfg(capability("..."))`, `has_capability("...")`, the
  `platform` stdlib wrappers (`supports_terminal()`), `nirqoba target` output
  and the platform description handed to the parser and type checker.
- Overrides are compile-time only. They do not change what the runtime or
  linker can actually do; removing a capability that the code still calls
  directly does not make that call fail at link time.

```nirqoba
import platform;

static_assert(!has_capability("terminal"), "removed for this build");

@cfg(not(capability("terminal")))
string function surface_name() {
    return "portable";
}
```

Compiling the program above with `--capability=-terminal` selects
`surface_name` returning `"portable"`; a conditional
`@cfg(capability("terminal")) import terminal;` is dropped with it.

Capability gating also works on members inside declarations, not just
top-level items: conditional class/interface/impl methods, struct fields and
enum variants are removed before layout, overload resolution and conformance
checks, so a capability override cannot leave a dangling member in the active
type. See [conditional-compilation.md](conditional-compilation.md).

## Validation and Folding

- `has_capability("name")` is folded at compile time to a `bool` in `const`
  initializers, `static_assert`, `comptime` functions and runtime
  expressions.
- The builtin requires a string literal:
  - non-literal argument → `NRQ3015`
    (`'has_capability' requires a string literal capability name at compile time`),
  - wrong arity → `NRQ3018` with the dedicated hint
    (`'has_capability' takes one string literal naming a capability, for example has_capability("filesystem")`),
  - unknown name → `NRQ3047` listing the catalog.
- Inside `static_assert`, an unknown capability makes the condition not a
  compile-time boolean (`NRQ3015: static_assert condition is not a
  compile-time boolean: unknown capability '...'`) rather than `NRQ3047`.
- `@cfg(capability("name"))` validates the name at parse time and reports
  `NRQ2016` for unknown names.
- `platform.supports_terminal()` is a `comptime` wrapper around
  `has_capability("terminal")`; it works in `const`, `static_assert` and
  comptime functions and cannot be called at run time (`NRQ3015`), like other
  comptime functions.

## Current Limits

- The catalog is compiled into the compiler; users cannot declare new
  capabilities in source or project manifests.
- Capability defaults are OS-based presets and do not yet consult the
  standard library, linked libraries or project configuration.
- Runtime availability is not probed; overrides are trusted for the
  compile-time contract only.
- Capability-gated stdlib coverage is currently limited to `terminal`; other
  OS-specific modules (Win32, Vulkan) still rely on explicit imports and OS
  documentation. Portable OS implementations are selected with the
  `lib/platform/<selector>/` overlay convention described in
  [platform-abstraction.md](platform-abstraction.md), not by new capabilities.
- Capability overrides do not change capability defaults for other targets,
  do not create linker inputs and do not probe runtime hardware. A conditional
  implementation selected only by a capability override is the author's
  compile-time contract; missing runtime support is not detected by the
  compiler.
- `@cfg` capability predicates read the compile-time capability set only;
  there are no user-declared capabilities or project manifest capability
  requirements.
