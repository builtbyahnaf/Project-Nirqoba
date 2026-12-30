# Nirqoba Language Baseline — Version 1.0 Audit

> **Historical document — not the current language baseline.** This file
> documents the historical `0.918-beta` language baseline (2026-12-01) and its
> earlier `0.670-beta` body. It is retained for audit history only. For the
> current language surface and release status, see
> [`NIRQOBA_DOCUMENTATION_FOR_AGENTS.md`](NIRQOBA_DOCUMENTATION_FOR_AGENTS.md)
> and [`readiness.md`](../releases/readiness.md).

**Version audited:** `0.918-beta` (2026-12-01, §0). The body below is the
`0.670-beta` measurement; §0a is the `0.761-beta` correction and §0b the
`0.733-beta` correction.
**Synchronized:** `0.918-beta` (2026-12-01)
**Method (body, `0.670-beta`):** read-only audit of `compiler/lib/Frontend`
(lexer, parser, AST), `compiler/lib/Sema`,
`compiler/include/nirqoba/Common/Type.h`, and `runtime/`, cross-checked against
sixteen probe programs compiled with the shipped compiler. No compiler, runtime
or test file was modified.
**Probe sources:** `build/tmp/14a/*.nrqba` (scratch, not committed).

Rows in the body marked **✔ run** were compiled and executed during that audit;
the printed result is quoted. Rows marked **code** are established from the
implementation without a probe. Anything absent there is absent at `0.670-beta`,
not necessarily today; §0 is the current measurement.

---

## 0. Language surface audit at `0.918-beta` (2026-12-01)

**Method:** read-only audit of the working tree at audit time (HEAD `12b5ae4c`,
plus the TIR/MLIR interface changes then present in the tree). The lexer keyword
table (`compiler/lib/Frontend/Token.cpp`), grammar (`Frontend/Parser.cpp`), type
model (`Common/Type.h`), checker (`Sema/TypeChecker.cpp`), TIR/MLIR lowering, the
diagnostic catalogue and the integration fixture names were read. No compiler,
runtime, test or source file was modified, and nothing was built or executed.
Every claim below is **source- or fixture-derived**, not a probe result.

**Current version:** `0.918-beta` (`CMakeLists.txt:11`), Macro Phase 16e.
**Corpus:** 407 positive and 269 negative integration fixtures.

### 0.1 Short answer

The language is no longer the thin Phase 1 surface described in the body. It has
first-class functions and closures, payload-bearing enums, generics over
structs/enums, interfaces with dynamic dispatch, a value-based error channel
(`Result`, `?`, inline and grouped `attempt`/`fetch_error`), structured
concurrency (`async`/`await`, tasks, channels, streams, locks, timeouts),
ownership qualifiers, CDMM, FFI, modules and a substantial builtin surface.

What it still lacks is **breadth**: generic functions and bounds, real
collections, expression-level pattern matching, a standard library that returns
`Result` from fallible operations, user constructors/destructors, formatter /
LSP / debug-info / package tooling, and fixes for two open runtime defects. The
core model is strong; the product surface is not yet 1.0.

### 0.2 What exists today

