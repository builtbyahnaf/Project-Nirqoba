# Nirqoba Language Baseline — Version 1.0 Audit

**Version audited:** `0.670-beta` (HEAD at audit time)
**Synchronized:** `0.761-beta` (2026-11-28), see §0; the `0.733-beta`
correction is kept as §0b
**Method:** read-only audit of `compiler/lib/Frontend` (lexer, parser, AST),
`compiler/lib/Sema`, `compiler/include/nirqoba/Common/Type.h`, and `runtime/`,
cross-checked against sixteen probe programs compiled with the shipped compiler.
No compiler, runtime or test file was modified.
**Probe sources:** `build/tmp/14a/*.nrqba` (scratch, not committed).

Rows marked **✔ run** were compiled and executed during the audit; the printed
result is quoted. Rows marked **code** are established from the implementation
without a probe. Anything absent is absent, not merely undocumented.

---

## 0. Status at `0.761-beta`

The audit body is the `0.670-beta` measurement and §0b is the `0.733-beta`
correction. This section is the current answer wherever the three disagree: Phase
10 added declarations, control flow and coroutines, and every row names the
fixture that shows it at `0.761-beta`.

### 0.1 Added by Phase 10 (`0.739-beta` -> `0.761-beta`)

| Feature | Status at `0.761-beta` | Evidence |
|---|---|---|
| `enum` (C-style) | Variants number from zero, `= value` sets a number and the next one continues from it, and `Color.Red` is an integer constant, so a value compares, switches and prints as the number it is | `positive/enum_values` |
| `class` with methods | A class body holds fields and functions. A method leaves the body as `Class_method`, whose first parameter is an implicit `borrow mut self`, so `p.sum()` passes `&p` and the method writes the caller's object rather than a copy | `positive/class_method_call`, `positive/class_method_mutates` |
| Unknown method | Rejected with `NRQ3025` | `negative/class_unknown_method` |
| `trait`, `interface` | Parsed and rejected as reserved for after 1.0 with `NRQ3036`: they are named in a diagnostic, not silently dropped | `negative/trait_reserved`, `negative/interface_reserved` |
| `do { … } while (cond);` | The body is checked and lowered first and the condition after it, so `continue` branches to the condition and `break` leaves the loop | `positive/do_while_basic`, `positive/do_while_break_continue` |
| Labels and `goto` | Function-scoped. A `goto` may branch backward or forward, a forward one not over a declaration | `positive/goto_forward_backward` |
| `goto` diagnostics | `NRQ3035` for an unknown target or one that jumps over a declaration, `NRQ3012` for a duplicate label | `negative/goto_unknown_label`, `negative/goto_over_initialization`, `negative/goto_duplicate_label` |
| `switch` over a closed set | A `bool` or enum subject must name every value or say `default`; an enum arm may be written `case Color.Red:` | `positive/switch_bool_exhaustive`, `positive/enum_switch_exhaustive`, `negative/switch_bool_not_exhaustive`, `negative/enum_switch_missing_variant` (`NRQ3037`) |
| `async` functions | `async <type> function f(…)` is lowered to a class `AsyncState_f` holding the hidden `async_state`, the parameters and the body's own bindings. The declaration itself becomes a factory that builds the machine and returns it by value | `positive/async_state_machine` |
| `await` | A suspension point: the machine stores its number, returns to the caller, and the next `resume()` branches to the label after it. `async_state` reads `0` before the first resume, `k` while suspended at await `k` and `-1` once finished; `async_result` holds what the body returned | `positive/async_state_machine`, `positive/async_sequential_resume`, `positive/async_no_await` |
| `await` diagnostics | `NRQ3038` for an `await` the transform cannot make a suspension point (outside an `async` body, or in value position); `NRQ3039` for a binding the machine cannot hold and for `async` on a class method | `negative/await_outside_async`, `negative/await_not_statement` |
| `Channel<T>` | A bounded FIFO of one-word messages. `channel.send` suspends while the buffer is full and resolves `false` once closed, `channel.receive` suspends while it is empty and drains what was buffered at close. `try_send`/`try_receive` report `1` delivered, `0` would block, `-1` closed | `positive/async_channel_fifo_close`, `positive/async_channel_backpressure` |
| `Stream<T>` and `await for` | A single-consumer generator: `stream.push`, `stream.ready`, `stream.take_value`, `stream.close`, `stream.fail`. `await for item in s { … }` expands to a machine-field flag around `await stream.ready(s)` and `stream.take_value(s)` | `positive/async_stream_await_for` |
| `Mutex`, `Semaphore` | Coroutine-safe locks over the `mutex.*` / `semaphore.*` spelling, created with `Mutex.create()` and `Semaphore.create(n)`. A contended acquire parks the coroutine on a pending token instead of blocking a worker | `positive/async_mutex_semaphore` |
| `with_timeout(ms) { … }` | A child scope with a deadline. Expiry cancels the region scope with `NRQ_TIMEOUT_ERROR` (`124`) and cancels the coroutine parked in it, so `task.scope_error()` reports `124` and the enclosing scope is cancelled | `positive/async_timeout_region` |
| Channel/stream/lock diagnostics | `NRQ3015` for a non-word element type, a message of the wrong type, a receive without an `&` slot and a non-integer timeout; `NRQ3038` for `await for` outside an `async` function | `negative/channel_wrong_element`, `negative/channel_create_bad_element`, `negative/channel_receive_slot`, `negative/with_timeout_non_integer`, `negative/await_for_outside_async` |

