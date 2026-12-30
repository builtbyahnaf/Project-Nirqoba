# Compile-Time Programming and Evaluation

**Status:** implemented and validated on Windows x64 in `1.039-beta` (V2
Micro-Phase 12); generic `comptime` template support was extended and validated
in `1.047-beta` (Micro-Phase 13; see `docs/language/generics.md`). No Linux-specific
validation was performed for these phases; Linux and concurrency work was left
untouched, and macOS remains unsupported.

Nirqoba evaluates a checked, bounded subset of the language during compilation
through `comptime` functions, module-level `const` declarations, `static_assert`
checks and type-introspection builtins. Evaluation is deterministic, has no
access to host time, randomness, I/O, processes, files or the network, and
produces ordinary runtime values that are materialized by TIR lowering. There
is no unrestricted execution of external programs at compile time.

## Syntax Summary

| Construct | Form | Purpose |
|---|---|---|
| Compile-time function | `comptime T function name(params...) { ... }` | Executes during compilation and cannot be called at run time. |
| Generic compile-time function | `comptime T function name<T, const N: int>(T[N] values) { ... }` | Type and compile-time integer parameters; evaluated per concrete argument set. |
| Module-level assertion | `static_assert(cond);` or `static_assert(cond, "message");` | Checked after declarations are registered; emits no runtime code. |
| Statement-level assertion | `static_assert(cond, "message");` | Builtin call checked where it appears; condition must be compile-time constant. |
| Module constant | `const T NAME = expression;` | Folds scalars, static strings and aggregates at compile time. |
| Fixed-array length | `const int LEN = TABLE.length;` | Folds the fixed length of an array constant. |
| Introspection | `sizeof(T)`, `alignof(T)`, `type_name(T)`, `is_*_type(T)` | Produces constant layout, name and predicate results. |

`comptime` is a contextual keyword; no new token kinds were added. The
function form is unchanged apart from the leading `comptime` marker.

### Compile-Time Functions

```nrqba
comptime int function fold(int start, int iterations) {
    var int value = start;
    for (var int i = 0; i < iterations; i += 1) {
        value = (value * 33 + (i % 7) * 11 + 5) % 65521;
    }
    return value;
}

comptime int[4] function squares() {
    var int[4] values = [1, 1, 1, 1];
    for (var int i = 0; i < 4; i += 1) {
        values[i] = (i + 1) * (i + 1);
    }
    return values;
}

const int FIRST = fold(7, 40);
const int[4] TABLE = squares();
static_assert(TABLE[3] == 16, "fourth square");
```

Compile-time functions support blocks, local `let`/`var` declarations,
assignment and compound assignment, expressions, `if`/`else`, `while`, C-style
`for`, `for ... in` over fixed arrays, `break`, `continue` and `return`. They
may call other `comptime` functions, construct enums/ADTs, use the
introspection builtins and evaluate `static_assert`. Arguments and results must
be compile-time-supported value types.

Supported expression forms include integer, float, bool, char and string
literals; names and module constants; array, tuple and struct literals; fixed
array and tuple indexing; member access on structs/tuples/enums; unary and
binary operators; short-circuit logical operators; conditional expressions;
supported scalar casts; enum/ADT constructors; and direct calls to `comptime`
functions. Structural equality (`==`, `!=`) works over compile-time scalars,
strings and aggregates.

### Generic Compile-Time Functions

A `comptime` function may declare type parameters and compile-time value
parameters interleaved in any order. The evaluator interprets the template
directly for the concrete type and integer arguments of each call, caching one
concrete clone per distinct argument set. Type arguments may be written
explicitly or inferred from argument types and the expected result; calls to a
template that declares value parameters must name every generic argument.