| Area | At `0.918-beta` | Evidence |
|---|---|---|
| Literals | Decimal, hex `0x`, binary `0b`, float, char, string, escapes, numeric suffixes; no octal | Lexer |
| Operators | Arithmetic, `**`, unary, `++`/`--`, `&`/`*`, index, member/tuple index, assignment and compound assignment, comparisons, logical, bitwise, shifts, `as`, ternary; no `??`, `?.`, ranges, comma | Parser |
| Control flow | `if`/`else`, `while`, `for`, `do`/`while`, unlabelled `break`/`continue`, `switch` (int, char, bool, string, enum, ADT; exhaustive for closed sets), `goto` + labels, `defer`, blocks, destructuring, `@Nullable` | Fixtures |
| Declarations | `function`, `extern … function`, `struct`, `class` (fields + methods), `enum` (C-style and payload ADT), `interface`/`trait`, `impl … for`, `const`, `module`/`import` (with item alias), `public`/`private` | Parser, fixtures |
| Type model | Scalars, `string`/`string_owned`, fixed/dynamic/owned arrays, array views, owned/shared/managed/raw pointers, tuples, structs, enums, SOA, `Task`/`Channel`/`Stream`/`Mutex`/`Semaphore`, function types, ADTs, generic structs/enums, `@Nullable`, `Result` | `Common/Type.h` |
| Closures | `fn(...) -> T { … }` and `\|...\| -> T { … }`; capture by value or boxed cell; escaping environments go to GC, non-escaping ones stay in frame arenas; capture-free closures degrade to C function pointers | Phase 15, `closure_*` fixtures |
| Interfaces | Non-generic `interface`/`trait`, `impl … for`, dynamic dispatch with implicit `self`, concrete-to-interface coercion. The `0.918-beta` committed surface builds a table per coercion; the working tree at audit time contained a static-vtable (`VtableRef`) and interface-drop path (see 0.6, items 30–33) | Phase 16d, `interface_*` fixtures |
| Error channel | `Result<T,E>`, `Option<T>`, explicit `propagate` (Result/Option, `Into<T>` error conversion), postfix `?`, `panic`/`assert`, inline `attempt expr fetch_error { … }`, grouped `attempt { … } fetch_error { … }`, `resolve`, `fallback`, `is` with payload binding, `error_type` arms, `OR` routing, drop-walk on failure | Phase 14 (`1.055-beta`), `propagate_*` fixtures |
| Concurrency | `async` functions, `await` (standalone or on `Task<T>`), `Task<T>`, `launch`/`launch_io`, `task_scope`, cancellation, `Channel`, `Stream`/`await for`, `Mutex`, `Semaphore`, `with_timeout` | Phases 10–12, `async_*` fixtures |
| Memory | `borrow`/`borrow mut`/`shared`/`owned`/`out`, move checking, `defer`, CDMM stack/arena/pool/GC selection, `memory.*` allocators, SOA, secure memory, mapped files, GC controls | Fixtures |
| FFI | `extern` C functions, C function pointers (`ptr fn(...)`, `ptr function`), string/byte-pointer interop, capture-free closure degradation; no struct-by-value, no variadics | Fixtures, Phase 15 |
| Modules | One `module` per file, `import` with item alias, `--module-path`, private enforcement, cross-module IPO | Fixtures |
| Builtins | ~170 dispatch entries across `memory` (64), `task` (29), `stream` (11), `file` (11), `string` (9), `channel` (9), `mutex` (7), `gc` (6), `semaphore` (6), `string_builder` (4), `socket` (4), `result` (3), `array` (2), `time` (2), `env` (2), `aggregate`/`soa`/`system` (1 each), plus 10 `math` functions. Some `task.__*` names are internal lowering helpers | `TypeChecker.cpp` |
| CLI | `build`, `run`, `check`, `new`, `version`, `help`; `--emit=ast\|layout\|tir\|mlir\|llvm\|llvm-raw\|obj`; `-O0..3`/`Os`/`Oz`; IPO; PGO; target CPU/features; optimization remarks; `--fast-math`; `--inspect-cdmm` | `CLI/Driver.cpp` |
| Tests | 407 positive, 269 negative integration fixtures | `tests/integration` |

### 0.3 Keywords that are usable today

**52 spellings are lexed as keywords; 51 are usable; one (`protected`) is dead.**

| Category | Keywords |
|---|---|
| Declarations | `function`, `struct`, `enum`, `class`, `interface`, `trait`, `const`, `extern`, `public`, `private`, `module`, `import` |
| Statements / control | `let`, `var`, `return`, `if`, `else`, `while`, `for`, `break`, `continue`, `switch`, `case`, `default`, `do`, `goto`, `defer`, `async`, `await` |
| Types | `int`, `string`, `string_owned`, `bool`, `void`, `i8`, `i16`, `i32`, `i64`, `u8`, `u16`, `u32`, `u64`, `byte`, `char`, `f32`, `f64` |
| Literals | `true`, `false` |
| Cast / import alias | `as` |
| Expression | `print`, `fn` (`fn` is a closure/function-type keyword, **not** a function-declaration keyword — declarations use `function`) |