### 0.2 Rows in the body that Phase 10 makes stale

| Body location | Body says | At `0.761-beta` |
|---|---|---|
| §1.2 keywords | `async` and `await` are reserved and reported as a phase gap; `do`, `goto`, `enum`, `class`, `trait`, `interface` do not exist as keywords | All eight are keywords. Only `protected` and `fn` are still reserved-and-reported |
| §3 statements | `do … while` absent, `goto` absent, "no label syntax" | All three land in `0.739-beta`; `break`/`continue` still take no label, the label syntax is a `goto` target |
| §3 `switch` row | integer, `char`, `bool` and `string` subjects | Also enum subjects, and a closed value set must be exhaustive |
| §4.1 declarations | `struct`, functions, `extern` | Also `enum` and `class`; `trait` and `interface` parse and are rejected by name |
| §4.2 functions | no methods | True of structs: a `class` is what declares methods, flattened to `Class_method(self, …)` |
| §0.3 interfaces and traits | out of scope, absent | Out of scope still, but a declared construct rejected with `NRQ3036` |

### 0.15 Rows superseded at `0.784-beta`

| Body says | At `0.784-beta` |
|---|---|
| cancellation and executors are not implemented | `task_scope`, `launch`, `Task<T>`, cancellation and the lazy scheduler land in `0.777-beta` |
| no executor or `Future` type | `Task<T>` plus `await`; `launch`/`launch_io` supply the executor |
| no coordination primitives | `Channel<T>`, `Stream<T>`, `Mutex`, `Semaphore`, `with_timeout` land in `0.784-beta` |

### 0.3 Deliberate limits of the coroutine lowering

An `await` inside a nested block, an `await` whose value is consumed, `async` on a
class method, cancellation, and any executor or `Future` type are not implemented
at `0.761-beta`: a caller drives `AsyncState_<name>.resume()` itself until
`async_state` is `-1`. A suspension point in a nested block has no safe resumption
target yet - the dispatch `goto` would enter a block it did not start at - so it is
reported as `NRQ3038` rather than lowered.

---

## 0b. Status at `0.733-beta`

The body below is the `0.670-beta` audit: it records what the probes measured at
that version, so its "absent" rows mean "absent when the audit ran". This section
was the current answer at `0.733-beta` wherever the two disagreed; §0 supersedes
it. Each entry names the fixture or probe that shows the behavior at `0.733-beta`.

### 0b.1 Implemented, though the audit body lists it absent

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

### 0b.2 Standard library added at `0.733-beta`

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

### 0b.3 Out of scope for V1.0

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

## 1. Lexer

### 1.1 Literals

| Form | Status | Evidence |
|---|---|---|
| Decimal integer | ✔ run | `print(17 % 5)` → `2` |
| Hex integer `0x…` | code | `Lexer.cpp:211` (`0x` / `0b` prefixes) |
| Binary integer `0b…` | ✔ run | `0b1111 \| (0b1010 & 0b1100) ^ 0b0001` → `14` |
| Octal `0o…` | ✘ absent | no prefix branch in the lexer |
| Float | ✔ run | `print(3.5 as int)` → `3` |
| Char `'a'` | code | `TokenKind::CharLiteral` |
| String `"…"` | ✔ run | `print("body")` → `body` |
| Type suffix on literals | code | `Token::suffix` field |
| Escape sequences in strings/chars | code | handled in `Lexer.cpp` string scanning |

### 1.2 Keywords

**Parsed today:** `function`, `let`, `var`, `const`, `return`, `print`, `if`,
`else`, `while`, `for`, `break`, `continue`, `struct`, `module`, `import`,
`extern`, `public`, `private`, `defer`, `as`, `int`, `string`, `string_owned`,
`bool`, `void`, `true`, `false`, `i8 i16 i32 i64 u8 u16 u32 u64 byte char f32 f64`.

**Reserved, reported as a phase gap (not parsed):** `protected`, `async`,
`await`, `fn`. The parser emits a diagnostic naming the feature and its phase
rather than a generic syntax error (`Parser::report_phase_gap`).

