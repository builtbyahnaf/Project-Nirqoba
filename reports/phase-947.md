# Phase 0.947-beta — Generic `impl` Core and Element Teardown

Release label `0.943-beta` -> `0.947-beta`. Generic `impl` blocks become real
templates that instantiate one clone per concrete target without crashing the
compiler, and `drop.in_place<T>(&value)` lands as the primitive a generic
teardown is written against. The standard library collections are deliberately
untouched in this phase.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | `ImplDecl` carries the block's type parameters and target arguments | `compiler/include/nirqoba/Frontend/Ast.h` |
| 2 | Lookahead accepts `impl<T> ...` as a declaration | `compiler/lib/Frontend/Parser.cpp` |
| 3 | `parse_impl` reads `<T, U>`, the target and its `<...>` arguments | `compiler/lib/Frontend/Parser.cpp` |
| 4 | A generic block is kept as a template instead of flattened into functions | `compiler/lib/Frontend/Parser.cpp` |
| 5 | `GenericImplInfo` catalogs templates by interface and target | `compiler/include/nirqoba/Sema/TypeChecker.h` |
| 6 | Registration checks interface, generic target, arity, arguments, duplicates and `Drop` shape | `compiler/lib/Sema/TypeChecker.cpp` |
| 7 | `check_impls` routes generic blocks to registration | `compiler/lib/Sema/TypeChecker.cpp` |
| 8 | Concrete targets are recorded as they are instantiated | `compiler/lib/Sema/TypeChecker.cpp` |
| 9 | Each target clones every matching method with a concrete `ptr Target` receiver | `compiler/lib/Sema/TypeChecker.cpp` |
| 10 | Clones register their signature, interface catalog entry, class entry and TIR link | `compiler/lib/Sema/TypeChecker.cpp` |
| 11 | Clone bodies are checked after the catalog is complete (crash fix) | `compiler/lib/Sema/TypeChecker.cpp` |
| 12 | Both driver paths (`check`, `check_modules`) run the instantiation queue | `compiler/lib/Sema/TypeChecker.cpp` |
| 13 | `drop.in_place<T>(&value)` parsed at the call site | `compiler/lib/Frontend/Parser.cpp` |
| 14 | `drop.in_place` checks its type argument, arity and address | `compiler/lib/Sema/TypeChecker.cpp` |
| 15 | `drop.in_place` lowers to the element's destructor or a no-op | `compiler/lib/TIR/Builder.cpp` |
| 16 | 3 positive fixtures | `tests/integration/positive/generic_impl_drop`, `generic_impl_method`, `drop_in_place_primitive` |
| 17 | 4 negative fixtures | `tests/integration/negative/generic_impl_parameter_arity`, `generic_impl_non_generic_target`, `drop_in_place_requires_type`, `drop_in_place_element_mismatch` |

## Syntax

```nirqoba
struct Registry<T> {
    owned ptr T items;
    int len;
}

impl<T> Drop for Registry<T> {
    void function drop() {
        var int index = 0;
        while (index < self.len) {
            drop.in_place<T>(&self.items[index]);
            index = index + 1;
        }
    }
}
```

A generic block that provides an ordinary interface method is written the same
way, and a call written after the instantiation resolves against that target's
clone:

```nirqoba
interface Sized {
    int function size();
}

struct Box<T> {
    T value;
    int count;
}

impl<T> Sized for Box<T> {
    int function size() {
        return self.count;
    }
}
```

## The crash, and why the fix is a deferral

`impl<T> Drop for Registry<T>` used to make the compiler exit with 139. The
instantiation was performed from inside `instantiate_generic_struct`, so the
cloned destructor's body was checked while the struct being built was still
being built: its receiver `ptr Registry<int>` named a type that was not in the
catalog yet, and the checker walked into a layout that did not exist.

The phase splits the work in two:

1. **Cloning happens when the target is instantiated.** The clone's declaration
   is resolved, its signature is registered, its interface and class catalog
   entries are added (this is what makes `value.method()` resolve for a call
   written after the instantiation) and its `Drop` link is recorded for TIR.
   None of that reads layout.
2. **Body checking happens after the catalog is complete.** Clones are queued in
   `pending_generic_impl_methods_` and checked at the end of the pass, in both
   `check(Program&)` and `check_modules`, in a loop that drains the queue so a
   clone that names another generic target queues that target's clones too.

`instantiated_generic_impl_targets_` holds one instance per concrete target, so
`Registry<int>` gets one destructor however many times the program writes it.

## Element teardown

`drop.in_place<T>(&value)` destroys a value in storage the caller owns; the
storage itself is released by whoever allocated it. The checker requires the
element type, exactly one argument, and an address of that element type:

```nirqoba
var ptr Cell heap = memory.allocate<Cell>(sizeof(Cell));
(*heap).id = 7;
drop.in_place<Cell>(heap);   // runs Cell's destructor
drop.in_place<int>(&number); // no-op: int has no destructor
```

TIR lowers the call to `destructor_symbol_for(element)` when the element type has
a destructor and emits nothing otherwise. The scan of a generic `Drop` body is
therefore the same code for `Registry<int>` and `Registry<Cell>`; only the
element's destructor differs.

## Verification

| Check | Result |
|-------|--------|
| Build (`build/run_build.bat`) | clean |
| `nirqoba --version` | `0.947-beta (Phase 16)` |
| Unit tests | 581 / 581 |
| Integration tests | 924 / 924 (917 existing + 7 new) |

`generic_impl_drop` prints `numbers`, `registry`, `2`, `cells`, `registry`, `0`:
two targets, two clones, each running against its own layout.
`generic_impl_method` prints `5` then `4`: two targets, two clones, each reading
its own `count`. `drop_in_place_primitive` prints `cell`, `7`, `after`: the
element destructor ran, and the `int` call emitted nothing.

## Known limits in this phase

- Standard library collections are unchanged: `List<T>` and `HashMap<K, V>` keep
  their capacity, and neither grows nor tears down elements yet.
- Owned arrays still cannot hold owning elements. `owned_array<T>` carries no
  length, so a teardown has nothing to iterate; the restriction stays until a
  length or an explicit release-with-length exists.
- Dynamic reallocation of an owned field (`(*list).items = bigger`) is still
  rejected by the checker; that is the next phase's work.
- A pre-existing lowering bug: a `bool` field that precedes an `int` is read at
  the wrong offset inside an impl method. A non-generic `impl` reproduces it
  (`struct B { bool flag; int count; }`, `self.count` reads `flag`), so it is
  not caused by generic instantiation and is not fixed here.