**Contextual keywords** (lex as identifiers, recognised by the parser): `impl`,
`attempt`, `resolve`, `fetch_error`, `fallback`, `is`, `ptr`, `owned`, `shared`,
`borrow`, `mut`, `out`, `soa`, `managed`, `array_view`, `array_view_mut`,
`dynamic_array`, `owned_array`, `owned_ptr`, `owned_array_aligned`, `owned_soa`,
`Nullable`, `uninit`, `null`, `nullptr`, `NULL`, `sizeof`, `with_timeout`,
`task_scope`, `OR`, `in`, `launch`, `launch_io`, `self`, `error_type`, `create`,
`channel`, `stream`, `file`, `socket`, `mutex`, `mapping`, `secure`.

### 0.4 Frequently used keywords that are missing

| Keyword | Common role | Verdict at `0.918-beta` |
|---|---|---|
| `match` | Expression-level pattern matching with guards | **Missing.** `switch` is statement-only; ADT destructuring and `is` cover part of the use case, but there is no match expression, no guards, no ranges, and no binding outside a `switch` arm or `if` condition |
| `loop` | Unconditional loop | Missing; `while (true)` works |
| `type` | Type alias / newtype | Missing; no alias or distinct-type declaration exists |
| `static` | File/global storage | Missing; no global variables or statics |
| `where` | Generic bounds | Missing; no bounds or constraints at all |
| `operator` | Operator overloading | Missing |
| `yield` | Generator / block value | Deliberately replaced by `resolve` inside `attempt` blocks; no general generator |
| `try` / `catch` / `throw` / `finally` | Exception handling | Deliberately replaced by `Result` + `?` + `attempt`/`fetch_error`; no stack unwinding by design |
| `new` / `delete` | Heap construction | Deliberately replaced by `memory.*` allocators and CDMM |
| `namespace` / `using` / `package` | Namespace and package ergonomics | Missing; modules are file-level with `module`/`import` |
| `virtual` / `override` / `abstract` / `final` / `sealed` | Class inheritance control | Deliberately absent; interfaces provide dispatch, but there is no inheritance |
| `constexpr` / `inline` | Compile-time evaluation / inlining control | Missing; `const` folds initializers but is not a general comptime system |
| `ref` | By-reference parameter | Covered by `borrow`, `borrow mut`, `out`, and pointer types |
| `pub` | Public visibility | Covered by `public` |
| `protected` | Protected visibility | **Lexed but unusable** — see 0.6 |

Keywords that exist and are often assumed missing: `async`, `await`, `fn`,
`impl` (contextual), `trait`, `interface`, `enum`, `class`, `do`, `goto`,
`defer`, `switch`, `case`, `default`, `as`.

### 0.5 Crucial gaps blocking a production-ready stable release

Ordered by how much they block ordinary programs, not by implementation cost.