**Do not exist as keywords at all:** `match`, `do`, `loop`,
`enum`, `interface`, `class`, `trait`, `impl`, `type`, `static`, `goto`,
`namespace`, `using`, `try`, `catch`, `throw`, `yield`, `return_owned`. Such
words lex as identifiers; using them as statement starters produces a parse
error, not a "not implemented" diagnostic.

### 1.3 Comments

Line comments `//` and block comments `/* … */` (lexer trivia).

---

## 2. Operators

### 2.1 Present and working

| Category | Operators | Status |
|---|---|---|
| Arithmetic | `+ - * / %` | ✔ run |
| Exponentiation | `**` (right-associative; `2 ** 10` → `1024`) | ✔ run |
| Unary | `-x`, `+x`, `!x` (bool only), `~x` (→ `-1` for `~0`) | ✔ run |
| Increment / decrement | `++x`, `--x`, `x++`, `x--` | ✔ run (`positive/increment_decrement`); prefix yields the updated value, postfix the previous one |
| Conditional | `cond ? a : b` | ✔ run (`positive/ternary_conditional`); `bool` condition, one type for both branches, only the taken branch runs |
| Address-of | `&x` | ✔ run (`bump(&x)` → `42`) |
| Dereference | `*p`, `**pp` (nested) | ✔ run |
| Indexing | `a[i]` | ✔ run |
| Member access | `a.b`, `a.0` (tuple index) | ✔ run |
| Assignment | `=` | ✔ run |
| Compound assignment | `+= -= *= /= %= &= \|= ^= <<= >>=` | code (`parse_assignment_or_expression`) |
| Comparison | `== != < <= > >=` | ✔ run |
| Logical | `&& \|\| !` (short-circuit, bool operands required) | ✔ run |
| Bitwise | `& \| ^ ~` | ✔ run |
| Shift | `<< >>` | ✔ run (`1 << 4` → `16`, `256 >> 3` → `32`) |
| Cast | `expr as T` | ✔ run |
| Grouping | `( … )` | ✔ run |

### 2.2 Missing standard operators — the brief's assumptions, corrected

| Operator | Status | Evidence |
|---|---|---|
| `++` (pre/post) | **present** (0.690-beta) | one `PlusPlus` token; writes through the operand's storage, so it needs a mutable numeric variable, field, element or dereference |
| `--` (pre/post) | **present** (0.690-beta) | one `MinusMinus` token; `for (var i = n; i > 0; i--)` steps down |
| `<<` / `>>` | **present** | tokens `LessLess`/`GreaterGreater`, `BinaryOp::ShiftLeft/ShiftRight`; verified at run time. The brief listed these as missing; they are not. |
| Ternary `?:` | **present** (0.690-beta) | `cond ? a : b`, right-associative, one branch evaluated; the parser distinguishes it from postfix `?` by the `:` that pairs with it |
| Null-coalescing `??` | absent | same lexer error |
| Null-safe access `?.` | absent | no token |
| Range `..` / `...` | absent | no token |
| Arrow `->` | **tokenized but unused** | `TokenKind::Arrow` exists; no parser path consumes it |
| `sizeof` | **present** (0.695-beta) | `sizeof(T)` takes a type annotation, not an expression, and folds to an `int` constant built from the layout (`Lowering/DataLayout.h`). Scalars, pointers and padded structs all measure; a struct named in it is resolved to its declaration so its fields decide the size. Types with no fixed layout (text, views, containers) are a compile error rather than a made-up byte count |
| Comma operator | absent | `,` is a separator only |
| Spaceship `<=>` | absent | no token |
| String concatenation `+` | **present** (0.682-beta) | `"hello" + " world"` builds one owned buffer; `==`/`!=` compare content (see §5, B6) |

---

## 3. Statements and control flow

| Construct | Status | Evidence |
|---|---|---|
| `if` / `else if` / `else` | ✔ run | `parse_if`, `Parser.cpp:1008` |
| `while` | ✔ run | all stress-test code |
| `for (init; cond; step)` | ✔ run | `for (var i = 0; i < 10; i++)` → `31` after `continue`/`break` |
| `break` / `continue` | ✔ run | same probe |
| Early `return`, bare `return;` in `void` | ✔ run | used throughout |
| `defer <call>;` | ✔ run | runs at scope exit: printed `body` then `outer` |
| Block statements, nested scopes | ✔ run | |
| Destructuring `var (a, b) = (1, 2);` | ✔ run | → `3` |
| `@Nullable` annotation on a declaration | ✔ run | pointers and scalars both, see §5.6 |
| `value?` propagation | ✔ run | on a call and on a binding, see §5.7 |
| `switch (x) { case 1: { … } default: { … } }` | ✔ run (0.690-beta) | integer, `char`, `bool` and `string` subjects; one arm runs, each arm is its own scope, no fall-through, `break` leaves the switch (`positive/switch_*`) |
| `match` / pattern matching | **absent** | not a keyword |
| `do … while` | **absent** | `do { … } while (…)` → `expected '}' to close struct initializer` |
| `loop { }` | absent | not a keyword |
| Labelled break/continue | absent | no label syntax |
| `try` / `catch` / `throw` | absent | no keywords, no AST nodes |
| `goto` | absent | not a keyword |

