# Portable Programming Guide

**Status:** implemented guidance for `1.134-beta`, extended for the
`1.138-beta` nested `@cfg`, configuration-symbol and portable-overlay
features, and extended in `1.147-beta` with event/timer runtime portability
notes. Validated on Windows x64. Linux native validation is deferred
(`TODO_FOR_LINUX.md`); the guidance below is about compile-time portability
contracts, not a claim that every runtime backend has been revalidated.

This guide shows how to write Nirqoba code that targets the portable core and
uses OS-specific features only where needed, using the platform model,
`@cfg`, capabilities and the `platform` standard module.

## Principles

1. **Keep the portable core free of OS imports.** Business logic, data
   structures and algorithms live in modules that import only portable
   standard library modules. Put Win32, Vulkan or other native bindings behind
   a small facade.
2. **Ask capabilities, not OS names, for features.** Use
   `@cfg(capability("terminal"))` or `has_capability("terminal")` when the
   question is "is this facility available?". Use `os("windows")`,
   `arch("x86_64")`, `abi("msvc")` only when the code really needs that OS or
   ABI.
3. **Decide at compile time where possible.** `@cfg` removes declarations and
   imports before type checking; platform builtins fold to constants. Avoid
   shipping both implementations in a runtime `if` when one arm would not
   compile on the other target.
4. **Separate host and target.** If code reasons about the build machine (for
   example a build tool or diagnostics), use `host_os()`/`host_arch()` or
   `@cfg(host_os("..."))`; do not use target queries for host facts.
5. **State assumptions as `static_assert`.** Pointer width, byte order and
   required capabilities are cheap to check at compile time. Use
   `--cfg-symbol=<name>` plus `@cfg(config("..."))` for build-time feature
   switches that are independent of the target identity.
6. **Use overlays for one import name with per-target files.** When separate
   files are clearer than conditional declarations, place them under
   `lib/platform/<selector>/<module>.nrqba` (for example `common/`, `windows/`,
   `linux/`, `windows-x86_64/`). Consumers keep the same unqualified
   `import <module>;` on every target.
7. **Keep target layouts target-specific.** Put `@cfg` on the fields of a
   `@repr(C)` struct when a record differs by OS/ABI, and keep excluded
   members out of overloads and interface conformance.

## Recipe 1: Compile-Time Platform Queries

For `const` values, `static_assert` and `comptime` functions, import the
`platform` module:

```nirqoba
import platform;

static_assert(platform.pointer_bits() == 64, "64-bit target");
static_assert(platform.is_windows() || platform.is_linux(), "hosted target");

const string SEP = platform.path_separator();
const string EOL = platform.line_ending();
```

For ordinary runtime expressions, use the builtins directly; the compiler
folds them to constants where they appear:

```nirqoba
int function main() {
    print(target_os());
    print(target_arch());
    print(target_pointer_bits());
    print(has_capability("filesystem"));
    return 0;
}
```

`platform` functions are `comptime` functions and cannot be called at run time
(`NRQ3015`). `has_capability("name")` is not wrapped by `platform` except for
`terminal` (`supports_terminal()`) because the builtin requires a literal
argument; call it directly in runtime expressions.

## Recipe 2: Capability-Gated Feature with Portability Fallback

```nirqoba
import platform;

@cfg(capability("terminal"))
import terminal;

@cfg(capability("terminal"))
string function surface_name() {
    return "terminal";
}

@cfg(not(capability("terminal")))
string function surface_name() {
    return "portable";
}

int function main() {
    print(surface_name());
    print(has_capability("terminal"));
    return 0;
}
```

On Windows this selects `"terminal"` and `true`. With
`--capability=-terminal` the import and the terminal arm disappear, and the
program prints `"portable"` and `false`. On a Linux target the same fallback
is selected by default because `terminal` is not part of the Linux capability
set.

Test the fallback on your own machine without cross-compiling:

```text
nirqoba run main.nrqba --capability=-terminal
```

## Recipe 3: OS-Specific Module Behind a Portable Facade