| Priority | Gap | Why it blocks 1.0 |
|---|---|---|
| P0 | **No generic functions, bounds or `where` clauses** | Only structs/enums are generic and monomorphized. Reusable algorithms (`map`, `filter`, sorting, containers) cannot be written once; every element type needs a copy |
| P0 | **No standard collections** | No map, set, list, deque or hash table. Only fixed arrays, `dynamic_array`, array views and SOA. Real programs must build their own containers |
| P0 | **No `match` expression / guards** | `switch` is a statement with constant arms and ADT destructuring; it cannot produce a value, guard an arm, or bind outside a narrow context |
| P0 | **Standard library is narrow** | Strings lack split, case conversion, formatting and code-point iteration; files lack remove/rename/list-dir; sockets lack listen/accept/DNS; math lacks tan/log/exp/random; no JSON, regex or serialization |
| P0 | **Error handling is not universal** | `attempt` accepts only a source-declared `enum Result<T,E>`; the built-in `Result` box is a second representation. Fallible stdlib calls do not uniformly return `Result`, and there is no error-type conversion |
| P0 | **Two open runtime defects** | KD-001 (headerless mark-loss race in full GC) and KD-002 (H0 TLAB performance inversion) are open and unmitigated |
| P0 | **No production tooling** | No formatter, language server, REPL, package manager, test runner, doc generator or debug-info switch; the CLI is compiler-only |
| P1 | **Async is partial** | No `async` methods; state hoisting is limited to scalars, strings and one-word handles (pointer/task/channel/stream/mutex/semaphore); non-`Task` `await` must be a standalone statement; no `select`/`join`/`Future` combinators; no atomics or OS threads |
| P1 | **Interfaces are partial** | No generic interfaces or bounds. The `0.918-beta` committed surface has no interface ownership and builds a table per coercion; the audit-time working-tree fix adds a static table and `__iface_drop`, but only for pointer-initialized interfaces and without field destructors |
| P1 | **No constructors or destructors** | Destruction is compiler-generated only. User resource types cannot define their own teardown, and there is no constructor syntax beyond struct literals and factories |
| P1 | **No type aliases or newtypes** | Long generic spellings cannot be named, and primitive types cannot be made distinct for API safety |
| P1 | **No operator overloading / conversions** | Numeric and container types cannot define arithmetic or comparison; every operation is spelled as a builtin call |
| P1 | **FFI is incomplete** | No struct-by-value parameters or returns, no variadics; C++ interop and binding generation (Phase 14) are not started |
| P1 | **No labelled `break`/`continue`** | Nested loops cannot break the outer loop directly; `goto` is the only escape and is function-scoped |
| P1 | **Platform validation** | Windows x64 is the primary tested target; other targets are not validated by this audit |
| P2 | **No `??`, `?.`, ranges, comma operator** | Ergonomics, not expressiveness; each has a spelling today |
| P2 | **No default arguments, variadics or overloading** | Every call site must spell every argument; no convenience APIs |
| P2 | **No statics/globals, `constexpr`, comptime** | Program-wide constants must be threaded through parameters or rebuilt |
| P2 | **No inheritance** | Interfaces cover dispatch, but classes cannot share state or override behaviour |
| P2 | **`protected` is a dead keyword** | It is lexed and then rejected as a phase gap, so the surface advertises a feature that does not exist |

### 0.6 Every existing hole to plug

Grouped by area. Items 35–36 are tracked as open defects in
`docs/reference/KNOWN_DEFECTS.md`; the rest are source-visible limits or documented phase
boundaries.

**Language and grammar**

1. **`protected` is dead.** It is in the keyword table and in
   `is_reserved_future_keyword`, but `parse_program` accepts only `public` and
   `private`. In statement position it reports `NRQ2100` with "Phase 5", and the
   shared `report_phase_gap` message hard-codes "is not available in Phase 4" —
   two phases that are long past. Implement it or remove it from the keyword set.
2. **No generic functions.** `parse_function` goes from the name straight to
   `(`, so `function f<T>(…)` is a parse error. Only `struct` and `enum` call
   `parse_type_parameter_list`.
3. **No bounds or `where` clauses.** Generic parameters are unconstrained names;
   an operation on `T` is checked only after monomorphization.
4. **No type aliases or newtypes.** There is no `type` declaration or AST node.
5. **No `match` expression.** `switch` is a statement; `case` arms are constants
   or ADT variant patterns; there are no guards, ranges, or-patterns or binding
   outside the arm.
6. **`is` binds only in an `if` condition.** A bare `is` is an ordinary `bool`
   with no payload binding.
7. **No constructors or destructors.** Struct literals and factory functions are
   the only construction path; destruction is entirely compiler-generated.
8. **No operator overloading or user-defined conversions.**
9. **No labelled `break`/`continue`.** `parse_break`/`parse_continue` consume
   only the keyword and `;`.
10. **`goto` is function-scoped** and cannot cross an `attempt` block boundary or
    jump over a declaration.
11. **No default arguments, variadics or function overloading.**
12. **No `??`, `?.`, range or comma operators.** `->` is now consumed by closure
    syntax, so the old "tokenized but unused" defect is closed.
13. **No statics/globals, `static`, `constexpr` or general comptime evaluation.**
    `const` folds an initializer but is not a compile-time execution model.
14. **No inheritance.** `class` holds fields and methods only; `impl` supplies
    interface methods, not inherent methods on structs.

**Error handling**

15. **Two `Result` representations coexist.** `attempt` requires a
    source-declared `enum Result<T,E>`; the built-in `Type::result_type` box is a
    different representation and is rejected by `attempt`.