---

## 4. Declarations, modules, visibility

### 4.1 Program structure

- One optional `module <name>;` per file, and it must be the first item.
- Zero or more `import <module>;` lines, which must precede every declaration.
- Declarations: `struct`, function definitions, and `extern … function …;`.

### 4.2 Functions

```nirqoba
int function name(borrow Point* p, shared ptr Node n, int count) { … }
extern int function puts(ptr byte text);
```

- Return type is written **before** the keyword: `<type> function <name>(…)`.
- Parameters may carry ownership qualifiers: `borrow`, `borrow mut`, `shared`,
  `owned` (with optional resource domain `file`, `socket`, `mutex`, `mapping`,
  `secure`), plain `ptr`/`T*`.
- `extern` declares a symbol resolved from the linked C objects; the declaration
  ends at `;`.
- No default parameter values, no variadics, no overloading, no generics, no
  function pointers, no closures, no methods on structs (verified: no `fn`
  keyword support, and struct bodies parse fields only).

### 4.3 Structs

- Fields only. Each field is `[qualifier] <type> <name>;` where the qualifier may
  be `borrow [mut] [domain]`, `shared`, or `owned [domain]`.
- Initialisation by literal: `Point { x: 3, y: 4 }` ✔ run.
- No field defaults, no constructors, no destructors, no inheritance, no
  per-field visibility, no nested type declarations inside a struct.

### 4.4 Visibility and modules

- `public` and `private` are parsed before `struct` and `function`; the default is
  `public`.
- Enforcement is real, not decorative: `TypeChecker.cpp:791`, `:806` and `:6195`
  reject a **private** function or struct of another module, and a private symbol
  accessed from outside its module.
- The module system is a resolver, not raw includes:
  `compiler/lib/Driver/ModuleResolver.cpp` loads imports iteratively with
  `--module-path`, and `CompilationPipeline.cpp` orders checking so a consumer is
  checked after the module it imports.
- Cross-module type names are written `module.Type` and kept verbatim by the
  parser.
- `protected` is reserved and unused. There is no `pub(crate)`, no re-export, no
  explicit module visibility declaration beyond per-symbol `private`.

---

## 5. Type system

`TypeKind` (`compiler/include/nirqoba/Common/Type.h:70`):

| Group | Types |
|---|---|
| Scalars | `void`, `bool`, `int` (default integer), `i8 i16 i32 i64`, `u8 u16 u32 u64`, `char`, `f32 f64` |
| Text | `string` (borrowed, process-lifetime), `string_owned` (language-owned buffer) |
| Pointer | `T*`, `ptr T`, `owned_ptr<T>`, `shared ptr T`, `managed<T>` |
| Aggregate | `struct`, tuple `(T1, T2, …)` |
| Containers | `dynamic_array<T>`, `owned_array<T>`, `soa<T>` (struct-of-arrays), `array_view<T>` |

### 5.1 Numeric and cast rules
- Mixed-width arithmetic requires explicit `as` casts; implicit narrowing is a
  diagnostic.
- `as` casts exist between numeric types and `bool`, verified by `3.5 as int`.
- `string` → `string_owned` cast is rejected: `NRQ3015: cannot cast value of type
  'string' to 'string_owned'`.

### 5.2 Struct fields and pointer ownership
- Pointer-typed fields must carry a qualifier:
  `pointer field 'left' needs an ownership qualifier: declare it 'owned', 'borrow'
  or 'borrow mut'`.
- **`owned`, `shared` and `borrow` pointers cannot be stored in aggregate fields**
  (`owned, shared, and borrowed pointers cannot be stored in aggregate fields`).
  Only `shared ptr`/`managed<T>` fields survive, and a `shared` field may only be
  initialised to `nullptr` — assigning one after construction is rejected by the
  same rule. Consequence: a recursive or cyclic structure cannot be built in
  source today (see §10, blocker B3).

### 5.3 Address-of limitation
`&x` works for scalars. Taking the address of a struct-typed local is rejected:
`taking the address of 'Point' is not supported yet`.

### 5.4 Containers
- `memory.dynamic_array<T>()` + `memory.array_append(a, v)` + `a.length` + `a[i]`
  ✔ run.
- Adding, `append`, indexing and length all work (verified: `2`, `8`).
- `array_view<T>`: `memory.array_view(x)` is **not** a declared builtin at call
  site (`NRQ3011: call to undeclared function 'memory.array_view'`), although the
  type and some Sema strings exist.
