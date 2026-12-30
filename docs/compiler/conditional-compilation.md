# Conditional Compilation with `@cfg`

**Status:** top-level `@cfg` implemented in `1.134-beta`; nested declarations,
member-level filtering, new predicates and configuration symbols added in
`1.138-beta`. Validated on Windows x64; native Linux validation is deferred
(`TODO_FOR_LINUX.md`).

`@cfg(...)` selects which imports, declarations and members belong to the
program being compiled. It is evaluated by the parser against the resolved
target platform and command-line configuration symbols, after target
resolution and capability overrides, and before imports are loaded or
declarations are registered in the AST. Excluded declarations and members
never reach semantic analysis, type checking, layout or code generation.

## Syntax

```text
@cfg(<predicate>)
```

One `@cfg(...)` holds exactly one predicate, which is either an atom, an atom
taking a literal argument, or a combinator over nested predicates:

| Predicate | Evaluates | Argument values |
|---|---|---|
| `os("...")` | Target OS equals the value | `windows`, `linux`, `macos`, `freebsd`, `other`, `unknown` |
| `arch("...")` | Target architecture equals the value | `x86_64`, `aarch64`, `x86`, `arm`, `riscv64`, `other`, `unknown` |
| `abi("...")` | Target ABI equals the value | `msvc`, `gnu`, `musl`, `android`, `macos`, `other`, `unknown` |
| `endian("...")` | Target byte order equals the value | `little`, `big` |
| `pointer_bits(64)` | Target pointer width equals the integer | `32` or `64` (integer literal, not a string) |
| `vendor("...")` | Target triple vendor equals the value | Lowercase triple component: letters, digits, `_`, `-` (for example `pc`, `apple`) |
| `environment("...")` | Target triple environment equals the value | Lowercase triple component (for example `msvc`, `gnu`, `musl`, `android`) |
| `capability("...")` | Target's compile-time capability set contains the name | Any catalog name (see [capability-model.md](capability-model.md)) |
| `config("...")` | `--cfg-symbol=<name>` was passed | A valid configuration symbol name |
| `host_os("...")` | Host OS equals the value | Same values as `os` |
| `host_arch("...")` | Host architecture equals the value | Same values as `arch` |
| `host_abi("...")` | Host ABI equals the value | Same values as `abi` |
| `triple("...")` | Full target triple equals the value | Any non-empty string (exact match) |
| `all(p1, p2, ...)` | Every nested predicate is true | At least one predicate |
| `any(p1, p2, ...)` | At least one nested predicate is true | At least one predicate |
| `not(p)` | Negates one nested predicate | Exactly one predicate |

Notes:

- String atoms require a string literal. `pointer_bits` requires an integer
  literal (`32` or `64`); any other literal kind, missing argument or extra
  argument is `NRQ2015`.
- Predicates are separated by commas inside combinators; an atom takes exactly
  one argument.
- `all`, `any` and `not` must be parenthesised even around a single
  predicate: `all(os("windows"))`, `not(capability("terminal"))`.
- Capability names are validated against the capability catalog even though
  `capability("...")` is a boolean test; an unknown name is `NRQ2016`.
- `config("...")` names are validated as configuration symbols (a letter or
  `_`, followed by letters, digits or `_`); an invalid name is `NRQ2015`.
- An unknown predicate, invalid string/integer value, non-literal argument or
  malformed combinator is `NRQ2015`.
- A malformed `@cfg` never silently enables the declaration: a parse error is
  reported and the declaration or member is treated as inactive to avoid
  cascading errors.
- Target predicates (`os`, `arch`, `abi`, `endian`, `pointer_bits`, `vendor`,
  `environment`, `capability`, `triple`) always describe the compilation
  target, never the build machine. Host predicates (`host_os`, `host_arch`,
  `host_abi`) are separate. `config(...)` is a third, independent input set by
  the CLI.

## Where `@cfg` May Appear

### Top-level declarations and imports

`@cfg(...)` may precede:

- `import` statements (including conditional `import` of a module that exists
  only for some targets),
- `static_assert` declarations,
- functions, `comptime` functions, structs, classes, enums, traits, `impl`
  blocks, type aliases, `extern` declarations and `const` declarations.

Visibility and `@repr(C)` combine with `@cfg` in any order before a
declaration:

```nirqoba
@cfg(os("windows"))
@repr(C)
public struct Handle {
    int value;
}

@repr(C)
@cfg(os("windows"))
public struct Handle2 {
    int value;
}
```

Multiple `@cfg(...)` annotations on one declaration or member are combined
with logical AND:

```nirqoba
@cfg(os("linux"))
@cfg(arch("x86_64"))
const int LINUX_X64_TAG = 1;
```