16. **Error conversion is explicit and non-generic.** `propagate` converts a
    differing Result error type only when a unique non-generic
    `impl Into<Target> for Source` with `function into()` returning `Target`
    exists. Postfix `?` still performs no conversion. Generic error-conversion
    impl templates and automatic/implicit error conversion are not supported.
17. **Payload and `error` bindings are views.** Moving out of them or destroying
    them is not supported, because the `Result` value remains the owner.
18. **Grouped blocks have no error-type annotation.** The block's error type is
    inferred only from its own `attempt <expr>` statements; an empty handler is a
    diagnostic rather than an annotation-driven check.
19. **Mixed inline/grouped arms are rejected.** An inline `attempt` whose arm
    falls through is still an error, while a grouped statement arm may fall out.
20. **`resolve`/`fallback` share one slot.** An owned aggregate produced on
    several paths is not released separately per path, because the slot is
    written only on the path that reaches the merge.
21. **`fallback` must be the last statement in an arm.** An arm cannot compute
    after yielding.
22. **No `goto` inside a grouped block.**
23. **A fallible call hidden inside another expression** is caught by the
    ordinary type rule, not by the explicit-failure-point diagnostic.

**Async and concurrency**

24. **No `async` on class methods.** The desugaring rejects a leading `self`
    parameter with `NRQ3039`.
25. **State hoisting is limited.** Parameters and top-level bindings must be a
    scalar, a string or a one-word handle (pointer/task/channel/stream/mutex/
    semaphore) to survive an `await`; aggregates, owned values and resource
    handles cannot cross a suspension point.
26. **Non-`Task` `await` must be a standalone statement** in an `async` body.
    `await` in an arbitrary value position requires a `Task<T>` handle
    (`NRQ3038`).
27. **No `select`, `join`, `Future` combinators or task groups** beyond
    `task_scope` and `with_timeout`.
28. **No atomics or OS threads exposed.** Concurrency is coroutine tasks,
    channels, streams, mutexes and semaphores only.
29. **Cancellation and timeout are scope-based.** There is no per-task timeout
    handle beyond `with_timeout(ms) { … }`.

**Interfaces**

30. **Interface tables and drop are in flux.** The committed surface materializes
    a table per coercion. The working tree at audit time added `OpKind::VtableRef`
    (one static table per implementation) and `__iface_drop`; that change was
    uncommitted at audit time, had no fixtures, and is not counted as part of
    the `0.918-beta` baseline above.
31. **An interface cannot be returned from a frame that owns its object.** The
    object must already outlive the return.
32. **Interface-typed parameters are not implicitly converted at a dispatch
    call.** The caller must pass an interface-shaped value.
33. **Interface ownership is incomplete.** The audit-time `__iface_drop` calls
    `memory.deallocate(self)` but does not run the concrete type's field
    destructors; a borrowed pointer would be deallocated as if owned, and a
    value-initialized interface registers no drop at all. Uncommitted and
    unverified.
34. **No generic interfaces or bounds.**

**Memory and runtime**

35. **KD-001: headerless mark-loss race** in full collections (open,
    unmitigated). See `docs/reference/KNOWN_DEFECTS.md`.
36. **KD-002: H0 TLAB performance inversion** and refill overhead (open,
    unmitigated).
37. **`dynamic_array` cannot be embedded in an array or tuple** because element
    destruction is not implemented; the checker rejects it explicitly.
38. **`shared ptr` cycles are refcounted, not collected.** The collector reclaims
    managed cycles; a shared cycle stays alive until its count is broken.
39. **No user destructors**, so resource-bearing user types depend entirely on
    compiler drop rules.
40. **Arena eligibility excludes owned text, containers, shared/managed
    references and resource handles**; such values cannot live in a bulk-release
    arena.

**FFI**

41. **No struct-by-value parameters or returns.** An extern parameter takes the
    struct's parts or a pointer to its buffer.
42. **No variadics.**
43. **Capturing closures cannot degrade to C function pointers**; only
    capture-free closures and named functions can be passed to C-FFI.
44. **C++ interop and binding generation are not started** (Phase 14 of the
    roadmap).