- `dynamic_array<T>` cannot hold owned elements yet: the parser rejects
  `dynamic_array<string_owned>` / `owned_array<T>` / `soa<T>` elements with
  "the element teardown loop is not implemented".
- `soa<T>` requires a struct element (`NRQ:S oaNotReady` diagnostic).

### 5.5 Tuples
Type kind, literals `(1, 2)`, `.0`/`.1` access, and destructuring declarations all
exist and were verified by run.

### 5.6 `@Nullable`
Parsed as an annotation before a declaration, on pointers and on scalars.

A pointer is non-nullable by default, so holding `nullptr` in one requires the
annotation, and `== nullptr` / `!= nullptr` are what read it back.

A scalar has no spare bit pattern that means "absent", so the annotation boxes it:
the binding is the struct `{present: bool, value: T}`, both halves always written.
`@Nullable int maybe = nullptr;` clears the flag, `= 42` sets it, `maybe == nullptr`
and `maybe != nullptr` ask the flag without reading the payload, and the value is
read as `maybe.value`. Assignment follows the same two cases. Verified by run in
`positive/nullable_int_comparison`. Not implemented: the annotation on parameters,
returns and fields, and flow-sensitive narrowing through a check.

---

### 5.7 `Result<T, E>`
A stack value carrying one of two outcomes, built by the compiler as the struct
`{tag: bool, value: T, error: E}`. The half that is not live is zero-filled, so a
`Result` holds no allocation of its own and its teardown destroys at most one live
payload. Verified by run in `positive/result_construction_inspection`,
`positive/result_propagation_nested`, `positive/result_propagation_defer_stress`
and `negative/result_unwrap_on_err`.

```
Result<int, string> function divide(int a, int b) {
    if (b == 0) {
        return result.err("division by zero");
    }
    return result.ok(a / b);
}

var good = divide(10, 2);
print(good.is_ok());     // true
print(good.unwrap());    // 5
var bad = divide(1, 0);
if (bad.is_err()) {
    print(bad.unwrap_err());   // division by zero
}
```

- `result.ok(value)` and `result.err(error)` take `T` and `E` from the destination —
the binding's annotated type, or the enclosing function's return type — so the
constructors never spell them.
- `is_ok()`, `is_err()`, `unwrap()`, `unwrap_err()` are read on a binding or
directly on the call that produced the value: `divide(10, 2).unwrap()` needs no
intermediate name. `unwrap` on an `Err` and `unwrap_err` on an `Ok` are program
bugs: they print through the panic path and exit 70.
- `value?` continues with the payload, or returns the error from the enclosing
function, which must return a `Result` whose error type matches. Everything the
frame owns — deferred calls, automatic releases, CDMM region exits — runs first, in
the same LIFO order a `return` produces. `?` applies to a call (`call()?`) or to a
`Result` binding (`outcome?`); a binding is consumed by the propagation, so the
payload or error leaves the box and the box's own teardown stands down.

Not implemented: conversion between error types, and a standard library whose
fallible operations return `Result`.

---

## 6. Builtins (compiler-injected, `memory.`/`gc.`/`file.`/`…` namespaces)

The checker resolves these names directly (`TypeChecker.cpp`); they are not
declared in source and cannot be shadowed by an import.

### 6.1 `memory.` — 70 entries
Allocation: `allocate`, `manual_allocate`, `manual_release`, `reallocate`,
`secure_allocate`, `secure_release`, `secure_zero`, `deallocate`,
`shared_allocate`, `shared_retain`, `shared_release`, `shared_count`,
`get_ref_count`, `pin`, `unpin`, `pin_count`, `pin_violations`.
Allocators: `general_allocator`, `arena_allocator`, `pool_allocator`,
`stack_allocator`, `slab_allocator`, `buddy_allocator`, `free_list_allocator`,
`tlsf_allocator`, `region`, `arena`, `pool`, `use_allocator`, `reset_allocator`,
`destroy_allocator`, `get_allocator`, `get_default_allocator`,
`set_default_allocator`, `allocator_kind`, `arena_reset`, `arena_destroy`,
`pool_reset`, `pool_release`, `pool_destroy`.
Containers: `dynamic_array`, `owned_array`, `owned_array_aligned`, `owned_soa`,
`array_append`, `array_live_count`, `array_view`, `array_view_mut`.
Files/mapping: `map_file`, `unmap_file`, `mapped_read`, `mapped_write`,
`mapping_size`.
Introspection: `runtime_version`, `total_bytes`, `used_bytes`,
`available_bytes`, `cpu_count`, `cpu_features`, `thread_count`,
`device_memory_total_bytes`, `device_memory_used_bytes`, `start_ref_count`,
`stop_ref_count`.

