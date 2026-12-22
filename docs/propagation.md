# Explicit Error Propagation

This document is the design record for Project Nirqoba V2 Micro-Phase 14,
released in `1.055-beta`. It specifies the `propagate` construct before its
implementation and defines the compatibility boundary with postfix `?`.

## 1. Audit of the Existing Error Channel

The compiler currently has one canonical error representation: the
source-declared `enum Result<T, E> { Ok(T), Err(E) }` in `lib/std/result.nrqba`.
`Option<T>` in `lib/std/option.nrqba` is the absent-value enum
`Some(T) | None`.

Existing early-exit forms:

- **Postfix `?`** parses to the internal call `result.propagate(value)`. Sema
  accepts a `Result` from a call or a binding, requires the enclosing function to
  return a `Result` with the **exact same** error type, and returns the `Ok`
  payload type. It does not accept `Option` and performs no error conversion.
- **`attempt <expr> fetch_error { ... }`**, **`attempt { ... } fetch_error
  { ... }`**, bare `attempt <expr>` (bubble), `resolve`, and `fallback` recover
  from an error locally. They are not early returns from the enclosing function.
  `error_type A OR B` and `default` arms route errors by type or fallback.
- **Cleanup**: a function return runs every live lexical cleanup (`defer`,
  automatic binding cleanup, user `Drop`, owned arrays and CDMM region exits) in
  LIFO order before the TIR `Return`. A propagated binding is consumed, so its
  own automatic cleanup is suppressed.

The gap is therefore not the representation, it is the propagation spelling:
`?` is terse, lacks a searchable keyword, cannot propagate `Option`, and
rejects a different error type even when the program defines a conversion.

## 2. Keyword Evaluation

Candidates considered against Nirqoba's vocabulary, grammar and diagnostics:

| Candidate | Assessment |
| --- | --- |
| `propagate` | **Selected.** A plain verb that states exactly what happens, reads naturally as `propagate load(path)`, has no exception or panic connotation, and is unambiguous as a prefix form. It is not used as an identifier in the standard library or test corpus. |
| `bubble` | Informal and less precise in documentation; sounds like a control-flow trick rather than a typed early return. |
| `raise` | Suggests exceptions and an unwinding runtime; Nirqoba has no hidden exceptions. |
| `try` | Suggests exception syntax (`try`/`catch`) and conflicts with the language's explicit-value model. |
| `pass` | Ambiguous: often means "do nothing" or a function parameter modifier. |
| `yield` | Already suggests generator/coroutine suspension, and the language has `await` for suspension. |
| `unwrap` | Suggests panic-on-failure (`unwrap()` already aborts); propagation is the opposite of a panic. |
| `return_on_error` / `propagate_if_err` | Verbose, hard to read in an expression, and encodes two operations in one name. |

`propagate` becomes a reserved keyword (`TokenKind::KwPropagate`). Reserving it
gives a clear token in lexer diagnostics, syntax highlighting, and parser errors.
Source compatibility note: a program that used `propagate` as an ordinary
identifier must rename that binding or declaration. No repository source,
standard-library file, or existing fixture uses it as an identifier. Postfix `?`
does not change.

## 3. Syntax and Grammar

`propagate` is a prefix unary expression:

```text
PropagateExpr := 'propagate' UnaryExpr
UnaryExpr     := ... | PropagateExpr
```

It binds like the other prefix operators (`await`, unary `-`, `!`). Therefore:

```nirqoba
let int v = propagate load();       // propagate the call's failure, bind Ok payload
let int w = propagate load() + 1;   // (propagate load()) + 1
let int x = propagate (a + b);      // parenthesized operand
let Result<int, Error> r = propagate inner(); // propagates from a Result
let Option<int> o = propagate find();         // propagates from an Option
```

The operand must be a call or a binding, the same ownership rule postfix `?`
uses. A field or element needs an owner whose teardown the construct cannot
control; assign it to a binding first. Parentheses around a call or binding are
transparent.

## 4. Semantics

### 4.1 Result propagation

For `propagate expr` where `expr : Result<T, E>`:

1. `expr` is evaluated once. If it is a binding, the binding is consumed:
   automatic cleanup for that binding is suppressed so the payload is not
   destroyed twice.
2. If the variant is `Ok(payload)`, the expression yields `payload : T` and
   execution continues.
3. If the variant is `Err(error)`, every enclosing lexical scope is left, all
   live `defer` calls, automatic cleanups, user `Drop` destructors, owned
   allocations and CDMM region exits run in LIFO order, and the enclosing
   function returns `Err(error)`.
