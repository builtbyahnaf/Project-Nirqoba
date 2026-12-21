# Pattern Matching and Destructuring

**Status:** implemented and validated on Windows x64 in `1.035-beta` (V2
Micro-Phase 11). No Linux-specific validation was performed for this phase;
Linux and concurrency work was left untouched, and macOS remains unsupported.

Nirqoba uses one recursive pattern syntax across `switch`, `match`, `is`
tests, and `let`/`var` destructuring. Patterns are type-checked, inferred from
the subject, and lowered directly into TIR branch tests and projections with
no pattern runtime library.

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
| Struct | `Point { x, y }`, `Point { x: 0, y, .. }` | Matches fields by name; shorthand binds `x`, and `..` ignores the remaining fields. |
| Tuple | `(a, (b, c))` | Destructures a tuple by position. `(p)` groups a pattern; it is not a one-element tuple pattern. |
| Fixed array | `[a, b, c]`, `[first, .., last]` | Destructures a fixed-length array. One `..` may appear anywhere and absorbs the remaining elements. |

Whitespace and trailing commas follow the surrounding `match`/`switch` syntax.
Patterns nest freely: a variant payload may be a struct, tuple, array, range,
OR, literal, or another variant pattern.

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

### `match`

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
for closed types.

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

## Exhaustiveness, Ordering, and Diagnostics

`switch` and `match` on `bool`, ADTs, and enums are checked for coverage.
Guard arms do not count as coverage because the guard may fail. The compiler
also checks ordering and consistency:

- A missing variant reports the concrete enum type and variant, for example
  `'switch' on enum 'Option<int>' does not cover None; name every variant or add a 'default' arm`.
- `bool` switches must cover both `true` and `false` or have `default`.
- Duplicate `case` labels in a switch and duplicate arm patterns in a match
  are rejected.
- A later arm already covered by earlier unguarded arms (including a prior
  wildcard) is rejected as unreachable.
- Duplicate binding names in one pattern are rejected.
- OR alternatives must bind the same names with the same types.
- Empty ranges, mixed-type bounds, and non-integer/non-char range bounds are
  rejected. A non-integer/non-char bound reports `a range bound must be an
  integer or char constant`.
- Guards must have type `bool`; for example an `int` guard reports
  `a 'match' arm guard must be 'bool', not 'int'`.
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
  block exits.
- Guarded arms first test with borrowed materialization. Ownership and cleanup
  registration are committed only after the pattern and guard both match, so a
  failed guard does not move or destroy the payload.
- Payloads not bound by the selected arm (for example a wildcard arm on an
  owning ADT) are released through the same cleanup path when the arm is
  selected.
- `is` tests never move or drop the subject; their nested bindings are
  borrowed. Extending the owner's lifetime (for example `file.text_live_count()`)
  shows no extra live resources from an `if ... is` test.
- `let`/`var` destructuring is non-consuming: it projects and copies plain
  field/element values and does not transfer ownership. Resource-bearing
  aggregates, owned element types, and borrowed array views are therefore
  rejected for destructuring. Move the whole value and match or use its
  fields explicitly when ownership is involved.
- An `@` binding around a resource-owning match payload is rejected because
  binding both the whole value and its fields would create two owners. Bind
  the fields or bind the whole value, not both.

The memory-model fixture `tests/memory_model/pattern_owned_payload_drop/`
verifies owned tuple payloads in loops, switch tuple patterns, wildcard
release, guarded fallthrough on owned ADTs, and borrowed nested `is` bindings
with live-text accounting.

## Compiler Architecture and Lowering

Patterns are represented by a single recursive `Pattern` AST with
`PatternKind` values `Wildcard`, `Binding`, `Literal`, `Range`, `Variant`,
`Struct`, `Tuple`, `Array`, `Or`, and `Rest`. All consumers share that
representation: parser, Sema, generic instantiation cloning, AST printing,
async/closure rewrites, and TIR lowering.

Type checking resolves a type for every pattern node. It fills literal kinds
and values, variant tags and enum values, range bounds and inclusivity,
struct and variant field indices, and array rest mappings. Generic enum
patterns are inferred from the concrete subject type, so an
`Option<Option<int>>` payload resolves recursively without explicit type
arguments on every nested pattern.

TIR lowering uses shared helpers in `compiler/lib/TIR/Builder.cpp`:

- `lower_pattern_test` emits ordered tests and payload projections for
  variants, fields, tuple elements, array elements, literals, and ranges.
  OR alternatives and range checks lower to short-circuit branches rather than
  materializing a logical-and/or chain.
- `allocate_pattern_binding_slots` and `materialize_pattern_bindings` bind
  values once per arm or destructuring. OR alternatives share one slot set per
  binding name, so `(k @ 1..=3) | (k @ 7..=9)` allocates a single `k` slot.
- `register_pattern_binding_cleanups` and `release_owned_value` handle owned
  payload drops, wildcard release of owning subjects, nested destructors, and
  temporary discard.
- `lower_is_test` uses the same pattern tests and borrowed bindings; legacy
  tag comparisons remain for tag-only tests.

`switch` and `match` precompute the subject tag where applicable and generate a
source-order chain of test blocks and arm bodies. Guarded arms test borrowed
bindings, branch on the guard, and continue to the next arm on failure. This
keeps pattern tests out of the runtime and avoids unnecessary copies or drops
on failed arms.

Unit tests in `tests/unit/sema_test.cpp` and `tests/unit/tir_test.cpp` cover
type resolution, diagnostics, tag tests and projections, branch-chain
lowering, shared OR slots, guarded fallthrough, `if ... is`, and destructuring
slot uniqueness.

## Fixtures and Benchmarks

Positive integration fixtures:

- `patterns_nested_destructuring`
- `patterns_switch_ranges_or_literals`
- `patterns_guards_and_order`
- `patterns_nested_variants`
- `patterns_match_struct_tuple_array`

Negative fixtures cover non-exhaustive ADT/enum switches, guarded switches,
duplicate cases/arms/bindings, non-bool guards, unreachable arms and tails,
OR binding mismatches, empty/mixed/non-integer/float ranges, refutable
destructuring, resource/array-view/`@` restrictions, rest misuse, unknown and
duplicate struct fields, missing fields, and numeric `is` subjects.

The benchmark in `benchmarks/patterns/` measures dense literal `switch`,
range/OR/guard `match`, nested variant matching, struct destructuring, and
struct/tuple aggregate matching with `time.cycles()`. Its recorded
`1.035-beta` baseline and methodology are in `benchmarks/patterns/README.md`
and `results.json`. It records per-iteration cycle counts and checks
deterministic checksums; no universal speedup is claimed.

## Limitations

- Ranges are restricted to integer and char constant bounds; float, string,
  and non-constant range bounds are not supported.
- `is` subjects must be ADTs and its top-level pattern must be a variant,
  literal, or binding pattern; arbitrary struct/tuple/array/OR patterns are
  only available in `switch`, `match`, and destructuring.
- Destructuring declarations are irrefutable and non-consuming; owning
  aggregates, owned element types, and borrowed array views must be matched or
  handled through whole-value moves instead.
- Resource-owning payloads cannot be bound by `@` around both the aggregate
  and its fields.
- Pattern lowering is structural and relies on the optimizer for dense
  switching; this phase does not add a dedicated jump-table pattern strategy.
- Windows x64 is the only platform validated for this phase.
