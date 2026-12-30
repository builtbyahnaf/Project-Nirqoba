# Compile-Time Import Resolution

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

V2 Micro-Phase 4 adds unqualified name resolution for public exports of
imported modules, and V2 Micro-Phase 21 makes unqualified usage canonical:
redundant `module.symbol` qualification is deprecated with a High-severity
warning (`NRQ4001`). Import resolution is a compiler feature: resolved
references bind directly to the target declaration during semantic analysis.
Generated code does not search modules at runtime and does not use string-based
symbol lookup.

## Basic Behavior

```nrqoba
// mathlib.nrqba
module mathlib;

public const int BASE = 10;

public int function add(int a, int b) {
    return a + b;
}

public struct Point {
    public int x;
    public int y;
}
```

```nrqoba
// main.nrqba
import mathlib;

int function main() {
    let int total = add(BASE, 7);
    let Point p = Point { x: 1, y: 2 };
    print(total + p.x + p.y);
    return 0;
}
```

`import module;` exposes the module's public types, functions, constants,
classes, enums, generic functions/types and other public declarations to
compile-time name resolution in the importing module. Private declarations
still require their own module and are not exposed. Multiple whole-module
imports, nested/transitive dependencies and generic instantiations all resolve
through the same declaration-binding path.

Qualified access (`module.name`, `alias.name`) remains supported and is the
explicit way to resolve an ambiguity or reach a symbol that is not exported.
When the public symbol is already available unqualified, writing the module
prefix triggers the `NRQ4001` deprecation warning described below; the
qualified form still compiles and runs unchanged.

## Name-Resolution Priority

Resolution for an unqualified name is deterministic and uses these levels in
order:

1. Local variables, parameters and local declarations in the current scope.
2. The importing module's own declarations.
3. Explicit selective imports (`import module.item;`).
4. Public exports of modules imported without selection, in stable import order.
5. Existing root/qualified fallback behavior.

A name found at an earlier level shadows names at later levels. Local variables
and parameters keep their existing shadowing rules, so a local `add` continues
to win over an imported `add`.

## Selective Imports

```nrqoba
import left;
import right;
import right.value;

int function main() {
    print(value());      // right.value from the selective import
    print(left.value()); // qualified access chooses left explicitly
    return 0;
}
```

A selective import (`import module.item;`) names one public item explicitly. It
takes priority over whole-module imports. Non-selective imports, including
aliased imports, participate in unqualified resolution when no selective import
matches.

## Aliases

```nrqoba
import android as mobile;

int function main() {
    let view = RecyclerView.create();        // unqualified public export
    let other = mobile.RecyclerView.create(); // alias-qualified access
    return 0;
}
```

Aliases keep their existing per-module scope behavior. An aliased import still
participates in unqualified resolution for public exports; the alias provides an
explicit qualified route. Aliases do not create global declarations.

## Ambiguity Diagnostics

If two or more imported modules export the same unqualified public name and no
higher-priority name exists, the compiler must not choose one arbitrarily. It
emits `NRQ3042` and reports the competing modules in sorted order:

```nrqoba
import android;
import desktop;

int function main() {
    let int view = RecyclerView.create();
    return view;
}
```

Example diagnostic:

```text
error[NRQ3042]: ambiguous class 'RecyclerView' is exported by multiple imported modules ('android', 'desktop'); qualify it as 'android.RecyclerView'
```

The programmer resolves the ambiguity with qualified or aliased access.

## Supported Declaration Kinds

Unqualified resolution covers public:

- functions and methods, including generic functions;
- types, structs, classes, enums, generic structs/types and type aliases;
- constants;
- enum variants and associated/static members through the unqualified type
  name (`Mode.Slow`, `Counter.create`, `Maybe<int>.Some`);
- namespaces/modules imported through qualified paths.

Cross-module struct field types are resolved in their declaring module context,
so imported types and nested cross-module references remain stable. References
are bound during semantic analysis to the canonical module declaration. No
runtime module lookup or dynamic symbol search is added, so an imported function
or type has no extra runtime module-lookup overhead compared with a directly
referenced declaration.

## Canonical Unqualified Usage (Micro-Phase 21)

Unqualified names are the canonical spelling for public imports:

```nrqoba
import mathlib;

int function main() {
    let int total = add(BASE, 7);
    print(add(total, 1));       // canonical unqualified public export
    print(mathlib.add(1, 2));   // deprecated: NRQ4001, use add(1, 2)
    return total;
}
```

Redundant qualification is reported as `NRQ4001` (High) with the source
location of the qualified root, a replacement suggestion and help text:

