# Generic Programming Guide

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** implemented and validated on Windows x64 in `1.047-beta` (V2
Micro-Phase 13), then extended in `1.103-beta` with associated types, interface
composition, default interface methods and associated-type equality bounds.
The `1.103-beta` extension has focused Windows x64 validation (31/31 selected
integration fixtures); native Linux x86_64 validation was not rerun for that
extension. Linux and macOS validation is not claimed beyond what is recorded in
the validation notes below.

This guide covers generic functions, structs, enums, classes, interfaces and
`impl` blocks, generic type aliases, generic methods, associated types,
interface composition, compile-time value parameters, type inference,
deterministic overload resolution, generic compile-time evaluation, cross-module
behavior, ownership, diagnostics, tests and limitations. See
`docs/SYNTAX_GUIDELINES.md` part 12 for the surrounding interface/`impl`/`Drop`
syntax and `docs/language/comptime.md` for compile-time rules.

## Syntax

```nrqba
// Type parameters, in any order, on functions, structs, enums, classes,
// interfaces, impl blocks, methods and type aliases.
struct Box<T> {
    T value;
}

enum Maybe<T> {
    Some(T),
    None
}

// Compile-time value parameters are non-negative integer constants.
T function first<T, const N: int>(T[N] values) {
    return values[0];
}

// Type and value parameters may be interleaved; calls follow declared order.
T function middle<const N: int, T>(T[N] values) {
    return values[N / 2];
}

// Bounds use `where` and may combine interfaces with `+`.
T function reveal<T>(T value) where T: Describable + Sized {
    print(value.label());
    print(value.size());
    return value;
}

// Aggregate bounds follow the generic parameter list, before `{`.
struct Pair<T> where T: Describable {
    T first;
    T second;
}

// Generic type aliases are transparent.
type Single<T> = Box<T>;
type PairOf<T, U> = Box<T>;
```

Generic `impl` blocks may target generic structs or enums, implement a generic
interface template, and add bounds that are stricter than the target's own
bounds:

```nrqba
interface Into<T> {
    T function into(T fallback);
}

impl<T> Into<T> for Box<T> {
    T function into(T fallback) {
        return self.value;
    }
}

interface Describable { string function label(); }
interface Sized { int function size(); }

impl<T> Describable for Box<T> where T: Describable + Sized {
    string function label() {
        return self.value.label();
    }
}
```

A conditional generic `impl` is instantiated only when its concrete type
arguments satisfy its `where` bounds. A `Box<int>` can therefore remain a
valid value while having no `Describable` implementation.

### Generic Methods

Methods (instance and static) may declare their own type parameters in
addition to the type arguments of their class or `impl`. The method's
parameters remain variables for call-site deduction.

```nrqba
class Box<T> {
    public T value;

    public function echo<U>(U value) -> U {
        return value;
    }

    public function first_with<U>(U other, T fallback) -> T {
        return fallback;
    }

    public static function pickup<U>(T stored, U other) -> U {
        return other;
    }
}
```

`async` generic functions and methods are rejected with focused diagnostics.

### Type Aliases

`type Name<T, ...> = TargetType;` declares a transparent generic alias:

- Aliases expand during type resolution and do not create a distinct runtime
  type; an alias-of-an-alias and a concrete instantiation of an alias resolve to
  the same underlying concrete type.
- Module-qualified aliases (`alpha.Pair<int>`) work through imports.
- Alias arity, missing arguments, private alias access and recursive alias
  definitions are diagnosed.
- Value parameters are not accepted on type aliases.

## Associated Types, Composition and Default Methods

An interface may declare associated types, compose superinterfaces, and provide
default method bodies:

```nrqba
interface Named {
    string function name();
}

interface Container {
    type Item;
    int function count();
    Item function at(int index);
}

interface Growable : Container, Named {
    type Tag;
    Tag function tag();
    void function push(Container::Item value);
    Item function first() { return self.at(0); }
}

struct Range {
    public int start;
    public int length;
    public string label;
}

impl Container for Range {
    type Item = int;
    int function count() { return self.length; }
    int function at(int index) { return self.start + index; }
}

impl Named for Range {
    string function name() { return self.label; }
}

impl Growable for Range {
    type Item = int;
    type Tag = string;
    int function count() { return self.length; }
    int function at(int index) { return self.start + index; }
    string function name() { return self.label; }
    string function tag() { return "range"; }
    void function push(int value) { self.start = value; }
    // `first` comes from Growable's default body.
}

T function first_of<C, T>(C c) where C: Container<Item = T> {
    return c.at(0);
}

int function sum_of<C>(C c) where C: Container<Item = int> {
    var int total = 0;
    var int i = 0;
    while (i < c.count()) {
        total = total + c.at(i);
        i = i + 1;
    }
    return total;
}
```

- **Bindings:** every associated type advertised by an interface (including
  inherited ones) must be bound in the implementation (`type Item = int;`).
  Missing, extra, duplicate, cyclic and conflicting bindings are diagnosed at
  the binding or `impl` that caused them. A concrete projection such as
  `Range::Item` resolves from the implementation binding; a generic projection
  `R::Item` resolves from the bound/instantiated type parameter. `Self::Item`
  also works in impl method bodies and local declarations.
- **Generic impls:** bindings substitute type parameters, so
  `impl<T> Container for Box<T> { type Item = T; ... }` gives
  `Box<Box<int>>` the associated type `Box<int>`.
- **Equality constraints:** `where C: Container<Item = T>` requires the
  implementation's binding to equal `T` after substituting the call's type
  arguments. Generic-interface constraints can combine both forms:
  `where P: Producer<T, Out = T>`. Nested and self-referential equalities such
  as `where C: Container<Item = Box<int>>` and `where N: Node<Next = N>` are
  checked deterministically.
- **Projection signatures:** an interface method may use bare associated names,
  `Self::Item`, `Interface::Item` or `Container::Item`; generic functions may
  return or accept projection types such as `R::Item function first_of<R>(R c)`.
  Substitution rewrites projections when a type variable is instantiated, and
  signature comparison resolves them against the impl binding before method
  bodies are checked.
- **Composition:** `interface Growable : Container, Named` flattens inherited
  methods and associated types before its own, accepts transitive and diamond
  superinterfaces, and rejects cycles, unknown superinterfaces and conflicting
  inherited names/types. Vtable order follows the same flattened order, so
  upcasting to a superinterface reuses the vtable prefix and program-global
  method slots. An `impl Growable for T` supplies the flattened contract;
  missing inherited methods are diagnosed unless a default fills them.
- **Defaults:** an interface method with a body is materialized into each impl
  that does not override it, with associated bindings substituted and the
  receiver inserted (`self: ptr Target`). An explicit impl method overrides the
  default. Concrete and generic impl blocks share the same materialization
  path.
- **Bound method resolution:** when several `where` bounds provide a method,
  the unique most-derived interface wins (`Growable` over `Container`). If
  unrelated bounds provide the same method, the call is reported as ambiguous
  listing the sorted bound names. Concrete impl selection likewise prefers a
  subinterface impl over its superinterface impl and keeps unrelated matches
  ambiguous.
- **Dynamic interface erasure:** a dynamic interface value carries only the
  data pointer and vtable, so an associated type has no concrete runtime type.
  Calling a method whose parameter or return type is a projection through a
  dynamic interface value is rejected with an erasure diagnostic; use a generic
  bound (`where T: Container<Item = int>`) or call on the concrete type.
  Non-projection methods, composition upcasts and default methods remain
  callable through dynamic interface values.
- **Dispatch cost:** generic bound calls are resolved and specialized at
  compile time, so associated-type access through a bound adds no runtime
  dispatch. Dynamic interface calls and upcasts use the existing vtable path.

## Inference and Explicit Arguments

When a generic function or method call omits type arguments, each argument is
checked once and unified against the declaration pattern, including nested
generic structs, references, fixed arrays and value-parameter array lengths.
A type parameter that appears only in the result can be deduced from the
expected result type (`let int sum = zero();`). Explicit arguments pin the
instantiation and are still arity/kind validated.

Generic functions with compile-time value parameters must spell every generic
argument at runtime call sites (`first<int, 3>(numbers)`). Type arguments for
templates without value parameters may be inferred (`identity(7)`) unless an
inference conflict or unresolved parameter is reported.

## Deterministic Overload Resolution

Same-named runtime generic function templates form an overload set. Resolution
is deterministic and has no declaration-order tie-break:

1. Templates are filtered by generic arity/kind and argument shape. Generic
   argument order and type/value kinds must match the declaration.
2. Templates that are alpha-equivalent after renaming type parameters are
   duplicates, not overloads, and are rejected (`generic function 'name' is
   already defined`).
3. Generic `comptime` templates do not form overload sets
   (`generic comptime function 'name' cannot be overloaded`), and a generic
   function cannot share its name with an ordinary function in the same scope.
4. `where` bounds are verified per candidate. Among viable candidates, the one
   with the most `where` constraints wins. Two viable candidates with the same
   count are ambiguous (`call to generic function 'name' is ambiguous: N
   overloads match these arguments equally well ...`).
5. If every candidate fails, the diagnostic names the overload set (`no
   overload of generic function 'name' matches these arguments: ...`). A single
   failed candidate keeps its focused bound or type diagnostic.

`public` overloads are exported together. Selective import
`import module.name;` copies every public overload under the bare name and
excludes private overloads; conflicting imported/declared names are diagnosed
instead of silently shadowing.

### Impl Method Selection

When a method call on a value has an expected destination type and more than
one `impl` provides that method name, the impl whose return type matches the
destination is selected before the type's plain method table. Impls are sorted
by interface name, so selection is deterministic. Two impls matching the same
return type produce an ambiguity diagnostic that lists the impls in sorted
order. Applicable conditional generic impl templates are instantiated in sorted
interface-name then source-line order; duplicate concrete impls are diagnosed
once, and later declarations deterministically win during cloning.

## Generic Compile-Time Functions

`comptime` free functions may declare type parameters and non-negative `int`
value parameters interleaved as `<T, const N: int>`. The evaluator interprets
each template for concrete arguments and caches one concrete clone per argument
set (bounded at 1,024 instances per evaluation). Explicit type arguments,
inferred type arguments from arguments/expected results, bounds checks,
module-qualified calls and value-parameter substitution are supported.

Unsupported forms are diagnosed instead of folded: negative or non-constant
value arguments, wrong generic arity, type/value kind mismatches, omitted value
parameters, unsatisfied bounds, unresolved inference, calling a runtime generic
template at compile time and calling a generic comptime template at runtime.
Generic `comptime` methods are not supported, and generic `comptime` templates
cannot be overloaded.

## Ownership, Lifetimes and Monomorphization

Generic declarations are specialized into concrete declarations per argument
set; no runtime type-erasure dispatch or hidden allocation is added for
ordinary generic calls. Interface coercion still uses the existing vtable path
when a value is converted to an interface type.

Specialization substitutes both type and value arguments, including symbolic
array lengths and qualifiers on references/resource types. Ownership and
borrow rules run against concrete parameter types, so moves, borrows, `Drop`,
HMMM/CDMM field walks, `drop.in_place<T>`, `managed<T>` allocations, owned
strings and destructor order behave the same as for hand-written concrete code:

- `impl<T> Drop for Holder<T>` runs before the CDMM field walk, and generic
  locals are dropped in reverse declaration order.
- Generic functions taking or returning owned generic aggregates preserve
  single-owner cleanup; owned text fields are released once.
- Generic structs with managed references allocate and release through the GC
  runtime without special-casing the generic instance.

Monomorphization and recursive instantiation are bounded. Polymorphic
recursion that keeps growing a type argument or exceeds the instantiation
guard produces a diagnostic instead of exhausting the compiler. Identical
argument sets reuse the same cached instance/symbol, avoiding duplicate
specializations.

## Cross-Module Behavior

- Imported generic structs, enums, classes, aliases, interfaces and functions
  resolve through module qualification and same-name modules; module aliasing
  works.
- Private generic functions, structs, enums and aliases are rejected with
  focused visibility diagnostics. Public generic declarations and all public
  overloads are visible to importers.
- Generic enum/struct patterns match both bare and qualified names across
  modules, including nested generic payloads.
- A parameter named like an imported module still allows a module-qualified
  generic call with explicit type arguments (`list.list_grow<T>(list)` inside
  `list_push<T>`); explicit arguments are not reclassified as method arguments
  when the dotted callee resolves to a generic function.

## Diagnostics

Focused errors cover unsatisfied/unknown/duplicate bounds, invalid bound names,
type/value argument arity and kind mismatches, negative/non-constant value
arguments, omitted value arguments, duplicate/shadowed value parameters,
symbolic array length mismatches or unresolved lengths, inference conflicts and
unresolved inference, type-alias arity/cycles/visibility, generic method
ownership/arity/shadowing, `async` generic rejection, polymorphic recursion,
duplicate/non-overloadable generic declarations, no matching overload,
ambiguous overloads, impl ambiguity, private imports and selective-import
conflicts. Associated-type diagnostics additionally cover missing, extra,
duplicate, cyclic and conflicting bindings; duplicate associated declarations;
composition cycles, unknown superinterfaces, conflicting inherited associated
types and incomplete subinterface impls; unknown associated constraints;
unsatisfied equality bounds; ambiguous bound method selection; and attempts to
call projection-typed methods through dynamic interface values. The full list is
exercised by the negative fixtures below.

## Tests and Validation

- **Unit tests:** 10 new Sema/evaluator tests covering qualifier-preserving
  substitution, type aliases, compound/aggregate bounds, generic impl interface
  templates and enum targets, call-site inference, generic methods, value
  parameters/symbolic array lengths, overloads and generic comptime templates.
  Unit suite: `846/846` passed.
- **Positive fixtures (26):** `comptime_generic_function`,
  `comptime_generic_multi_module`, `generic_compound_bounds`,
  `generic_conditional_impl`, `generic_cross_module_ownership`,
  `generic_function_inference`, `generic_function_inference_ownership`,
  `generic_impl_concrete_enum`, `generic_impl_enum_target`,
  `generic_impl_interface_template`, `generic_interface_qualified_shapes`,
  `generic_method_bounds`, `generic_method_level`,
  `generic_method_ownership`, `generic_module_name_shadowing`,
  `generic_nested_cross_module_types`, `generic_overload_multi_module`,
  `generic_overload_selective_import`, `generic_overload_specialization`,
  `generic_overload_value_parameters`, `generic_readonly_operations`,
  `generic_same_name_modules`, `generic_type_alias`,
  `generic_type_alias_modules`, `generic_value_parameters`,
  `generic_value_parameters_multi_module`.
- **Negative fixtures (56):** cover compile-time generic arguments/bounds/
  inference/value parameters/runtime-call boundaries; aggregate duplicate and
  unknown bounds; async generic classes/methods; compound/enum/struct/function/
  method bound violations; cross-module private generic structs/enums; inference
  conflicts, shapes and unresolved parameters; conditional impl bounds;
  interface template argument/arity/duplicate/missing-method/signature checks;
  method duplicate parameters, owner shadowing and polymorphic recursion; overload
  ambiguity, bound failure, comptime rejection, conflicts with functions,
  duplicates, no match, private imports and selective conflicts; symbolic array
  local/value length errors; type alias arity/missing arguments/private/recursive
  errors; value argument kind/negative/non-constant/omitted/arity/duplicate/
  shadow errors.
- **Memory-model fixtures (3):** `generic_drop_order` (reverse generic struct
  drop order), `generic_owned_text_cleanup` (owned text fields dropped once) and
  `generic_managed_allocation` (managed generic array allocation and GC cleanup).
- **Full Windows validation (`1.047-beta`):** integration and memory-model suite
  `1,340` total, `1,338` passed, `0` failed, `2` skipped (pre-existing PGO
  toolchain fixtures). Linux and macOS were not validated for that phase;
  Linux/concurrency work was not modified.
- **Advanced interfaces and associated types (`1.103-beta`):** 27 new fixtures
  (10 positive/interaction and 17 negative), including
  `associated_type_generic_functions`, `associated_type_projection_returns`,
  `associated_type_generic_method_bodies`, `associated_type_recursive_self_bound`,
  `associated_type_cross_module`, `associated_type_vtable_slots_cross_module`,
  `associated_type_stdlib_sequence`,
  `interface_composition_defaults_upcast`,
  `interface_composition_defaults_interaction` and the
  `interface_regression_existing_contracts` compatibility regression.
  Focused Windows x64 validation ran 31 fixtures (the 27 new fixtures plus
  `interface_dynamic_dispatch`, `generic_interface_dispatch`,
  `generic_impl_interface_template` and `generic_function_bound_dispatch`):
  `31/31` passed, `0` failed. Native Linux x86_64 validation was not performed
  for this extension because no native Linux toolchain/WSL environment was
  available; Windows x64 is the validated platform for the extension.

## Benchmark

`benchmarks/generics/` compares a generic-heavy workload (16 record types implementing
`Score`, one `Box<T>`, and four generic function templates including an
overloaded `pick` pair) against a hand-written concrete baseline performing the
same 200,000-iteration runtime loop modulo `1,000,003`.

Recorded `1.047-beta` medians (`benchmarks/generics/results.json`):

| Metric | Generic | Baseline | Notes |
|---|---:|---:|---|
| Compile time | 247.037 ms | 213.338 ms | `+33.699 ms`, `1.1580x` median |
| Executable size | 122,880 bytes | 122,880 bytes | `1.0x` |
| Runtime cycles | 7,789,403 | 7,816,782 | Same deterministic checksum `93822` |

All compile/runtime samples and min/max values are kept in
`benchmarks/generics/results.json`. The workload demonstrates deterministic
monomorphization for this case; no universal compile-time or runtime speedup is
claimed. Runtime medians are within scheduling noise.

## Limitations

- Overload ranking uses the count of `where` constraints, not a partial order
  over bound specificity; equal counts are ambiguous.
- Generic `comptime` functions and ordinary/generic functions do not mix in
  overload sets; duplicate/conflicting names are rejected.
- Impl selection uses expected return type plus sorted interface-name order;
  there is no explicit user disambiguation syntax for two matching impls.
- Compile-time value parameters (`const N: int`) are accepted on generic free
  functions only, not on methods, structs, classes, enums, interfaces or type
  aliases. Runtime value-generic calls must spell every generic argument, and
  runtime value-generic recursion is monomorphized eagerly.
- Generic methods cannot be `async`, cannot declare value parameters and cannot
  shadow their owner's type parameters.
- Type aliases are transparent only; specialization attributes beyond overload
  sets and conditional impls are not available. Associated types, interface
  composition and default methods are supported as described above.
- Dynamic interface values cannot call methods with associated-type projection
  parameters or return types; use a generic bound or the concrete type.
  Non-projection methods, composition upcasts and defaults remain available.
- A subinterface `impl` must supply the flattened contract: inherited methods
  must be implemented unless a default fills them, inherited associated types
  must be re-bound, and a binding must agree with a direct superinterface
  `impl` for the same target.
- Generic `comptime` methods are not supported, and generic `comptime`
  templates cannot be overloaded.
- Windows x64 is the only platform validated for the `1.103-beta` extension;
  existing Linux/macOS validation caveats remain (native Linux x86_64 was not
  rerun for this extension).