Imports still obey the ordinary ordering rule: every `import` (conditional or
not) must appear before the first declaration or `static_assert`, otherwise
the parser reports `NRQ2001`.

### Nested members and declarations

`@cfg(...)` may also precede the following members where the grammar permits:

| Container | Conditional members |
|---|---|
| `struct` | Fields |
| `class` | Fields, methods (constructors are class methods named after the class) |
| `enum` | Variants |
| `interface` | Methods and associated type declarations |
| `impl ... for ...` | Methods (and associated declarations supported by the impl grammar) |
| `trait` | Methods and associated declarations already supported by the trait grammar |
| Module / top level | Nested type declarations where the grammar permits them (module scope and interface associated types) |

```nirqoba
@repr(C)
public struct PlatformFile {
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

public enum AccessMode {
    @cfg(os("windows"))
    WINDOWS_SHARED,
    @cfg(os("linux"))
    LINUX_FLOCK,
    PORTABLE
}
```

Notes about the grammar:

- Structs declare fields only (no methods), so `@cfg` on struct methods is not
  applicable; methods are conditional on classes, interfaces, impls and traits.
- Nested type declarations inside a struct body are not part of the grammar;
  nested types exist at module scope and as interface associated types.
  `@cfg` applies to both.
- Member annotations (visibility, `@cfg`, `@repr(C)` on fields where
  permitted) may appear in any order before the member. Declaration order of
  the remaining active members is preserved.
- Annotation syntax is not supported inside `static_assert` expressions; use
  the platform builtins or the `platform` standard module there.

## Semantics

- Excluded `import`: the statement is parsed, but the module is neither added
  to the program's imports nor resolved or loaded. A conditional import of a
  module that does not exist for the current target is therefore harmless.
- Excluded top-level declaration: the declaration is parsed completely
  (`struct`, function body, `impl` body and so on) so syntax errors are still
  reported, but it is not added to the program, not desugared and not visible
  to name resolution or type checking.
- Excluded `static_assert`: the condition is not evaluated at all. A failing
  assertion on an inactive branch cannot fail the build.
- Duplicate names across mutually exclusive arms are fine: only the selected
  arm reaches the AST. If more than one arm with the same declaration kind and
  name is active for the selected target, the parser reports `NRQ2018`
  (`conflicting @cfg ... declarations`) naming both predicates and the
  target triple.
- Excluded member: the member is parsed and validated syntactically, then
  omitted from the declaration. It is not registered as a field, method,
  enum variant, interface requirement or impl member. It takes no part in:
  - type layout, alignment, padding, size or `@repr(C)` field offsets;
  - field/variant/method lookup, overload resolution or interface conformance;
  - enum discriminants or the runtime representation;
  - generated TIR, LLVM IR or object code.
- Active members keep their declaration order and visibility. An active
  duplicate member (two active fields with the same name, two active methods
  with the same signature, or duplicate active enum variants) is `NRQ2018`.
  Methods with distinct parameter shapes may coexist as overloads; the
  conflict key includes the method name, parameter types, bounds and shape, so
  generic overloads with different shapes remain legal.
- Interface conformance is checked against the interface's active members
  only. An impl arm excluded for the current target is absent from the AST and
  does not satisfy or conflict with anything.
- Using an active-program reference to a declaration or member excluded for
  the current target reports `NRQ2017` (`kNoActiveCfgDeclaration`), naming the
  declaration or qualified member (`Owner.member`), the target triple and the
  predicate that excluded it. The same diagnostic is used for calls, struct
  construction, field access, enum variants, methods, name uses and
  annotations; repeated references on one source line are deduplicated.
- The parser records every excluded declaration and member in
  `Program::excluded_decls()` (`kind`, qualified `name`, rendered
  `@cfg(...)` predicate, source location) for diagnostics and tests.

### Example: portable fallback

```nirqoba
import platform;

@cfg(capability("terminal"))
import terminal;

@cfg(capability("terminal"))
int function active_surface() { return 1; }

@cfg(not(capability("terminal")))
int function active_surface() { return 0; }
```

Compiling with `--capability=-terminal` selects the portable arm and also
drops the conditional import, so no terminal-only module is loaded. The
selected arm is the only one emitted into TIR and LLVM IR.

### Example: OS branches across a cross-target build

```nirqoba
@cfg(os("windows"))
int function platform_code() { return 1; }

@cfg(os("linux"))
int function platform_code() { return 2; }

int function main() {
    return platform_code();
}
```

With `--target-profile=explicit --target x86_64-unknown-linux-gnu`, only
`platform_code` returning `2` is emitted, and the emitted LLVM module carries
the Linux triple.

