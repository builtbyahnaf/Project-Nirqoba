# Compile-Time Import Resolution

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

V2 Micro-Phase 4 adds unqualified name resolution for public exports of
imported modules. Import resolution is a compiler feature: resolved references
bind directly to the target declaration during semantic analysis. Generated code
does not search modules at runtime and does not use string-based symbol lookup.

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
    print(mathlib.add(1, 2)); // qualified access still works
    return 0;
}
```

`import module;` exposes the module's public types, functions, constants,
classes, enums and other public declarations to compile-time name resolution in
the importing module. Private declarations still require their own module and
are not exposed.

Qualified access (`module.name`, `alias.name`) remains fully supported and is
the explicit way to resolve an ambiguity.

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

- functions and methods;
- types, structs, classes and enums;
- constants;
- namespaces/modules imported through qualified paths.

Cross-module struct field types are resolved in their declaring module context,
so imported types and nested cross-module references remain stable. References
are bound during semantic analysis to the canonical module declaration. No
runtime module lookup or dynamic symbol search is added, so an imported function
or type has no extra runtime module-lookup overhead compared with a directly
referenced declaration.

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
`docs/serialization.md` section 6 and `tests/integration/projects/`; the
generated 34-file, 97-edge module-graph check and run are measured in
`benchmarks/phase20_tooling/`.