```nirqoba
// platform_io.nrqba
module platform_io;

@cfg(os("windows"))
import win32;

@cfg(os("windows"))
public int function console_width() {
    // Win32 implementation (details omitted).
    return 80;
}

@cfg(not(os("windows")))
public int function console_width() {
    return 80;
}
```

Consumers import `platform_io` and call `console_width()` on every supported
target. Because the Win32 import is inside `@cfg(os("windows"))`, a Linux
build never tries to load `lib/win32`. `@cfg` guards top-level declarations,
imports and supported members (fields, methods, enum variants, interface and
impl members); it cannot appear on statements inside a function.

For a larger module with a separate file per target, keep the same import
name and use a platform overlay instead:

```text
lib/platform/common/platform_io.nrqba   // portable fallback
lib/platform/windows/platform_io.nrqba  // Win32 implementation
lib/platform/linux/platform_io.nrqba    // POSIX implementation
```

```nirqoba
import platform_io;   // picks the most specific applicable overlay
```

The resolver selects the applicable selector with the highest specificity
(number of matched target components among OS, arch, ABI, environment), with
`common` as the zero-specificity fallback. Only the winning file is loaded;
other targets' files are never opened. Missing applicable implementations
report `NRQ2020`, equal-specificity ties report `NRQ2019`, and import cycles
are diagnosed as usual. See
[compiler/platform-abstraction.md](compiler/platform-abstraction.md).

## Recipe 3b: Target-Specific Fields and Members

Put `@cfg` directly on struct fields, class/interface methods, impl methods
and enum variants when the declaration stays conceptually the same but its
shape depends on the target:

```nirqoba
@repr(C)
public struct PlatformFile {
    public int tag;

    @cfg(os("windows"))
    public int handle;

    @cfg(os("linux"))
    public int fd;
}

public class Device {
    public int id;

    @cfg(os("windows"))
    public int function open_handle() { return id; }

    @cfg(os("linux"))
    public int function open_fd() { return id; }
}
```

Excluded fields do not enter layout, alignment, padding or offsets; excluded
methods do not enter overload resolution or interface conformance; excluded
enum variants do not enter discriminants or runtime representation. Using an
excluded member reports `NRQ2017` with the target triple and predicate. Two
active members with the same name/signature report `NRQ2018`.

## Recipe 3c: Configuration Symbols

Use `--cfg-symbol=<name>` for opt-in compile-time switches that are not
target facts:

```nirqoba
@cfg(config("fast_path"))
public int function tile_width() { return 16; }

@cfg(not(config("fast_path")))
public int function tile_width() { return 8; }
```

```text
nirqoba check main.nrqba
nirqoba check --cfg-symbol=fast_path main.nrqba
nirqoba target --cfg-symbol=fast_path
```

`config(...)` is independent of OS, arch, ABI and capabilities: passing
`--cfg-symbol` never changes the target triple, layout rules or linker
behavior. Invalid or missing symbol values are `NRQ5002` (exit 2).

## Recipe 4: Verify Cross-Target Selection Without a Cross Toolchain

You can check the Linux arm from a Windows host without linking or running:

```text
nirqoba check --target-profile=explicit --target x86_64-unknown-linux-gnu main.nrqba
nirqoba build --emit=llvm-raw --target-profile=explicit --target x86_64-unknown-linux-gnu main.nrqba
nirqoba build --emit=obj --target-profile=explicit --target x86_64-unknown-linux-gnu main.nrqba
```

The raw IR shows the selected declarations only; `--emit=obj` produces a
Linux-target object (ELF for `x86_64-unknown-linux-gnu`). Executable linking
for a cross target is rejected with `NRQ5015`; see
[cross-compilation.md](compiler/cross-compilation.md).

## Recipe 5: Path and Line-Ending Conventions

`platform.path_separator()` and `platform.line_ending()` report the target's
conventions at compile time. Use them for generated text or display strings:

```nirqoba
import platform;

const string SEP = platform.path_separator();
const string EOL = platform.line_ending();

int function main() {
    print(SEP);
    print(EOL == "\r\n");
    return 0;
}
```

