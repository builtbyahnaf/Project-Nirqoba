# Pattern Matching and Destructuring

**Status:** implemented and validated on Windows x64 in `1.051-beta` (V2
Micro-Phase 14, extending V2 Micro-Phase 11). No Linux-specific validation was
performed for this phase; Linux and concurrency work was left untouched, and
macOS remains unsupported.

Nirqoba uses one recursive pattern syntax across `switch`, `match`
expressions, `match` statements, `is` tests, and `let`/`var` destructuring.
Patterns are type-checked, inferred from the subject, and lowered directly
into TIR branch tests and projections with no pattern runtime library.

## Pattern Forms

| Form | Example | Meaning |
|---|---|---|
| Wildcard | `_` | Matches any value and binds nothing. |
| Binding | `n`, `int n` | Binds the whole matched value; the optional type must agree with the subject. |
| At-binding | `whole @ Pattern` | Binds the value and also matches the nested pattern. |
| Integer / char literal | `42`, `-1`, `'a'` | Matches an exact value. Constant and enum labels may also be used as literal patterns. |
| Float / string / bool literal | `2.5`, `"ready"`, `true` | Matches an exact value. |
| Inclusive range | `0..=9`, `'a'..='z'` | Matches an integer or char constant between both bounds. |
| Exclusive range | `0..10` | Matches the lower bound up to, but not including, the upper bound. |
| OR | `0..=3 \| 8..=10` | Matches any alternative; every alternative must bind the same names with the same types. |
| Variant | `Option.Some(v)`, `Some(v)`, `Color.Red` | Tests an ADT or enum variant and destructures its payload recursively. A generic enum may be written `Option<int>.Some(v)`; the type is inferred when omitted. |
| Generic struct | `Box<int> { value }`, `Duo<int, int> { first, second }` | Matches a concrete instantiation of a generic struct by name and fields. |
| Struct | `Point { x, y }`, `Point { x: 0, y, .. }` | Matches fields by name; shorthand binds `x`, and `..` ignores the remaining fields. |
| Tuple | `(a, (b, c))` | Destructures a tuple by position. `(p)` groups a pattern; it is not a one-element tuple pattern. |
| Fixed array | `[a, b, c]`, `[first, .., last]` | Destructures a fixed-length array. One `..` may appear anywhere and absorbs the remaining elements. |

Whitespace and trailing commas follow the surrounding `match`/`switch` syntax.
Patterns nest freely: a variant payload may be a struct, tuple, array, range,
OR, literal, or another variant pattern.

A qualified pattern such as `shapes.Point { x, y }` or
`shapes.Maybe<int>.Just(v)` names a public struct or enum declared in another
module. Private struct fields stay inaccessible outside their declaring module,
including in destructuring and match patterns.

### Array rest positioning

An array pattern must describe the exact fixed length of the subject. The
single `..` rest pattern absorbs every position not named by the other
elements. Elements before `..` map from the left, and elements after `..` map
from the right, so on an `int[4]` value:

```nrqba
let [first, .., last] = values; // first = values[0], last = values[3]
let [head, second, ..] = values; // head = values[0], second = values[1]
```

See `tests/integration/positive/patterns_nested_destructuring/` and
`patterns_match_struct_tuple_array/` for executable examples.

## Statements and Expressions

### `switch`

```nrqba
enum Shape {
    Circle(int),
    Rect(int, int),
    Point
}

int function area_bucket(Shape shape) {
    switch (shape) {
        case Shape.Circle(r) if r > 10: { return 3; }
        case Shape.Circle(r):           { return 2; }
        case Shape.Rect(w, h) if w == h: { return 1; }
        case Shape.Rect(w, h):          { return 0; }
        case Shape.Point:               { return 0; }
    }
    return -1;
}
```

`switch` remains a statement with no fallthrough. `case` takes any pattern and
an optional `if` guard; a `default` arm is also supported. Cases are tested in
source order. A guarded arm that matches but whose guard fails continues with
the following arms.

