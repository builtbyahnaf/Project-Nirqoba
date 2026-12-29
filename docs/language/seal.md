# Sealed Immutable State

**Status:** implemented for `1.231-beta` and qualified on Windows x64
(`RelWithDebInfo`). Linux and other platforms are not qualified for this
milestone; Debug remains unsupported by design.

`seal` gives a local value permanent immutability after successful
initialization. It is distinct from the other read-only forms:

| Form | Meaning |
|---|---|
| `const T x = value;` | Existing immutable value/binding semantics. |
| `readonly T& view = source;` | Non-owning read-only borrow of a mutable local. |
| `T working = readonly source;` | Tracked mutable working value with lazy copy-on-write. |
| `seal T x = expr;` / `seal x = expr;` | Fully initialized local that becomes permanently immutable. |
| `seal x;` | One-time transition of a fully initialized mutable local `var`. |

`seal` extends the existing ownership, borrowing, move, and destruction rules.
It does not create a second ownership system and adds no per-object metadata,
hidden allocation, lock, or runtime check.

## Syntax

```nrqba
struct Point { int x; int y; }

int function main() {
    seal Point origin = Point { x: 0, y: 0 };
    print(origin.x);

    var Point mutable_point = Point { x: 1, y: 2 };
    mutable_point.x = 7;
    seal mutable_point;
    print(mutable_point.x);

    var int count = 3;
    seal count;
    print(count);
    return 0;
}
```

The explicit type form (`seal T x = expr;`) and inferred form
(`seal x = expr;`) both require a complete initializer. `uninit` is rejected.
The transition form `seal x;` requires an existing mutable local `var` whose
fields and elements are all initialized. Sealing is one-time; a second
`seal x;` is rejected.

## Sealable types

`seal` supports values whose state can be made transitively immutable by the
existing ownership and borrow rules:

- Numeric, unsigned, floating-point, `bool`, `char`, and simple C-style enum
  values.
- Fixed arrays, tuples, and nested combinations of sealable values.
- Plain structs whose fields are recursively sealable, including generic
  struct instantiations with sealable type arguments.
- Local `dynamic_array<T>` values with sealable elements, and structs with
  internal `owned ptr T` storage where the owned storage has a fixed layout
  (for example `list.List<T>` from the standard library).
- Generic functions can seal locals; the rules are checked after generic
  instantiation.

Types that carry external aliases or non-plain ownership are rejected as not
sealable: raw pointers, owned/shared/managed pointers, borrowed references and
reference-bearing fields, closures and C function pointers, tasks, channels,
streams, asynchronous mutexes/semaphores, array views, ADTs with payloads,
and owned/borrowed text (`string`, `owned string`). A `dynamic_array` field
inside a struct is also rejected because its buffer could outlive or alias the
containing value.

## Initialization and transitions

- `seal T x = uninit;` is rejected. A sealed declaration must be fully
  initialized at declaration.
- `seal x;` checks that the binding has no uninitialized or partially
  initialized fields or elements.
- A binding declared outside a loop cannot be sealed from inside the loop.
- Sealing a function parameter is rejected because callers may still hold
  aliases; seal a local copy instead.
- A binding that may be sealed on only one branch is still considered
  possibly sealed after the branch merge; later mutation is rejected.
- A binding cannot be sealed while a live pointer, mutable borrow, immutable
  borrow, readonly reference, tracked working view, or array view aliases it.

## Mutation prevention and boundaries

After sealing, supported mutation is rejected at compile time with diagnostic
`NRQ3071`. Diagnostics name the sealed binding and the mutation path where one
is available (for example `o.inner.a`, `o.arr[...]`, `pair.0`, or a container
argument). Covered operations include:

- Direct assignment, compound assignment, increment/decrement, field and index
  writes, tuple element writes, and writes through nested aggregates.
- Method calls on sealed receivers, including methods reached through dotted
  resolution.
- Moving, copying, or coercing sealed non-copyable values. Plain copyable
  values (scalars, enums, fixed arrays, tuples, and plain structs) may be
  copied to independent mutable values; the copy is not sealed and cannot
  affect the sealed original.
