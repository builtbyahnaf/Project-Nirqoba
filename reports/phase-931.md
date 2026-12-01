# Phase 0.931-beta — Generic Functions and Bounds

Release label `0.927-psi` -> `0.931-beta`. The language gains its last missing
abstraction primitive: a function may be written once over type parameters and
is monomorphized for the concrete types each call site names.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | `TypeBound` AST node and the generic surface of `FunctionDecl` | `compiler/include/nirqoba/Frontend/Ast.h` |
| 2 | `where` keyword | `compiler/lib/Frontend/Token.cpp`, `Token.h` |
| 3 | Generic function signatures and `where` clauses | `compiler/lib/Frontend/Parser.cpp` |
| 4 | Generic call type arguments `name<T>(...)` | `compiler/lib/Frontend/Parser.cpp` |
| 5 | Type-variable substitution over the whole type model | `compiler/lib/Sema/GenericInstantiation.cpp` |
| 6 | AST instantiation (every expression and statement kind) | `compiler/lib/Sema/GenericInstantiation.cpp` |
| 7 | Generic function catalog and declaration validation | `compiler/lib/Sema/TypeChecker.cpp` |
| 8 | Call-site bound verification before monomorphization | `compiler/lib/Sema/TypeChecker.cpp` |
| 9 | Instance registry, mangling and recursive instantiation | `compiler/lib/Sema/TypeChecker.cpp` |
| 10 | Re-entrant body checking (state snapshot/restore) | `compiler/lib/Sema/TypeChecker.cpp` |
| 11 | Templates skipped by body checking and lowering | `TypeChecker.cpp`, `TIR/Builder.cpp` |
| 12 | Instances emitted under the template module's symbol | `TIR/Builder.cpp` |

## Syntax

```nirqoba
T function identity<T>(T value) { return value; }

string function describe<T>(T value) where T: Describable {
    return value.label();
}
```

A call names the types it is written for:

```nirqoba
print(identity<int>(21));
print(describe<Celsius>(warm));
```

## How monomorphization works

1. **The template is never checked on its own.** A declaration with type
   parameters has no concrete parameter types, so Sema registers it in
   `generic_functions_` and skips it in pass 1 (no signature), pass 2 (no body
   check) and lowering (no frame, no drop walk).
2. **The call site names the types.** `name<T, U>(...)` is parsed into the
   `type_arguments` the call already carried for ADT construction. A call that
   leaves them out is rejected with the exact spelling to use.
3. **Bounds are checked first.** Each `where T: Trait` is answered from the
   `impl` catalog before anything is built, so `describe<int>(5)` fails with the
   missing `impl` named instead of a body that cannot type-check.
4. **The body is copied with the types replaced.** `instantiate_generic_function`
   walks the whole AST - parameters, return type, local annotations, casts,
   constructed aggregates, closure signatures, switch pattern bindings, nested
   generic arguments - and rewrites every occurrence of a type variable.
5. **The copy is an ordinary function.** It is named by a mangled symbol
   (`identity__int`), its signature is registered, its declaration types are
   resolved against the struct catalog, and it is checked with the same
   `check_function` a hand-written function goes through.
6. **Instances are deduplicated.** Two calls written for the same concrete types
   share one function; a recursive generic call finds the instance it is part of,
   because the signature exists before the body is checked.

## CDMM integration

Because the instance holds no type variables, every memory-management decision
is taken for a concrete type by machinery that already existed:

- **Drop walks.** An aggregate the body builds is the concrete struct, so the
  generated teardown frees that struct's own fields. `generic_function_cdmm_drop`
  proves two owned strings - one field, one local - are gone by checking
  `file.text_live_count()` after the instance returns.
- **Ownership handoff.** An `owned ptr T` / `ptr T` parameter of an instance is
  the same pointer type a hand-written function takes, so the transfer rules and
  the checked deallocator apply unchanged.
- **Managed references.** `managed<T>` becomes `managed<Node>`; the value the
  instance returns is rooted by its caller's frame and traced by the collector
  (`generic_function_managed_reference`, including a `gc.collect()` pass).
- **Frames.** TIR lays out the instance's frame from its concrete parameter
  types, exactly as it does for a declared function.

## Cross-module instances

A template belongs to the module that declares it, so an instance keeps that
module's symbol (`alpha.identity__int`) even when it is emitted beside its caller.
`FunctionDecl::link_symbol` records it and `TirBuilder::lower_module` prefers it
over the emitting module's prefix, which is what makes
`import alpha; alpha.identity<int>(…)` link.

## Deliberate limits

- **No type inference at call sites.** The types are written
  (`identity<int>(x)`). Inferring them from arguments would require checking every
  argument before the signature exists, and a second check of an argument that
  transfers ownership is not something Sema can do idempotently; the diagnostic
  names the exact spelling instead of guessing.
- **One trait per bound.** `where T: A, T: B` is reported as a duplicate bound
  rather than read as a conjunction.
- **Bounds name declared types.** An `impl` is written for a named type, so a
  bound is satisfied by a struct that has one; a `Box<int>` argument has no
  `impl` of its own yet.
- **`async` generic functions** are rejected: the coroutine frame is laid out
  before the call site's type arguments are known.
- **`main` cannot be generic**: nothing calls it with type arguments.
- **A template is checked per instance.** The checker has no rule for a body
  written over type variables, so a declaration whose body is never instantiated
  is never body-checked. Every call site is fully checked, and an instantiation
  that was checked is exactly as verified as a hand-written function.

## Parser disambiguation

`name<T>(args)` is read as a generic call when the matching `>` is followed by
`(`. This shares the lookahead the generic-struct and ADT spellings already used.
A comparison chain of the exact shape `a < b > (c)` is therefore read as a call;
the spelling is not produced by any idiom the language has.

## Verification

- Unit suite: `581/581`.
- Integration suite: see the release record in `docs/VERSION_LOG.md`.
- New fixtures: `generic_function_basic`, `generic_function_bound_dispatch`,
  `generic_function_generic_struct`, `generic_function_recursion`,
  `generic_function_cdmm_drop`, `generic_function_multi_parameter`,
  `generic_function_nested_arguments`, `generic_function_nested_call`,
  `generic_function_bound_pair`, `generic_function_managed_reference`,
  `generic_function_multi_module`; negatives
  `generic_function_missing_type_arguments`, `generic_function_bound_violation`,
  `generic_function_type_argument_arity`, `generic_function_unknown_trait`,
  `generic_function_bound_names_non_parameter`,
  `generic_function_duplicate_bound`, `generic_function_generic_main`.