### Example: conflicting active arms (diagnostic)

```nirqoba
@cfg(os("windows"))
public struct PlatformFile { public int handle; }

@cfg(not(os("linux")))
public struct PlatformFile { public int other; }
```

On Windows both predicates are true. `nirqoba check` reports `NRQ2018` at the
second declaration, naming `@cfg(os("windows")) at line 2` and
`@cfg(not(os("linux"))) at line 5` for target `x86_64-pc-windows-msvc`.

## Configuration symbols

`--cfg-symbol=<name>` (or `--cfg-symbol <name>`) adds a compile-time
configuration symbol for one invocation. It is repeatable and applies to
`check`, `build`, `run` and `target`:

```nirqoba
@cfg(config("simd"))
public int function width() { return 8; }

@cfg(not(config("simd")))
public int function width() { return 4; }
```

```text
nirqoba check main.nrqba
nirqoba check --cfg-symbol=simd main.nrqba
nirqoba target --cfg-symbol=simd
```

- Symbol names must start with a letter or `_` and continue with letters,
  digits or `_`. A malformed name is `NRQ5002` (exit 2); a missing value after
  `--cfg-symbol` is also `NRQ5002`.
- `nirqoba target` prints `cfg-symbols: <comma-separated list>` after the
  `capabilities:` line when at least one symbol was given; without symbols
  this extra line is omitted and the report ends at `capabilities:`.
- Configuration symbols are an independent compile-time input. They never
  change the target triple, OS, architecture, ABI or capability set, and they
  never change what the linker or runtime provides.
- A malformed `@cfg(config("..."))` name is `NRQ2015`; a well-formed name that
  was not passed on the command line simply evaluates to false.

## Choosing Between `@cfg` and Runtime Platform Queries

- Use `@cfg` when a declaration or member must exist on only some targets,
  when it imports or calls OS-specific code, when the excluded branch must not
  be type-checked or laid out, or when a target-specific ABI field must not
  affect another target's layout.
- Platform builtins (`target_os()`, `has_capability("...")` and the
  `platform` stdlib wrappers) fold to constants and may be used inside
  expressions, `const` initializers and `static_assert`. In a function body
  they become constant values during lowering, so simple boolean branches
  fold away too, but both branches still had to parse and type-check and the
  selected declarations all exist.
- Do not use a runtime platform query to guard an OS-only import or a
  declaration or member that only exists on one OS; use `@cfg` for that.

## Diagnostics

| Code | Meaning |
|---|---|
| `NRQ2015` | Invalid `@cfg` predicate, invalid predicate value/argument, invalid config symbol name in `config(...)`, missing/non-string argument, empty combinator, or wrong `not` arity |
| `NRQ2016` | `@cfg(capability("..."))` names a capability outside the catalog |
| `NRQ2017` | Reference to a declaration or member excluded for the selected target; names the qualified declaration, target triple and excluding predicate |
| `NRQ2018` | More than one active declaration/member arm with the same name/signature after filtering; names both predicates and the target triple |
| `NRQ2001` | An import (including a conditional one) appears after a declaration or `static_assert` |
| `NRQ3015` | Active `static_assert` is not a compile-time boolean (for example it calls `has_capability` with an unknown name) |
| `NRQ3047` | Runtime/platform builtin `has_capability("...")` names an unknown capability |
| `NRQ5002` | Invalid or missing `--cfg-symbol` value (CLI, exit 2) |

## Current Limits

- `@cfg` applies to imports, top-level declarations and the member kinds
  listed above. There are no statement-level or expression-level
  conditionals, and no `cfg_attr`-style conditional annotation.
- Nested type declarations inside struct bodies are not part of the grammar.
- `@repr(C)` remains a top-level declaration annotation; it can be combined
  with `@cfg` on a declaration, but not placed conditionally on individual
  fields.
- Excluded declarations and members are still parsed for syntax, so their
  bodies must be syntactically valid even on the branch that is dropped.
- Configuration symbols are provided per invocation on the command line; there
  is no project manifest or environment-variable configuration source.
- Interface conformance and overload resolution see only the active members;
  a target that excludes all implementations of an interface method receives
  `NRQ2017` on use rather than a generic conformance error.

## Related

- [target-model.md](target-model.md) — target profiles, platform builtins,
  `nirqoba target` report including `cfg-symbols`
- [capability-model.md](capability-model.md) — capability catalog, defaults
  and overrides
- [platform-abstraction.md](platform-abstraction.md) — module overlays and
  alternative implementation selection
- [portable-programming.md](../runtime/portable-programming.md) — practical recipes
- `examples/portable/` — runnable examples for this milestone