For runtime filesystem operations, prefer the portable path/fs/glob modules,
which already accept both separators where documented; do not hard-code `\`
in portable source unless you gate it with `@cfg(os("windows"))`.

## Pitfalls

| Pitfall | Why it fails | Fix |
|---|---|---|
| Calling `platform.is_windows()` from a runtime expression | `platform` functions are comptime-only (`NRQ3015`) | Use `target_os() == "windows"` or `has_capability(...)` in runtime expressions, or store the result in a `const` |
| Guarding an OS-only import with a runtime `if` | Imports are resolved before type checking | Put `@cfg(...)` on the `import` |
| Putting a conditional import after a declaration | Imports must precede declarations (`NRQ2001`) | Move all imports, including conditional ones, to the top |
| Assuming `--capability=-terminal` changes runtime behavior | Overrides affect the compile-time contract only | Gate declarations with `@cfg` so removed features are not called |
| Using `os("windows")` for a capability question | Locks the abstraction to one OS and misses future targets | Use `capability("...")` when the facility is catalogued |
| Using `target_os()` in host-side build logic | Mixes target and build machine | Use `host_os()`/`host_arch()`/`host_triple()` |
| Using `@cfg` on a statement inside a function | Statement-level conditionals are not supported | Move the branch into conditional functions or methods |
| Two active arms after filtering | Duplicate active declarations/members are `NRQ2018` | Make predicates mutually exclusive (`not(...)`) or use a more specific selector |
| Relying on overlay directory order when selectors tie | Equal specificity is ambiguous (`NRQ2019`) | Use one selector or add a more specific component |
| Expecting `--cfg-symbol` to change target identity or linked libraries | Config symbols are compile-time toggles only | Gate declarations with `@cfg(config("..."))` and keep target facts separate |
| Passing an unknown `config("...")` name | It is simply false, not an error | Check exact symbol spelling; invalid symbol syntax is `NRQ2015` in source and `NRQ5002` on the CLI |

## Portability Status of Existing Stdlib Modules

The host/guest stdlib modules (`fs`, `path`, `glob`, `io`, `process`, `env`,
`net`, `tls`, `http`, `time`, `threading`-related runtime facilities, ...)
already have Windows and Linux implementations as recorded in
`docs/runtime/system-programming.md`, `docs/stdlib/io.md`, `docs/stdlib/networking.md` and
`docs/stdlib/concurrency.md`; they are the preferred portable surface over direct
Win32 imports. `terminal` is the first module with a capability contract and
is Windows-only today. `examples/portable/` is a complete runnable source tree
covering conditional fields, conditional interfaces/impls, conditional
imports, overlays, capability selection, cross-target checks and diagnostics.
Linux validation of the `1.138-beta` compiler changes is tracked in
`TODO_FOR_LINUX.md`.

## `1.147-beta` Event and Timer Runtime Portability

`event.*` and `timer.*` are portable builtins at the source level: examples and
fixtures use no platform FFI, and the same Nirqoba programs compile for any
target. That is a compile-time/source-portability statement, not proof that
every runtime backend behaves the same yet:

- **Windows x64** has the validated event backend (Win32 kernel events and
  `WaitForMultipleObjects`) and timer service (portable monotonic C++20 thread).
- **Linux** currently exposes an explicit unsupported event backend (event
  creation returns null and waits report `UNSUPPORTED`); timers are portable
  source but were not natively validated for `1.147-beta`. Do not write code
  that assumes successful event waits on Linux until the POSIX backend and
  native validation listed in `TODO_FOR_LINUX.md` are completed.

Guard code that requires working event waits with the appropriate target
selection and a documented runtime fallback, or keep it in the Windows-only
part of a facade; check return codes (`nullptr`/`UNSUPPORTED`) rather than
assuming success. Runtime cancellation-aware waits and cleanup semantics are
described in [event-driven.md](event-driven.md) and
[cleanup.md](cleanup.md).