```text
main.nrqba:7:11: warning[NRQ4001]: module qualification 'mathlib.add' is unnecessary; 'add' is already available unqualified
    print(mathlib.add(1, 2));
          ^~~~~~~~~~~~
  = help: remove the module prefix; qualification is only needed to disambiguate an unqualified name or reach a symbol that is not exported
  = suggestion: add
```

Exact `NRQ4001` rules:

- It requires a written qualified root bound to a module import (including an
  `as` alias) in the current module.
- The unqualified name must resolve to the same public declaration through the
  normal unqualified priority order: current-module declaration, selective
  import, then a unique whole-module export. Selective-only imports are not
  flagged because the symbol is not available through a whole-module import.
- It is not emitted when unqualified lookup would be ambiguous (`NRQ3042`),
  shadowed by a local or current-module declaration, private, intercepted by a
  builtin, or bound to a different module's declaration.
- It covers calls (ordinary and generic), constants, struct literals, enum
  variants, static calls and alias/struct constructors. Type annotations are not
  flagged.
- The warning is non-fatal and does not change program semantics. The
  qualification remains valid and the program compiles and runs identically if
  the warning is ignored or confirmed.

## Multiple Imports and Canonical Migration

```nrqoba
import left;
import right;
import right.value;

int function main() {
    print(value());      // right.value: selective import wins
    print(left.value()); // qualification required to disambiguate (no NRQ4001)
    return 0;
}
```

When two imported modules export the same public name, unqualified use reports
`NRQ3042` and the programmer chooses with qualified or aliased access. That
qualified access is legitimate and does not emit `NRQ4001`. Nested imports are
resolved transitively for module discovery, but an import declaration remains
scoped to the importing module: each module must import the module whose public
export it references. Generic nested cross-module references are resolved in
their declaring module context.

The repository's standard library and examples were migrated to canonical
unqualified usage in Micro-Phase 21 (619 redundant qualifications across
`lib/std`, `lib/win32`, `lib/vulkan` and `examples`), and a compiler check of
those roots reports zero `NRQ4001` warnings. `path.join` remains qualified in
the Altair loader examples because `string.join` is also imported and the bare
`join` would be genuinely ambiguous.

See [warnings.md](../stdlib/warnings.md) for warning levels, filtering flags and the
interactive High-warning confirmation policy.

## Scope and Visibility

- Imports are scoped to the importing source module, not to the whole program.
- `private` declarations stay private; unqualified access does not weaken
  visibility checks. Existing `NRQ3030` diagnostics still apply.
- Existing import diagnostics remain: missing module `NRQ3028`, cyclic import
  `NRQ3029`, private access `NRQ3030`, duplicate module `NRQ3031`, and duplicate
  or conflicting import binding/alias `NRQ3032`.
- Ambiguous unqualified imports emit `NRQ3042`.

## Compiler Architecture

The implementation is in `compiler/lib/Sema/TypeChecker.cpp` and
`compiler/include/nirqoba/Sema/TypeChecker.h`:

- `module_unqualified_imports_` records, for each importing canonical module,
  the canonical modules whose public exports are unqualified candidates. Every
  non-selective import participates, including aliased imports.
- `module_selective_names_` records explicit `import module.item;` names per
  importing module; these names take priority over whole-module exports.
- `find_imported_export` searches the relevant symbol catalog for public
  matches. One match is returned directly; multiple matches are sorted,
  deduplicated and reported as `NRQ3042` without selecting a winner.
- `reported_import_ambiguities_` deduplicates one diagnostic per importing
  module, kind and name.
- `kAmbiguousImport = "NRQ3042"` is defined in
  `compiler/include/nirqoba/Diagnostics/Diagnostic.h`.

No runtime code, runtime searching or external dependency is involved.

## Tests

Positive fixtures:

- `import_unqualified_basic`: public functions, constants, types, structs,
  enums, classes and qualified access.
- `import_unqualified_alias`: alias-qualified and unqualified resolves.
- `import_unqualified_selective_priority`: selective import priority over
  multiple whole-module imports.
- `import_unqualified_ambiguous_qualified_ok`: ambiguity avoided by qualified
  access.
- `import_unqualified_multiple`: multiple whole-module imports resolve in
  deterministic order.
- `import_unqualified_nested`: nested/transitive module dependencies resolve
  unqualified public exports through the declaring module.
- `import_unqualified_generic_nested`: generic functions/types with nested
  cross-module references resolve unqualified.
- `warning_qualification_legitimate`: shadowing, selective priority and
  ambiguity disambiguation keep legitimate qualification warning-free.

Negative fixtures:

- `import_unqualified_ambiguous`: deterministic `NRQ3042` for classes.
- `import_unqualified_ambiguous_function`: deterministic `NRQ3042` for
  functions.
- `import_unqualified_missing_symbol`: unresolved imported symbol still reports
  existing diagnostic behavior.
- `import_unqualified_private`: private exports stay inaccessible.

Compile-time behavior is measured in `benchmarks/archive_compression/` with a
generated 24-module, 72-function project comparing unqualified imports against
qualified alias imports.

## Module Dependency Resolution (Micro-Phase 20)

Module discovery and dependency ordering live in
`compiler/include/nirqoba/Driver/ModuleResolver.h` and
`compiler/lib/Driver/ModuleResolver.cpp`. The resolver does not add new import
syntax; it makes existing module imports deterministic and diagnosable:

- **Canonical identity:** each module file has one canonical path key (resolved
  weakly-canonical path with an absolute lexical fallback, ASCII-lowercased on
  Windows), so `a/../b`, absolute and relative spellings, and a root file passed
  twice resolve to a single module. Root input deduplicates by canonical key.
- **Deterministic load order:** `load_order_` records first-discovery order;
  dependency edges are deduplicated and the remaining unresolved modules are
  visited in deterministic sorted order. Every module is parsed, checked and
  compiled once; symbols are registered once.
- **Transitive imports:** imports pulled in by imported modules are resolved
  recursively before use. Dependency edges carry the importing module, and
  mapping conflicts on a target file that is already loaded are still
  validated.
- **Per-module visibility:** an import declaration is scoped to its importing
  module. A module does not inherit another module's imports; it must import
  the module whose public export it references. Qualified access and public
  visibility rules are unchanged.
- **Cycle diagnostics:** cyclic dependencies retain the
  `cyclic module dependency detected: ...` prefix and report the dependency
  chain (`a -> b -> c -> a`).
- **Missing-module diagnostics:** a missing module reports
  `module '<name>' not found in the project's 'src' tree or its path dependencies (imported by '<importer>'; import chain: <root> -> ... -> <name>)`,
  giving both the importer and the full discovery chain.
- **Failure recovery:** a failed resolution produces diagnostics without
  partially registering duplicate modules, so repeated checks and commands see
  the same deterministic result.

Fixtures covering these rules are listed in
`docs/stdlib/serialization.md` section 6 and `tests/integration/projects/`; the
generated 34-file, 97-edge module-graph check and run are measured in
`benchmarks/phase20_tooling/`.

## Conditional Imports (1.134-beta)

An import may be prefixed with `@cfg(...)` (for example
`@cfg(os("windows")) import win32;` or
`@cfg(capability("terminal")) import terminal;`). The predicate is evaluated
at parse time against the resolved target platform:

- When it is true, the import behaves exactly like an unconditional import.
- When it is false, the statement is parsed for syntax but is not added to the
  program and the module is not resolved or loaded, so a module that exists
  only for another target does not cause a missing-module error.
- Conditional imports still obey the ordinary ordering rule: every `import`
  (conditional or not) must appear before the first declaration or
  `static_assert`, otherwise the parser reports `NRQ2001`.
- `@cfg` can be combined with visibility/annotation ordering rules only on
  declarations; imports take `@cfg(...)` directly.
- The `lib/win32/` module search directory is added only for Windows targets,
  and all declarations in `lib/std/terminal.nrqba` are guarded by
  `@cfg(capability("terminal"))`, so its conditional import yields an empty
  module where the capability is absent.

### Portable platform overlays (`1.138-beta`)

A module can keep one unqualified import name while its file differs by target.
Place overlay files under `lib/platform/<selector>/<module>.nrqba` in the
project root/module search roots:

```text
lib/platform/common/backend.nrqba
lib/platform/windows/backend.nrqba
lib/platform/linux/backend.nrqba
lib/platform/windows-x86_64/backend.nrqba
```

A selector is a `-`-separated, order-free list of target components matched
against OS, arch, ABI and environment (case-insensitive); `common` matches
everything at specificity 0. The highest specificity applicable file wins and
is the only file opened. Platform overlay lookup takes precedence over the
referencing-directory and search-path lookup for that module name; named
project-module mappings take precedence over overlays. Equal top specificity
across distinct files reports `NRQ2019` at the import; if overlay candidates
exist for the module but none applies to the target, the resolver reports
`NRQ2020`. Ordinary missing modules without overlay candidates still report
`NRQ2028`. Visibility, ordinary import diagnostics and dependency-cycle
detection are unchanged.

See [compiler/conditional-compilation.md](compiler/conditional-compilation.md)
for the predicate grammar and diagnostics (`NRQ2015`, `NRQ2016`).
