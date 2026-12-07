#!/usr/bin/env python3
"""Phase 16b documentation sync: bring LANGUAGE_BASELINE.md up to 0.733-beta."""

from pathlib import Path

path = Path(__file__).resolve().parent.parent / "docs/LANGUAGE_BASELINE.md"
text = path.read_text(encoding="utf-8")
had_crlf = "\r\n" in text
work = text.replace("\r\n", "\n")

edits = []

edits.append((
    """# Nirqoba Language Baseline — Version 1.0 Audit

**Version audited:** `0.670-beta` (HEAD at audit time)""",
    """# Nirqoba Language Baseline — Version 1.0 Audit

**Version audited:** `0.670-beta` (HEAD at audit time)
**Synchronized:** `0.733-beta` (2026-11-27), see §0""",
))

edits.append((
    """---

## 1. Lexer""",
    """---

## 0. Status at `0.733-beta`

The body below is the `0.670-beta` audit: it records what the probes measured at
that version, so its "absent" rows mean "absent when the audit ran". This section
is the current answer wherever the two disagree. Each entry names the fixture or
probe that shows the behavior at `0.733-beta`.

### 0.1 Implemented, though the audit body lists it absent

| Feature | Status at `0.733-beta` |
|---|---|
| `array_view` built from any source | `memory.array_view<T>` and its mutable form take an owned array, a dynamic array, another view or a raw block (`positive/array_view_construction`, `positive/owned_array_view`, `positive/mutable_owned_array_view`); closes **B7**. |
| Owned elements in a dynamic array | A `dynamic_array<T>` releases its owned elements with the array (`positive/dynamic_array_owned_elements`, `positive/dynamic_array_lifecycle`). |
| Multi-element `memory.allocate<T>(n)` | Every element is addressable, not only element 0 (`positive/stack_placed_memory_allocate`; the defect B7 described no longer reproduces). |
| Field borrows | `&p.x` into a `borrow int*` parameter compiles and runs. |
| Flow-sensitive narrowing | A `@Nullable` local narrows inside the guarded block (`if (p != null) { … p.field … }`). |
| `math.abs` on an integer | Returns the argument's own integer type; the value is computed with a compare and a select rather than through `double`. |
| Scalar and text FFI | `extern int function puts(ptr byte text);` links and runs. |
| `++` / `--` | Closes **B4** (`positive/increment_decrement`). |
| `switch` | Closes **B5** (`positive/switch_integer_dispatch`, `positive/switch_string_and_char`, `positive/switch_arm_cleanup`). |
| String `+`, `==`, `.length`, `s[i]`, `string.slice` | Closes the dead end **B6** recorded (`positive/string_concat_lifetime`, `positive/string_equality`, `positive/string_length_and_index`). |
| `panic`, `assert` | Closes **B8**. |
| `main(string[] args)`, `env.args` | Closes **B9**. |
| `sizeof` | Byte size of a type or a value as a constant (`positive/sizeof_layout`). |

### 0.2 Standard library added at `0.733-beta`

| Builtin | Behavior |
|---|---|
| `string.contains(text, needle)` | `bool`; the empty needle is contained in every string, including the empty one. |
| `string.find(text, needle)` | `int` byte index of the first occurrence, `-1` when absent. |
| `string.trim(text)` | `string_owned` copy without leading or trailing whitespace; text that is all whitespace yields `""`. |
| `string_builder.new()`, `string_builder.append(builder, text)`, `string_builder.build(builder)` | Appends grow the buffer geometrically and `build` copies once, so assembling a string from many pieces is linear instead of quadratic. `build` returns `string_owned` and leaves the builder usable. |
| `env.get(name)` | Borrowed `string` over the process environment; an unset variable reads as `""` and nothing is released. |
| `input([prompt])` | `string_owned` line from stdin without its newline; `""` at end of input, and an optional prompt is written to stdout first. |
| `math.pow(a, b)`, `math.round(x)`, `math.min(a, b)`, `math.max(a, b)` | `pow` and `round` are `f64` operations; `min`/`max` keep an integer result exact when both operands share one integer type and fall back to `f64` otherwise. |

Fixtures: `positive/string_search_and_trim`, `positive/string_builder_append`,
`positive/math_breadth`, `positive/env_get`, `positive/stdin_input_line`.

### 0.3 Out of scope for V1.0

These are deferred deliberately, not missing by oversight. None of them is needed
to write the CLI programs the MVP targets, and each is large enough to be its own
phase after 1.0.

| Feature | Why it is out of scope |
|---|---|
| Closures and function values | Need a capture environment type, a calling representation that carries it, and a lifetime rule for captured borrows. A parameter of function type does not parse today (`NRQ2002`), and no MVP program needs one. |
| User-defined generics | The monomorphization entry point does not exist; every generic in the language today is builtin (`array_view<T>`, `dynamic_array<T>`, `memory.owned_array<T>`). |
| Interfaces and traits | Need vtable construction, dynamic dispatch and a lifetime rule for the objects behind them: a whole dispatch layer for a feature no MVP fixture needs. |
| Destructors | Teardown is the compiler's today: every owned value is released on every path out of its scope. A user-written destructor would owe arbitrary code the same guarantees, which is a phase of its own. |
| Pattern matching with payloads | `match` is not a keyword. `switch` covers constant dispatch and tuple destructuring covers the rest of what an MVP program needs. |
| Variadics | An `extern` declaration takes a fixed signature and the language has no spelling for a variadic parameter (`...` is rejected at the type). |

---

## 1. Lexer""",
))

edits.append((
    """**Do not exist as keywords at all:** `switch`, `case`, `match`, `do`, `loop`,""",
    """**Do not exist as keywords at all:** `match`, `do`, `loop`,""",
))

edits.append((
    """loop that builds text does not leak.* What remains is search and splitting: no
`find`, `contains`, `split`, `trim`, case conversion or pattern formatting, and no
way to walk a string by code point rather than by byte.""",
    """loop that builds text does not leak.* Search and trimming closed in
`0.733-beta`: `string.contains`, `string.find` (byte index, `-1` when absent),
`string.trim`, and `string_builder`, which appends in amortized constant time and
copies once at the end. What remains is splitting, case conversion, pattern
formatting, and a walk by code point rather than by byte.""",
))

edits.append((
    """parameter receives cannot be without a move.* What remains is the parsing a CLI
has to do itself: no flag parser, and no environment-variable access alongside it.""",
    """parameter receives cannot be without a move.* `env.get` added the environment
access in `0.733-beta`: a borrowed `string` over the process environment that
reads an unset variable as `""` and releases nothing. What remains is the parsing a
CLI has to do itself: no flag parser.""",
))

for old, new in edits:
    count = work.count(old)
    if count != 1:
        raise SystemExit(f"anchor found {count} times:\n{old[:100]}")
    work = work.replace(old, new)

if had_crlf:
    work = work.replace("\n", "\r\n")
path.write_text(work, encoding="utf-8", newline="")
print("synced LANGUAGE_BASELINE.md")
