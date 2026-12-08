# Phase 0.951-beta — Struct Layout Fix and Owned-Field Reallocation

Release label `0.947-beta` -> `0.951-beta`. Field offsets through a pointer
receiver now match the layout the compiler stores, an owned field can be pointed
at a fresh block from a mutable borrow, and `List<T>` grows.

## What was delivered

| # | Item | Where |
|---|------|-------|
| 1 | Pointer-base field addresses use the aggregate's physical field index | `compiler/lib/Lowering/TirToMlir.cpp` |
| 2 | Pointer-base field addresses step through the aggregate type, not the field type | `compiler/lib/Lowering/TirToMlir.cpp` |
| 3 | Shared-pointer field addresses are recorded for pointer receivers too | `compiler/lib/Lowering/TirToMlir.cpp` |
| 4 | A mutable borrowed receiver counts as a live aggregate owner | `compiler/lib/Sema/TypeChecker.cpp` |
| 5 | The joining block is marked moved, so the local stops owning it | `compiler/lib/Sema/TypeChecker.cpp` |
| 6 | Replacing a block with the wrong element type is diagnosed | `compiler/lib/Sema/TypeChecker.cpp` |
| 7 | Store records that it releases the block the field held | `compiler/include/nirqoba/TIR/IR.h`, `TIR/Builder.cpp` |
| 8 | Lowering releases the old block before the store, without destructors | `compiler/lib/Lowering/TirToMlir.cpp` |
| 9 | `list_grow<T>` and a growing `list_push<T>` | `lib/std/collections/list.nrqba` |
| 10 | 6 positive fixtures (layout, growth, impl reallocation) | `tests/integration/positive/layout_mixed_fields`, `layout_nested_fields`, `layout_pointer_chain`, `collections_list_growth`, `realloc_sibling_fields`, `realloc_impl_method` |
| 11 | 1 memory-model fixture (three reallocations) | `tests/memory_model/realloc_owned_field` |
| 12 | 4 negative fixtures | `tests/integration/negative/realloc_immutable_receiver`, `realloc_value_field_needs_move`, `realloc_element_type_mismatch`, `realloc_borrowed_block` |
| 13 | `collections_list` expectation: a full list grows | `tests/integration/positive/collections_list/expect.json` |

## The layout bug

Fields are stored widest-alignment first, so `struct Mixed { bool flag; int count; int wide; }`
is stored as `{ int wide, int count, bool flag }` and declaration index 1
(`count`) is physical index 1 while declaration index 2 (`wide`) is physical 0.
Both field accesses go through `GetElementPtr`, and the value path applied
`aggregate_physical_index` while the pointer path did not - and then scaled the
index by the *field's* size instead of stepping through the aggregate:

```text
pointer base, before:  gep i32, ptr self, i64 <declaration index>
pointer base, after:   gep { i32, i32, i1 }, ptr self, i32 0, i32 <physical index>
```

`self.count` therefore read the `bool` slot. The two paths now take the same
mapping and the same two-index aggregate step.

```nirqoba
struct Mixed {
    bool flag;
    int count;
    int wide;
}

impl Measured for Mixed {
    int function total() {
        return self.count + self.wide;   // 12 for {false, 9, 3}
    }
}
```

## The reallocation

The checker refused `(*buffer).items = block` because a `borrow mut ptr` receiver
owns no allocation, so the "live mutable aggregate owner" test failed. A mutable
borrow of a pointer is now that owner: the caller passed an initialized aggregate
whose field already names a block. The new block joins the field as a move - the
local that held it stops owning it - and Sema marks the destination as holding a
live value.

Lowering turns that mark into a checked release before the store:

```text
%old = load ptr, ptr %field
call nrq_memory_deallocate_checked(ptr %old)
store ptr %new, ptr %field
```

Only the block is freed. The elements were copied into `%new` before the store
ran, so the release runs no destructor and the elements are not double-owned.

## Growth

```nirqoba
bool function list_grow<T>(borrow mut ptr List<T> list) {
    var int bigger = (*list).cap * 2;
    if (bigger < 2) {
        bigger = 2;
    }
    var ptr T block = memory.allocate<T>(sizeof(T) * bigger);
    var int index = 0;
    while (index < (*list).len) {
        block[index] = (*list).items[index];
        index = index + 1;
    }
    (*list).items = block;
    (*list).cap = bigger;
    return true;
}
```

The copy has to precede the store because the store is what frees the old block.
`list_push<T>` calls it when the list is full, so a push into a full list succeeds
instead of returning `false`.

## Verification

| Check | Result |
|-------|--------|
| Build (`build/run_build.bat`) | clean |
| `nirqoba --version` | `0.951-beta (Phase 16)` |
| Unit tests | 581 / 581 |
| Integration tests | 935 / 935 (924 existing + 11 new) |

`layout_mixed_fields` prints `9`, `3`, `12`, `true`, `40`, `42`: direct reads and
method reads agree on every field. `layout_nested_fields` prints `7`, `5`, `35`:
the same rule through nesting. `collections_list_growth` prints `8`, `5`, `0`,
`20`, `40`: capacities 1 -> 2 -> 4 -> 8 with every element carried over.
`realloc_owned_field` prints `16`, `11`, `22` after three reallocations: the
runtime aborts on a double free, so a clean exit means each old block was
released exactly once.

## Known limits in this phase

- Growth copies elements, so it is restricted to element types that own nothing.
  Moving owning elements into the new block is the next phase's work.
- `HashMap<K, V>` and `Set<T>` are unchanged: still fixed capacity, no rehash.
- Owned arrays still cannot hold owning elements, for the same reason as before:
  an `owned_array<T>` carries no length to iterate at teardown.
- Replacing a field of a *value* binding still requires the field to be moved on
  every control-flow path; only a mutable borrowed pointer may grow a field.