### 6.2 `gc.`
`collect`, `enable`, `disable`, `is_enabled`, `set_threshold`, `get_statistics`
(returns a struct with `live_objects` and related counters, ✔ run).

### 6.3 `file.`
`open`, `close`, `read`, `write`, `exists` ✔ run, `read_text` ✔ run,
`read_text_owned`, `write_text` ✔ run, `append_text`, `free_text`,
`text_live_count`.
Text buffers: `file.read_text` returns a **borrowed, process-lifetime** string
that must never be freed. Freeing either kind explicitly terminates the process
with the runtime fatal (exit 70) — see §8.

### 6.4 `math.`
`abs`, `sqrt` (✔ run on floats), `sin`, `cos`, `floor`, `ceil`.
`math.abs` on an **integer** fails to lower: `'llvm.call' op operand type mismatch
for operand 0: 'i64' != 'f64'` (`NRQ5004`). Float arguments work.

### 6.5 Others
- `mutex.create/destroy/lock/unlock` — represented, resource-domain checked.
- `socket.connect/close/send/receive`.
- `time.now`, `time.cycles`.
- `system.exit`.
- `array.allocate`, `array.owned_release`, `soa.owned_release`,
  `aggregate.owned_drop` (internal ownership plumbing).
- `print` — one argument; accepts numeric, `bool`, `char`, `string`; prints a
  newline. There is no `print` formatting, no `println` distinction, no
  `eprint`.
- `string.from_int`, `string.from_float`, `string.to_int`, `string.to_float`,
  `string.slice` — text construction, parsing and copying; `string.byte_at`
  (internal) reads one byte for `s[i]`.
- `env.args()` — the process arguments as an `array_view<string>`, borrowed from
  the table the runtime builds at startup.

---

## 7. Runtime

`runtime/` (headers under `runtime/include/nirqoba/runtime/`, 302 exported `nrq_`
symbols) provides:

`allocator`, `alloc_hint`, `args`, `array`, `cache_line`, `cdmm`, `fatal`, `ffi`,
`file`, `gc`, `gc_debug`, `gc_inline`, `io`, `math`, `socket`, `sync`, `system`,
`version`.

- **CDMM** (`cdmm.h`) — the stack/pool/arena/collector selector's runtime half.
- **FFI** (`ffi.h`) — one exported path, `nrq_ffi_free`, for releasing storage a C
  function transferred to Nirqoba; nothing else crosses the boundary implicitly.
- **Fatal** (`fatal.h`) — `nrq_runtime_fatal` writes to stderr and exits `70`.
  Documented as *internal invariant* protection, not a language feature.
- I/O: console (`io`), files (`file`), sockets (`socket`), memory-mapped files.
- Synchronisation: mutex only (no atomics, channels, threads, or thread spawning).
- Diagnostics: `gc_debug` instrumentation, `--inspect-cdmm` classification report.

---

## 8. Error handling

There is no exception mechanism; failure is a value or a deliberate abort.

| Mechanism | Status |
|---|---|
| Exceptions (`try`/`catch`/`throw`) | absent by design |
| `Result<T, E>` | value type with `?`, see §5.7 |
| `panic(message)` / `assert(cond[, message])` | ✔ run (0.685-beta): message on stderr, exit 70 |
| `Option<T>` | absent; `@Nullable` covers absence, see §5.6 |
| `unreachable()` | absent (the string `"unreachable"` exists only in internal TIR lowering) |
| Process exit | `system.exit(code)` ✔ code |
| Runtime fatal | `nrq_runtime_fatal` → exit `70`, not reachable from source |
| File/resource failure | builtins return sentinels (`file.exists` → bool); no error channel |

Observed consequences worth stating plainly:

1. Calling `file.free_text` on a borrowed `file.read_text` result is a compile
error as of `0.685-beta` (`NRQ3015`): the ownership rule is enforced before the
program exists rather than by the runtime's fatal path.
2. `file.write_text` + `file.read_text` + `print` works (exit 0), and the same
program with an added `file.free_text(text)` is rejected at compile time because
the text is borrowed.

Error handling exists; what is left is breadth. `Result` covers the callee's
choices, and `panic`/`assert` cover the states a program cannot continue from. The
standard library still reports I/O failure through sentinels, so every caller has
to wrap it before the language's own error channel can carry it.

---

## 9. Verified probe matrix