4. The enclosing function must return a `Result<U, F>`.

### 4.2 Error conversion

If `E` and `F` are identical, the projected error is returned unchanged. If they
differ, `propagate` looks for a unique `impl Into<F> for E` whose `into()` method
returns `F` (the same generic `interface Into<T> { T function into(); }`
template the language already supports for user conversions). When exactly one
such impl exists, the extracted error value is passed to that method and its
result becomes the `Err` payload of the return value. When none exists, the
compiler reports that `E` cannot be converted to `F` and names the required
`Into<F>` implementation. When two or more impls provide an `into()` returning
`F`, the conversion is rejected as ambiguous.

Conversion is explicit: the program writes the `impl` block, and the destination
error type comes from the enclosing function's return type. There is no implicit
conversion of unrelated types and no second error representation.

### 4.3 Option propagation

For `propagate expr` where `expr : Option<T>`:

- The enclosing function must return an `Option<U>`.
- `Some(payload)` yields `payload : T`.
- `None` leaves every enclosing scope with full cleanup, then returns
  `Option.None`.
- There is no error value to convert, so `Into` is not consulted. Propagating a
  `Result` inside an `Option`-returning function, or an `Option` inside a
  `Result`-returning function, is rejected with a focused diagnostic.

### 4.4 Function boundaries and nested scopes

Propagation always targets the **enclosing function**, never a nested block,
loop, `attempt` handler, closure body or `fetch_error` arm. Inside a nested
block, loop iteration, `if` branch, or `match` arm, the same cleanup path runs
for all scopes from the innermost one out to the function's top-level scope. A
`propagate` inside an `attempt` block returns from the function rather than
resolving the attempt; local recovery should use `fallback`/`resolve`/arm
routing instead. `defer` runs on both the success and failure paths exactly as
for `return`.

### 4.5 Generic and compile-time behavior

- Generic functions may use `propagate`; monomorphization clones the
  `PropagateExpr` with its operand and preserves any resolved conversion symbol.
- The construct is checked during ordinary semantic analysis for every generic
  instance, so invalid operand types, mismatched return channels and missing
  conversions are reported on the concrete instance.
- `propagate` is a run-time early return. It is not evaluated at compile time:
  using it inside a `comptime` function or a constant initializer produces a
  clear compile-time diagnostic instead of a silent fallback.

## 5. Invalid Propagation Diagnostics

The checker reports:

- non-`Result`/non-`Option` operand;
- a `Result` propagated from an `Option`-returning or non-generic-returning
  function (and the symmetric `Option`/`Result` cases);
- incompatible error types with the required `Into<T>` implementation;
- ambiguous `Into` conversions;
- non-call/non-binding operands whose ownership cannot be tracked safely;
- use in a `comptime` function.

## 6. Compatibility and Migration from `?`

Postfix `?` remains implemented with its current meaning and restrictions:

- `value?` still requires a `Result` from a call or binding;
- it still requires the enclosing function to return a `Result` with the exact
  same error type;
- it still rejects `Option` and performs no conversion;
- all existing `?` fixtures and parser expectations continue unchanged.

Migration is optional and incremental:

| Existing code | Explicit spelling |
| --- | --- |
| `let x = load()?;` | `let x = propagate load();` |
| `var r = work()?;` | `var r = propagate work();` |
| Same error type | unchanged; `propagate` also accepts it |
| Different error types | add `impl Into<OuterError> for InnerError { OuterError function into() { ... } }` and use `propagate` |
| `Option` currently unwrapped with `match` | `propagate` in an `Option`-returning helper |

`propagate` does not silently alter `?` and does not deprecate it in this phase;
`?` remains the concise spelling, while `propagate` is the explicit, documented
form for new code and for programs that need `Option` or error conversion.

## 7. Ownership and Cleanup Guarantees

The TIR lowering mirrors a normal return on the failure path:

1. read the variant tag, branch to success or failure;
2. on failure, emit deferred calls, automatic cleanups, user `Drop`, field
   releases and CDMM region exits from depth 0 (the whole function frame);
3. project the error payload, optionally call the resolved `into()` conversion
   with the address of a temporary error slot, then construct the enclosing
   `Err`/`None` and emit `Return`;
4. on success, project the `Ok`/`Some` payload and continue.

Because the failure path uses the same `emit_deferred_from(0, function)` as
`return`, no live resource is skipped on any propagation path. A consumed binding
has its automatic cleanup cancelled before either path. Tests cover defer order,
owned text, owned arrays, user destructors and CDMM region cleanup on both the
success and failure paths.