**Standard library**

45. **No map, set, list, deque or hash table.** Only arrays, views,
    `dynamic_array` and SOA.
46. **Strings are byte-oriented and thin.** No split, case conversion, format,
    code-point iteration or pattern matching; `string` has 9 dispatch entries.
47. **Files lack remove, rename, list-directory and metadata operations.**
    `file.*` has open/read/read_text/read_text_owned/write/append_text/exists/
    close/free_text/text_live_count.
48. **Sockets are client-only in the surface:** connect/send/receive/close; no
    listen/accept/DNS.
49. **Math is 10 functions:** `abs`, `sqrt`, `sin`, `cos`, `floor`, `ceil`,
    `round`, `pow`, `min`, `max`; no `tan`, inverse trig, `log`, `exp` or random.
50. **Time is `time.now` and `time.cycles` only**; no formatting or calendar.
51. **No JSON, regex, serialization or CLI flag parser.**

**Tooling and diagnostics**

52. **No formatter, LSP, REPL, package manager, test runner, doc generator or
    debug-info flag.** The CLI is `build`/`run`/`check`/`new`/`version`/`help`.
53. **Whole-program compilation per invocation**; there is no documented
    incremental or cached build story.
54. **Diagnostic names lag implementation.** `NRQ3040` is still named
    `kClosureNotLowered`, but now reports "a closure body must be a block"; the
    name describes a limitation that no longer exists. `NRQ2100` is still named
    `kNotImplementedInPhase1`, although it is the generic phase-gap code.
55. **`is_reserved_future_keyword` lists keywords that are implemented**
    (`if`, `while`, `for`, `break`, `continue`, `struct`, `module`, `import`,
    `public`, `private`, `fn`). It is only consulted after the real handlers, so
    it is harmless today but is stale as a specification.
56. **`report_phase_gap` hard-codes "is not available in Phase 4"** and
    `phase_for_keyword` maps `protected` to "Phase 5". Both messages are stale
    for a 0.918-beta compiler and mislead a user about what is missing.

### 0.7 Rows in the body that `0.918-beta` makes stale

| Body location | Body says | At `0.918-beta` |
|---|---|---|
| §1.2 keywords | `async`, `await`, `fn` are reserved and reported as a phase gap; `do`, `goto`, `enum`, `class`, `trait`, `interface` do not exist | All are usable. Only `protected` is still a phase gap |
| §2.2 `->` | Tokenized but unused | Consumed by closure return types (`fn(...) -> T`) |
| §3 statements | `do … while`, `goto`, `switch` absent; no labels | All exist, plus ADT destructuring in `switch` and labels for `goto` |
| §4.2 functions | No generics, function pointers, closures, methods | Generic structs/enums, function types, closures and class methods all exist; generic **functions** are still absent |
| §4.3 structs | Fields only | Still true for inherent methods, but `impl Interface for Struct` adds interface methods |
| §5 type system | No function type, no ADTs, no generics | `TypeKind::Function`, `TypeKind::Adt`, generic structs/enums, SOA, tasks/channels/streams |
| §5.7 `Result` | One `Result<T,E>` struct | Also a source-declared `enum Result<T,E>` accepted by `attempt` |
| §8 error handling | `Result` + `?` only | Explicit `propagate` for Result/Option with `Into<T>` conversion, postfix `?`, inline and grouped `attempt`/`fetch_error`, `resolve`, `fallback`, `is`, drop-walk |
| §10 blockers B1–B10 | Closures, generics, interfaces, async, channels listed as future work | All delivered in Phases 10–16; the remaining blockers are the ones in 0.5, not the old B-list |

### 0.8 What is genuinely solid at `0.918-beta`

- A real ownership model: `borrow`/`borrow mut`/`shared`/`owned`/`out`, move
  checking, resource domains and deterministic `defer` cleanup.
- CDMM: automatic stack/arena/pool/GC selection with per-site inspection
  (`--inspect-cdmm`), plus secure and mapped memory.
- First-class functions with capture analysis, GC/arena placement and C-FFI
  degradation.
- Payload ADTs with exhaustive `switch`, `is` binding and tag-switched drop
  walks.