```nrqba
comptime T function identity<T>(T value) {
    return value;
}

comptime int function add_n<const N: int>(int x) {
    return x + N;
}

comptime int function countdown<const N: int>() {
    if (N == 0) {
        return 0;
    }
    return countdown<N - 1>() + 1;
}

comptime T function first<T, const N: int>(T[N] values) {
    return values[0];
}

const int A = identity<int>(9);        // explicit type argument
const int B = identity(7);             // inferred from argument type
const int C = add_n<4>(9);             // compile-time value parameter
const int D = countdown<5>();          // recursive evaluation through N
const int E = first<int, 3>([4, 5, 6]); // symbolic array length substituted
```

- Value parameters currently support only `int` and must be non-negative
  compile-time constants; they can be used as fixed-array lengths (`T[N]`,
  `int[N]`) in the template's signature. Each concrete instance substitutes the
  length into its parameter and return types before the body is evaluated.
- `where` bounds on the template's type parameters are verified for the concrete
  type arguments before the body runs, using the declaration's own module for
  trait and impl lookup.
- Module-qualified calls such as `alpha.identity<int>(9)` resolve against the
  imported module's comptime template; the catalog of generic functions is
  checked before the call is considered a variant constructor.
- Unsupported generic comptime forms are refused with focused diagnostics:
  negative or non-constant value arguments, wrong generic argument counts,
  type/value kind mismatches, unsatisfied bounds, unresolved inference and
  calling a runtime generic template at compile time.
- Statement-level limitations still apply inside generic comptime bodies (no
  `goto`, `defer`, `async` or `attempt`). `match` expressions, `match`
  statements, `switch` statements, destructuring declarations and `is` tests
  are supported (see `docs/language/patterns.md`). Methods cannot
  declare compile-time value parameters yet.

### Constants and Lazy Evaluation

Module constants are evaluated lazily on demand, with cycle detection, after
type, struct, enum, ADT and function signatures are registered. A constant may
reference another constant or `comptime` function declared later in the file,
and exported constants/functions from an imported module can participate in
compile-time evaluation in the importer.

```nrqba
const int A_TOTAL = Z_LATER + 1;
const int C_BASE = 4;
const int Z_LATER = C_BASE * 2;
static_assert(A_TOTAL == 9, "forward constant chain");
```

Supported constant value types are integers, floats, booleans, chars, static
`string` values, fixed arrays, tuples, structs, simple enums and ADTs whose
payloads recursively use supported types, within the aggregate element limit.
Enums with discriminants fold to integer values; ADT variants fold to tagged
variant constants. Fixed arrays, tuples, structs and variant payloads retain
their structure for lowering and structural equality.

Strings support concatenation, ordering/equality, indexing and `.length` in
compile-time expressions; chars support ordering; scalar numeric casts run at
compile time. Runtime-owned values such as `string_owned`, pointers, borrowed
views, tasks, channels and resource-owning aggregates are not compile-time
values. In particular, a module-level `const string_owned` is rejected because
a compile-time constant owns no runtime allocation.

### Integer and Cast Folding Semantics

Since `1.097-psi`, compile-time integer folding matches runtime LLVM wrapping
semantics exactly:

- Integer arithmetic (`+`, `-`, `*`), unary negation and `~` wrap to the
  declared type's width and signedness; folding never relies on host signed
  overflow. Literal suffixes (`i8`/`int8` through `u64`/`uint64`/`uint`) select
  the folded constant's type.
- Ordering comparisons use unsigned comparison when either operand is an
  unsigned integer type. Division, remainder and exponentiation use
  unsigned-aware arithmetic; division overflow (`min / -1`) remains a
  compile-time diagnostic.
- Shift counts are validated against the operand type's bit width (not a
  fixed 63), and signed right shift performs an arithmetic shift.
- Float-to-integer casts reject non-finite values and values outside the target
  integer type's range instead of truncating through host UB. In-range values
  are truncated toward zero and normalized to the target width.
- `static_assert` and constant folding agree with runtime results for every
  integer width, so a constant expression can be checked against the equivalent
  runtime expression.

### `static_assert`

