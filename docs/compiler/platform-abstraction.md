# Platform Abstraction Architecture

**Status:** abstraction layers implemented in `1.134-beta`; fine-grained
member `@cfg`, alternative implementation diagnostics and the
`lib/platform/<selector>/` portable overlay added in `1.138-beta`. Validated
on Windows x64; Linux native validation is deferred (`TODO_FOR_LINUX.md`).
This document describes how Nirqoba keeps portable language/standard-library
code separate from OS-specific code without turning every API into a runtime
dispatch layer or introducing a parallel interface/trait system.

## Layers

| Layer | Lives in | Responsibility |
|---|---|---|
| Target/platform description | `compiler/include/nirqoba/Platform/TargetPlatform.h`, `compiler/lib/Platform/TargetPlatform.cpp` | Map a triple and host triple to OS/arch/ABI/endianness/vendor/environment/pointer width, compute capabilities, apply overrides and `--cfg-symbol` values, compute platform builtins, format the `nirqoba target` report |
| Target resolution | `compiler/include/nirqoba/Backend/TargetInfo.h`, `compiler/lib/Backend/TargetInfo.cpp` | Select portable/native/explicit triple, CPU and features from CLI options before any module is loaded |
| Conditional compilation | `compiler/lib/Frontend/Parser.cpp` | Evaluate `@cfg(...)` at parse time and filter excluded imports, top-level declarations and members (fields, methods, enum variants, interface/impl/trait members) |
| Excluded-declaration registry | `compiler/include/nirqoba/Frontend/Ast.h`, `compiler/lib/Frontend/Parser.cpp`, `compiler/lib/Sema/TypeChecker.cpp` | Record excluded declarations/members and turn uses of them into `NRQ2017` diagnostics |
| Platform module resolution | `compiler/lib/Driver/ModuleResolver.cpp`, `compiler/lib/Driver/CompilationPipeline.cpp` | Discover `lib/platform/<selector>/` overlays with the module search roots, select the most specific applicable implementation, reject ambiguity (`NRQ2019`) and missing implementations (`NRQ2020`) |
| Compile-time folding | `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/Sema/Comptime.cpp`, `compiler/lib/TIR/Builder.cpp` | Fold platform builtins in `const`, `static_assert`, comptime functions and runtime expressions |
| Driver | `compiler/lib/Driver/CompilationPipeline.cpp` | Resolve target before loading modules; pass one `TargetPlatform` to parser, resolver and checker; gate Windows-only module search paths; reject cross-target executable linking |
| Portable stdlib facade | `lib/std/platform.nrqba` | `comptime` wrappers for the platform queries (`current_os()`, `current_arch()`, `current_abi()`, `current_vendor()`, `current_environment()`, `current_endian()`, `is_windows()`, `supports_terminal()`, `path_separator()`, ...) |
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

The same pattern works at member level. This uses ordinary Nirqoba
interfaces and `impl` blocks; no second trait system is introduced:

```nirqoba
public interface FileOps {
    @cfg(os("windows"))
    int function open_handle(int path_id);

    @cfg(os("linux"))
    int function open_fd(int path_id);
}

public struct PlatformFile {
    public int backend_id;

    @cfg(os("windows"))
    public int handle;

    @cfg(os("linux"))
    public int fd;
}

@cfg(os("windows"))
impl FileOps for PlatformFile {
    int function open_handle(int path_id) {
        return self.backend_id + path_id;
    }
}

@cfg(os("linux"))
impl FileOps for PlatformFile {
    int function open_fd(int path_id) {
        return self.backend_id * path_id;
    }
}
```

Only the active interface methods, fields and impl block exist in the AST for
the selected target. The excluded impl does not participate in conformance,
overload resolution or type layout.

Guidelines:

1. **Gate the declaration, not the call.** If an implementation calls an
   OS-only import or an API that exists only on one target, guard both the
   import and every declaration or member that depends on it with the same
   predicate. A runtime `if` around the call is not enough because the import
   would still fail on a target where the module is unavailable.
2. **Prefer capabilities over OS names for features.** `@cfg(capability("..."))`
   describes what the code needs. `os("...")`, `arch("...")`, `abi("...")`,
   `vendor("...")`, `environment("...")` and `pointer_bits(64)` are for code
   that genuinely targets one platform's ABI, file format or system API.
3. **Keep the portable fallback total.** Every `@cfg(P)` arm should have a
   matching `@cfg(not(P))` arm, or a portable default that remains correct
   when the capability is absent. Duplicate names across mutually exclusive
   arms are allowed; only the selected arm is added to the AST. Two active
   arms with the same declaration or member are rejected with `NRQ2018`.
4. **Check the contract at compile time.** Add `static_assert` checks at the
   top of a portable module when it relies on assumptions about the target
   (pointer width, byte order, capability availability).
5. **Use the `platform` module for named queries.** `platform.is_windows()`,
   `platform.is_cross_target()`, `platform.pointer_bits()`,
   `platform.current_abi()`, `platform.current_vendor()`,
   `platform.current_environment()` and `platform.current_endian()` keep
   query spelling in one place; call the `has_capability("name")` builtin
   directly for capabilities other than `terminal`, because the builtin
   requires a literal argument.
6. **Test both arms on the host.** `@cfg(not(capability("terminal")))` can
   be exercised on Windows with `--capability=-terminal`, configuration
   branches can be exercised with `--cfg-symbol=<name>`, and cross-target
   branches can be checked with `nirqoba check` and inspected in IR/object
   output (see [cross-compilation.md](cross-compilation.md)).

This is a controlled compile-time abstraction: the compiler does not invent a
universal OS API, does not generate bindings and does not dispatch at run
time. Each facade is ordinary Nirqoba source whose inactive arms are removed
before type checking.

