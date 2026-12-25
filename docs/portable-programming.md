# Portable Programming Guide

**Status:** implemented guidance for `1.134-beta`, validated on Windows x64.
Linux native validation is deferred (`TODO_FOR_LINUX.md`); the guidance below
is about compile-time portability contracts, not a claim that every runtime
backend has been revalidated.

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
   required capabilities are cheap to check at compile time.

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
build never tries to load `lib/win32`. Remember that `@cfg` guards only
top-level declarations and imports; it cannot appear on statements inside a
function.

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

## Portability Status of Existing Stdlib Modules

The host/guest stdlib modules (`fs`, `path`, `glob`, `io`, `process`, `env`,
`net`, `tls`, `http`, `time`, `threading`-related runtime facilities, ...)
already have Windows and Linux implementations as recorded in
`docs/system-programming.md`, `docs/io.md`, `docs/networking.md` and
`docs/concurrency.md`; they are the preferred portable surface over direct
Win32 imports. `terminal` is the first module with a capability contract and
is Windows-only today. Linux validation of the `1.134-beta` compiler changes
is tracked in `TODO_FOR_LINUX.md`.