### `match` expression

```nrqba
enum Option<T> {
    Some(T),
    None
}

int function classify(Option<int> value) {
    return match value {
        Option.Some(Option.Some(int v)) => v + 1,
        Option.Some(Option.None) => 1,
        Option.None => 0
    };
}
```

`match` is an expression. Arms are tested in source order, separated by commas
(an optional trailing comma is accepted), and all arm bodies must have the same
type. Guards run after the pattern's bindings are available; a failed guard
falls through to later arms. Unlike `switch`, `match` must be exhaustive by
pattern coverage, so a final `_`, binding, or complete variant set is required
for closed types. A `match` expression whose arms have type `void` is lowered
without a result slot.

### `match` statement

```nrqba
int function score(Shape shape) {
    var int result = 0;
    match shape {
        Shape.Circle(r) if r > 10 => { result = 3; }
        Shape.Circle(r) => { result = 2; }
        Shape.Rect(w, h) => { result = w + h; }
        Shape.Point => { result = 0; }
    }
    return result;
}
```

A `match` statement has no result value. Syntax is `match subject { pattern
[if guard] => { ... } ... }`. Every arm body must be a block in `{ ... }`;
mixing block arms and expression arms is a parse error (`'match' statement
arms must all use '{ ... }' block bodies`). Block arms are scoped like ordinary
blocks: bindings declared in an arm are visible only in that arm, and owned
bindings and temporaries are cleaned up on every exit path, including `return`,
`break`, and `continue`. There is no fallthrough. `match` statements use the
same exhaustiveness and unreachable-arm analysis as `match` expressions. A
`match` expression used as a statement is still accepted through the ordinary
expression-statement form.

### Type tests with `is`

```nrqba
if (nested is Option.Some(Option.Some(int v))) {
    // `v` is available here as a borrowed binding
    print(v);
}
```

`is` supports ADT subjects with a top-level variant, literal, or binding
pattern; variant payloads may nest full patterns. Numeric and other non-ADT
subjects are rejected with a clear diagnostic because `is` tests an enum
variant. Null comparisons such as `is NULL` remain ordinary comparison
expressions. Bindings introduced by `is` are borrowed for the guarded block:
the subject stays owned by its original binding, is not moved, and is not
dropped by the test or its bindings.

### Reference-aware patterns

A readonly reference (`readonly T&`) can be matched directly as the subject of
`match`, `match` statements, `switch`, `is`, and destructuring. The reference
is loaded once, then fields, elements, and variant payloads are read from the
referent without taking ownership:

```nrqba
struct Point { int x; int y; }

int function sum(readonly Point& view) {
    return match view {
        Point { x, y } => x + y
    };
}

int function main() {
    var Point p = Point { x: 3, y: 4 };
    readonly Point& view = p;
    print(sum(&p));
    p.x = 10;
    print(match view { Point { x, y } => x + y }); // sees the mutation
    return 0;
}
```

The referent is never consumed, released, or dropped by the pattern. Pattern
bindings copy or project the borrowed value and keep trivial/non-owing
ownership, so matching a reference does not register payload cleanups or move
the source. Later mutation of the source is visible through the reference.
Readonly references can name scalars, enums, fixed arrays, tuples, structs, and
ADTs whose payloads are trackable plain values; references to resource-owning
payloads such as `string_owned` remain rejected.

### Destructuring declarations

```nrqba
let Point { x, y } = point;
let (a, (b, c)) = nested_tuple;
let int[3] values = [1, 2, 3];
let [head, .., tail] = values;
```

Destructuring initializes each bound name in the enclosing scope. It requires
an irrefutable pattern because there is no fallback branch; use `match` or
`if ... is` when a value may fail to match. Struct shorthand fields and
explicit `field: pattern` forms both work. Missing struct fields require `..`.
A readonly reference can be destructured directly; the bindings remain
non-owning and do not consume the referent.

## Exhaustiveness, Ordering, and Diagnostics

