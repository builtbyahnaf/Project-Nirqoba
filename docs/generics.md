# Generic Programming Guide

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** implemented and validated on Windows x64 in `1.047-beta` (V2
Micro-Phase 13). Linux and macOS validation is not claimed for this phase.

This guide covers generic functions, structs, enums, classes, interfaces and
`impl` blocks, generic type aliases, generic methods, compile-time value
parameters, type inference, deterministic overload resolution, generic
compile-time evaluation, cross-module behavior, ownership, diagnostics, tests
and limitations. See `docs/SYNTAX_GUIDELINES.md` part 12 for the surrounding
interface/`impl`/`Drop` syntax and `docs/comptime.md` for compile-time rules.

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
conflicts. The full list is exercised by the negative fixtures below.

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
- **Full Windows validation:** integration and memory-model suite `1,340` total,
  `1,338` passed, `0` failed, `2` skipped (pre-existing PGO toolchain fixtures).
  Linux and macOS were not validated for this phase; Linux/concurrency work was
  not modified.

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
- Type aliases are transparent only; there are no associated types or
  specialization attributes beyond overload sets and conditional impls.
- Generic `comptime` methods are not supported, and generic `comptime`
  templates cannot be overloaded.
- Windows x64 is the only platform validated for this phase; existing Linux
  build-only and macOS-unsupported caveats remain.