`static_assert` accepts a boolean compile-time condition and an optional string
message. A passing assertion emits no runtime work; a failing assertion is
reported at compile time with the supplied message, for example
`static_assert failed: two plus two is not five`. A statement-level assertion
inside a `comptime` function runs when that function is evaluated.

Module-level assertions are collected in source order and evaluated after
declaration registration, so they can use forward references, imported
constants/functions, folded aggregates, introspection results and `comptime`
calls. Statement-level assertions are builtin calls handled by Sema and the
evaluator; they cannot read ordinary runtime locals because those values do not
exist at compile time.

### Type Introspection

The builtins available in constant expressions, assertions and `comptime`
function bodies are:

| Builtin | Result | Meaning |
|---|---|---|
| `sizeof(T)` | `int` | Byte size of a type with fixed layout. |
| `alignof(T)` | `int` | Alignment of a type with fixed layout. |
| `type_name(T)` | `string` | Canonical source-level type name. |
| `is_integer_type(T)` | `bool` | True for integer types. |
| `is_unsigned_type(T)` | `bool` | True for unsigned integer types. |
| `is_float_type(T)` | `bool` | True for floating-point types. |
| `is_bool_type(T)` | `bool` | True for `bool`. |
| `is_pointer_type(T)` | `bool` | True for pointer types. |
| `is_array_type(T)` | `bool` | True for fixed-array types. |
| `is_struct_type(T)` | `bool` | True for named struct types. |
| `is_enum_type(T)` | `bool` | True for enum and ADT types. |

Type arguments are resolved before evaluation. An unknown or undeclared type
name is rejected recursively (for example `'sizeof' was given a type it cannot
resolve`), including inside type constructors such as `int[N]`. `sizeof` and
`alignof` require a type with a fixed layout and reject unmeasurable types such
as `void` or `array_view<T>` with a focused diagnostic. Predicate builtins
inspect the resolved type without executing anything.

### Platform Introspection (1.134-beta)

The compiler also folds platform builtins that query the resolved target:
`target_os()`, `target_arch()`, `target_abi()`, `target_triple()`,
`target_vendor()`, `target_environment()`, `target_endian()`,
`target_pointer_bits()`, `target_is_host()`, `target_is_cross()`, `host_os()`,
`host_arch()`, `host_triple()`, and `has_capability("name")` (a string literal
naming a catalog capability). They work in `const` initializers,
`static_assert`, `comptime` function bodies and ordinary runtime expressions,
where they fold to constants during lowering. `import platform;` wraps the
common queries as `comptime` functions (`current_os()`, `is_windows()`,
`supports_terminal()`, `pointer_bits()`, ...); like other comptime functions
they cannot be called at run time (`NRQ3015`). An unknown capability in
`has_capability` is `NRQ3047` (or `NRQ3015` inside `static_assert`, which is
not a compile-time boolean). For conditional declarations and imports, use
`@cfg(...)` rather than runtime branches. See
[compiler/target-model.md](compiler/target-model.md),
[compiler/capability-model.md](compiler/capability-model.md),
[platform.md](../runtime/platform.md) and
[compiler/conditional-compilation.md](compiler/conditional-compilation.md).

## Compile-Time vs Runtime Separation

The boundary is enforced in both directions:

- A `comptime` function cannot be called from runtime code; the compiler
  reports `comptime function '<name>' cannot be called at run time`.
- A `comptime` function cannot call an ordinary runtime function; the compiler
  reports either `runtime function '<name>' cannot be called at compile time`
  or `comptime function may only call comptime functions and compile-time
  builtins`.
- A module-level `const` must be initialized from a compile-time expression;
  runtime values, calls to runtime functions and non-constant initializers are
  rejected.
- `comptime` functions are not lowered to runtime functions or call targets.
  Folded constants are lowered at their use sites: scalar constants become
  constant operands, folded strings become static string constants, fixed
  arrays materialize through `ArrayAlloca` plus element stores, tuples/structs
  through aggregate construction, and ADT variants through tag/payload
  construction.
