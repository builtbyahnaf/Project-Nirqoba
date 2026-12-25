# Conditional Compilation with `@cfg`

**Status:** implemented in `1.134-beta` and validated on Windows x64; Linux
native validation is deferred (`TODO_FOR_LINUX.md`).

`@cfg(...)` selects which imports and top-level declarations belong to the
program being compiled. It is evaluated by the parser against the resolved
target platform, after target resolution and capability overrides and before
imports are loaded or declarations are registered in the AST. Excluded
declarations never reach semantic analysis, type checking or code generation.

## Syntax

```text
@cfg(<predicate>)
```

One `@cfg(...)` holds exactly one predicate, which is either an atom, an
atom taking a string literal, or a combinator over nested predicates:

| Predicate | Evaluates | Argument values |
|---|---|---|
| `os("...")` | Target OS equals the value | `windows`, `linux`, `macos`, `freebsd`, `other`, `unknown` |
| `arch("...")` | Target architecture equals the value | `x86_64`, `aarch64`, `x86`, `arm`, `riscv64`, `other`, `unknown` |
| `abi("...")` | Target ABI equals the value | `msvc`, `gnu`, `musl`, `android`, `macos`, `other`, `unknown` |
| `endian("...")` | Target byte order equals the value | `little`, `big` |
| `capability("...")` | Target's compile-time capability set contains the name | Any catalog name (see [capability-model.md](capability-model.md)) |
| `host_os("...")` | Host OS equals the value | Same values as `os` |
| `host_arch("...")` | Host architecture equals the value | Same values as `arch` |
| `triple("...")` | Full target triple equals the value | Any string (exact match) |
| `all(p1, p2, ...)` | Every nested predicate is true | At least one predicate |
| `any(p1, p2, ...)` | At least one nested predicate is true | At least one predicate |
| `not(p)` | Negates one nested predicate | Exactly one predicate |

Notes:

- Every atom argument must be a string literal. Predicates are separated by
  commas inside combinators; an atom takes exactly one argument.
- `all`, `any` and `not` must be parenthesised even around a single
  predicate: `all(os("windows"))`, `not(capability("terminal"))`.
- Capability names are validated against the capability catalog even though
  `capability("...")` is a boolean test; an unknown name is `NRQ2016`.
- An unknown predicate, invalid string value, non-string argument or malformed
  combinator is `NRQ2015`.
- A malformed `@cfg` never silently enables the declaration: a parse error is
  reported and the declaration is treated as inactive to avoid cascading
  errors.

## Where `@cfg` May Appear

`@cfg(...)` may precede:

- `import` statements (including conditional `import` of a module that exists
  only for some targets),
- `static_assert` declarations,
- functions, `comptime` functions, structs, enums, traits, `impl` blocks,
  type aliases, `extern` declarations and `const` declarations.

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

Multiple `@cfg(...)` annotations on one declaration are combined with logical
AND:

```nirqoba
@cfg(os("linux"))
@cfg(arch("x86_64"))
const int LINUX_X64_TAG = 1;
```

Imports still obey the ordinary ordering rule: every `import` (conditional or
not) must appear before the first declaration or `static_assert`, otherwise
the parser reports `NRQ2001`.

## Semantics

- Excluded `import`: the statement is parsed, but the module is neither added
  to the program's imports nor resolved or loaded. A conditional import of a
  module that does not exist for the current target is therefore harmless.
- Excluded declaration: the declaration is parsed completely (`struct`,
  function body, `impl` body and so on) so syntax errors are still reported,
  but it is not added to the program, not desugared and not visible to name
  resolution or type checking.
- Excluded `static_assert`: the condition is not evaluated at all. A failing
  assertion on an inactive branch cannot fail the build.
- Duplicate names across mutually exclusive arms are fine: only the selected
  arm reaches the AST.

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

## Choosing Between `@cfg` and Runtime Platform Queries

- Use `@cfg` when a declaration must exist on only some targets, when it
  imports or calls OS-specific code, or when the excluded branch must not be
  type-checked.
- Platform builtins (`target_os()`, `has_capability("...")` and the
  `platform` stdlib wrappers) fold to constants and may be used inside
  expressions, `const` initializers and `static_assert`. In a function body
  they become constant values during lowering, so simple boolean branches
  fold away too, but both branches still had to parse and type-check and the
  selected declarations all exist.
- Do not use a runtime platform query to guard an OS-only import or a
  declaration that only exists on one OS; use `@cfg` for that.

## Diagnostics

| Code | Meaning |
|---|---|
| `NRQ2015` | Invalid `@cfg` predicate, invalid predicate value, missing/non-string argument, empty combinator, or wrong `not` arity |
| `NRQ2016` | `@cfg(capability("..."))` names a capability outside the catalog |
| `NRQ2001` | An import (including a conditional one) appears after a declaration or `static_assert` |
| `NRQ3015` | `static_assert` on an active branch is not a compile-time boolean (for example it calls `has_capability` with an unknown name) |
| `NRQ3047` | Runtime/platform builtin `has_capability("...")` names an unknown capability |

## Current Limits

- `@cfg` applies to whole top-level declarations and imports only. There are
  no field-level, statement-level or expression-level conditionals.
- There is no `cfg_attr`-style conditional annotation and no negation syntax
  other than `not(...)`.
- `@cfg` is evaluated from the target platform; it does not read environment
  variables or user-defined configuration symbols.
- Excluded declarations are still parsed for syntax, so their bodies must be
  syntactically valid even on the branch that is dropped.