- Container operations: `list_push`/`list_set` and other mutating standard
  library calls taking `&sealed` are rejected; `list_len`/`list_get` and other
  immutable borrow APIs are allowed. Rolling the header with
  `memory.array_append` or mutating elements of a sealed `dynamic_array` is
  rejected. Array views (`memory.array_view` and `memory.array_view_mut`) over
  sealed storage are rejected with `NRQ3071`; read sealed dynamic arrays with
  `.length`, `.capacity`, and indexing instead.
- Pointer and borrow aliases: taking `&sealed` outside a direct immutable
  borrow argument is rejected; mutable borrow parameters, raw-pointer
  parameters, `drop.in_place`, output slots such as `channel.receive`, channel
  send, stream push, task launch arguments, and indirect calls reject sealed
  state. A returned borrow derived from sealed state cannot escape, and writes
  through an immutable borrow expression or returned immutable borrow are
  rejected.
- Closures and callbacks: capturing a sealed binding in a closure is rejected
  with `NRQ3043`; passing sealed state to a callback is rejected.
- Generics and modules: the rules apply after generic instantiation and across
  module boundaries; a module cannot bypass the sealed rules through exported
  borrow-returning functions or mutable parameters.
- FFI and unsafe boundaries: passing `&sealed`, sealed state, or sealed-derived
  borrows to `extern` calls is rejected, including variadic arguments. A call
  that receives `&sealed` as an immutable borrow is allowed only when the
  callee's summary has no write or borrow-escape effect for that parameter.
  Ordinary non-sealed immutable borrows keep their existing legacy behavior
  (for example standard-library code that passes an address derived from a
  non-sealed borrow to a C function); that legacy raw-pointer FFI boundary is
  not a sealed-state guarantee. C code or hand-built raw pointers that never
  receive sealed state through the checked language boundary remain outside
  the sealed guarantee.

## Compiler and IR behavior

- AST records sealed declarations/statements and the parser accepts `seal` as
  a contextual keyword. Comptime functions reject `seal`.
- Sema tracks `sealed` (may be sealed on a live path) and `definitely_sealed`
  (sealed on every path) in the existing symbol table and merges them with
  conditional ownership.
- TIR emits a marker operation (`tir.seal <slot> "<name>"`) after the
  initialization store and at transition points. The marker has no runtime
  code. The TIR verifier tracks sealed storage roots through CFG joins,
  pointers, field/index projections, borrows, calls, and returns, and rejects
  source writes, mutable borrows, escaping aliases, and non-null generated
  writes. Compiler-generated destructor calls and null cleanup stores for a
  sealed slot are allowed only after that slot entered generated destruction
  in the current basic block.
- Lowering to MLIR keeps the marker as a no-op and records the function
  attribute `nirqoba.sealed_slots`. LLVM IR contains no sealed metadata or
  runtime checks; sealed state is enforced before code generation.
- Optimization and whole-program LTO cannot reintroduce source writes because
  sealed enforcement is complete in Sema and independently checked in TIR
  before lowering. Equivalent sealed and non-sealed programs produce
  byte-identical LLVM IR and object code in the focused size comparison.

## Diagnostics and limits

- `NRQ3071` reports sealed-state violations and identifies the binding and
  path when available.
- `NRQ3043` reports closure capture of sealed state.
- `NRQ3015` continues to report legacy immutable-borrow write and borrow-return
  violations.
- Existing `const`, `readonly T&`, and copy-on-write working-value behavior is
  preserved; their regression fixtures continue to pass.

Limits: `seal` is for local bindings, not globals, parameters, or fields in a
mutable object. Array views cannot be created over sealed state. A callee that
accepts an immutable borrow of sealed state is trusted only through its
checked borrow-effect summary; arbitrary external C mutation through raw
addresses that never pass through checked sealed handoff is outside the
guarantee. Only Windows x64 `RelWithDebInfo` was qualified in this milestone.