- `static_assert` and introspection calls produce no runtime calls; folded
  results appear as literals where used.

### Ownership and Memory Model

Compile-time values are immutable-by-value constants with no runtime ownership
obligations. Materializing a folded aggregate or folded string at runtime does
not allocate an owned resource, change text liveness accounting, or introduce
cleanup registrations. A runtime-owned string built alongside folded constants
keeps its ordinary lifetime and is dropped normally.

HMMM/CDMM ownership, borrowing, `Drop` walks, arena/pool/manual/GC behavior and
runtime ownership checking are unchanged by this phase. The memory-model suite
covers a folded struct/array constant and static folded string coexisting with
runtime-owned text (`comptime_folded_payload_and_owned_text`) and rejects an
owned string as a compile-time constant (`comptime_const_string_owned`).

## Limits, Determinism, and Failure Handling

Evaluation is a deterministic interpreter over the checked AST. It has no
host I/O, clock, random source, environment access, process spawning, file
access or network access, and it uses no runtime mutation of source-program
state. Repeating the same evaluation produces identical folded values,
including aggregate element order and string contents.

Resource limits stop runaway programs instead of hanging the compiler:

| Limit | Value | Diagnostic form |
|---|---:|---|
| Expressions/nodes | 100,000 | `compile-time evaluation exceeded the expression limit (100000)` |
| Evaluation steps | 200,000 | `compile-time evaluation exceeded the step limit (200000)` |
| Call depth | 64 | `compile-time recursion depth limit (64) exceeded` |
| Aggregate elements | 1,024 | type/aggregate cannot be constructed at compile time or exceeds the element limit |

Indexing is bounds-checked at compile time, division/modulo by zero is
reported as `division by zero in compile-time expression`, missing returns are
rejected, constant cycles are reported with the involved constant name, and
unsupported expressions/casts report focused diagnostics instead of silently
skipping evaluation. An infinite loop normally reaches the expression limit
before the step limit because every loop condition/body expression charges the
node budget.

## Compiler Architecture

`compiler/lib/Sema/Comptime.cpp` contains the evaluator, lazy constant
evaluation, static-assert evaluation and introspection helpers.
`TypeChecker::PendingConstInfo` tracks pending/current/evaluated/failed
constants and detects cycles. Module constants and assertions are registered
after type declarations and function signatures so forward and cross-module
references resolve consistently. Evaluator value storage holds folded
constants (including `Array`, `Tuple`, `Struct`, and `EnumVariant` kinds with
elements, type name, variant name and tag) plus resolved `Type` information.

Compile-time call frames are stored in a `std::deque` so pointers into a
caller's local constant (used while assigning an aggregate element) remain
valid when the right-hand side enters a nested `comptime` call. Module-level
assertions are recorded in `Program::static_asserts()`, and
`FunctionDecl::is_comptime_` is preserved when generic declarations are cloned.
Generic comptime templates are evaluated by `eval_generic_comptime_call`, which
validates explicit arguments or deduces type arguments, checks bounds, clones
the template through `instantiate_generic_function` with the concrete type and
value substitution, and caches concrete clones per template and argument set
during one evaluation (bounded at 1,024 instances). TIR lowering materializes
folded constants only at use sites in `compiler/lib/TIR/Builder.cpp`.

Generic `comptime` templates do not form overload sets: each generic `comptime`
name resolves to one template, and a second declaration with the same name is
rejected (`generic comptime function 'name' cannot be overloaded`). Runtime
generic templates do support overload resolution; those rules are documented in
`docs/SYNTAX_GUIDELINES.md` section 12.4.

## Fixtures, Tests and Benchmark

Positive integration fixtures:

- `comptime_functions_control_flow`
- `comptime_const_aggregates`
- `comptime_const_transformations`
- `comptime_constants_forward_refs`
- `comptime_strings_and_casts`
- `comptime_static_asserts`
- `comptime_type_introspection`
- `comptime_determinism`
- `comptime_cross_module`
- `comptime_generic_function`
- `comptime_generic_multi_module`
- `comptime_integer_semantics` (`1.097-psi`: wrapping arithmetic, unsigned
  comparisons, suffix-typed literals and width-correct shifts)