- Interfaces with real dynamic dispatch and validated `impl` blocks.
- A value-based error channel with grouped blocks and a failure-path drop walk
  that replaces stack unwinding.
- Structured concurrency with cancellation, channels, streams, locks and
  timeouts.
- A working module system with private enforcement and cross-module IPO.
- A broad builtin surface for memory, files, sockets, GC and math.

The foundation is a systems language with a strong memory and concurrency model.
The 1.0 work is now in **breadth and productization**: generic functions and
bounds, collections, pattern matching, a `Result`-based standard library,
constructors/destructors, tooling, and the two open runtime defects.

---

## 0a. Status at `0.761-beta`

The audit body is the `0.670-beta` measurement and §0b is the `0.733-beta`
correction. This section was the current answer at `0.761-beta` wherever those
two disagreed: Phase 10 added declarations, control flow and coroutines, and
every row names the fixture that shows it at `0.761-beta`. §0 supersedes it.

### 0a.1 Added by Phase 10 (`0.739-beta` -> `0.761-beta`)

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

### 0a.2 Rows in the body that Phase 10 makes stale

| Body location | Body says | At `0.761-beta` |
|---|---|---|
| §1.2 keywords | `async` and `await` are reserved and reported as a phase gap; `do`, `goto`, `enum`, `class`, `trait`, `interface` do not exist as keywords | All eight are keywords. Only `protected` and `fn` are still reserved-and-reported |
| §3 statements | `do … while` absent, `goto` absent, "no label syntax" | All three land in `0.739-beta`; `break`/`continue` still take no label, the label syntax is a `goto` target |
| §3 `switch` row | integer, `char`, `bool` and `string` subjects | Also enum subjects, and a closed value set must be exhaustive |
| §4.1 declarations | `struct`, functions, `extern` | Also `enum` and `class`; `trait` and `interface` parse and are rejected by name |
| §4.2 functions | no methods | True of structs: a `class` is what declares methods, flattened to `Class_method(self, …)` |
| §0.3 interfaces and traits | out of scope, absent | Out of scope still, but a declared construct rejected with `NRQ3036` |

### 0a.15 Rows superseded at `0.784-beta`

| Body says | At `0.784-beta` |
|---|---|
| cancellation and executors are not implemented | `task_scope`, `launch`, `Task<T>`, cancellation and the lazy scheduler land in `0.777-beta` |
| no executor or `Future` type | `Task<T>` plus `await`; `launch`/`launch_io` supply the executor |
| no coordination primitives | `Channel<T>`, `Stream<T>`, `Mutex`, `Semaphore`, `with_timeout` land in `0.784-beta` |

### 0a.3 Deliberate limits of the coroutine lowering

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
was the current answer at `0.733-beta` wherever the two disagreed; §0 and §0a
supersede it. Each entry names the fixture or probe that shows the behavior at `0.733-beta`.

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
- `propagate value` is the explicit propagation form. For a `Result<T, E>`, `Ok`
yields its payload and `Err` returns from the enclosing `Result`-returning
function after every live `defer`, automatic cleanup, user `Drop` and CDMM region
exit runs in LIFO order. If the enclosing error type differs, a unique
`impl Into<TargetError> for E { TargetError function into(); }` converts the
error; a missing or ambiguous impl is a diagnostic. For an `Option<T>`, `Some`
yields its payload and `None` returns `Option.None` from an `Option`-returning
function through the same cleanup path. `propagate` always targets the enclosing
function, even inside `attempt` groups or nested blocks, and is rejected in
`comptime` functions. The operand is a call or binding and a binding is consumed.
- Postfix `value?` keeps its original rules: it continues with the payload or
returns the error from an enclosing `Result` function whose error type matches
exactly. It is Result-only, applies to a call (`call()?`) or binding
(`outcome?`), and consumes the binding. `?` and `propagate` share one Result enum
and one cleanup path; `?` remains supported without semantic change.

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
70. What remains is breadth: explicit `propagate` supports `Option` and
`Into<T>` error conversion, while postfix `?` intentionally keeps its exact-type
Result-only rule; there is still no implicit conversion and the standard library
does not yet return `Result` from every operation that can fail. See
`docs/language/propagation.md`.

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