`switch` and `match` on `bool`, ADTs, and enums are checked for coverage.
Guard arms do not count as coverage because the guard may fail. The compiler
also checks ordering and consistency:

- A missing variant reports the concrete enum type and variant, for example
  `'switch' on enum 'Option<int>' does not cover None; name every variant or add a 'default' arm`.
- `bool` switches and matches must cover both `true` and `false` or have a
  wildcard/`default`.
- Duplicate `case` labels in a switch and duplicate arm patterns in a match
  are rejected.
- A later arm already covered by earlier unguarded arms (including a prior
  wildcard) is rejected as unreachable.
- Ordered scalar coverage uses interval analysis for integer and char
  patterns. A literal or range fully covered by earlier literals/ranges is
  reported as unreachable, including `0..=10` followed by `5`, `0..=10`
  followed by `5..=7`, and `'a'..='z'` followed by `'m'`.
- A `match` on an open integer or char domain needs a final `_`, binding, or
  covering range set; otherwise it reports `'match' on 'int' needs a '_' arm`.
- Duplicate binding names in one pattern are rejected.
- OR alternatives must bind the same names with the same types.
- Empty ranges, mixed-type bounds, and non-integer/non-char range bounds are
  rejected. A non-integer/non-char bound reports `a range bound must be an
  integer or char constant`.
- Guards must have type `bool`; for example an `int` guard reports
  `a 'match' arm guard must be 'bool', not 'int'`.
- A struct pattern from another module that names a private field reports
  `cannot access private field 'hidden' of struct 'vault.Box' from outside module 'vault'`.
- `..` is only accepted inside array and struct patterns, and an array pattern
  may contain at most one `..`.
- Struct patterns reject unknown or duplicate fields and report missing fields
  with the suggestion to add them or `..`.
- Destructuring rejects refutable patterns, resource-bearing aggregates, owned
  element types, and borrowed array views. An `@` pattern cannot bind a whole
  resource-owning value; bind its fields instead.

## Ownership and Lifetimes

Pattern matching participates in the existing HMMM/CDMM ownership model:

- When a `match` or `switch` consumes a resource-bearing ADT subject, the
  selected arm's bindings receive ownership of the payload and register the
  normal deterministic cleanups, including user `Drop` and nested
  destructors. Bindings are scoped to the arm and are destroyed when the arm's
  block exits. A `match` statement arm is a normal block scope, so cleanups run
  on normal completion and on `return`/`break`/`continue`.
- Guarded arms first test with borrowed materialization. Ownership and cleanup
  registration are committed only after the pattern and guard both match, so a
  failed guard does not move or destroy the payload.
- Payloads not bound by the selected arm (for example a wildcard arm on an
  owning ADT) are released through the same cleanup path when the arm is
  selected.
- `is` tests never move or drop the subject; their nested bindings are
  borrowed.
- Readonly reference subjects are loaded through the reference and tested
  without consuming the source. Their pattern bindings are non-owning and
  register no cleanup; matching a reference to an array, struct or ADT leaves
  the source usable and later mutations visible.
- `let`/`var` destructuring is non-consuming: it projects and copies plain
  field/element values and does not transfer ownership. Resource-bearing
  aggregates, owned element types, and borrowed array views are therefore
  rejected for destructuring.
- An `@` binding around a resource-owning match payload is rejected because
  binding both the whole value and its fields would create two owners.

Memory-model fixtures cover these paths:
`tests/memory_model/pattern_owned_payload_drop/` (owned tuple payloads in
loops, switch tuple patterns, wildcard release, guarded fallthrough, borrowed
`is`), `tests/memory_model/match_statement_lifecycle/` (match statement arm
cleanup and `break` out of an arm), and
`tests/memory_model/pattern_reference_lifecycle/` (readonly reference patterns
in a loop with live source mutation).

## Compile-Time Evaluation