Negative fixtures added in `1.097-psi` cover shift counts at or beyond the
operand width (`comptime_shift_width`) and out-of-range float-to-integer casts
(`comptime_float_cast_out_of_range`).

Negative fixtures cover runtime/comptime call boundary violations, runtime
functions (including runtime generic templates) called from compile-time code,
invalid generic comptime arguments (negative values, arity, kind, omitted value
parameters, inference conflicts and unresolved inference, unsatisfied bounds),
unsupported expressions, direct and mutual constant cycles, non-constant
initializers, division by zero, out-of-range indexing, invalid casts, missing
returns, recursion/loop limits, oversized element types, unknown/undeclared
types in `sizeof`/`type_name`, unmeasurable `sizeof` types, and failing or
malformed module/statement `static_assert`s.

Unit coverage adds 18 evaluator/Sema tests in `tests/unit/comptime_test.cpp`
and 4 TIR lowering tests in `tests/unit/comptime_tir_test.cpp`, including
nested-call caller-frame stability, deterministic repeated evaluation, limit
handling, introspection resolution, folded aggregate materialization, disabled
lowering of `comptime` functions, folded string constants, and generic comptime
evaluation with explicit, inferred, value-parameter, recursive and symbolic
array calls.

The benchmark in `benchmarks/comptime/` measures a workload whose `comptime`
functions generate, insertion-sort, reverse and summarize two 64-entry tables
with module assertions and introspection, compared against an ordinary
hard-coded baseline with the same runtime loop. Recorded `1.039-beta` results
in `benchmarks/comptime/results.json` and `README.md`: median compile time
222.420 ms for the comptime-heavy program vs 205.746 ms for the baseline
(+16.674 ms, `1.0810x`), 32,917,795 median lookup cycles over 500,000
iterations (`65.8356` cycles/iteration), and deterministic checksum `668786`
matching the baseline. No universal speedup or fixed compile overhead is
claimed.

## Limitations

- `comptime` functions cannot use `goto`, `defer`, `async`, `attempt`,
  method/indirect calls, or resource-managing constructs. `match` expressions
  and statements, `switch` statements, destructuring declarations and `is`
  tests work over compile-time-supported value types; owned text, pointers,
  views and resource-owning aggregates cannot cross the compile-time boundary.
- Generic `comptime` functions support type parameters and non-negative `int`
  compile-time value parameters on free functions. Compile-time value
  parameters are not supported on methods, structs, classes, enums or type
  aliases; value-generic calls must spell every generic argument; generic
  comptime methods are not supported yet; and generic `comptime` templates
  cannot be overloaded (only runtime generic functions form overload sets).
- String concatenation in Sema yields `string_owned`, so a `comptime` function
  cannot assign or return a concatenated string as static `string`; module
  constants can still fold static string expressions.
- A statement-level `static_assert` inside a runtime function cannot inspect
  runtime locals; the condition and message must be compile-time constants.
- Compile-time structural equality over aggregates works, but runtime aggregate
  equality is rejected by MLIR lowering; compare folded results through scalar
  fields or compile-time assertions instead.
- Only compile-time-supported scalar/static-string/aggregate value types may
  cross the compile-time boundary; `string_owned`, pointers, views, tasks,
  channels and resource-owning aggregates are excluded.
- Fixed-array fields do not expose a runtime `.length` member; fold the length
  into a module constant or use a known bound. Runtime `.length` on a folded
  string constant is not folded into a literal in TIR; assign it to a
  module-level `const int` when a constant length is needed.
- Infinite loops normally stop at the expression limit (100,000) before the
  step limit; both limits are enforced per evaluation.
- Windows x64 is the only platform validated for this phase; no Linux or macOS
  validation is claimed.