| # | Program | Result |
|---|---|---|
| A | `for` + `if` + `continue` + `break` + bitwise + shifts + `**` + `%` + `~` + `as` + `defer` | `31 14 16 32 1024 2 -1 3 body outer`, exit 0 |
| B | struct + `borrow Point*` parameter via `&p` | rejected: `taking the address of 'Point' is not supported yet` |
| C | `file.*` + `math.sqrt` + `math.abs(-4)` | lowering error `i64 != f64` |
| D | `borrow int*` + `&x` + `dynamic_array` + tuple destructure | `42 2 8 3` (with `@Nullable` line removed; see F) |
| E | `file.write_text` / `exists` / `read_text` / `free_text` | prints text, then exit **70** |
| F | `borrow int*`, `dynamic_array`, tuple, `math.abs(-4.5)` | `42 2 8 3 4.5`, exit 0 |
| G | `read_text_owned` + `free_text` + `text_live_count` | text, `0`, then exit **70** |
| H | `read_text` alone | `hello file`, exit 0 |
| I | `read_text_owned` alone | `hello file`, exit 0 |
| J | `&&`, `\|\|`, `!` on `bool` | `and or false false`, exit 0 |
| K | `extern int function puts(ptr byte text);` called with a string | `argument 1 … must be of type 'u8*', not 'string'` |
| L | `"x" as string_owned` | `cannot cast value of type 'string' to 'string_owned'` |
| M–O | `extern int function abs(int)` called with a literal / a variable / `i32` | `llvm.call operand type mismatch 'i64' != 'f64'` for all three |
| — | `i++`, `++i`, `--i` | `0`, `1`, `2`, exit 0 since `0.690-beta` |
| — | `switch (2) { case 1: … case 2: … default: … }` | `two`, exit 0 since `0.690-beta` |
| — | `x > 0 ? 5 : 6` | `5`, exit 0 since `0.690-beta` |
| — | `do { } while (…)` | parse error |
| — | `"hello" + " world"` | `NRQ3015: operator '+' requires numeric operands` |

---

## 10. Version 1.0 blockers

Ordered by how much they cost a real program, not by how hard they are. Where a
release closed the release-blocking part of an entry, the closure is recorded inline
(`0.675-beta`: B2 scalar half, B10; `0.680-beta`: B2 text half, B3;
`0.682-beta`: B6, B7, B9; `0.685-beta`: B1, B8; `0.690-beta`: B4, B5).

**B1 — Error handling exists.** *Closed in `0.685-beta`.* `Result<T, E>` is a stack
value — `{tag, value, error}`, the half that is not live always zero-filled, so it
allocates nothing and both paths tear down safely — built with `result.ok(v)` /
`result.err(e)`, read with `is_ok`/`is_err`/`unwrap`/`unwrap_err`, and propagated
with postfix `?`, which either continues with the payload or leaves the enclosing
function returning the error type. The early leave is a return: `defer` blocks,
automatic releases and CDMM region exits run in LIFO order first, which
`positive/result_propagation_defer_stress` proves with an owned text buffer and an
owned array that both reach live count zero on the error path. `panic(message)` and
`assert(cond[, message])` abort through the runtime's fatal path on stderr with exit
70. What remains is breadth: no error interface or `?` conversion between error
types, and the standard library does not yet return `Result` from the operations
that can fail.

**B2 — FFI cannot take a struct by value.** *The scalar half closed in
`0.675-beta` (a declared function outranks a same-named math builtin, and a `string`
satisfies a `ptr byte` parameter) and the text half in `0.680-beta`: a byte-pointer
result of an external function binds or coerces to a borrowed `string`, with no copy
and no release registered, so `strchr` and `getenv` reach the language.* What remains
is aggregation: an extern parameter takes its struct's parts or a pointer to its
buffer, never the struct itself.

**B3 — Recursive data builds and reclaims, but is awkward to walk.** *Closed in
`0.680-beta` for `owned ptr` and `shared ptr` fields: `(*a).next = b` stores through
a pointer, `nullptr` initializes a field of any pointer kind, and a payload whose
fields own storage is destroyed field by field: a drop generated per payload type
that calls itself for the child each node names, so a list or a tree returns every
block it owns exactly once from the outermost owner. Clearing a shared field releases
the count it held, which is how a cycle is broken from source.* What remains is the
ergonomics and two gaps: there is no borrow of a field (`&` of a struct-typed value or
of a `*pointer` is still rejected), so a chain is walked by projecting through links
or by moving each link into a binding rather than with a cursor loop; a payload mixing
pointer fields with text, arrays or resource handles still keeps the literal-driven
field walk instead of the recursive drop; and a `shared ptr` cycle is refcounted, not
collectable — the collector reclaims a cycle of `managed` references, while a shared
one stays alive until its count is broken.

**B4 — Increment, decrement and a one-line conditional.** *Closed in `0.690-beta`.*
`++` and `--` are one token each and write through their operand's storage, so
`for (var i = 0; i < n; i++)` steps a counter, `++i` yields the updated value and
`i++` the value before it. A computed value or an immutable binding is rejected at
the operator rather than lowered into a store that cannot happen. `cond ? a : b` is
an expression: the condition must be `bool`, both branches must have one type, and
each branch is its own block, so the branch not taken never runs its calls or
allocations. `?` keeps its second meaning - postfix `Result` propagation - and the
parser tells the two apart by their surroundings. What remains is the rest of the
operator surface: no `??`, `?.` or ranges.

