# Platform Abstraction Architecture

**Status:** implemented in `1.134-beta`, validated on Windows x64; Linux
native validation is deferred (`TODO_FOR_LINUX.md`). This document describes
how Nirqoba keeps portable language/standard-library code separate from
OS-specific code without turning every API into a runtime dispatch layer.

## Layers

| Layer | Lives in | Responsibility |
|---|---|---|
| Target/platform description | `compiler/include/nirqoba/Platform/TargetPlatform.h`, `compiler/lib/Platform/TargetPlatform.cpp` | Map a triple and host triple to OS/arch/ABI/endianness, compute capabilities, apply overrides, compute platform builtins, format the `nirqoba target` report |
| Target resolution | `compiler/include/nirqoba/Backend/TargetInfo.h`, `compiler/lib/Backend/TargetInfo.cpp` | Select portable/native/explicit triple, CPU and features from CLI options |
| Conditional compilation | `compiler/lib/Frontend/Parser.cpp` | Evaluate `@cfg(...)` at parse time and drop excluded imports/declarations |
| Compile-time folding | `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/Sema/Comptime.cpp`, `compiler/lib/TIR/Builder.cpp` | Fold platform builtins in `const`, `static_assert`, comptime functions and runtime expressions |
| Driver | `compiler/lib/Driver/CompilationPipeline.cpp` | Resolve target before loading modules; pass one `TargetPlatform` to parser, resolver and checker; gate Windows-only module search paths; reject cross-target executable linking |
| Portable stdlib facade | `lib/std/platform.nrqba` | `comptime` wrappers for the platform queries (`current_os()`, `is_windows()`, `supports_terminal()`, `path_separator()`, ...) |
| Capability-gated stdlib | `lib/std/terminal.nrqba` | Guard every declaration with `@cfg(capability("terminal"))` so the module is empty where the capability is absent |
| OS-specific stdlib | `lib/win32/`, `lib/vulkan/`, Windows-only branches in `lib/std/*` | Direct Win32/FFI bindings, loaded only by code that explicitly asks for them |
| Runtime backends | `runtime/src/*_windows.cpp`, `runtime/src/*_posix.cpp` / shared `runtime/src/*.cpp` | OS-specific implementations behind the same runtime C ABI |

The layers point one way: portable code depends on the language platform
queries and the portable stdlib; OS-specific modules depend on the runtime and
native libraries; the compiler never depends on OS-specific stdlib modules
except to search `lib/win32` for Windows targets.

## Writing a Controlled Platform Abstraction

A portable module exposes one declaration per operation and selects its
implementation with `@cfg`. Consumers import only the portable module and
never import `win32` or other OS modules directly.

```nirqoba
// surface.nrqba -- portable facade
module surface;

@cfg(capability("terminal"))
import terminal;

@cfg(capability("terminal"))
public int function active_surface() {
    return 1;
}

@cfg(not(capability("terminal")))
public int function active_surface() {
    return 0;
}
```

Guidelines:

1. **Gate the declaration, not the call.** If an implementation calls an
   OS-only import or an API that exists only on one target, guard both the
   import and every declaration that depends on it with the same predicate.
   A runtime `if` around the call is not enough because the import would still
   fail on a target where the module is unavailable.
2. **Prefer capabilities over OS names for features.** `@cfg(capability("..."))`
   describes what the code needs. `os("...")` / `arch("...")` / `abi("...")`
   are for code that genuinely targets one platform's ABI, file format or
   system API.
3. **Keep the portable fallback total.** Every `@cfg(P)` arm should have a
   matching `@cfg(not(P))` arm, or a portable default that remains correct
   when the capability is absent. Duplicate names across arms are allowed;
   only the selected arm is added to the AST.
4. **Check the contract at compile time.** Add `static_assert` checks at the
   top of a portable module when it relies on assumptions about the target
   (pointer width, byte order, capability availability).
5. **Use the `platform` module for named queries.** `platform.is_windows()`,
   `platform.is_cross_target()`, `platform.pointer_bits()` and friends keep
   query spelling in one place; call the `has_capability("name")` builtin
   directly for capabilities other than `terminal`, because the builtin
   requires a literal argument.
6. **Test both arms on the host.** `@cfg(not(capability("terminal")))` can
   be exercised on Windows with `--capability=-terminal`, and cross-target
   branches can be checked with `nirqoba check` and inspected in IR/object
   output (see [cross-compilation.md](cross-compilation.md)).

This is a controlled compile-time abstraction: the compiler does not invent a
universal OS API, does not generate bindings and does not dispatch at run
time. Each facade is ordinary Nirqoba source whose inactive arms are removed
before type checking.

## Coexistence of Portable and OS-Specific Code

- A program may contain portable modules, capability-gated modules and
  OS-specific modules side by side. `@cfg` removes imports and declarations
  that do not belong to the selected target before resolution, so a Windows
  module imported under `@cfg(os("windows"))` is never loaded when compiling
  for Linux.
- `@repr(C)` structs can be combined with `@cfg` in either order, so ABI
  layouts can be declared per platform.
- The driver adds `lib/win32` to the module search path only when the target
  OS is Windows, so cross-target compilation cannot resolve a Win32 module by
  accident.
- `lib/std/terminal.nrqba` is the reference capability-gated module: all 11
  top-level declarations carry `@cfg(capability("terminal"))`. On Windows the
  module is available normally; with `--capability=-terminal` or on a Linux
  target it parses to an empty module, and callers must select a portable
  arm.
- Platform builtins work everywhere: inside `const`, `static_assert`,
  comptime functions and ordinary runtime expressions (folded to constants).

## What the Compiler Does Not Abstract

- Runtime behavior of OS APIs (console modes, signals, path case rules,
  permissions) is not unified by the capability system; it remains documented
  per module.
- The packaged runtime archive is host-built, so cross-target work stops at
  object/IR emission; there is no cross-linker or Linux sysroot setup.
- Native Linux execution has historical validation in `1.1-stable`, but this
  milestone's compiler/platform changes were validated only on Windows x64.
  The Linux implementation and validation checklist is tracked in
  `TODO_FOR_LINUX.md`.

## Related Documents

- [target-model.md](target-model.md) — profiles, target platform, builtins
- [conditional-compilation.md](conditional-compilation.md) — `@cfg` syntax and semantics
- [capability-model.md](capability-model.md) — catalog, defaults, overrides
- [cross-compilation.md](cross-compilation.md) — what is and is not possible today
- [docs/platform.md](../platform.md) — `platform` standard module
- [docs/portable-programming.md](../portable-programming.md) — practical guide