## Alternative Implementations and `@cfg`

For a portable abstraction, alternative implementations can live in two
forms, and both can be mixed:

- **Same-file conditional declarations/members**: guarded structs, classes,
  functions, interfaces, `impl` blocks, fields, methods and enum variants.
  Mutually exclusive predicates produce exactly one active definition. Two
  active definitions with the same name/signature are `NRQ2018`.
- **Conditional imports**: `@cfg(...) import backend;` loads a module only on
  matching targets. An excluded conditional import is neither resolved nor
  loaded, so an OS-only dependency cannot leak into another target's build.

### Portable module overlays

A module can also have target-specific files while keeping one import name.
The driver discovers a `lib/platform/` directory alongside the project root
and module search roots. Each immediate child directory is a selector and
each selector holds ordinary module files:

```text
my_app/
  main.nrqba                 // import platform_file;
  lib/platform/
    common/platform_file.nrqba
    windows/platform_file.nrqba
    linux/platform_file.nrqba
    windows-x86_64/platform_file.nrqba
```

Resolution rules:

1. `import platform_file;` looks in `lib/platform/<selector>/platform_file.nrqba`
   before ordinary search paths. The import spelling is unchanged on every
   target.
2. A selector is a `-`-separated list of target components in any order.
   Components are matched case-insensitively against the target's OS, arch,
   ABI and environment (for example `windows`, `linux`, `x86_64`, `msvc`,
   `gnu`). The selector `common` matches every target with specificity 0.
   A selector with any unrecognized component does not apply to the target.
3. Specificity is the number of distinct matched target categories (OS,
   arch, ABI, environment). The highest specificity among applicable files
   wins; `windows-x86_64` beats `windows`, which beats `common`.
4. If two or more distinct files tie for the highest specificity, the
   resolver reports `NRQ2019` at the import and names the competing selectors
   and paths. Keep only one winning selector or make one more specific.
5. If `lib/platform/` overlay candidates exist for a module but no file
   applies to the selected target (including no `common` fallback), the
   resolver reports `NRQ2020` at the import, naming the module, target triple
   and import chain. Ordinary modules with no `lib/platform` candidate keep
   the existing `NRQ2028` missing-module diagnostic.
6. Only the winning file is opened and parsed. Files under non-matching
   selector directories are never loaded, so host-only dependencies cannot
   leak into a cross-target compilation.
7. Overlay files use ordinary module visibility and dependency-cycle rules.
   Import cycles through overlay files are diagnosed like any other module
   cycle.

When a project uses named project modules (a module mapping is already
recorded from a project graph), that mapping takes precedence over overlay
lookup. Overlay resolution is compile-time and target-driven; there is no
runtime module selection.

## Conditional Layout and ABI

Target-dependent declarations are ordinary `@cfg`-filtered declarations:

- Fields of a `@repr(C)` struct may be conditional. Excluded fields are
  omitted from layout, alignment, padding, size and field offsets, so each
  target sees a consistent struct definition with only its active fields.
- Conditional enum variants are removed before representation is computed;
  the active variant list determines discriminants and runtime
  representation for the target.
- Conditional methods (class, interface, impl) are removed before overload
  resolution and conformance checks.
- `@repr(C)` is a top-level declaration annotation and combines with `@cfg`
  in either order. There is no field-level conditional `@repr(C)`.
- Layout and ABI lowering use the resolved target's pointer width and ABI, not
  the host's, including when the target is a cross target.
- Uses of an excluded declaration or member are diagnosed with `NRQ2017`,
  naming the qualified member, target triple and excluding predicate, rather
  than producing an undefined-name error or accidentally using host layout.

See `examples/portable/abi_record.nrqba` and `platform_contract.nrqba` for
runnable examples.

## Coexistence of Portable and OS-Specific Code

- A program may contain portable modules, capability-gated modules, overlay
  implementation modules and OS-specific modules side by side. `@cfg` removes
  imports and declarations/members that do not belong to the selected target
  before resolution, so a Windows module imported under `@cfg(os("windows"))`
  is never loaded when compiling for Linux.
- `@repr(C)` structs can be combined with `@cfg` in either order, so ABI
  layouts can be declared per platform.
- The driver adds `lib/win32` to the module search path only when the target
  OS is Windows, so cross-target compilation cannot resolve a Win32 module by
  accident. Module overlays are selected only from matching selectors under
  `lib/platform`.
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
- Platform overlays select source modules at compile time; they do not
  perform dynamic loading, ABI shimming, or verify that an overlay's public
  declarations match a shared contract beyond ordinary type checking of the
  import.
- Overlay selector directories do not match vendor or pointer width as
  separate components; use in-source `@cfg(vendor("..."))` or
  `@cfg(pointer_bits(64))` for those distinctions.
- Native Linux execution has historical validation in `1.1-stable`, but this
  milestone's compiler/platform changes were validated only on Windows x64.
  The Linux implementation and validation checklist is tracked in
  `TODO_FOR_LINUX.md`.

## Related Documents

- [target-model.md](target-model.md) — profiles, target platform, builtins
- [conditional-compilation.md](conditional-compilation.md) — `@cfg` syntax and semantics
- [capability-model.md](capability-model.md) — catalog, defaults, overrides
- [cross-compilation.md](cross-compilation.md) — what is and is not possible today
- [docs/runtime/platform.md](../runtime/platform.md) — `platform` standard module
- [docs/language/imports.md](../language/imports.md) — import resolution, visibility, cycles
- [docs/runtime/portable-programming.md](../runtime/portable-programming.md) — practical guide
- `examples/portable/` — complete multi-file demonstration