**B5 — `switch`.** *Closed in `0.690-beta`.* `switch (value) { case 1: { … }
default: { … } }` selects on an integer, `char`, `bool` or `string` value and runs
exactly one arm. An arm is a brace-delimited scope of its own, so its bindings, its
`defer`s and its owned values are released when that arm is left, and no arm falls
through into the next one. A repeated label, a second `default`, or a label of a
type the subject cannot be compared with is a compile error; `break` leaves the
switch, while `continue` still belongs to the loop around it. `match` and pattern
matching remain absent, as does exhaustiveness checking.

**B6 — String handling is thin but usable.** *The dead end closed in
`0.682-beta`: `+` concatenates any pair of string values into an owned buffer,
`==`/`!=` compare content, `.length` and `s[i]` read the bytes, `string.slice`
copies a range, and `string.from_int`, `string.from_float`, `string.to_int` and
`string.to_float` convert between text and numbers. Concatenation releases the
intermediate of `a + b + c` and any concatenation passed straight to a call, so a
loop that builds text does not leak.* Search and trimming closed in
`0.733-beta`: `string.contains`, `string.find` (byte index, `-1` when absent),
`string.trim`, and `string_builder`, which appends in amortized constant time and
copies once at the end. What remains is splitting, case conversion, pattern
formatting, and a walk by code point rather than by byte.

**B7 — Array views are built from any source.** *Closed in `0.682-beta`:
`memory.array_view<T>` and its mutable form take an owned array, a dynamic
array, another view, or a raw element block, spelled `(source, length)` or
`(source, start, length)`. The view borrows and never releases - the dynamic
array live count is unchanged by creating one - and the mutable form still
demands a mutable owner. The entry's multi-element defect (`memory.allocate<T>(n)`
reliable only at element 0) no longer reproduces; the array and view fixtures
write and read every element.* What remains is what a view cannot do: it cannot be
stored in an aggregate or returned past its owner's lifetime, and there is no
builtin to fill, copy into, or search one.

**B8 — Panic and assert.** *Closed in `0.685-beta`.* `panic(message)` writes
`panic: <message>` and `assert(condition[, message])` writes `assertion failed:
<message>` (bare `assertion failed` when no message is given), both to stderr, both
ending the process with exit 70 through the runtime's fatal path. `assert` lowers as
control flow, so the passing case costs one branch and emits nothing. The driver had
to grow the other half of the deal: `run_process` now keeps stderr on its own pipe
with a reader thread, so a failing program's message reaches the terminal and the
failures are assertable in the integration fixtures.

**B9 — Program arguments are readable.** *Closed in `0.682-beta`: `main` may
declare `string[] args`, which receives the tokens after the executable path, and
`env.args()` hands out an `array_view<string>` over the same table from any
function. The accessor borrows process storage, so it copies nothing, releases
nothing and can be read as many times as a program likes, which the owning array a
parameter receives cannot be without a move.* `env.get` added the environment
access in `0.733-beta`: a borrowed `string` over the process environment that
reads an unset variable as `""` and releases nothing. What remains is the parsing a
CLI has to do itself: no flag parser.


**B10 — `math` is small.** *Integer `abs` is closed in `0.675-beta`: it keeps its
argument's type and lowers to a compare-and-negate, and a runtime entry point that
wants a float now gets a converted argument instead of a rejected one.* `math` has
six functions and no `min`/`max`/`pow`/`round`.

### Secondary defects found while auditing (not blockers)

- `&` cannot be taken of a struct-typed local.
- The `->` token is lexed but no grammar rule consumes it.
- Multi-field structs promoted to a loop's stack slot read their fields back stale
  (`0.670-beta`, characterized in `benchmarks/stress_test_5/README.md`).

---

## 11. What is genuinely solid

For balance, the parts a developer can rely on today:

- A bounded, checked arithmetic and bitwise surface with explicit casts.
- Real ownership analysis: `borrow`/`borrow mut`/`shared`/`owned` parameters,
  move checking, resource domains, deferred cleanup (`defer`) with deterministic
  ordering.
- CDMM: automatic stack/pool/arena/collector selection, reported per site,
  measured at parity with manual allocation for stack and arena tiers.
- A working module system with `private` enforcement and `--module-path` imports.
- Deterministic file I/O, memory-mapped files, sockets and mutexes in the runtime.
- Generational/cycle-capable collector with `gc.get_statistics`, enable/disable and
  threshold control.

The foundation is a systems language with a strong memory model and a thin,
partially broken surface language. The V1 work is not in the model; it is in the
grammar, the aggregates, the strings and the error channel.