`comptime` functions and constant initializers evaluate `match` expressions,
`match` statements, `switch` statements, destructuring declarations, and `is`
tests using the same patterns. Supported pattern forms include literal,
wildcard, binding, guarded, ranged (inclusive/exclusive), OR alternatives,
nested struct, tuple, array, enum, and ADT patterns, generic comptime pattern
types (`Option<T>.Some(T v)`), and alternative patterns. The evaluator works
on folded compile-time values, supports `if ... is` with pattern bindings, and
uses the same boundary limits and diagnostics as other compile-time code.
Runtime resource-owned values cannot cross the compile-time boundary, so
pattern matching there operates on compile-time-supported scalars, static
strings and aggregates.

```nrqba
comptime int function pick(int n) {
    return match n {
        0 => 100,
        1..=9 => 200,
        _ => 300
    };
}

const int VALUE = pick(5); // folded to 200
```

See `tests/integration/positive/patterns_comptime_eval/`.

## Compiler Architecture and Lowering

Patterns are represented by a single recursive `Pattern` AST with
`PatternKind` values `Wildcard`, `Binding`, `Literal`, `Range`, `Variant`,
`Struct`, `Tuple`, `Array`, `Or`, and `Rest`. `MatchStmt` is a statement AST
node with a subject, source-ordered arms, optional guards, and block bodies.
All consumers share that representation: parser, Sema, generic instantiation
cloning, AST printing, async/closure rewrites, the compile-time evaluator, and
TIR lowering.

Type checking resolves a type for every pattern node. It fills literal kinds
and values, variant tags and enum values, range bounds and inclusivity,
struct and variant field indices, and array rest mappings. Generic enum and
generic struct patterns are inferred from the concrete subject type, so an
`Option<Option<int>>` payload resolves recursively without explicit type
arguments on every nested pattern. `check_match_statement` checks each block
arm in its own scope, applies the same exhaustiveness and unreachable checks as
`match` expressions, and rejects fallthrough. Public/private struct field
visibility is enforced while resolving struct patterns. Intervals for ordered
scalar coverage come from `coverage_interval_useful` and its interval table:
earlier literals/ranges split the query range at their boundaries, so later
arms fully covered by prior interval rows are unreachable. Readonly reference
subjects unwrap to the pointee type and mark pattern bindings borrowed and
non-owning.

The compile-time evaluator in `compiler/lib/Sema/Comptime.cpp` has a pattern
matcher over `FoldedConstant` (`match_pattern`, `bind_pattern_value`,
`literal_matches`, `read_range_endpoint`, `eval_is_test`). It handles
`MatchExpr`, `MatchStmt`, `SwitchStmt`, `DestructuringStmt`, `IsExpr`,
guarded arms, OR alternatives, ranges, and nested aggregates. Early constant
folding can run before some Sema-resolved pattern metadata is populated, so
the evaluator falls back to the pattern's literal expression, raw range
endpoints, constant lookups and enum-name lookups. Generic comptime templates
are evaluated per concrete argument set through the existing generic
instantiation path.

TIR lowering uses shared helpers in `compiler/lib/TIR/Builder.cpp`:

- `lower_pattern_test` emits ordered tests and payload projections for
  variants, fields, tuple elements, array elements, literals, and ranges.
  OR alternatives and range checks lower to short-circuit branches rather than
  materializing a logical-and/or chain.
- `load_pattern_subject` loads a readonly reference subject through its
  pointer (zero-offset GEP plus Load) before the same pattern test chain runs.
  Consuming cleanup registration is skipped for reference materializations.
- `lower_match_statement` lowers each arm to its own test block and scoped
  block body, sharing label/break/continue handling with the surrounding
  control-flow lowering. No result slot is allocated.
- `allocate_pattern_binding_slots` and `materialize_pattern_bindings` bind
  values once per arm or destructuring. OR alternatives share one slot set per
  binding name, so `(k @ 1..=3) | (k @ 7..=9)` allocates a single `k` slot.
