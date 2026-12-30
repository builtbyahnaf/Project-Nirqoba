# `platform` Standard Module

**Status:** implemented in `lib/std/platform.nrqba` in `1.134-beta`; expanded
in `1.138-beta` with `current_abi()`, `current_vendor()`,
`current_environment()` and `current_endian()`. Validated on Windows x64;
Linux native validation is deferred (`TODO_FOR_LINUX.md`).

`import platform;` exposes named compile-time queries over the resolved target
platform. Each function is a `comptime` wrapper around a compiler platform
builtin, so results are fixed when the target is resolved and belong in
`const` initializers, `static_assert` and `comptime` functions.

```nirqoba
import platform;

static_assert(platform.is_windows(), "host is Windows");
static_assert(platform.pointer_bits() == 64, "64-bit target");

const string SEP = platform.path_separator();
const string EOL = platform.line_ending();

int function main() {
    print(SEP);
    print(EOL == "\r\n");
    return 0;
}
```

## Functions

| Function | Result | Builtin it wraps | Meaning |
|---|---|---|---|
| `current_os()` | `string` | `target_os()` | Target OS name: `windows`, `linux`, `macos`, `freebsd`, `other` or `unknown` |
| `current_arch()` | `string` | `target_arch()` | Target architecture: `x86_64`, `aarch64`, `x86`, `arm`, `riscv64`, `other` or `unknown` |
| `current_abi()` | `string` | `target_abi()` | Target ABI: `msvc`, `gnu`, `musl`, `android`, `macos`, `other` or `unknown` |
| `current_vendor()` | `string` | `target_vendor()` | Target triple vendor component, such as `pc` or `unknown` |
| `current_environment()` | `string` | `target_environment()` | Target triple environment component, such as `msvc` or `gnu` |
| `current_endian()` | `string` | `target_endian()` | Target byte order: `little` or `big` |
| `is_windows()` | `bool` | `target_os() == "windows"` | Target is Windows |
| `is_linux()` | `bool` | `target_os() == "linux"` | Target is Linux |
| `is_host_target()` | `bool` | `target_is_host()` | Target matches the compiler's host platform |
| `is_cross_target()` | `bool` | `target_is_cross()` | Target differs from the host |
| `supports_terminal()` | `bool` | `has_capability("terminal")` | Target's capability set contains `terminal` |
| `pointer_bits()` | `int` | `target_pointer_bits()` | Pointer width in bits (32 or 64) |
| `path_separator()` | `string` | `target_os()` | `\` on Windows, `/` otherwise |
| `line_ending()` | `string` | `target_os()` | `\r\n` on Windows, `\n` otherwise |

All functions are `public`. `has_capability("name")` is not wrapped, except
for `terminal` through `supports_terminal()`, because the builtin requires a
string literal; call it directly for other capabilities.

## Semantics

- The answers describe the **compilation target** selected by
  `--target-profile` / `--target` / `--native`, not the host, except
  `is_host_target()`/`is_cross_target()` which compare the two. Use the
  `host_os()`, `host_arch()` and `host_triple()` builtins for host facts.
- `supports_terminal()` reflects `--capability=+terminal` / `-terminal`
  overrides. On Windows it is `true` by default; on Linux targets it is
  `false` unless overridden.
- `path_separator()` and `line_ending()` are compile-time values for
  generated text; portable runtime filesystem operations should still use the
  path/fs/glob modules.
- Configuration symbols passed with `--cfg-symbol=<name>` are not exposed as
  runtime functions or `platform` wrappers; they are read only by the
  `@cfg(config("..."))` predicate.

```nirqoba
import platform;

const int PTR = platform.pointer_bits();
const string OS = platform.current_os();

comptime int function double_pointer_bits() {
    return platform.pointer_bits() * 2;
}

static_assert(double_pointer_bits() == 128, "comptime wrapper call");
static_assert(platform.is_host_target() || platform.is_cross_target(), "one is true");
```

## Using It with `@cfg`

`platform` functions are comptime-only and cannot be called at run time
(`NRQ3015`). For conditional declarations use `@cfg(...)` with the matching
predicate instead:

```nirqoba
@cfg(os("windows"))
int function windows_only() { return 1; }

@cfg(capability("terminal"))
int function terminal_only() { return 2; }

@cfg(not(capability("terminal")))
int function portable_only() { return 3; }

@cfg(all(os("windows"), abi("msvc"), pointer_bits(64)))
int function windows_x64_only() { return 4; }
```

For ordinary runtime expressions, use the builtins directly
(`target_os()`, `has_capability("...")`, `target_pointer_bits()`, ...); they
fold to constants during lowering.

## Diagnostics

| Situation | Diagnostic |
|---|---|
| Calling a `platform` wrapper at run time | `NRQ3015`: `comptime function 'platform.<name>' cannot be called at run time` |
| `has_capability` with a non-literal argument | `NRQ3015`: `'has_capability' requires a string literal capability name at compile time` |
| `has_capability` with wrong arity | `NRQ3018` with a hint to pass one string literal capability |
| `has_capability` with an unknown capability | `NRQ3047` listing the catalog |
| Zero-argument platform builtin given arguments | `NRQ3018` (for example `'target_os' takes no arguments`) |
| `static_assert` using an unknown capability | `NRQ3015`: `static_assert condition is not a compile-time boolean: unknown capability '...'` |

## Related

- [Target model](compiler/target-model.md)
- [Conditional compilation](compiler/conditional-compilation.md)
- [Capability model](compiler/capability-model.md)
- [Portable programming guide](portable-programming.md)
- [`terminal` module capability gating](compiler/capability-model.md#default-capability-sets)
- `lib/std/platform.nrqba` source


## `1.143-beta` terminal and portability note

`supports_terminal()` remains a compile-time capability query, not proof of a
runtime console. Windows defaults to `terminal`; Linux defaults without it, and
`--capability=+terminal` on Linux only opts into explicit compile-time
declarations. No POSIX terminal backend is implemented in `1.143-beta`; use
`Terminal.is_tty()` at runtime on Windows to distinguish a live console from
redirected/piped handles. See [terminal-contracts.md](terminal-contracts.md)
and [nirqotui-integration.md](nirqotui-integration.md).

## `1.147-beta` event and timer portability note

`event.*` and `timer.*` are builtin language/runtime surfaces, not a new
capability. Their source programs are portable Nirqoba, but backend support
differs by target in this milestone:

- **Windows x64 (validated):** events use Win32 kernel events and
  `WaitForMultipleObjects`; timers use the portable C++20 monotonic service
  thread. This is the only validated target for `1.147-beta`.
- **Linux (deferred, unvalidated):** `event_linux.cpp` is an explicit
  unsupported stub (`create` returns null, waits return
  `NRQ_EVENT_UNSUPPORTED`); the cancellation wait signal has no POSIX native
  implementation, and the portable timer source was not natively validated on
  Linux for this milestone. The deferred work and VM commands are recorded in
  `TODO_FOR_LINUX.md`.

A cross-target compile is therefore not proof of Linux event/timer runtime
behavior. WORA source portability is preserved, while runtime guarantees remain
Windows x64 only until the POSIX event backend and native Linux validation are
completed. See [event-driven.md](event-driven.md) and
[portable-programming.md](portable-programming.md).