- `register_pattern_binding_cleanups` and `release_owned_value` handle owned
  payload drops, wildcard release of owning subjects, nested destructors, and
  temporary discard. Reference-subject patterns skip these releases.
- `lower_is_test` uses the same pattern tests and borrowed bindings; legacy
  tag comparisons remain for tag-only tests.

`switch` and `match` precompute the subject tag where applicable and generate a
source-order chain of test blocks and arm bodies. Guarded arms test borrowed
bindings, branch on the guard, and continue to the next arm on failure. This
keeps pattern tests out of the runtime and avoids unnecessary copies or drops
on failed arms.

Unit tests in `tests/unit/sema_test.cpp`, `tests/unit/tir_test.cpp`,
`tests/unit/comptime_test.cpp`, and `tests/unit/comptime_tir_test.cpp` cover
type resolution, diagnostics, interval range unreachable diagnostics, match
statement exhaustiveness, readonly reference patterns, tag tests and
projections, branch-chain lowering, shared OR slots, guarded fallthrough,
`if ... is`, destructuring slot uniqueness, and compile-time matching.

## Fixtures and Benchmarks

Positive integration fixtures include:

- `patterns_nested_destructuring`
- `patterns_switch_ranges_or_literals`
- `patterns_guards_and_order`
- `patterns_nested_variants`
- `patterns_match_struct_tuple_array`
- `patterns_match_statement`
- `patterns_comptime_eval`
- `patterns_generic_types`
- `patterns_reference_aware`
- `patterns_exhaustive_ranges`
- `patterns_cross_module`

Negative fixtures cover non-exhaustive ADT/enum/integer matches, match
statement non-exhaustive and mixed block/expression arms, non-bool guards,
duplicate cases/arms/bindings, unreachable arms and tails, interval-covered
range/literal arms (integer and char), OR binding mismatches, empty/mixed/
non-integer/float ranges, refutable destructuring, resource/array-view/`@`
restrictions, rest misuse, unknown and duplicate struct fields, missing
fields, cross-module private struct fields, and numeric `is` subjects.

The benchmark in `benchmarks/patterns/` measures dense literal `switch`,
range/OR/guard `match`, nested variant matching, struct destructuring,
struct/tuple aggregate matching, and statement-form `match` with block arms
using `time.cycles()`. Its `1.051-beta` baseline and methodology are in
`benchmarks/patterns/README.md` and `results.json`. With 7 runs it records
median cycles per iteration: dense switch `0.3836`, range/OR/guard match
`1.9798`, nested variant `0.3872`, struct destructuring `0.2290`, aggregate
match `0.2326`, and match statement `1.9738`; checksum `226030734375`. Cycle
counts vary with host scheduling and CPU frequency; no universal speedup is
claimed.

## Limitations

- Ranges are restricted to integer and char constant bounds; float, string,
  enum-label, and non-constant range bounds are not supported.
- `is` subjects must be ADTs and its top-level pattern must be a variant,
  literal, or binding pattern; standalone struct, tuple, array, and OR
  patterns are only available in `switch`, `match`, and destructuring.
- Readonly reference patterns require the reference to be formed from a
  trackable plain value type. References to resource-owning payloads such as
  `string_owned`, dynamic arrays, and arbitrary owning aggregates are rejected;
  borrow the value and match it in its own module instead.
- Destructuring declarations are irrefutable and non-consuming; owning
  aggregates, owned element types, and borrowed array views must be matched or
  handled through whole-value moves instead.
- Resource-owning payloads cannot be bound by `@` around both the aggregate
  and its fields.
- Pattern lowering is structural and relies on the optimizer for dense
  switching; this phase does not add a dedicated jump-table pattern strategy.
- Compile-time pattern matching operates only on compile-time-supported value
  types; owned text, pointers, views, tasks, channels and resource-owning
  aggregates cannot cross the compile-time boundary.
- Windows x64 is the only platform validated for this phase; no Linux or macOS
  pattern-matching validation is claimed.
