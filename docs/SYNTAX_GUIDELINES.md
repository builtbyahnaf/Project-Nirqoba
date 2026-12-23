<a id="nirqoba-syntax-guidelines--complete-language-reference"></a>
# Nirqoba Syntax Guidelines: Complete Language Reference

> **Release:** `1.0-stable` (Phase 19, LLVM/MLIR 23.1.4)  
> **Audience:** Human Developers & AI Coding Agents  
> **Companion Drop-In File:** [docs/CODING_AGENTS.md](CODING_AGENTS.md) | **Implementation & Operations Companion (`1.0-stable`):** [docs/NIRQOBA_DOCUMENTATION_FOR_AGENTS.md](NIRQOBA_DOCUMENTATION_FOR_AGENTS.md)  
> **Graphics References:** [docs/win32-api-reference.md](win32-api-reference.md) | [docs/vulkan-reference.md](vulkan-reference.md)  
> **Verification Status:** Every grammar rule, standard library signature, Win32 & Vulkan binding, diagnostic code, and reference program in this document is verified against the `1.014-beta` compiler (`742/742` unit tests, `1,149/1,149` integration & memory-model tests).

---

## How to Navigate This Reference

- **New to Nirqoba or writing code right now?** Start with **[Part 0: Quick-Reference Syntax Cheat Sheet](#part-0)** and **[Part 25: AI Agent Verification Checklist](#part-25)**.
- **Looking up a specific construct?** Use the **Master Table of Contents** below or search by anchor (`#part-0` through `#part-25`).
- **Debugging a compiler error?** Jump directly to **[Part 21: Complete Diagnostic Code Catalog (`NRQ1005`–`NRQ5014`)](#part-21)**.
- **Need a real, compiler-verified example?** Browse **[Part 22: Compiler-Verified Reference Corpus](#part-22)** or **[Part 19: Complete Standard Library Reference](#part-19)**.
- **Migrating from Rust, C++, Python, TypeScript, or Go?** See **[Part 23: Cross-Language Migration & Anti-Patterns](#part-23)**.

---

## Master Table of Contents

- **[Part 0: Quick-Reference Syntax Cheat Sheet](#part-0)**
  - [0.1 Core Syntax at a Glance](#s0-1)
  - [0.2 Top 12 Syntax Rules That Prevent 95% of Errors](#s0-2)
- **[Part 1: Lexical Structure, Source Files, and Complete Keyword Reference](#part-1)**
  - [1.1 Source File Encoding & Extension](#s1-1)
  - [1.2 Whitespace and Comments](#s1-2)
  - [1.3 Identifiers & Naming Conventions](#s1-3)
  - [1.4 Complete Hard & Aliased Keyword Table](#s1-4)
  - [1.5 Contextual Keywords & Compiler Attributes](#s1-5)
  - [1.6 Punctuators & Multi-Character Tokens](#s1-6)
- **[Part 2: Literals, Escape Sequences, and Constant Expressions](#part-2)**
  - [2.1 Integer Literals](#s2-1)
  - [2.2 Floating-Point Literals](#s2-2)
  - [2.3 Character Literals](#s2-3)
  - [2.4 String Literals & Escape Sequences](#s2-4)
  - [2.5 Boolean Literals](#s2-5)
  - [2.6 Compile-Time Constant Expressions (`const`)](#s2-6)
  - [2.7 Compile-Time Functions, `static_assert`, and Introspection](#s2-7)
- **[Part 3: Complete Primitive & Quantized Type System](#part-3)**
  - [3.1 Standard & Machine-Word Integer Types](#s3-1)
  - [3.2 Sub-Byte, Non-Power-of-2, and 1.58-Bit Ternary Types](#s3-2)
  - [3.3 Floating-Point & Quantized Floating-Point Types](#s3-3)
  - [3.4 Non-Numeric Primitive Types](#s3-4)
  - [3.5 Explicit Cast Rules (`as`)](#s3-5)
- **[Part 4: Variables, Mutability, Scoping, and `register` Bindings](#part-4)**
  - [4.1 Grammar](#s4-1)
  - [4.2 `register` Bindings (Pure-SSA Guarantee)](#s4-2)
  - [4.3 Definite Assignment, Shadowing, and Lexical Scope](#s4-3)
- **[Part 5: Operators, Precedence, Associativity, and Operator Traits](#part-5)**
  - [5.1 Complete Operator Precedence Table (Highest to Lowest)](#s5-1)
  - [5.2 Short-Circuiting & Ternary vs Postfix `?` Disambiguation](#s5-2)
  - [5.3 Operator Traits (`Add`, `Sub`, `Eq`)](#s5-3)
- **[Part 6: Expressions, Statements, and Control Flow](#part-6)**
  - [6.1 `if` / `else if` / `else`](#s6-1)
  - [6.2 Loops: `while`, `for`, `do-while`, `break`, `continue`](#s6-2)
  - [6.3 `switch` Statement (No Fallthrough, Exhaustive on Closed Types)](#s6-3)
  - [6.4 `match` Expression (Pattern Matching + Guards)](#s6-4)
  - [6.5 `defer` Statements (LIFO Deterministic Cleanup)](#s6-5)
  - [6.6 `goto` and Labels](#s6-6)
- **[Part 7: Functions, Recursion, Function Types, and Closures](#part-7)**
  - [7.1 Function Declarations](#s7-1)
  - [7.2 Function Types (`fn(...) -> T`)](#s7-2)
  - [7.3 Closures & Capture Semantics](#s7-3)
- **[Part 8: Compound Data Types: Arrays, Tuples, Pointers, and Views](#part-8)**
  - [8.1 Fixed-Size Arrays (`T[N]`)](#s8-1)
  - [8.2 Packed Sub-Byte Arrays (`int4[N]`, `uint4[N]`, `t1[N]`)](#s8-2)
  - [8.3 Tuples (`(T1, T2, ...)`)](#s8-3)
  - [8.4 Pointers (`ptr T`, `&x`, `*p`, Indexing)](#s8-4)
  - [8.5 Borrowed Slice Views (`array_view<T>`)](#s8-5)
- **[Part 9: Structs, Memory Layout, and `@repr(C)`](#part-9)**
  - [9.1 Struct Declaration & Instantiation](#s9-1)
  - [9.2 Field Reordering, Padding, and `--emit=layout`](#s9-2)
  - [9.3 Owning Fields & Dynamic Field Reallocation](#s9-3)
- **[Part 10: Classes and OOP Encapsulation](#part-10)**
  - [10.1 Class Declarations, Visibility, and `static` Constructors](#s10-1)
  - [10.2 Generic Classes & Async Class Methods](#s10-2)
- **[Part 11: Enums, Algebraic Data Types (ADTs), and Pattern Matching](#part-11)**
  - [11.1 Unit Enums & Explicit Discriminants](#s11-1)
  - [11.2 Payload Enums (Tagged Unions / ADTs)](#s11-2)
  - [11.3 Destructuring & Ownership in `match`](#s11-3)
- **[Part 12: Generics, Type Aliases, Interfaces, `impl`, and `Drop`](#part-12)**
  - [12.1 Lazy Monomorphization & `where` Bounds](#s12-1)
  - [12.2 Interfaces & Dynamic Dispatch Vtables](#s12-2)
  - [12.3 Deterministic Destructors (`impl Drop for T` & `drop.in_place<T>`)](#s12-3)
- **[Part 13: Error Handling: `Result`, `Option`, `propagate`, `?`, and `attempt`](#part-13)**
  - [13.1 `Option<T>` and `Result<T, E>`](#s13-1)
  - [13.2 Error Propagation (`propagate` and `?`)](#s13-2)
  - [13.3 Single-Expression `attempt ... fetch_error`](#s13-3)
  - [13.4 Grouped `attempt { ... resolve ... } fetch_error`](#s13-4)
- **[Part 14: Memory Model & Compiler-Driven Memory Management (CDMM)](#part-14)**
  - [14.1 Ownership Categories](#s14-1)
  - [14.2 Move Semantics & Use-After-Move Prevention](#s14-2)
  - [14.3 Borrow Checker Rules](#s14-3)
  - [14.4 Escape Analysis, Stack Promotion & `--inspect-cdmm`](#s14-4)
- **[Part 15: Explicit Allocators, Arenas, Pools, and Opt-In GC](#part-15)**
  - [15.1 Core `memory.*` Primitives](#s15-1)
  - [15.2 Tracked Arenas and Pools](#s15-2)
  - [15.3 Opt-In Generational Incremental GC (`gc.*`)](#s15-3)
- **[Part 16: Concurrency & Asynchronous Programming](#part-16)**
  - [16.1 `async` Functions, `Task<T>`, `launch`, `launch_io`, and `await`](#s16-1)
  - [16.2 Combinators: `task.join`, `task.select`, and `with_timeout`](#s16-2)
  - [16.3 Typed Channels (`Channel<T>`) & Async Streams (`await for`)](#s16-3)
  - [16.4 Coroutine-Safe Synchronization (`Mutex` & `Semaphore`)](#s16-4)
- **[Part 17: Modules, Visibility, and `Nirqoba.toml` Projects](#part-17)**
  - [17.1 `module` and `import` Declarations](#s17-1)
  - [17.2 Project Manifest (`Nirqoba.toml`)](#s17-2)
- **[Part 18: C Foreign Function Interface (FFI)](#part-18)**
  - [18.1 `extern "C"` Declarations & Variadics (`...`)](#s18-1)
  - [18.2 `@repr(C)` Structs & ABI Rules](#s18-2)
- **[Part 19: Complete Standard Library (`lib/std/`) & Built-In Intrinsics Reference](#part-19)**
  - [19.0 Built-In Compiler Intrinsics (No `import` Required)](#s19-0)
  - [19.1 `lib/std/collections/list.nrqba` (`import list;`)](#s19-1)
  - [19.2 `lib/std/collections/hashmap.nrqba` (`import hashmap;`)](#s19-2)
  - [19.3 `lib/std/collections/set.nrqba` (`import set;`)](#s19-3)
  - [19.4 `lib/std/collections/text_map.nrqba` (`import text_map;`)](#s19-4)
  - [19.5 `lib/std/string.nrqba` (`import string;`)](#s19-5)
  - [19.6 `lib/std/file.nrqba` (`import file;`)](#s19-6)
  - [19.7 `lib/std/env.nrqba` (`import env;`)](#s19-7)
  - [19.8 `lib/std/option.nrqba` (`import option;`)](#s19-8)
  - [19.9 `lib/std/result.nrqba` (`import result;`)](#s19-9)
  - [19.10 `lib/std/time.nrqba` (`import time;`)](#s19-10)
  - [19.11 `lib/std/random.nrqba` (`import random;`)](#s19-11)
  - [19.12 `lib/std/terminal.nrqba` (`import terminal;`)](#s19-12)
  - [19.13 `lib/std/math.nrqba` (`import math;`)](#s19-13)
  - [19.14 `lib/std/fs.nrqba`, `env`, `path`, `glob`, `process` — System Programming (`import fs;`)](#s19-14)
  - [19.15 `lib/win32/` Native Windows App & 2D Game Engine Foundation](#s19-15)
  - [19.16 `lib/std/math3d.nrqba` (`import math3d;`)](#s19-16)
  - [19.17 `lib/vulkan/` Hardware-Accelerated 3D Foundation](#s19-17)
- **[Part 20: Compiler CLI, Optimization Pipelines, and `--debug` LLVM Translation](#part-20)**
  - [20.1 Subcommands & Common Workflows](#s20-1)
  - [20.2 `--debug` vs `--debug-enabled`](#s20-2)
  - [20.3 Optimization, IPO, PGO, Target & Inspection Flags](#s20-3)
- **[Part 21: Complete Diagnostic Code Catalog (`NRQ1005`–`NRQ5014`)](#part-21)**
  - [21.1 Master Diagnostic Table](#s21-1)
  - [21.2 Enabling Rust-Style Debug Diagnostics (`= help:`)](#s21-2)
  - [21.3 Compiler-Verified Anti-Pattern & Rejection Gallery](#s21-3)
- **[Part 22: Compiler-Verified Reference Corpus & Idiomatic Cookbook](#part-22)**
  - [22.1 Numerics, Custom Bit-Widths, Quantization & `register`](#s22-1)
  - [22.2 Control Flow, `switch`, `match`, `defer` & `goto`](#s22-2)
  - [22.3 Structs, Layout, Classes & OOP Encapsulation](#s22-3)
  - [22.4 Generics, Interfaces, `impl`, Operator Traits & `Drop`](#s22-4)
  - [22.5 Error Handling (`Result`, `Option`, `?`, `attempt`)](#s22-5)
  - [22.6 Standard Library: Collections, Strings, Files & Environment](#s22-6)
  - [22.7 Closures & First-Class Functions](#s22-7)
  - [22.8 Asynchronous Concurrency, Channels, Streams, Mutex & Timeouts](#s22-8)
  - [22.9 C Foreign Function Interface (FFI), `@repr(C)` & Variadics](#s22-9)
  - [22.10 Hybrid Memory Model, Arenas, Pools & CDMM Ownership](#s22-10)
  - [22.11 Memory-Model Contract Suite (`tests/memory_model/`)](#s22-11)
- **[Part 23: Cross-Language Migration & Anti-Patterns](#part-23)**
  - [23.1 Coming from Rust](#s23-1)
  - [23.2 Coming from C / C++](#s23-2)
  - [23.3 Coming from Python / TypeScript / Go](#s23-3)
- **[Part 24: Consolidated EBNF Grammar Reference](#part-24)**
- **[Part 25: AI Agent Pre-Output Verification Checklist](#part-25)**

---

<a id="part-0"></a>
## Part 0: Quick-Reference Syntax Cheat Sheet

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Next: Part 1: Lexical Structure](#part-1)

This cheat sheet gives humans and AI coding agents an instant 60-second overview of Nirqoba `1.0-stable` syntax. Every construct below is valid in the `1.0-stable` compiler.

<a id="s0-1"></a>
### 0.1 Core Syntax at a Glance

| Construct | Canonical Nirqoba Syntax | Notes |
|---|---|---|
| Source extension | `.nrqba` | Never `.nrq` or `.nq` (`NRQ5007`) |
| Entry point | `int function main() { return 0; }` or `void function main() { }` | `main` takes no parameters; use `import env; env.args()` for CLI args |
| Immutable binding | `let x = 42;` or `let int x = 42;` | Type annotation goes **before** variable name |
| Mutable binding | `var count = 0;` or `var int count = 0;` | Reassignable; parameters are implicitly mutable |
| Compile-time constant | `const int MAX = 100;` | Evaluated at compile time (`NRQ3019` if non-constant) |
| Pure-SSA register binding | `register let base = 40;` / `register var i = 0;` | `register` precedes `let`/`var`; forbids `&` and escaping capture |
| Function declaration | `int function add(int a, int b) { return a + b; }` | Return type comes **before** `function` keyword |
| Public function | `public int function area(int w, int h) { return w * h; }` | Visibility modifier precedes return type |
| Generic function | `T function id<T>(T value) { return value; }` | Type parameters follow function name |
| Generic bounds | `T function max_of<T>(T a, T b) where T: Comparable { ... }` | `where` clause follows parameter list |
| Generic value parameter | `T function first<T, const N: int>(T[N] values) { ... }` | `const N: int` is a compile-time integer usable as a fixed-array length; calls supply `<T, N>` |
| Explicit cast | `x as double`, `n as int4`, `c as int` | **No implicit numeric widening or narrowing** |
| Print built-in | `print(value);` | Accepts scalars, `bool`, `char`, `string`, `string_owned` |
| Fixed array | `var int[4] arr = [1, 2, 3, 4];` | Type `[N]` precedes variable name |
| Packed sub-byte array | `var int4[4] nibs = [1 as int4, 2 as int4, 3 as int4, 4 as int4];` | 2 `int4` per byte; 4 `t1` per byte |
| Tuple | `let (int, string) pair = (1, "ok");` / `pair.0`, `pair.1` | 0-indexed field access |
| Pointer & address-of | `var ptr int p = &x;`, `*p = 10;` | `ptr T` (never `T*`); `&x` takes address |
| Borrowed pointer param | `borrow ptr List<T> list`, `borrow mut ptr List<T> list` | Passed with `&list` |
| Borrowed slice view | `let view = memory.array_view<int>(arr, 0, len);` | `borrow array_view<T>`, `borrow mut source array_view<T>` |
| Struct | `struct Point { public int x; public int y; }` | Value semantics by default; `@repr(C)` for C ABI |
| Struct literal | `Point { x: 1, y: 2 }` | Named field initializer |
| Class (OOP) | `class Account { private int balance; public static function new(...) -> Account { ... } }` | Supports `public`/`private`/`protected`, `static`, implicit `self` |
| Enum / ADT | `enum Shape { Circle(int), Rect(int, int), Point }` | Variants accessed as `Shape.Circle(r)` |
| Match expression | `match s { Shape.Circle(r) if r > 5 => ..., Shape.Point => 0 }` | Expression returning a value; must be exhaustive |
| Switch statement | `switch (v) { case 1: ... default: ... }` | Statement; no fallthrough; exhaustive for `bool`/`enum` |
| Interface | `interface Sized { int function size(); }` | Implemented via `impl Sized for T { ... }` |
| Generic impl & Drop | `impl<T> Drop for List<T> { void function drop() { ... } }` | Deterministic destructor; `self` is implicit |
| Operator traits | `impl Add for Meters { Meters function add(Meters rhs) { ... } }` | `Add`, `Sub`, `Eq` |
| Closure | `let f = fn (x: int) -> int { return x + 1; };` or `\|x: int\| -> int { return x + 1; }` | Function type: `fn(int) -> int` |
| Explicit error propagation | `let v = propagate fallible();` | Propagates a Result error (with optional `Into<T>` conversion) or Option absence |
| Postfix result propagation | `let v = fallible()?;` | Result-only, exact-error-type shorthand kept compatible |
| Ternary conditional | `cond ? a : b` | Right-associative; short-circuits untaken branch |
| Attempt error block | `let v = attempt call() fetch_error { error_type E1 OR E2: fallback 0; };` | Structured exhaustive error recovery |
| Grouped attempt | `let v = attempt { let a = attempt f(); resolve a + 1; } fetch_error { ... };` | Multi-step error handling with `resolve` |
| Defer cleanup | `defer memory.deallocate(buf);` | LIFO execution on lexical scope exit / return / break / continue |
| Async & concurrency | `async int function f() { ... }`, `task_scope { Task<int> t = launch f(); int r = await t; }` | Structured concurrency with `Channel<T>`, `Mutex`, `Semaphore`, `with_timeout` |
| C FFI | `extern "C" int32 function printf(ptr byte fmt, ...);` | Supports `@repr(C)` structs and `...` variadics |
| Module & import | `module math_util;`, `import list;`, `import env;` | File name matches module name (`<name>.nrqba`) |

<a id="s0-2"></a>
### 0.2 Top 12 Syntax Rules That Prevent 95% of Errors

1. **Return type BEFORE `function`**: Write `int function foo(int x)`, **never** `function foo(x: int) -> int` or `fn foo(x: int) -> int`.
2. **Type BEFORE variable name**: Write `let int x = 5;` or `var string s = "hi";` (or inferred `let x = 5;`), **never** `let x: int = 5;`. *(Exception: closure parameter lists use `x: int`, e.g., `fn (x: int) -> int`.)*
3. **`register` BEFORE `let`/`var`**: Write `register var i = 0;` or `register let k = 10;`, **never** `var register int i = 0;`.
4. **Explicit `as` casts for ALL numeric conversions**: `int`, `int32`, `int64`, `uint`, `float`, `double`, `int4`, `t1` never implicitly convert to each other. Always cast explicitly (`x as double`, `1 as int4`).
5. **No implicit `self` parameter in `impl` / `class` methods**: Inside `impl` or `class`, write `int function get() { return self.value; }`: `self` is bound automatically.
6. **Pointer syntax is `ptr T`, not `T*`**: Write `var ptr int p = &x;`, `borrow ptr List<int> xs`, `borrow mut ptr List<int> xs`.
7. **Standard collections use module functions, not OOP dot methods**:
   - `import list;` -> `list.list_new<T>(cap)`, `list.list_push<T>(&xs, val)`, `list.list_get<T>(&xs, i)`, `list.list_len<T>(&xs)`.
   - `import hashmap;` -> `hashmap.map_new<K, V>(cap)`, `hashmap.map_put<K, V>(&m, k, h, v)`, `hashmap.map_get<K, V>(&m, k, h)`.
   - `import set;` -> `set.set_new<T>(cap)`, `set.set_add<T>(&s, v, h)`, `set.set_contains<T>(&s, v, h)`.
8. **Enum variants use `.` (dot), static class methods use `.` or `::`**: `Shape.Circle(5)`, `option.Option<int>.Some(42)`, `result.ok(10)`, `Account.new(10, 5)` or `Account::new(10, 5)`.
9. **Parentheses are required around `if`, `while`, `for`, `switch` conditions**: `if (x > 0) { ... }`, `while (i < n) { ... }`, `switch (code) { ... }`. (`match` does NOT require parentheses: `match value { ... }`.)
10. **Semicolons terminate all statements, `let`/`var`/`const` declarations, `return`, `defer`, `type` aliases, and `extern` declarations**: including `match` expressions used as initializers (`let x = match v { ... };`).
11. **`string` is borrowed; `string_owned` is owned**: Functions that construct new text return `string_owned`; `"" + borrowed_str` creates an owned copy.
12. **Every file is `.nrqba` and every non-`void` function must return on all control paths** (`NRQ3006`).

---

<a id="part-1"></a>
## Part 1: Lexical Structure, Source Files, and Complete Keyword Reference

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 0](#part-0) | [Next: Part 2: Literals & Constants](#part-2)

<a id="s1-1"></a>
### 1.1 Source File Encoding & Extension

- **File extension:** Every Nirqoba source file **must** end with `.nrqba`. Passing any other extension to `nirqoba build`, `nirqoba run`, or `nirqoba check` fails immediately with diagnostic `NRQ5007`.
- **Encoding:** Source files are UTF-8 encoded. String literals and comments may contain arbitrary UTF-8 code points.
- **Empty files:** A source file containing zero non-trivia tokens (only whitespace and/or comments) is rejected by the lexer with `NRQ1005`.
- **Line endings:** Both LF (`\n`) and CRLF (`\r\n`) are accepted identically.

<a id="s1-2"></a>
### 1.2 Whitespace and Comments

Whitespace characters (`' '`, `'\t'`, `'\r'`, `'\n'`) separate tokens and have no syntactic significance. Nirqoba is brace-delimited and semicolon-terminated; indentation never affects semantics.

Two comment styles are supported:

```nirqoba
// Single-line comment: runs until the next newline or end of file.

/* Block comment: spans one or more lines.
   Block comments do NOT nest; the first closing token ends the comment. */
```

An unclosed `/*` block comment reaching EOF produces `NRQ1007` (`unterminated block comment`).

<a id="s1-3"></a>
### 1.3 Identifiers & Naming Conventions

```ebnf
Identifier ::= IdentifierStart IdentifierContinue*
IdentifierStart    ::= [A-Za-z_]
IdentifierContinue ::= [A-Za-z0-9_]
```

- Identifiers are **case-sensitive** (`Count` and `count` are distinct symbols).
- Hard keywords cannot be used as variable, struct, or module names.
- Note on `var` as a function name: `var` is allowed contextually as a function name and qualified member call (specifically to support `env.var(name)` in `lib/std/env.nrqba`), while remaining a hard keyword for local variable declarations.

**Recommended Nirqoba Naming Conventions:**

| Entity | Convention | Example |
|---|---|---|
| Modules & files | `snake_case` | `module text_map;`, `text_map.nrqba` |
| Functions & methods | `snake_case` | `list_push`, `calculate_area`, `to_upper` |
| Local variables & fields | `snake_case` | `total_count`, `modified_time` |
| Constants | `SCREAMING_SNAKE_CASE` | `const int MAX_RETRIES = 5;` |
| Structs, Classes, Enums, Interfaces | `PascalCase` | `HashMap`, `FileError`, `Account`, `Sized` |
| Enum variants | `PascalCase` | `Option.Some`, `Result.Err`, `Shape.Circle` |
| Type parameters | Single uppercase or `PascalCase` | `T`, `K`, `V`, `E` |

<a id="s1-4"></a>
### 1.4 Complete Hard & Aliased Keyword Table

Every token keyword defined in `compiler/include/nirqoba/Frontend/Token.h`:

| Keyword | Classification | Purpose | Reference |
|---|---|---|---|
| `function` | Hard | Declares a named function or method (`ReturnType function name(...)`). | Part 7 |
| `let` | Hard | Declares an immutable local or module binding. | Part 4 |
| `var` | Hard | Declares a mutable local binding. | Part 4 |
| `const` | Hard | Declares a compile-time constant binding. | Part 4 |
| `register` | Hard | Binding qualifier forbidding `&` and escaping captures; lowers to pure SSA. | Part 4 |
| `return` | Hard | Returns control (and optionally a value) from a function. | Part 6 |
| `print` | Hard | Built-in formatted output intrinsic (`print(expr);`). | Part 19 |
| `int` | Hard | Canonical signed machine-word/default integer type. | Part 3 |
| `int8` | Hard | Signed 8-bit integer (`-128..127`). | Part 3 |
| `int16` | Hard | Signed 16-bit integer (`-32768..32767`). | Part 3 |
| `int32` | Hard | Signed 32-bit integer. | Part 3 |
| `int64` | Hard | Signed 64-bit integer. | Part 3 |
| `uint` | Hard | Canonical unsigned integer type. | Part 3 |
| `uint8` | Hard | Unsigned 8-bit integer (`0..255`). | Part 3 |
| `uint16` | Hard | Unsigned 16-bit integer (`0..65535`). | Part 3 |
| `uint32` | Hard | Unsigned 32-bit integer. | Part 3 |
| `uint64` | Hard | Unsigned 64-bit integer. | Part 3 |
| `isize` | Hard | Pointer-sized signed integer (machine word). | Part 3 |
| `usize` | Hard | Pointer-sized unsigned integer (machine word). | Part 3 |
| `byte` | Hard | Unsigned 8-bit raw byte type used in buffers and FFI (`ptr byte`). | Part 3 |
| `int4` | Hard | Signed 4-bit integer (`-8..7`); packs 2 per byte in arrays. | Part 3 |
| `uint4` | Hard | Unsigned 4-bit integer (`0..15`); packs 2 per byte in arrays. | Part 3 |
| `int12` | Hard | Signed 12-bit integer (`-2048..2047`). | Part 3 |
| `uint12` | Hard | Unsigned 12-bit integer (`0..4095`). | Part 3 |
| `int24` | Hard | Signed 24-bit integer (`-8388608..8388607`). | Part 3 |
| `uint24` | Hard | Unsigned 24-bit integer (`0..16777215`). | Part 3 |
| `t1` | Hard | 1.58-bit ternary numeric type (`-1`, `0`, `1`); packs 4 per byte in arrays. | Part 3 |
| `float` | Hard | IEEE 754 32-bit floating point (`binary32`). | Part 3 |
| `double` | Hard | IEEE 754 64-bit floating point (`binary64`). | Part 3 |
| `float16` | Hard | IEEE 754 16-bit floating point (`binary16`). | Part 3 |
| `float4` | Hard | 4-bit signed quantized floating point. | Part 3 |
| `float8` | Hard | 8-bit signed quantized floating point. | Part 3 |
| `float12` | Hard | 12-bit signed quantized floating point. | Part 3 |
| `float24` | Hard | 24-bit signed quantized floating point. | Part 3 |
| `ufloat4` | Hard | 4-bit unsigned quantized floating point. | Part 3 |
| `ufloat8` | Hard | 8-bit unsigned quantized floating point. | Part 3 |
| `ufloat12` | Hard | 12-bit unsigned quantized floating point. | Part 3 |
| `ufloat16` | Hard | 16-bit unsigned quantized floating point. | Part 3 |
| `ufloat24` | Hard | 24-bit unsigned quantized floating point. | Part 3 |
| `i8 / i16 / i32 / i64` | Deprecated Alias | Legacy signed aliases for `int8`..`int64`; prefer canonical names. | Part 3 |
| `u8 / u16 / u32 / u64` | Deprecated Alias | Legacy unsigned aliases for `uint8`..`uint64`; prefer canonical names. | Part 3 |
| `f32 / f64` | Deprecated Alias | Legacy float aliases for `float` / `double`; prefer canonical names. | Part 3 |
| `bool` | Hard | Boolean type (`true` or `false`). | Part 3 |
| `char` | Hard | Unicode scalar character (`'a'`, `'\n'`). | Part 3 |
| `string` | Hard | Borrowed UTF-8 string view. | Part 3 |
| `string_owned` | Hard | Heap-owned UTF-8 string released deterministically by CDMM. | Part 3 |
| `void` | Hard | Unit/empty return type for functions returning no value. | Part 3 |
| `true / false` | Hard | Boolean literal values. | Part 2 |
| `as` | Hard | Explicit type conversion operator (`expr as TargetType`). | Part 3 |
| `if / else` | Hard | Conditional branch statement. | Part 6 |
| `while` | Hard | Pre-condition loop statement. | Part 6 |
| `for` | Hard | C-style counted loop or `await for` async stream loop. | Part 6 / 16 |
| `do` | Hard | Post-condition `do { ... } while (cond);` loop. | Part 6 |
| `break` | Hard | Exits the innermost loop (running deferred cleanups). | Part 6 |
| `continue` | Hard | Advances to the next iteration of the innermost loop. | Part 6 |
| `switch / case / default` | Hard | Multi-way statement dispatch (no fallthrough). | Part 6 |
| `match` | Hard | Exhaustive pattern-matching expression with `=>` arms and `if` guards. | Part 6 / 11 |
| `goto` | Hard | Structured jump to a label within the same function (`NRQ3035` checked). | Part 6 |
| `defer` | Hard | Schedules a statement to execute on lexical scope exit (LIFO). | Part 6 |
| `struct` | Hard | Declares a value-type record/aggregate. | Part 9 |
| `class` | Hard | Declares an encapsulated OOP type with methods and visibility. | Part 10 |
| `enum` | Hard | Declares a closed enumeration or tagged algebraic data type (ADT). | Part 11 |
| `interface` | Hard | Declares a dynamic-dispatch behavioral contract (`impl Interface for Type`). | Part 12 |
| `trait` | Reserved | Parsed by grammar; reserved for post-1.0 trait extensions (`NRQ3036`). Use `interface` + `impl`. | Part 12 |
| `type` | Hard | Declares a type alias (`type Name = TargetType;`). | Part 12 |
| `where` | Hard | Introduces generic trait/interface bounds on declarations. | Part 12 |
| `module` | Hard | Declares the module name of the current `.nrqba` file. | Part 17 |
| `import` | Hard | Imports another module or standard library module. | Part 17 |
| `extern` | Hard | Declares an external C ABI function (`extern "C" ...;`). | Part 18 |
| `static` | Hard | Declares a type-level class method with no `self` receiver. | Part 10 |
| `public` | Hard | Exposes a declaration, field, or method outside its module/class. | Part 10 / 17 |
| `private` | Hard | Restricts a declaration, field, or method to its defining module/class. | Part 10 / 17 |
| `protected` | Hard | Protected visibility modifier for class members. | Part 10 |
| `async` | Hard | Marks a function or method as an asynchronous coroutine. | Part 16 |
| `await` | Hard | Suspends an `async` function until a `Task`, channel, mutex, or sleep resolves. | Part 16 |
| `fn` | Hard | Introduces a function type (`fn(int) -> int`) or closure expression (`fn (x: int) -> int { ... }`). | Part 7 |

<a id="s1-5"></a>
### 1.5 Contextual Keywords & Compiler Attributes

Contextual keywords have special meaning in their syntactic positions:

| Keyword / Token | Purpose |
|---|---|
| `self` | Implicit receiver inside `impl` and `class` instance methods. |
| `impl` | Introduces an implementation block (`impl Interface for Type`, `impl<T> Drop for List<T>`). |
| `borrow` | Marks a borrowed parameter, pointer, or view (`borrow ptr T`, `borrow array_view<T>`). |
| `mut` | Marks mutable borrow access (`borrow mut ptr T`, `borrow mut source array_view<T>`). |
| `owned` | Marks an owned pointer or resource field (`public owned ptr T items;`, `owned file ptr byte handle;`). |
| `shared` | Marks sharded atomic reference-counted ownership. |
| `managed` | Marks opt-in GC-managed allocation/storage. |
| `manual` | Marks explicit manual allocator ownership. |
| `ptr` | Pointer type constructor (`ptr T`, `borrow ptr T`, `owned ptr T`). |
| `array_view` | Borrowed contiguous slice view (`array_view<T>`). |
| `attempt` | Starts an error-handling expression or grouped block. |
| `fetch_error` | Attaches error recovery handlers to an `attempt` expression/block. |
| `error_type` | Selects one or more error variants in a `fetch_error` block. |
| `OR` | Combines multiple error variants in an `error_type A OR B:` arm. |
| `fallback` | Supplies a recovery value from a `fetch_error` arm. |
| `resolve` | Yields the success value from a grouped `attempt { ... resolve expr; }` block. |
| `task_scope` | Starts a structured concurrency scope that awaits all child tasks before exit. |
| `launch` | Spawns a CPU-pool `Task<T>` inside a `task_scope`. |
| `launch_io` | Spawns an I/O-pool `Task<T>` inside a `task_scope`. |
| `with_timeout` | Bounds an async block by a millisecond deadline (`with_timeout(ms) { ... }`). |
| `comptime` | Marks a function as compile-time-only (`comptime T function name(...) { ... }`); it cannot be called at run time. |
| `static_assert` | Compile-time assertion builtin at module scope or statement level (`static_assert(cond, "message");`). |
| `sizeof` | Compile-time byte size operator (`sizeof(T)`). |
| `drop` | Namespace for `drop.in_place<T>(&slot)` in custom `Drop` implementations. |
| `@repr(C)` | Attribute enforcing C ABI field ordering and alignment on a `struct`. |

<a id="s1-6"></a>
### 1.6 Punctuators & Multi-Character Tokens

The lexer uses maximal munch. The complete punctuator inventory:

- **Delimiters:** `(`, `)`, `{`, `}`, `[`, `]`, `,`, `;`, `:`, `::`, `.`, `...`, `->`, `=>`, `?`, `@`
- **Arithmetic & Power:** `+`, `-`, `*`, `/`, `%`, `**`, `++`, `--`
- **Assignment & Compound Assignment:** `=`, `+=`, `-=`, `*=`, `/=`, `%=`, `|=`, `&=`, `^=`, `<<=`, `>>=`
- **Comparison:** `==`, `!=`, `<`, `<=`, `>`, `>=`
- **Logical:** `&&`, `||`, `!`
- **Bitwise:** `&`, `|`, `^`, `~`, `<<`, `>>`

#### Maximal Munch Pitfalls (WRONG vs RIGHT)

```nirqoba
// WRONG: `a => b` is lexed as FatArrow (`=>`), NOT `a = > b`
// RIGHT: match arm uses `=>`; comparison is `>=`
if (a >= b) {
    print("greater or equal");
}

// WRONG: `++` is one token (increment), not two unary pluses
// RIGHT: use explicit `x += 1;` or `x = x + 1;` for clarity
```

---

<a id="part-2"></a>
## Part 2: Literals, Escape Sequences, and Constant Expressions

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 1](#part-1) | [Next: Part 3: Primitive & Quantized Types](#part-3)

<a id="s2-1"></a>
### 2.1 Integer Literals

```ebnf
IntegerLiteral ::= DecimalLit | HexLit | BinaryLit
DecimalLit     ::= [0-9] ([0-9_])*
HexLit         ::= '0' ('x' | 'X') [0-9a-fA-F] ([0-9a-fA-F_])*
BinaryLit      ::= '0' ('b' | 'B') [01] ([01_])*
```

- Default inferred type for an unsuffixed integer literal is `int`.
- Underscores may be used as visual digit separators only between digits of the same numeric component (e.g., `1_000_000`, `0xFF_FF`, `0b1010_0101`). Leading, trailing, or repeated separators are invalid.
- Integer literals exceeding signed 64-bit range emit `NRQ1009`.
- To target a specific integer width (`int8`, `int32`, `uint64`, `int4`, `t1`, etc.), use an explicit `as` cast:

```nirqoba
int function main() {
    let dec = 1_000_000;
    let hex = 0xDEAD_BEEF;
    let bin = 0b1100_1010;
    let small = 42 as int8;
    let nibble = 7 as int4;
    let trit = (0 - 1) as t1;
    print(dec);
    print(hex);
    print(bin);
    print(small as int);
    print(nibble as int);
    print(trit as int);
    return 0;
}
```

<a id="s2-2"></a>
### 2.2 Floating-Point Literals

```ebnf
FloatLiteral ::= [0-9]+ '.' [0-9]+ ( ('e' | 'E') ('+' | '-')? [0-9]+ )?
```

- Default inferred type for a floating-point literal is `double` (64-bit IEEE 754).
- Malformed floats (e.g., trailing exponent with no digits `1.0e`) emit `NRQ1010`.
- Cast explicitly for `float` (32-bit), `float16`, or quantized float widths:

```nirqoba
int function main() {
    let double pi = 3.14159265358979;
    let float f = 1.5 as float;
    let float16 h = 1.25 as float16;
    let double sci = 6.022e23;
    print(pi);
    print(f);
    print(h as float);
    print(sci);
    return 0;
}
```

<a id="s2-3"></a>
### 2.3 Character Literals

Character literals are enclosed in single quotes (`'a'`) and have type `char` (32-bit Unicode scalar value):

```nirqoba
int function main() {
    let char a = 'A';
    let char nl = '\n';
    let char tab = '\t';
    let char quote = '\'';
    let char slash = '\\';
    let char zero = '\0';
    print(a);
    print(a >= 'A' && a <= 'Z');
    print(a as int);   // 65
    return 0;
}
```

- An unterminated character literal emits `NRQ1011`.
- An unknown escape sequence emits `NRQ1006`.
- `char` supports relational comparisons (`<`, `<=`, `>`, `>=`, `==`, `!=`) and explicit `char <-> int` casts via `as`.

<a id="s2-4"></a>
### 2.4 String Literals & Escape Sequences

String literals are enclosed in double quotes (`"..."`) and have type `string` (a borrowed static UTF-8 view with zero heap allocation).

| Escape | Meaning | Byte Value |
|---|---|---|
| `\n` | Line feed (newline) | `0x0A` |
| `\r` | Carriage return | `0x0D` |
| `\t` | Horizontal tab | `0x09` |
| `\\` | Literal backslash | `0x5C` |
| `\"` | Literal double quote | `0x22` |
| `\'` | Literal single quote | `0x27` |
| `\0` | NUL byte | `0x00` (valid in char literals; string literals cannot contain embedded NUL bytes) |
| `\e` | ASCII ESC (ANSI/VT control sequences) | `0x1B` |
| `\xNN` | Exact 2-digit hexadecimal byte (e.g. `\x1b`, `\xFF`) | `0x00`..`0xFF` |

- `\e` and `\xNN` work in both string literals and character literals (`let string red = "\e[31mHello\x1b[0m";`).
- Unterminated string literals emit `NRQ1007`.
- Unknown or malformed escapes (such as `\x1` or `\xZZ`) emit `NRQ1006`.
- String concatenation with `+` requires **both** operands to be strings (`string` or `string_owned`) and produces a `string_owned` buffer managed by CDMM. Mixing a string and a number (e.g. `"" + int_val`) is rejected with `NRQ3015` (there is no implicit numeric-to-string conversion; serialize numbers to ASCII bytes via `list.List<uint8>` + `fs.write_bytes` or `extern "C" __cdecl` `snprintf`):

```nirqoba
int function main() {
    let string greeting = "Hello";
    let string_owned full = greeting + ", Nirqoba!\n";
    print(full);
    return 0;
}
```

<a id="s2-5"></a>
### 2.5 Boolean Literals

The only boolean literals are `true` and `false` (type `bool`). Integers do **not** implicitly convert to `bool` (`if (1)` is a `NRQ3015` type error; write `if (x != 0)`).

<a id="s2-6"></a>
### 2.6 Compile-Time Constant Expressions (`const`)

`const` declarations require an initializer that folds at compile time from literals, other `const` values, pure constant arithmetic/logical/bitwise expressions, supported compile-time function calls, aggregate constructors and compile-time-only builtins. Constants are evaluated lazily with cycle detection, so forward references and cross-module constants work. Non-constant initializers emit `NRQ3019`, and division/modulo by constant zero emits `NRQ3021`.

```nirqoba
const int BUFFER_LEN = 1024;
const int HALF_LEN = BUFFER_LEN / 2;
const bool ENABLED = true;

int function main() {
    var int[HALF_LEN] scratch;
    print(HALF_LEN);
    print(ENABLED);
    return 0;
}
```

<a id="s2-7"></a>
### 2.7 Compile-Time Functions, `static_assert`, and Introspection

`comptime` is a contextual keyword placed before the return type of a function. A `comptime` function is interpreted during compilation and is never lowered to runtime code. It may call other `comptime` functions and compile-time-only builtins, but not runtime functions; runtime code cannot call a `comptime` function.

```nirqoba
comptime int[4] function squares() {
    var int[4] values = [1, 1, 1, 1];
    for (var int i = 0; i < 4; i += 1) {
        values[i] = (i + 1) * (i + 1);
    }
    return values;
}

const int[4] TABLE = squares();
const int TABLE_SIZE = TABLE.length;
static_assert(TABLE[3] == 16, "fourth square");
```

- Compile-time functions support local `let`/`var`, assignment, `if`/`else`, `while`, C-style `for`, `for ... in` over fixed arrays, `break`, `continue`, `return`, direct `comptime` calls, enum/ADT constructors, structural equality, supported scalar casts, static string/char operations, and compile-time `static_assert`.
- Supported folded constant types are integers, floats, bool, char, static `string`, fixed arrays, tuples, structs, enums and ADTs whose fields/payloads recursively use supported types. `string_owned`, pointers, borrowed views, tasks, channels and resource-owning aggregates are not compile-time values.
- `static_assert(cond)` or `static_assert(cond, "message")` is checked during compilation and emits no runtime work. Module-level assertions run after declaration registration and may use forward references; statement-level assertions are builtin calls and cannot read runtime locals.
- Introspection builtins: `sizeof(T)`, `alignof(T)`, `type_name(T)`, `is_integer_type(T)`, `is_unsigned_type(T)`, `is_float_type(T)`, `is_bool_type(T)`, `is_pointer_type(T)`, `is_array_type(T)`, `is_struct_type(T)`, `is_enum_type(T)`. Unknown types and types without fixed layout (such as `void` or `array_view<T>` for `sizeof`/`alignof`) are rejected with focused diagnostics.
- Evaluation is deterministic and bounded: 100,000 expressions, 200,000 steps, call depth 64 and 1,024 aggregate elements per evaluation. There is no host I/O, time, randomness, process, filesystem or network access at compile time.
- `match` expressions and statements, `switch` statements, destructuring declarations and `is` tests are supported in compile-time evaluation over compile-time value types. `goto`, `defer`, `async`, `attempt`, method/indirect calls and generic `comptime` methods are not supported in compile-time evaluation yet. Generic `comptime` functions may declare type parameters and non-negative `int` value parameters interleaved as `<T, const N: int>`; explicit type arguments are written `identity<int>(9)`, asserted calls may infer type arguments (`identity(7)`), and calls to a template with value parameters must spell every generic argument (`add_n<4>(9)`). Internally `T[N]`/`int[N]` are substituted with the concrete length. Runtime `.length` on a folded string constant and `.length` on fixed-array fields are not folded at runtime use sites; assign a module-level `const int` when a folded length is needed.
- See `docs/comptime.md` for the full language guide, ownership rules, diagnostics, fixtures, benchmark baseline and limitations.

---

<a id="part-3"></a>
## Part 3: Complete Primitive & Quantized Type System

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 2](#part-2) | [Next: Part 4: Variables, Mutability & `register`](#part-4)

Nirqoba `1.0-stable` features a strictly typed numeric hierarchy with **zero implicit numeric conversions**, arbitrary bit-width integers, IEEE floats, quantized ML floats, and 1.58-bit ternary values.

<a id="s3-1"></a>
### 3.1 Standard & Machine-Word Integer Types

| Canonical Type | Legacy Alias | Signedness | Bit Width | Standalone `sizeof` | Value Range |
|---|---|---|---|---|---|
| `int` | None | Signed | 64-bit (machine word) | 8 bytes | `-2^63 .. 2^63 - 1` |
| `uint` | None | Unsigned | 64-bit (machine word) | 8 bytes | `0 .. 2^64 - 1` |
| `isize` | None | Signed | Pointer width (64-bit on x64) | 8 bytes | `-2^63 .. 2^63 - 1` |
| `usize` | None | Unsigned | Pointer width (64-bit on x64) | 8 bytes | `0 .. 2^64 - 1` |
| `int8` | `i8` | Signed | 8-bit | 1 byte | `-128 .. 127` |
| `int16` | `i16` | Signed | 16-bit | 2 bytes | `-32,768 .. 32,767` |
| `int32` | `i32` | Signed | 32-bit | 4 bytes | `-2,147,483,648 .. 2,147,483,647` |
| `int64` | `i64` | Signed | 64-bit | 8 bytes | `-2^63 .. 2^63 - 1` |
| `uint8` | `u8` | Unsigned | 8-bit | 1 byte | `0 .. 255` |
| `uint16` | `u16` | Unsigned | 16-bit | 2 bytes | `0 .. 65,535` |
| `uint32` | `u32` | Unsigned | 32-bit | 4 bytes | `0 .. 4,294,967,295` |
| `uint64` | `u64` | Unsigned | 64-bit | 8 bytes | `0 .. 2^64 - 1` |
| `byte` | None | Unsigned | 8-bit | 1 byte | `0 .. 255` (raw memory / FFI buffers) |

> **Rule for AI Agents:** Always emit the canonical `0.963+` names (`int`, `int8`, `int16`, `int32`, `int64`, `uint`, `uint8`, `uint16`, `uint32`, `uint64`, `float`, `double`, `float16`). Never emit legacy `i8`/`i32`/`f32`/`f64` in new code.

<a id="s3-2"></a>
### 3.2 Sub-Byte, Non-Power-of-2, and 1.58-Bit Ternary Types

Nirqoba lowers non-power-of-2 integer widths directly to native MLIR/LLVM arbitrary-width integers (`i4`, `i12`, `i24`, `i2`) and bit-packs sub-byte arrays densely in memory:

| Type | Bit Width | Standalone `sizeof` | Packed Array Density | Range |
|---|---|---|---|---|
| `t1` | 2 bits (1.58-bit ternary) | 1 byte | **4 elements per byte** (`sizeof(t1[8]) == 2`) | `-1`, `0`, `1` |
| `int4` | 4 bits (signed) | 1 byte | **2 elements per byte** (`sizeof(int4[4]) == 2`) | `-8 .. 7` |
| `uint4` | 4 bits (unsigned) | 1 byte | **2 elements per byte** (`sizeof(uint4[4]) == 2`) | `0 .. 15` |
| `int12` | 12 bits (signed) | 2 bytes | 2 bytes/element | `-2048 .. 2047` |
| `uint12` | 12 bits (unsigned) | 2 bytes | 2 bytes/element | `0 .. 4095` |
| `int24` | 24 bits (signed) | 3 bytes | 3 bytes/element | `-8,388,608 .. 8,388,607` |
| `uint24` | 24 bits (unsigned) | 3 bytes | 3 bytes/element | `0 .. 16,777,215` |

```nirqoba
int function main() {
    // Sub-byte packed arrays save 4x-16x memory for ML weights
    print(sizeof(int4[1024]));  // 512 bytes (2 nibbles/byte)
    print(sizeof(t1[1024]));    // 256 bytes (4 trits/byte)

    var int4[4] weights = [3 as int4, (0 - 4) as int4, 7 as int4, (0 - 8) as int4];
    var t1[4] trits = [1 as t1, 0 as t1, (0 - 1) as t1, 1 as t1];

    print(weights[1] as int);   // -4 (sign-extended accurately)
    print(trits[2] as int);     // -1
    return 0;
}
```

<a id="s3-3"></a>
### 3.3 Floating-Point & Quantized Floating-Point Types

| Type | Legacy Alias | Width | Representation | Standalone `sizeof` |
|---|---|---|---|---|
| `float` | `f32` | 32-bit | IEEE 754 `binary32` | 4 bytes |
| `double` | `f64` | 64-bit | IEEE 754 `binary64` (default float literal) | 8 bytes |
| `float16` | None | 16-bit | IEEE 754 `binary16` | 2 bytes |
| `float4` / `ufloat4` | None | 4-bit | Signed / unsigned quantized float | 1 byte (packed in arrays) |
| `float8` / `ufloat8` | None | 8-bit | Signed / unsigned quantized float | 1 byte |
| `float12` / `ufloat12` | None | 12-bit | Signed / unsigned quantized float | 2 bytes |
| `ufloat16` | None | 16-bit | Unsigned 16-bit quantized float | 2 bytes |
| `float24` / `ufloat24` | None | 24-bit | Signed / unsigned 24-bit quantized float | 3 bytes |

<a id="s3-4"></a>
### 3.4 Non-Numeric Primitive Types

| Type | Ownership | Semantics |
|---|---|---|
| `bool` | Copy (trivial) | 1-byte boolean (`true` / `false`) |
| `char` | Copy (trivial) | 4-byte Unicode scalar (`U+0000..U+10FFFF`) |
| `string` | Borrowed view | Immutable pointer+length UTF-8 slice; zero heap allocation |
| `string_owned` | Owned resource | Heap-backed UTF-8 buffer; moved on transfer, freed deterministically by CDMM on scope exit |
| `void` | Unit | Return type only; cannot be used as a variable or field type |

<a id="s3-5"></a>
### 3.5 Explicit Cast Rules (`as`)

Nirqoba **forbids all implicit numeric conversions**. Every conversion across widths, signedness, integer/float boundaries, or `char`/`int` boundaries must be written explicitly with `as`:

```nirqoba
int function main() {
    let int a = 42;
    let int32 b = a as int32;
    let double d = (a as double) / 4.0;
    let float f = d as float;
    let char ch = 65 as char;
    let int code = ch as int;
    print(b);
    print(d);
    print(f);
    print(ch);
    print(code);
    return 0;
}
```

#### Common Cast Pitfalls (WRONG vs RIGHT)

```nirqoba
// WRONG: NRQ3015: cannot assign `int` literal to `float` without `as`
// let float x = 1.5;      // 1.5 is `double`!
// let int32 n = 10;       // 10 is `int`!

// RIGHT:
let float x = 1.5 as float;
let int32 n = 10 as int32;
```

---

<a id="part-4"></a>
## Part 4: Variables, Mutability, Scoping, and `register` Bindings

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 3](#part-3) | [Next: Part 5: Operators & Precedence](#part-5)

<a id="s4-1"></a>
### 4.1 Grammar

```ebnf
VarDecl   ::= 'register'? ('let' | 'var') Type? Identifier ('=' Expr)? ';'
            | 'const' Type Identifier '=' ConstExpr ';'
            | Type Identifier ('=' Expr)? ';'   // shorthand typed mutable local
```

Nirqoba supports three binding forms:

1. **`let` (Immutable Binding):** Cannot be reassigned after initialization (`NRQ3014` on reassignment).
2. **`var` (Mutable Binding):** Can be reassigned any number of times with values of the same type.
3. **`const` (Compile-Time Constant):** Immutable and folded at compile time (`NRQ3019` if initializer is not constant).

Type inference works whenever an initializer is present:

```nirqoba
int function main() {
    let inferred_int = 10;           // inferred as `int`
    let int explicit_int = 20;       // explicit type before name
    var count = 0;                   // mutable `int`
    var double ratio = 0.5;          // mutable `double`
    const int LIMIT = 100;           // compile-time constant

    count = count + inferred_int + explicit_int;
    ratio = ratio * 2.0;
    print(count);
    print(ratio);
    print(LIMIT);
    return 0;
}
```

<a id="s4-2"></a>
### 4.2 `register` Bindings (Pure-SSA Guarantee)

The `register` qualifier precedes `let` or `var` (`register let x = ...;`, `register var acc = ...;`).

**Semantic Contract:**
- A `register` binding is guaranteed to lower to **pure SSA values** in TIR/MLIR/LLVM without ever touching the stack (`alloca`) or CDMM heap allocators.
- Taking the address of a `register` binding (`&acc`) is a **compile-time error**.
- Capturing a `register` binding by mutable/escaping reference inside a closure is a **compile-time error**.
- Passing a `register` binding by value or updating it in a tight loop is completely legal and optimal for hot accumulators and induction variables.

```nirqoba
int function dot_accum(int n) {
    register let stride = 3;
    register var acc = 0;
    register var i = 0;
    while (i < n) {
        acc = acc + i * stride;
        i = i + 1;
    }
    return acc;
}

int function main() {
    print(dot_accum(10));
    return 0;
}
```

#### `register` Pitfalls (WRONG vs RIGHT)

```nirqoba
// WRONG: `register` after `var` is a syntax error
// var register int x = 0;

// WRONG: cannot take address of a `register` binding
// register var x = 5;
// var ptr int p = &x;

// RIGHT:
register var x = 5;
x = x + 1;
```

<a id="s4-3"></a>
### 4.3 Definite Assignment, Shadowing, and Lexical Scope

- **Use before initialization (`NRQ3020`):** Reading a variable declared without an initializer before every control-flow path assigns to it is rejected at compile time.
- **Duplicate declaration in the same block (`NRQ3012`):** Declaring two variables with the same name in the exact same block is forbidden.
- **Inner-scope shadowing:** An inner `{ ... }` block may declare a variable with the same name as an outer variable; the inner binding shadows the outer one until the inner block closes.
- **Function parameters are mutable (`var`):** A function body may reassign its own parameters (which modifies the local copy unless the parameter is a `borrow mut ptr`).

---

<a id="part-5"></a>
## Part 5: Operators, Precedence, Associativity, and Operator Traits

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 4](#part-4) | [Next: Part 6: Control Flow](#part-6)

<a id="s5-1"></a>
### 5.1 Complete Operator Precedence Table (Highest to Lowest)

| Precedence | Category | Operators | Associativity | Notes |
|---|---|---|---|---|
| 1 (Highest) | Primary & Postfix | `()`, `[]`, `.`, `::`, `?` (propagation), `++`, `--` | Left-to-right | `expr?` propagates `Result.Err` |
| 2 | Unary Prefix | `-`, `+`, `!`, `~`, `&`, `*`, `++`, `--`, `await`, `propagate` | Right-to-left | `&x` address-of, `*p` dereference; `propagate load() + 1` adds after propagation |
| 3 | Explicit Cast | `as` | Left-to-right | `x as double` |
| 4 | Exponentiation | `**` | Right-to-left | Power operator |
| 5 | Multiplicative | `*`, `/`, `%` | Left-to-right | Integer `/` truncates toward zero |
| 6 | Additive | `+`, `-` | Left-to-right | `+` also concatenates strings into `string_owned` |
| 7 | Bitwise Shift | `<<`, `>>` | Left-to-right | Logical/arithmetic shift |
| 8 | Relational | `<`, `<=`, `>`, `>=` | Left-to-right | Works on numerics and `char` |
| 9 | Equality | `==`, `!=` | Left-to-right | Works on scalars, `string`, `bool`, `char`, `Eq` structs |
| 10 | Bitwise AND | `&` | Left-to-right | Integer operands only |
| 11 | Bitwise XOR | `^` | Left-to-right | Integer operands only |
| 12 | Bitwise OR | `|` | Left-to-right | Integer operands only |
| 13 | Logical AND | `&&` | Left-to-right | Short-circuiting; `bool` operands only |
| 14 | Logical OR | `||` | Left-to-right | Short-circuiting; `bool` operands only |
| 15 | Ternary Conditional | `cond ? then_expr : else_expr` | Right-to-left | Short-circuiting; branches must have identical types |
| 16 (Lowest) | Assignment | `=`, `+=`, `-=`, `*=`, `/=`, `%=`, `&=`, `|=`, `^=`, `<<=`, `>>=` | Right-to-left | Statement/expression assignment |

<a id="s5-2"></a>
### 5.2 Short-Circuiting & Ternary vs Postfix `?` Disambiguation

- `&&`, `||`, and `cond ? a : b` strictly short-circuit: the untaken operand or branch is never evaluated (no calls, allocations, or side effects occur on the untaken side).
- The parser disambiguates postfix `?` (`Result` propagation) from ternary `?:` automatically, so both can appear in the same expression:

```nirqoba
import result;

result.Result<int, string> function safe_div(int a, int b) {
    if (b == 0) {
        return result.err("divide by zero");
    }
    return result.ok(a / b);
}

result.Result<string, string> function classify_ratio(int a, int b) {
    // `?` propagates Err immediately; ternary classifies the Ok integer
    let label = safe_div(a, b)? > 0 ? "positive" : "non-positive";
    return result.ok(label);
}
```

<a id="s5-3"></a>
### 5.3 Operator Traits (`Add`, `Sub`, `Eq`)

Custom structs can overload `+`, `-`, and `==` by implementing the standard operator traits. The compiler rewrites `a + b` into `a.add(b)`, `a - b` into `a.sub(b)`, and `a == b` into `a.eq(b)`, obeying normal ownership and borrow rules:

```nirqoba
struct Vec2 {
    public int x;
    public int y;
}

impl Add for Vec2 {
    Vec2 function add(Vec2 rhs) {
        return Vec2 { x: self.x + rhs.x, y: self.y + rhs.y };
    }
}

impl Sub for Vec2 {
    Vec2 function sub(Vec2 rhs) {
        return Vec2 { x: self.x - rhs.x, y: self.y - rhs.y };
    }
}

impl Eq for Vec2 {
    bool function eq(Vec2 rhs) {
        return self.x == rhs.x && self.y == rhs.y;
    }
}

int function main() {
    let Vec2 a = Vec2 { x: 3, y: 4 };
    let Vec2 b = Vec2 { x: 1, y: 2 };
    let Vec2 c = a + b;
    let Vec2 d = c - b;
    print(c.x);        // 4
    print(a == d);     // true
    return 0;
}
```

---

<a id="part-6"></a>
## Part 6: Expressions, Statements, and Control Flow

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 5](#part-5) | [Next: Part 7: Functions & Closures](#part-7)

<a id="s6-1"></a>
### 6.1 `if` / `else if` / `else`

```ebnf
IfStmt ::= 'if' '(' Expr ')' Block ('else' (IfStmt | Block))?
```

- Condition **must** be parenthesized and have type `bool`.
- Braces `{ ... }` are mandatory on all branches.

```nirqoba
int function sign(int x) {
    if (x < 0) {
        return -1;
    } else if (x == 0) {
        return 0;
    } else {
        return 1;
    }
}
```

<a id="s6-2"></a>
### 6.2 Loops: `while`, `for`, `do-while`, `break`, `continue`

```ebnf
WhileStmt   ::= 'while' '(' Expr ')' Block
DoWhileStmt ::= 'do' Block 'while' '(' Expr ')' ';'
ForStmt     ::= 'for' '(' ForInit? ';' Expr? ';' Expr? ')' Block
```

- `break` and `continue` outside a loop emit `NRQ3022` and `NRQ3023`, respectively.
- Stack slots for loop-local variables are hoisted to the function entry block (`alloca_at_entry`), so millions of iterations never grow the stack.
- Every `break`, `continue`, or loop-iteration end deterministically runs `defer` statements and `Drop` destructors for locals declared inside that loop body.

```nirqoba
int function main() {
    // C-style for loop
    var sum = 0;
    for (var i = 0; i < 10; i += 1) {
        if (i % 2 == 0) {
            continue;
        }
        sum += i;
    }
    print(sum);   // 25

    // do-while loop
    var n = 3;
    do {
        n -= 1;
    } while (n > 0);
    print(n);     // 0
    return 0;
}
```

<a id="s6-3"></a>
### 6.3 `switch` Statement (No Fallthrough, Exhaustive on Closed Types)

```ebnf
SwitchStmt ::= 'switch' '(' Expr ')' '{' SwitchArm* '}'
SwitchArm  ::= 'case' Pattern ('if' Expr)? ':' Stmt*
             | 'default' ':' Stmt*
```

- **No implicit fallthrough:** Control exits the `switch` at the end of the matched arm automatically.
- **Source order:** `case` patterns are tested in source order. A matching pattern with a failing `if` guard continues with later arms.
- **Exhaustiveness (`NRQ3037`):** Switching on `bool`, an ADT, or an `enum` without covering every variant and without a `default:` arm is a compile-time error. Guarded arms do not count toward coverage.
- Supports `int`, `char`, `bool`, `string`, fixed arrays, tuples, structs, ADTs, and `enum` discriminants.

```nirqoba
enum Color { Red, Green, Blue }

int function code_of(Color c) {
    switch (c) {
        case Color.Red:
            return 1;
        case Color.Green:
            return 2;
        case Color.Blue:
            return 3;
    }
}
```

<a id="s6-4"></a>
### 6.4 `match` Expression (Pattern Matching + Guards)

```ebnf
MatchExpr ::= 'match' Expr '{' MatchArm (',' MatchArm)* ','? '}'
MatchArm  ::= Pattern ('if' Expr)? '=>' (Expr | Block)
MatchStmt ::= 'match' Expr '{' MatchStmtArm+ '}'
MatchStmtArm ::= Pattern ('if' Expr)? '=>' Block

Pattern   ::= '_'
            | Identifier ('@' Pattern)?
            | Type Identifier ('@' Pattern)?
            | Literal
            | Pattern '..=' Pattern
            | Pattern '..' Pattern
            | Pattern '|' Pattern
            | EnumType? Variant ('(' PatternList? ')')?
            | Identifier '{' StructPatternFields? '}'
            | '(' Pattern ')'
            | '(' PatternList ')'
            | '[' ArrayPatternElements? ']'
ArrayPatternElements ::= Pattern (',' Pattern)* (',' '..' (',' Pattern)?)?
StructPatternFields ::= StructPatternField (',' StructPatternField)* (',' '..')?
StructPatternField   ::= Identifier (':' Pattern)?
```

- `match` is an **expression** whose arms must all evaluate to the same type.
- Statement form `match subject { pattern [if guard] => { ... } ... }` has no
  value; every arm must use a block body, arms have their own scope and
  cleanups, there is no fallthrough, and exhaustiveness is required. Mixing
  block and expression arms is a parse error.
- Arms are separated by commas `,`; a trailing comma is allowed.
- Guards (`if cond`) run after the pattern binds variables; if the guard is false, matching continues with subsequent arms.
- Patterns are tested in source order. Later arms already covered by earlier unguarded arms (including a prior `_` wildcard) are rejected as unreachable.
- A `match` must be exhaustive (`NRQ3037` on missing variants) unless a wildcard, binding, or complete variant set covers the subject.

Pattern forms:

| Pattern | Example | Notes |
|---|---|---|
| Wildcard | `_` | Matches anything and binds nothing. |
| Binding | `n`, `int n` | Binds the whole value; an explicit type must agree with the subject. |
| At-binding | `whole @ Pattern` | Binds the whole value and matches the nested pattern. |
| Literals | `0`, `-1`, `'a'`, `2.5`, `"ok"`, `true` | Constant and enum labels are also accepted as literal patterns. |
| Ranges | `0..=9`, `0..10`, `'a'..='z'` | Integer or char constant bounds; lower bound must be below (or below-or-equal to) the upper bound. |
| OR | `1..=3 \| 8..=10` | Every alternative must bind the same names with the same types. |
| Variants | `Option.Some(v)`, `Some(v)`, `Color.Red` | Type arguments are optional when inferable; payload patterns nest recursively. |
| Structs | `Point { x, y }`, `Point { x: 0, y, .. }` | Fields match by name; `..` ignores remaining fields. |
| Tuples | `(a, (b, c))` | Positional destructuring; `(p)` groups a pattern rather than making a 1-tuple pattern. |
| Fixed arrays | `[a, b, c]`, `[first, .., last]` | Exact fixed length; one `..` may absorb middle, leading, or trailing positions. |

```nirqoba
enum Value {
    Num(int),
    Pair(int, int),
    Empty
}

int function eval(Value v) {
    return match v {
        Value.Num(x) if x < 0 => -x,
        Value.Num(x) => x,
        Value.Pair(a, b) => a + b,
        Value.Empty => 0
    };
}
```

Nested composition is supported everywhere a pattern is accepted:

```nirqoba
let int score = match payload {
    Packet { kind: 1, pair: (a, b), data: [head, .., last] } if head > 0 => a + b + last,
    _ => 0
};
```

`if (value is Pattern)` supports ADT subjects with a top-level variant, literal, or binding pattern, including nested variant payloads. Bindings introduced by `is` are borrowed for the guarded block; they do not move or drop the subject. Destructuring declarations such as `let Point { x, y } = p;` and `let [head, .., tail] = arr;` require irrefutable patterns and reject resource-bearing aggregates, owned element types, and borrowed array views. See `docs/patterns.md` for the full ownership and diagnostic rules.

<a id="s6-5"></a>
### 6.5 `defer` Statements (LIFO Deterministic Cleanup)

`defer stmt;` schedules `stmt` to run when the enclosing lexical block exits, whether by normal fallthrough, `return`, `break`, `continue`, or `attempt` error unwinding.

- Multiple `defer` statements in the same block execute in **Last-In, First-Out (LIFO)** order.
- Deferred statements observe variable values at the point of execution (or capture pointers/handles cleanly).

```nirqoba
int function main() {
    var buf = memory.allocate<byte>(64);
    defer memory.deallocate(buf);

    {
        defer print("inner second");
        defer print("inner first");
    }
    // Prints "inner first", then "inner second", then frees `buf` on return.
    return 0;
}
```

<a id="s6-6"></a>
### 6.6 `goto` and Labels

Nirqoba supports function-local labels (`label_name:`) and `goto label_name;` for low-level state machines and error-cleanup patterns. Jumping to an undefined label or bypassing required variable initialization is rejected with `NRQ3035`.

```nirqoba
int function main() {
    var x = 0;
    loop_start:
    x += 1;
    if (x < 3) {
        goto loop_start;
    }
    print(x);   // 3
    return 0;
}
```

---

<a id="part-7"></a>
## Part 7: Functions, Recursion, Function Types, and Closures

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 6](#part-6) | [Next: Part 8: Arrays, Tuples, Pointers & Views](#part-8)

<a id="s7-1"></a>
### 7.1 Function Declarations

```ebnf
FuncDecl ::= Visibility? 'async'? ReturnType 'function' Identifier GenericParams?
             '(' ParamList? ')' WhereClause? Block
Param    ::= ParamQualifiers? Type Identifier
```

- **Return type precedes `function`** (`int function add(int a, int b)`).
- **No forward declarations needed:** Top-level function signatures are collected before body checking, so mutual recursion works regardless of declaration order.
- **Entry point `main`:** Must return `int` or `void` (`NRQ3003`) and accept zero parameters (`NRQ3004`). Missing `main` emits `NRQ3001`; duplicate `main` emits `NRQ3002`.
- **Every non-`void` path must return (`NRQ3006`).** A `void` function returning a value emits `NRQ3005`.

```nirqoba
bool function is_even(int n) {
    if (n == 0) { return true; }
    return is_odd(n - 1);
}

bool function is_odd(int n) {
    if (n == 0) { return false; }
    return is_even(n - 1);
}

int function main() {
    print(is_even(10));  // true
    print(is_odd(7));    // true
    return 0;
}
```

<a id="s7-2"></a>
### 7.2 Function Types (`fn(...) -> T`)

Function types are written `fn(ParamType1, ParamType2) -> ReturnType`:

```nirqoba
int function apply(fn(int) -> int f, int x) {
    return f(x);
}
```

<a id="s7-3"></a>
### 7.3 Closures & Capture Semantics

Nirqoba supports two equivalent closure syntaxes:

1. **Keyword form:** `fn (x: int, y: int) -> int { return x + y; }`
2. **Pipe form:** `|x: int, y: int| -> int { return x + y; }` (or `|| -> int { ... }` for zero parameters)

> **Important Syntax Detail:** Unlike regular functions (which put the type before the parameter name: `int x`), **closure parameter lists use `name: Type`** (`fn (x: int) -> int`)!

**Capture & CDMM Allocation Rules:**
- **Immutable capture:** Capturing a `let` binding forbids mutating it inside the closure.
- **Mutable capture:** Capturing a `var` binding shares the mutable cell between the closure and enclosing scope.
- **Non-escaping closures:** Automatically placed in a stack or CDMM arena frame (zero GC overhead).
- **Escaping stateful closures** (e.g., returned from a factory function): Automatically promoted to a GC-traced environment object so they remain valid across collections.
- **C FFI callbacks:** Non-capturing closures lower to plain C function pointers; capturing closures are rejected where a bare C callback pointer is required.

```nirqoba
fn() -> int function make_counter(int start) {
    var count = start;
    return fn () -> int {
        count = count + 1;
        return count;
    };
}

int function main() {
    var total = 0;
    let add_to_total = fn (x: int) -> void {
        total += x;
    };
    let peek = || -> int {
        return total;
    };

    add_to_total(10);
    add_to_total(25);
    print(peek());         // 35

    let counter = make_counter(100);
    print(counter());      // 101
    print(counter());      // 102
    return 0;
}
```

---

<a id="part-8"></a>
## Part 8: Compound Data Types: Arrays, Tuples, Pointers, and Views

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 7](#part-7) | [Next: Part 9: Structs & Layout](#part-9)

<a id="s8-1"></a>
### 8.1 Fixed-Size Arrays (`T[N]`)

```ebnf
ArrayType    ::= Type '[' ConstIntExpr ']'
ArrayLiteral ::= '[' (Expr (',' Expr)*)? ']'
```

- Array dimensions associate **outermost-first**: `int[2][3]` is an array of 2 rows, each containing 3 `int` elements.
- Constant out-of-bounds indices are rejected at compile time (`NRQ3026`).
- Fixed arrays have **value semantics**: passing `int[4]` to a function copies it unless passed via `borrow ptr` or `memory.array_view`.

```nirqoba
int function main() {
    var int[2][3] mat = [
        [1, 2, 3],
        [4, 5, 6]
    ];
    print(mat[1][2]);   // 6
    return 0;
}
```

<a id="s8-2"></a>
### 8.2 Packed Sub-Byte Arrays (`int4[N]`, `uint4[N]`, `t1[N]`)

Arrays of sub-byte numeric types pack elements densely at the bit level while preserving exact element indexing and sign-extension:

- `int4[N]` / `uint4[N]`: 2 elements per byte (`sizeof(int4[16]) == 8`).
- `t1[N]`: 4 elements per byte (`sizeof(t1[64]) == 16`).

```nirqoba
int function main() {
    var int4[4] nibs = [1 as int4, (0 - 2) as int4, 7 as int4, (0 - 8) as int4];
    nibs[0] = 5 as int4;
    print(sizeof(int4[4]));  // 2
    print(nibs[0] as int);   // 5
    print(nibs[1] as int);   // -2
    return 0;
}
```

<a id="s8-3"></a>
### 8.3 Tuples (`(T1, T2, ...)`)

Tuples group heterogeneous values without defining a named struct:

- Access elements by 0-based numeric field: `pair.0`, `pair.1`.
- Destructuring mismatches emit `NRQ3027`.
- Tuples containing owned elements (`(int, string_owned)`) automatically participate in CDMM `Drop` walks.

```nirqoba
(int, int) function divmod(int a, int b) {
    return (a / b, a % b);
}

int function main() {
    let (int, int) qr = divmod(17, 5);
    print(qr.0);   // 3
    print(qr.1);   // 2
    return 0;
}
```

<a id="s8-4"></a>
### 8.4 Pointers (`ptr T`, `&x`, `*p`, Indexing)

- Pointer types use the prefix keyword `ptr`: `ptr int`, `ptr byte`, `owned ptr T`, `borrow ptr T`, `borrow mut ptr T`.
- `&expr` yields a pointer to a mutable or immutable addressable location (forbidden on `register` bindings).
- `*p` dereferences a pointer.
- Pointer field access supports both `(*p).field` and auto-deref `p.field` where permitted.
- Pointer indexing `p[i]` accesses the `i`-th element of a contiguous buffer allocated via `memory.allocate<T>(...)`.

```nirqoba
void function increment(borrow mut ptr int target) {
    *target = *target + 1;
}

int function main() {
    var int count = 10;
    increment(&count);
    print(count);   // 11
    return 0;
}
```

<a id="s8-5"></a>
### 8.5 Borrowed Slice Views (`array_view<T>`)

`memory.array_view<T>(owner, offset, length)` creates a zero-cost borrowed slice over an owned array or fixed array:

- Immutable view parameter: `borrow array_view<int> slice`
- Mutable view parameter: `borrow mut source array_view<int> slice` (bound to its source lifetime)
- Properties: `slice.length`, element access `slice[i]`
- Views cannot outlive their owning buffer or escape via return unless tied to a caller-owned borrow parameter.

```nirqoba
int function sum_slice(borrow array_view<int> slice) {
    var int total = 0;
    var int i = 0;
    while (i < slice.length) {
        total += slice[i];
        i += 1;
    }
    return total;
}

int function main() {
    var arr = memory.owned_array<int>(4);
    arr[0] = 10; arr[1] = 20; arr[2] = 30; arr[3] = 40;
    let view = memory.array_view<int>(arr, 0, 4);
    print(sum_slice(view));   // 100
    return 0;
}
```

---

<a id="part-9"></a>
## Part 9: Structs, Memory Layout, and `@repr(C)`

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 8](#part-8) | [Next: Part 10: Classes & OOP Encapsulation](#part-10)

<a id="s9-1"></a>
### 9.1 Struct Declaration & Instantiation

```ebnf
StructDecl ::= ('@repr' '(' 'C' ')')? Visibility? 'struct' Identifier GenericParams?
               '{' StructField* '}'
StructField ::= Visibility? OwnershipQualifier? Type Identifier ';'
```

- Structs are **value types**: assigning or passing a struct copies trivial structs or moves owning structs.
- Instantiate with named field literals: `Point { x: 10, y: 20 }`.
- Accessing an unknown field emits `NRQ3025`.
- Accessing a `private` field from outside its defining module emits `NRQ3030`.

```nirqoba
struct Point {
    public int x;
    public int y;
}

int function manhattan(Point p) {
    return p.x + p.y;
}

int function main() {
    var Point origin = Point { x: 3, y: 4 };
    origin.x = 10;
    print(manhattan(origin));   // 14
    return 0;
}
```

<a id="s9-2"></a>
### 9.2 Field Reordering, Padding, and `--emit=layout`

- **Default Nirqoba structs:** The compiler reorders fields widest-alignment-first (declaration order breaks ties) to minimize interior padding and maximize cache-line density.
- **Inspect layout:** Run `nirqoba build file.nrqba --emit=layout` to print exact byte offsets, size, alignment, padding bytes, and `elements_per_cache_line`.
- **`@repr(C)` structs:** Preserve exact declaration order and C ABI alignment/padding for passing structs by value or pointer across `extern "C"` boundaries.

```nirqoba
@repr(C)
struct PacketHeader {
    public uint8 version;
    public uint8 flags;
    public uint16 length;
    public uint32 sequence;
}
```

<a id="s9-3"></a>
### 9.3 Owning Fields & Dynamic Field Reallocation

Structs may hold owned pointers (`owned ptr T`), owned strings (`string_owned`), or other owning structs/collections:

```nirqoba
struct Buffer {
    public owned ptr int data;
    public int len;
}
```

When an owned field on a live mutable owner (or `borrow mut ptr` receiver) is reassigned (`(*buf).data = new_block;`), the compiler automatically lowers a checked CDMM deallocation of the old buffer before storing the new buffer, preventing memory leaks on dynamic growth.

---

<a id="part-10"></a>
## Part 10: Classes and OOP Encapsulation

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 9](#part-9) | [Next: Part 11: Enums, ADTs & Pattern Matching](#part-11)

<a id="s10-1"></a>
### 10.1 Class Declarations, Visibility, and `static` Constructors

```ebnf
ClassDecl ::= Visibility? 'class' Identifier GenericParams? '{' ClassMember* '}'
ClassMember ::= FieldDecl | MethodDecl
MethodDecl  ::= Visibility? 'static'? 'async'? ReturnType 'function' Identifier
                GenericParams? '(' ParamList? ')' Block
```

- **Visibility modifiers:** `public`, `private`, `protected`.
- **Encapsulation invariant:** `private` fields and methods cannot be accessed outside the class's defining module (`NRQ3030`), forcing external callers through `public static` constructors and `public` methods.
- **Static methods (`static`):** Have no implicit `self` receiver. Called via either `ClassName.method(...)` or `ClassName::method(...)` (or `mod.ClassName.method(...)` across modules).
- **Instance methods:** Automatically bind `self` (do **not** write `self` in the parameter list). Instance methods can read and mutate `self.field` directly.

```nirqoba
class Counter {
    private int value;
    private int step;

    public static function new(int initial, int step) -> Counter {
        return Counter { value: initial, step: step };
    }

    public int function current() {
        return self.value;
    }

    public int function increment() {
        self.value = self.value + self.step;
        return self.value;
    }
}

int function main() {
    var c = Counter.new(10, 5);
    print(c.current());     // 10
    print(c.increment());   // 15
    print(c.increment());   // 20
    return 0;
}
```

<a id="s10-2"></a>
### 10.2 Generic Classes & Async Class Methods

Classes support generic type parameters (`class Box<T> { ... }`) and `async` methods (`public async int function fetch() { ... }`).

```nirqoba
class Box<T> {
    private T item;

    public static function wrap(T value) -> Box<T> {
        return Box<T> { item: value };
    }

    public T function unwrap() {
        return self.item;
    }
}
```

---

<a id="part-11"></a>
## Part 11: Enums, Algebraic Data Types (ADTs), and Pattern Matching

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 10](#part-10) | [Next: Part 12: Generics, Interfaces, `impl` & `Drop`](#part-12)

<a id="s11-1"></a>
### 11.1 Unit Enums & Explicit Discriminants

```nirqoba
enum HttpStatus {
    Ok = 200,
    NotFound = 404,
    ServerError = 500
}
```

<a id="s11-2"></a>
### 11.2 Payload Enums (Tagged Unions / ADTs)

Enum variants may carry zero, one, or multiple typed payload fields, and enums may be generic:

```nirqoba
enum Shape {
    Circle(int),
    Rect(int, int),
    Point
}

enum Either<L, R> {
    Left(L),
    Right(R)
}
```

- Construct variants with dot syntax: `Shape.Circle(10)`, `Shape.Rect(4, 5)`, `Shape.Point`, `Either<int, string>.Left(42)`.
- ADTs holding owned payloads (`string_owned`, `List<T>`, `owned ptr T`) automatically run a tag-dispatched CDMM `Drop` walk when the enum leaves scope or is overwritten.

<a id="s11-3"></a>
### 11.3 Destructuring & Ownership in `match`

```nirqoba
enum Message {
    Text(string_owned),
    Code(int),
    Quit
}

int function handle(Message msg) {
    return match msg {
        Message.Text(body) => {
            print(body);
            1
        },
        Message.Code(c) if c >= 400 => -c,
        Message.Code(c) => c,
        Message.Quit => 0
    };
}
```

- Matching an owned payload moves it into the arm binding; the binding is dropped cleanly at the end of the arm. A guarded arm tests with borrowed bindings and commits ownership only when the guard succeeds, so failed guards do not move or destroy the payload.
- Payloads left unbound by a selected arm (for example a wildcard arm on an owning ADT) are released through the deterministic cleanup path.
- Both qualified (`Shape.Circle(r)`) and unqualified (`Circle(r)`) variant patterns are accepted inside `match`.
- Patterns nest recursively across variants, structs, tuples, fixed arrays, ranges, literals, OR alternatives, rest patterns, and at-bindings. Struct patterns support `..`; array patterns support one `..` at any position, mapped from the left and right.
- `@` cannot bind a whole resource-owning aggregate while also destructuring its fields; bind the fields or the whole value instead.
- `is` tests borrow nested bindings and never move or drop the subject. `let`/`var` destructuring is irrefutable and non-consuming, and rejects resource-bearing aggregates, owned element types, and borrowed array views.
- Missing any variant without a wildcard `_` or complete coverage emits `NRQ3037`. Duplicate, unreachable, empty-range, non-bool guard, and malformed rest/struct patterns are rejected with focused diagnostics.
- See `docs/patterns.md` for the full pattern language, ownership rules, lowering, diagnostics, fixtures, and benchmark baseline.

---

<a id="part-12"></a>
## Part 12: Generics, Type Aliases, Interfaces, `impl`, and `Drop`

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 11](#part-11) | [Next: Part 13: Error Handling](#part-13)
>
> See `docs/generics.md` for the complete generic programming guide, including value parameters, inference, overloads, impl selection, compile-time templates, ownership, fixtures and limitations.

<a id="s12-1"></a>
### 12.1 Lazy Monomorphization & `where` Bounds

Generics (`struct Box<T>`, `enum Option<T>`, `T function id<T>(T x)`, `impl<T> ...`) are monomorphized lazily per concrete type argument set, yielding zero-overhead specialized native code.

```nirqoba
interface Comparable {
    int function compare(int other);
}

T function identity<T>(T value) {
    return value;
}

type IntPair = (int, int);
```

<a id="s12-2"></a>
### 12.2 Interfaces & Dynamic Dispatch Vtables

```ebnf
InterfaceDecl ::= Visibility? 'interface' Identifier GenericParams? '{' MethodSig* '}'
ImplBlock     ::= 'impl' GenericParams? InterfaceType 'for' TargetType WhereClause? '{' MethodDecl* '}'
```

- Interfaces support generic parameters (`interface Into<T> { T function into(); }`).
- A single type may implement multiple concrete instantiations of a generic interface (`impl Into<int> for Meters`, `impl Into<double> for Meters`).
- Assigning a concrete value to an interface binding (`let Into<int> x = m;`) packages the value with the exact vtable for that `impl`.

```nirqoba
interface Describable {
    string function label();
}

struct Dog { public int age; }
struct Cat { public int age; }

impl Describable for Dog {
    string function label() { return "dog"; }
}

impl Describable for Cat {
    string function label() { return "cat"; }
}

int function main() {
    let Describable a = Dog { age: 4 };
    let Describable b = Cat { age: 2 };
    print(a.label());   // dog
    print(b.label());   // cat
    return 0;
}
```

<a id="s12-3"></a>
### 12.3 Deterministic Destructors (`impl Drop for T` & `drop.in_place<T>`)

Any struct (including generic structs) may implement `Drop` to run custom teardown logic deterministically before the CDMM field walk frees its owned fields:

```nirqoba
struct Buffer<T> {
    public owned ptr T items;
    public int len;
}

impl<T> Drop for Buffer<T> {
    void function drop() {
        var int i = 0;
        while (i < self.len) {
            drop.in_place<T>(&self.items[i]);
            i = i + 1;
        }
    }
}
```

**Guaranteed Drop Ordering:**
1. User-defined `Drop::drop()` runs **first** (while all fields are still live).
2. CDMM field-walk then releases every owned field of the struct.
3. Multiple locals in a scope are destroyed in **reverse declaration order** (LIFO).
4. Values returned to a caller transfer ownership without invoking `Drop` in the callee.
5. `drop.in_place<T>(&slot)` invokes `T`'s destructor/CDMM release on an element slot without freeing the enclosing backing array (essential for `List<T>`, `HashMap<K, V>`, and `Set<T>`).

<a id="s12-4"></a>
### 12.4 Generic Function Overloads & Impl Method Selection

Same-named runtime generic function templates form an **overload set**. Resolution is deterministic:

1. Templates are filtered by generic-argument arity/kind and argument shape. Two templates that are alpha-equivalent (identical after renaming type parameters) are duplicates, not overloads, and are rejected with `generic function 'name' is already defined`.
2. Generic `comptime` functions do not form overload sets (`generic comptime function 'name' cannot be overloaded`), and a generic function cannot share its name with an ordinary function in the same scope.
3. Each shape-matching template's `where` bounds are checked. Among viable candidates, the template with the most `where` constraints wins. Two viable candidates with the same constraint count are ambiguous and report how many overloads matched and the constraint count.
4. When no candidate matches, the diagnostic names the overload set (`no overload of generic function 'name' matches these arguments: ...`). A single failed candidate keeps its focused bound or type diagnostic.
5. `public` overloads are exported together. Selective import `import module.name;` copies every public overload under the bare name and never imports private ones.
6. If an imported or declared generic name conflicts with an existing name, the conflict is reported instead of silently shadowing.

```nirqoba
int function pick<T>(T value) { return 0; }
int function pick<T>(T value, int extra) { return 1; }
int function pick<T>(T value) where T: Describable { return 2; }

pick(3);        // unconstrained template -> 0
pick(3, 5);     // two-argument template -> 1
pick(dog);      // bounded template -> 2 when Dog implements Describable
```

**Impl method selection:** when a method call on a value has an expected destination type and several `impl`s provide the same method name, the impl whose return type matches the destination is chosen before the type's plain method table. Impls are ordered by interface name, so the selection is deterministic. If two impls both match the expected return type, the call is rejected as ambiguous and the diagnostic lists the impls in sorted order. Applicable conditional generic impl templates are instantiated in sorted interface-name then source-line order; later declarations deterministically win over earlier duplicate concrete impls, and a duplicate concrete impl is diagnosed once.

```nirqoba
interface Into<T> { T function into(); }

struct Meters { int amount; }
impl Into<int> for Meters { int function into() { return self.amount; } }
impl Into<double> for Meters {
    double function into() { return (self.amount as double) / 1000.0; }
}

let Meters m = Meters { amount: 2500 };
let int whole = m.into();      // selects Into<int>
let double part = m.into();    // selects Into<double>
```

---

<a id="part-13"></a>
## Part 13: Error Handling: `Result`, `Option`, `propagate`, `?`, and `attempt`

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 12](#part-12) | [Next: Part 14: Memory Model & CDMM](#part-14)

Nirqoba has **no hidden exceptions** (`try`/`catch` does not exist). All recoverable errors are explicit values using `Result<T, E>`, `Option<T>`, `propagate`, postfix `?`, and `attempt ... fetch_error`.

<a id="s13-1"></a>
### 13.1 `Option<T>` and `Result<T, E>`

```nirqoba
import option;
import result;

// Option<T>: Some(T) | None
let option.Option<int> found = option.Option<int>.Some(42);
let int v = option.option_unwrap_or<int>(found, 0);

// Result<T, E>: Ok(T) | Err(E)
result.Result<int, string> function parse_positive(int x) {
    if (x <= 0) {
        return result.err("must be positive");
    }
    return result.ok(x);
}
```

Built-in `Result` helper methods:
- `r.is_ok()` -> `bool`
- `r.is_err()` -> `bool`
- `r.unwrap()` -> `T`
- `result.result_unwrap_or<T, E>(r, fallback)` -> `T`

<a id="s13-2"></a>
### 13.2 Error Propagation (`propagate` and `?`)

`propagate value` is the explicit prefix form. It is a unary operator, so `propagate load() + 1` adds one to the successful payload. The operand must be a call or a binding; a binding is consumed.

- For `Result<T, E>`: `Ok(v)` yields `v`; `Err(e)` runs every live `defer`, automatic cleanup, `Drop` and CDMM region exit in LIFO order, then returns `Err` from the enclosing function. The function must return a `Result`. If its error type differs from `E`, the compiler selects the unique `impl Into<TargetError> for E` whose `into()` returns the target error type; no impl or an ambiguous set is a diagnostic.
- For `Option<T>`: `Some(v)` yields `v`; `None` runs the same full cleanup and returns `Option.None` from an `Option`-returning function.
- `propagate` always targets the enclosing function, even inside a block, loop, `attempt` group or `match` arm. It is a run-time construct and is rejected in `comptime` functions.

```nirqoba
import result;
import option;

interface Into<T> {
    T function into();
}

struct LowError { int code; }
struct HighError { int code; }

impl Into<HighError> for LowError {
    HighError function into() { return HighError { code: self.code + 100 }; }
}

result.Result<int, LowError> function low(int value) {
    if (value < 0) { return result.err(LowError { code: -value }); }
    return result.ok(value * 2);
}

result.Result<int, HighError> function high(int value) {
    let int scaled = propagate low(value);
    return result.ok(scaled + 1);
}

option.Option<int> function required(option.Option<int> value) {
    return option.Option<int>.Some(propagate value);
}
```

Postfix `?` remains fully supported with its existing rules: it accepts only a `Result` from a call or binding, requires the enclosing function to return a `Result` with the exact same error type, and performs no conversion or `Option` propagation. `value?` and `propagate value` share the same `Result` enum and cleanup path. Migrate `call()?` to `propagate call()` when an explicit spelling is preferred; add an `Into<TargetError>` impl when converting error types. The full design and migration rules are in `docs/propagation.md`.

The postfix example below is unchanged:

```nirqoba
import result;

result.Result<int, int> function checked_div(int a, int b) {
    if (b == 0) {
        return result.err(1);
    }
    return result.ok(a / b);
}

result.Result<int, int> function compute(int x, int y) {
    let q = checked_div(x, y)?;
    return result.ok(q * 2);
}
```

<a id="s13-3"></a>
### 13.3 Single-Expression `attempt ... fetch_error`

```ebnf
AttemptExpr ::= 'attempt' Expr 'fetch_error' '{' ErrorArm+ '}'
ErrorArm    ::= 'error_type' Variant ('OR' Variant)* ':' ErrorAction ';'
              | 'default' ':' ErrorAction ';'
ErrorAction ::= 'fallback' Expr | 'return' Expr? | Stmt
```

```nirqoba
enum IoErr { NotFound, Denied, Timeout }

Result<int, IoErr> function read_metric(int mode) {
    if (mode == 0) { return Result<int, IoErr>.Ok(100); }
    if (mode == 1) { return Result<int, IoErr>.Err(IoErr.Denied); }
    return Result<int, IoErr>.Err(IoErr.NotFound);
}

int function load_metric(int mode) {
    let int value = attempt read_metric(mode) fetch_error {
        error_type NotFound: fallback 0;
        error_type Denied OR Timeout: fallback -1;
    };
    return value;
}
```

<a id="s13-4"></a>
### 13.4 Grouped `attempt { ... resolve ... } fetch_error`

Grouped `attempt` blocks let multiple fallible `attempt call()` steps share a single `fetch_error` handler while guaranteeing deterministic `Drop` teardown of every already-initialized local if a later step fails:

```nirqoba
int function pipeline(int mode) {
    let int total = attempt {
        let int a = attempt read_metric(mode);
        let int b = attempt read_metric(0);
        resolve a + b;
    } fetch_error {
        error_type Denied: fallback 50;
        error_type NotFound OR Timeout: return -1;
    };
    return total;
}
```

---

<a id="part-14"></a>
## Part 14: Memory Model & Compiler-Driven Memory Management (CDMM)

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 13](#part-13) | [Next: Part 15: Allocators, Arenas, Pools & GC](#part-15)

Nirqoba's hybrid memory model gives deterministic ownership and zero-cost borrowing by default while letting the compiler (CDMM) and developer choose stack promotion, arenas, pools, sharded reference counting, manual allocation, or opt-in generational GC per allocation site.

<a id="s14-1"></a>
### 14.1 Ownership Categories

| Category | Qualifier / Type | Lifetime & Release Mechanism |
|---|---|---|
| **Copy / Trivial** | Scalars, `bool`, `char`, trivial structs/arrays | Bitwise copy; no cleanup required |
| **Unique Owned** | `owned ptr T`, `string_owned`, `memory.owned_array<T>`, owning structs (`List<T>`, `File`) | Single owner; moves on assignment/call/return; deterministic `Drop` + deallocation on scope exit |
| **Borrowed** | `borrow ptr T`, `borrow mut ptr T`, `borrow array_view<T>`, `string` | Non-owning reference checked by CFG borrow flow; zero runtime overhead |
| **Shared** | `shared` allocations | Sharded atomic reference count; deterministic final-release cleanup; cycle boundary documented |
| **Arena / Pool** | Tracked arena & pool allocations | Tied to arena/pool scope lifetime; bulk reset/destroy; escape rejected at compile time |
| **Manual** | Explicit `manual` allocator handles | Explicit allocation/release pairing checked for provenance and double-free |
| **Managed (Opt-In GC)** | `managed` / `gc.*` allocations | Generational incremental collector (`H0`/`H8`/`H16`); zero GC IR emitted in non-managed functions |

<a id="s14-2"></a>
### 14.2 Move Semantics & Use-After-Move Prevention

- Assigning or passing an owned value (`string_owned`, `List<T>`, `owned ptr T`) **moves** ownership to the destination.
- Reading or moving from a moved-from binding is rejected at compile time (`NRQ3033` / ownership violation).
- Returning a local owned binding transfers ownership to the caller without invoking `Drop` in the callee.
- **Conditional moves:** Moving in one branch of an `if`/`else` leaves the binding "maybe moved" after the merge; it cannot be read unless reinitialized on all paths, and CDMM tracks drop flags automatically so it is freed at most once.

```nirqoba
void function consume(string_owned text) {
    print(text);
    // `text` is freed deterministically here
}

int function main() {
    let string_owned s = "" + "hello";
    consume(s);
    // WRONG: `print(s);` here is a compile-time use-after-move error!
    return 0;
}
```

<a id="s14-3"></a>
### 14.3 Borrow Checker Rules

1. **Shared immutability:** Multiple `borrow ptr T` or `borrow array_view<T>` borrows of the same owner may coexist simultaneously.
2. **Mutable exclusivity:** While a `borrow mut ptr T` or `borrow mut source array_view<T>` is active, no other read or write borrow (and no direct mutation/move/release of the owner) is allowed.
3. **Disjoint fields:** Borrowing distinct fields of the same struct simultaneously is allowed.
4. **No dangling returns:** A function cannot return a borrow to a local variable; returning a borrow is only valid when tied to a caller-supplied borrow parameter.
5. **Loop & branch scoping:** Borrows created inside a loop body expire at the end of each iteration.

<a id="s14-4"></a>
### 14.4 Escape Analysis, Stack Promotion & `--inspect-cdmm`

- Local `memory.owned_array<T>` and `memory.allocate<T>` calls that do not escape the function are automatically promoted to entry-block stack slots (`alloca_at_entry`) with a 16-byte SIMD alignment floor, eliminating heap traffic completely.
- Loop-scoped allocations that do not escape the loop are promoted to scoped loop arenas.
- Pass `--inspect-cdmm` to `nirqoba build` or `nirqoba run` to print every automated CDMM placement decision (`stack`, `arena`, `owned`, `gc`) and its justification to `stderr`.

---

<a id="part-15"></a>
## Part 15: Explicit Allocators, Arenas, Pools, and Opt-In GC

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 14](#part-14) | [Next: Part 16: Async & Concurrency](#part-16)

<a id="s15-1"></a>
### 15.1 Core `memory.*` Primitives

| Operation | Description |
|---|---|
| `memory.owned_array<T>(len)` | Allocates a uniquely owned contiguous array of `len` elements of type `T`. Released automatically on scope exit. |
| `memory.array_view<T>(arr, offset, len)` | Creates a zero-cost borrowed slice view over `arr[offset .. offset + len)`. |
| `memory.allocate<T>(bytes)` | Allocates raw typed heap storage (`ptr T`) of `bytes` bytes (typically `sizeof(T) * count`). |
| `memory.deallocate(ptr)` | Releases a manually managed `memory.allocate` pointer. |
| `sizeof(T)` | Compile-time size in bytes of type `T` (accounts for `@repr(C)` or packed array layouts). |

<a id="s15-2"></a>
### 15.2 Tracked Arenas and Pools

Arenas provide O(1) bump allocation and O(1) bulk reset/destruction with compile-time escape checking:
- Values allocated from an arena cannot escape the arena's lexical scope or survive an arena reset.
- Pools provide fixed-slot reuse with per-object release and bulk teardown.
- Supported allocator families: `general`, `arena`, `pool`, `slab`, `stack`, `region`, `buddy`, `tlsf`.
- Arena and pool paths emit **zero GC runtime calls** (verified by `tests/memory_model/arena_*` and `pool_*`).

<a id="s15-3"></a>
### 15.3 Opt-In Generational Incremental GC (`gc.*`)

Nirqoba's tracing garbage collector is **strictly opt-in**:
- Functions that do not touch managed values emit **zero** mutator enter/leave calls, **zero** shadow-stack root frames, and **zero** safepoints.
- Managed objects select adaptive headers per layout:
  - **H0 (Headerless):** Trace-free leaf payloads (0-byte header overhead, hardened TLAB bump allocation).
  - **H8 (Compact 8-byte header):** Single-element non-SoA managed objects fitting within a page.
  - **H16 (Extended 16-byte header):** SoA blocks and oversized allocations.
- **Generational & Incremental:** Young objects allocate from thread-local allocation buffers (TLABs), promote to old generation after surviving two minor cycles, and trace/sweep incrementally in bounded slices.
- **Explicit control:** `gc.collect()` triggers a full collection cycle; `gc.set_region_limit(...)` / `gc.set_trigger_percent(...)` tune memory budgets.

---

<a id="part-16"></a>
## Part 16: Concurrency & Asynchronous Programming

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 15](#part-15) | [Next: Part 17: Modules & `Nirqoba.toml`](#part-17)

Nirqoba implements **stackless coroutine state machines** with structured concurrency, lazy thread-pool initialization (zero background threads unless concurrency is used), and cooperative cancellation.

<a id="s16-1"></a>
### 16.1 `async` Functions, `Task<T>`, `launch`, `launch_io`, and `await`

```nirqoba
async int function compute(int x) {
    await task.sleep(5);
    return x * 2;
}

int function main() {
    task.configure(2, 2);   // (cpu_workers, io_workers)
    task_scope {
        Task<int> a = launch compute(10);      // CPU worker pool
        Task<int> b = launch_io compute(20);   // I/O worker pool
        int ra = await a;
        int rb = await b;
        print(ra + rb);                        // 60
    }
    return 0;
}
```

- `await` outside an `async` function (except structured top-level awaits supported in `main`) emits `NRQ3038`.
- `task_scope { ... }` guarantees every child `Task<T>` launched inside completes (or is cancelled and joined) before the scope exits, preventing orphan background tasks.
- Owned locals live across `await` suspension points are stored in the coroutine frame and dropped deterministically even on cancellation.

<a id="s16-2"></a>
### 16.2 Combinators: `task.join`, `task.select`, and `with_timeout`

- **`await task.select(t1, t2)`:** Resumes when the first task completes and returns `(winner_index, winner_value)`. The losing task remains untouched and awaitable.
- **`await task.join(t1, t2)`:** Awaits all tasks and returns a tuple of their results.
- **`with_timeout(ms) { ... }`:** Cancels suspended operations inside the block if `ms` milliseconds elapse; inspect `task.scope_error()` if needed.

```nirqoba
async int function bounded_work() {
    with_timeout(100) {
        await task.sleep(5);
        print("completed in time");
    }
    return 0;
}
```

<a id="s16-3"></a>
### 16.3 Typed Channels (`Channel<T>`) & Async Streams (`await for`)

```nirqoba
async int function producer(Channel<int> ch) {
    bool ok1 = await channel.send(ch, 10);
    bool ok2 = await channel.send(ch, 20);
    channel.close(ch);
    return 0;
}

int function main() {
    var ch = channel.create<int>(4);
    defer channel.release(ch);
    task_scope {
        Task<int> p = launch producer(ch);
        var int val = 0;
        while (await channel.receive(ch, &val)) {
            print(val);
        }
        int done = await p;
    }
    return 0;
}
```

For streaming sequences, create a stream with `stream.create<T>(cap)` (released via `defer stream.release(s);`) and iterate asynchronously with `await for (T item in s) { ... }`.

<a id="s16-4"></a>
### 16.4 Coroutine-Safe Synchronization (`Mutex` & `Semaphore`)

- `var m = Mutex.create();` + `defer mutex.release(m);` -> `await mutex.lock(m);` / `mutex.unlock(m);` / `mutex.is_locked(m)`.
- `var sem = Semaphore.create(permits);` + `defer semaphore.destroy(sem);` -> `await semaphore.acquire(sem);` / `semaphore.release(sem);` / `semaphore.count(sem)`.

---

<a id="part-17"></a>
## Part 17: Modules, Visibility, and `Nirqoba.toml` Projects

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 16](#part-16) | [Next: Part 18: C FFI](#part-18)

<a id="s17-1"></a>
### 17.1 `module` and `import` Declarations

```nirqoba
// file: geometry.nrqba
module geometry;

public int function area(int w, int h) {
    return w * h;
}

private int function helper(int x) {
    return x + 1;
}
```

```nirqoba
// file: main.nrqba
import geometry;

int function main() {
    print(geometry.area(6, 7));   // 42
    // geometry.helper(1) -> NRQ3030 (private access violation)
    return 0;
}
```

- **Path Import Aliasing (`import "path/to/module" as alias;`):** Bind an imported file or subdirectory path to a concise, collision-free local identifier (`import "sub/file1" as gfxlib; gfxlib.CustomGfxAPI.getHardwareData();`).
  - Aliasing is **scoped per importing module** and **replaces** the default filename stem in that file (referring to `file1.*` after aliasing to `gfxlib` emits `NRQ3011`).
  - Multiple files with the same filename stem (`import "dir_a/util" as util_a; import "dir_b/util" as util_b;`) load as distinct canonical modules without conflict.
  - Duplicate or conflicting import bindings in the same module emit `NRQ3032`, while `private` members accessed through an alias still enforce `NRQ3030` against the target module's canonical identity.
- **Search order & `<dir>_<stem>` libraries:** Importer's directory -> `--module-path <dir>` / project dependency directories -> `lib/std/`, `lib/std/collections/`, `lib/win32/`, and `lib/vulkan/` (with automatic fallback to `<exe_dir>/../lib/` for installed toolchains). Companion library stem collisions resolve via `<dir>_<stem>` (`import vulkan_types;` -> `vulkan/types.nrqba`, `import win32_vulkan;` -> `win32/vulkan.nrqba`).
- **Cross-module structs, classes, and `type` aliases:** Imported modules canonicalize their structs and classes under their canonical module identity so two modules can define the same bare name (`alpha.Token` vs `beta.Token`) without collision. Qualified struct literals (`geom.Point { x: 1, y: 2 }`), `.` and `::` static method calls (`alpha.Token::new(1)`, `gfxlib.CustomGfxAPI.getHardwareData()`), and cross-module `public type` aliases (`types.HWND`, usable in signatures, structs, and `as` casts) are supported first-class.
- **Unqualified imports (`import module;`):** Public exports of an imported module are visible unqualified in the importing module in addition to the existing `module.name` qualified access. Unqualified binding is compile-time only and emits direct references; no runtime module lookup is added. Locals/parameters shadow imported names, current-module declarations take priority over imports, and the resolution order is locals/parameters -> current module -> selective imports (`import module.item;`) -> whole-module imports (including aliased imports) -> root fallback. Struct field types resolve in their declaring module context.
- **Selective imports (`import module.item;`):** Bring only the named public item(s) from a module into unqualified scope. Selective imports take priority over whole-module imports from other modules. Aliases remain supported and continue to bind the qualified `alias.name` form.
- **Import ambiguity (`NRQ3042` / `kAmbiguousImport`):** If two or more imported modules expose the same unqualified public name at the same priority level, compilation fails with deterministic `NRQ3042`; the diagnostic lists the competing modules in sorted, deduplicated order. Resolve with a selective import, an alias, or qualified access.
- **Diagnostics:** Missing module -> `NRQ3028`; Cyclic import -> `NRQ3029`; Private access -> `NRQ3030`; Duplicate module -> `NRQ3031`; Import conflict / duplicate alias -> `NRQ3032`; Ambiguous unqualified import -> `NRQ3042`. See `docs/imports.md` for the full resolution model.

<a id="s17-2"></a>
### 17.2 Project Manifest (`Nirqoba.toml`)

Scaffold a complete project with `nirqoba new my_app`:

```toml
[package]
name = "my_app"
version = "0.1.0"

[bin]
name = "my_app"
path = "src/main.nrqba"

[dependencies]
utils = { path = "../utils" }
win32 = { path = "../lib/win32" }

[build]
link_libs = ["user32", "gdi32"]
link_args = ["/NOLOGO"]
```

- `[build]` `link_libs` and `link_args` are automatically aggregated and deduplicated across the root manifest and all transitive path dependencies.
- `nirqoba build` / `nirqoba run` / `nirqoba check` automatically discover `Nirqoba.toml` in the current directory.
- `nirqoba test [-- <args>...]` builds and executes every `.nrqba` test program under `tests/`.
- Manifest errors emit `NRQ5011` (invalid manifest), `NRQ5012` (missing entry point), `NRQ5013` (dependency cycle), and `NRQ5014` (test failed).

---

<a id="part-18"></a>
## Part 18: C Foreign Function Interface (FFI)

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 17](#part-17) | [Next: Part 19: Standard Library & Intrinsics](#part-19)

<a id="s18-1"></a>
### 18.1 `extern "C"` Declarations, Calling Conventions & Variadics (`...`)

```ebnf
ExternDecl  ::= 'extern' AbiString? CallConv? ReturnType CallConv? 'function' CallConv? Identifier '(' ParamList? (',' '...')? ')' ';'
AbiString   ::= '"C"' | '"cdecl"' | '"stdcall"' | '"system"' | '"fastcall"' | '"win64"' | '"sysv64"' | '"vectorcall"'
CallConv    ::= '__cdecl' | '__stdcall' | '__fastcall' | '__win64' | '__sysv64' | '__vectorcall'
```

```nirqoba
extern "C" __stdcall void function Sleep(uint32 ms);
extern "C" __stdcall ptr byte function GetStdHandle(int32 std_handle);
extern "C" __cdecl int32 function printf(ptr byte format, ...);
extern "stdcall" uint32 function GetCurrentProcessId();

int function main() {
    Sleep(0 as uint32);
    let int32 n = 42 as int32;
    let float f = 2.5 as float;  // promotes to double in C variadic tail
    printf("n=%d f=%.1f\n", n, f);
    return 0;
}
```

- Calling conventions lower directly to MLIR/LLVM calling conventions (`x86_stdcallcc`, `x86_fastcallcc`, `win64cc`, `x86_64_sysvcc`, `x86_vectorcallcc`, or default `ccc` for `__cdecl`/`"C"`) on both the external declaration and every call site.
- Combining callee-cleanup calling conventions (`__stdcall`, `__fastcall`, `__vectorcall`) with variadic `...` is rejected at parse time (`NRQ3015`).
- Duplicate or conflicting calling-convention annotations on the same declaration are rejected (`NRQ3015`).
- Variadic `extern "C"` calls build `var_callee_type` per call site so distinct call shapes to the same variadic symbol (e.g., `printf` with different argument lists) never leak state between calls.

<a id="s18-2"></a>
### 18.2 `@repr(C)` Structs, Opaque Handles & ABI Rules

- Only `@repr(C)` structs may cross a C FFI boundary by value; non-`@repr(C)` structs are rejected at compile time because Nirqoba reorders their fields. Visibility modifiers (`public`/`private`) may appear either before or after `@repr(C)` (`public @repr(C) struct ...` or `@repr(C) public struct ...`).
- `@repr(C)` structs may contain raw C pointer fields (`ptr void`, `ptr byte`, `ptr fn(...) -> R`) without CDMM `owned`/`borrow` qualifiers.
- Unqualified `ptr void` is an opaque unowned FFI handle (`HWND`, `HDC`, `HINSTANCE`, `LPVOID`, `VkInstance`, `VkDevice`): CDMM never emits `memory.deallocate` on scope exit, and raw `ptr T` pointers returned from `extern "C"` default to unowned raw pointers rather than owned allocations.
- At `extern "C"` call sites: `nullptr` is accepted for any `ptr T` parameter, raw `ptr T` converts implicitly to `ptr void`, and static `string` literals convert directly to `ptr byte` (both in `extern "C"` calls and in `@repr(C)` struct initializers).
- C variadic calls automatically apply C default argument promotions (`float` -> `double`).
- Passing a capturing closure as a C function pointer is rejected; capture-free closures and named functions degrade cleanly to raw C function pointers in `extern "C"` calls and `@repr(C)` struct initializers (e.g., Win32 `WNDCLASSEXA.lpfnWndProc`). When invoking a cached `ptr fn(...) -> R` field stored inside a struct or class, copy it into a local `let` binding before calling.

---

<a id="part-19"></a>
## Part 19: Complete Standard Library (`lib/std/`) & Built-In Intrinsics Reference

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 18](#part-18) | [Next: Part 20: CLI, Optimization & `--debug`](#part-20)

<a id="s19-0"></a>
### 19.0 Built-In Compiler Intrinsics (No `import` Required)

| Intrinsic | Signature / Usage | Notes |
|---|---|---|
| `print(x)` | `void` | Prints any scalar, `bool`, `char`, `string`, `string_owned` followed by newline |
| `input()` | `string_owned` | Reads a line from standard input |
| `sizeof(T)` | `int` | Compile-time byte size of type `T` |
| `math.sqrt(x)` / `math.abs(x)` / `math.floor(x)` / `math.ceil(x)` / `math.sin(x)` / `math.cos(x)` | `double` | Hardware-lowered math intrinsics |
| `time.now()` | `int64` | Unix epoch milliseconds |
| `system.exit(code)` | `void` (`noreturn`) | Immediate OS process exit |
| `file.read_text(path)` | `string` | Reads entire text file into a borrowed process-lifetime `string` (NOT `string_owned`) |
| `file.read_text_owned(path)` | `string_owned` | Reads entire text file into a CDMM-owned `string_owned` |
| `file.write_text(path, content)` | `int` | Writes/truncates file (`0` on success) |
| `file.append_text(path, content)` | `int` | Appends to file (`0` on success) |
| `file.exists(path)` | `bool` | Checks if path exists as a non-directory file |
| `memory.owned_array<T>(len)` | owned array | Uniquely owned contiguous array |
| `memory.array_view<T>(owner, off, len)` | `array_view<T>` | Borrowed slice view |
| `memory.allocate<T>(bytes)` | `ptr T` | Typed raw heap allocation |
| `memory.deallocate(p)` | `void` | Frees raw heap allocation |
| `drop.in_place<T>(&slot)` | `void` | Runs `T`'s `Drop` + CDMM release in place |
| `gc.collect()` | `void` | Triggers an explicit full GC cycle |

<a id="s19-1"></a>
### 19.1 `lib/std/collections/list.nrqba` (`import list;`)

Growable owned dynamic array `List<T>` with `Drop` element teardown.

**Authoritative Standard Library Source (`1.0-stable`):**

```nirqoba
module list;
import option;

// A list of `T`.
//
// The elements live in one owned block and the header records how many of them
// are live. When the list is destroyed, `Drop::drop` tears down each live
// element in place (`0 .. len - 1`) via `drop.in_place<T>` before the CDMM
// field walk releases the backing block itself. A push into a full list grows
// the block: live elements transfer into the new block without invoking their
// destructors, and replacing `items` releases only the old backing block.
struct List<T> {
    public owned ptr T items;
    public int len;
    public int cap;
}

impl<T> Drop for List<T> {
    void function drop() {
        var int index = 0;
        while (index < self.len) {
            drop.in_place<T>(&self.items[index]);
            index = index + 1;
        }
    }
}

List<T> function list_new<T>(int capacity) {
    var int room = capacity;
    if (room < 1) {
        room = 1;
    }
    let int element_size = sizeof(T);
    if (element_size <= 0 ||
        room > (2147483647 as int) / element_size) {
        return List<T> { items: nullptr, len: 0, cap: 0 };
    }
    var ptr T allocated = memory.allocate<T>(element_size * room);
    if (allocated == nullptr) {
        return List<T> { items: nullptr, len: 0, cap: 0 };
    }
    return List<T> {
        items: allocated,
        len: 0,
        cap: room
    };
}

// Grow the backing block and transfer the live elements into the new storage.
// Moving each live element into `block[index]` transfers ownership without
// running its destructor; re-pointing `(*list).items = block` then frees only
// the previous backing block. A growth that would overflow the capacity or
// byte size, or whose allocation fails, leaves the list unchanged and reports
// false.
bool function list_grow<T>(borrow mut ptr List<T> list) {
    let int old_cap = (*list).cap;
    if (old_cap < 0 || old_cap > (2147483647 as int) / 2) {
        return false;
    }
    var int bigger = old_cap * 2;
    if (bigger < 2) {
        bigger = 2;
    }
    let int element_size = sizeof(T);
    if (element_size <= 0 ||
        bigger > (2147483647 as int) / element_size) {
        return false;
    }
    var ptr T block = memory.allocate<T>(element_size * bigger);
    if (block == nullptr) {
        return false;
    }
    var int index = 0;
    while (index < (*list).len) {
        block[index] = (*list).items[index];
        index = index + 1;
    }
    (*list).items = block;
    (*list).cap = bigger;
    return true;
}

// True when the value was stored. A full list grows first, so the answer is true
// unless growing fails.
bool function list_push<T>(borrow mut ptr List<T> list, T value) {
    if ((*list).len == (*list).cap) {
        if (!list.list_grow<T>(list)) {
            return false;
        }
    }
    (*list).items[(*list).len] = value;
    (*list).len = (*list).len + 1;
    return true;
}

T function list_get<T>(borrow ptr List<T> list, int index) {
    return (*list).items[index];
}

void function list_set<T>(borrow mut ptr List<T> list, int index, T value) {
    drop.in_place<T>(&(*list).items[index]);
    (*list).items[index] = value;
}

int function list_len<T>(borrow ptr List<T> list) {
    return (*list).len;
}

int function list_capacity<T>(borrow ptr List<T> list) {
    return (*list).cap;
}

bool function list_is_empty<T>(borrow ptr List<T> list) {
    return (*list).len == 0;
}

// Destroy every live element in place and reset the length to zero while
// keeping the allocated backing block for reuse.
void function list_clear<T>(borrow mut ptr List<T> list) {
    var int index = 0;
    while (index < (*list).len) {
        drop.in_place<T>(&(*list).items[index]);
        index = index + 1;
    }
    (*list).len = 0;
}

// The element at `index`, or `None` when the index is out of range. The bounds
// check and the answer meet in one `match`, so a caller cannot read a slot the
// list does not hold.
option.Option<T> function list_get_checked<T>(borrow ptr List<T> list, int index) {
    if (index < 0 || index >= (*list).len) {
        return option.Option<T>.None;
    }
    return option.Option<T>.Some((*list).items[index]);
}

// The index of the first element equal to `value`, or `None`.
option.Option<int> function list_index_of<T>(borrow ptr List<T> list, T value) {
    var int index = 0;
    while (index < (*list).len) {
        if ((*list).items[index] == value) {
            return option.Option<int>.Some(index);
        }
        index = index + 1;
    }
    return option.Option<int>.None;
}
```

<a id="s19-2"></a>
### 19.2 `lib/std/collections/hashmap.nrqba` (`import hashmap;`)

Open-addressed generic hash map `HashMap<K, V>` with `Drop` key/value teardown and hash helpers.

**Authoritative Standard Library Source (`1.0-stable`):**

```nirqoba
module hashmap;
import option;

// A hash map from `K` to `V`.
//
// The table is one owned block of entries plus the count of the ones in use, so
// the CDMM field walk releases it with the map. Keys are compared with the
// language's own `==`, which is concrete by the time a call is instantiated, so
// the map needs no equality object. Hashing cannot be derived from `K` (there is
// no operator overloading), so the caller passes the hash it wants: `hash_text`,
// `hash_int` and `hash_bool` below cover the usual keys, and any other type
// supplies its own. The capacity is fixed at construction; a put into a table
// that is half full reports the failure instead of growing.
struct MapEntry<K, V> {
    public bool used;
    public int hash;
    public K key;
    public V value;
}

struct HashMap<K, V> {
    public owned ptr MapEntry<K, V> entries;
    public int capacity;
    public int count;
}

impl<K, V> Drop for HashMap<K, V> {
    void function drop() {
        var int index = 0;
        while (index < self.capacity) {
            if (self.entries[index].used) {
                drop.in_place<K>(&self.entries[index].key);
                drop.in_place<V>(&self.entries[index].value);
            }
            index = index + 1;
        }
    }
}

HashMap<K, V> function map_new<K, V>(int capacity) {
    var int room = capacity;
    if (room < 1) {
        room = 1;
    }
    var ptr MapEntry<K, V> block =
        memory.allocate<MapEntry<K, V>>(sizeof(MapEntry<K, V>) * room);
    var int index = 0;
    while (index < room) {
        block[index].used = false;
        index = index + 1;
    }
    return HashMap<K, V> { entries: block, capacity: room, count: 0 };
}

// Where a hash lands. A negative hash still names a slot: the remainder is moved
// into the table instead of wrapping to a negative index.
int function map_slot(int hash, int capacity) {
    var int slot = hash % capacity;
    if (slot < 0) {
        slot = slot + capacity;
    }
    return slot;
}

// True when the value was stored or replaced an existing key.
bool function map_put<K, V>(borrow mut ptr HashMap<K, V> map, K key, int hash,
                           V value) {
    var int slot = hashmap.map_slot(hash, (*map).capacity);
    var int probes = 0;
    while (probes < (*map).capacity) {
        if (!(*map).entries[slot].used) {
            if ((*map).count * 2 >= (*map).capacity) {
                return false;
            }
            (*map).entries[slot].used = true;
            (*map).entries[slot].hash = hash;
            (*map).entries[slot].key = key;
            (*map).entries[slot].value = value;
            (*map).count = (*map).count + 1;
            return true;
        }
        if ((*map).entries[slot].hash == hash &&
            (*map).entries[slot].key == key) {
            drop.in_place<V>(&(*map).entries[slot].value);
            (*map).entries[slot].value = value;
            return true;
        }
        slot = (slot + 1) % (*map).capacity;
        probes = probes + 1;
    }
    return false;
}

// The value under `key`, or `None` when the key was never put. The probe stops
// at the first free entry, because a put always fills the first free entry on the
// key's own probe path.
option.Option<V> function map_get<K, V>(borrow ptr HashMap<K, V> map, K key, int hash) {
    var int slot = hashmap.map_slot(hash, (*map).capacity);
    var int probes = 0;
    while (probes < (*map).capacity) {
        if (!(*map).entries[slot].used) {
            return option.Option<V>.None;
        }
        if ((*map).entries[slot].hash == hash &&
            (*map).entries[slot].key == key) {
            return option.Option<V>.Some((*map).entries[slot].value);
        }
        slot = (slot + 1) % (*map).capacity;
        probes = probes + 1;
    }
    return option.Option<V>.None;
}

// The same lookup, answered as a plain question. Probing the bucket directly
// avoids copying `V`, so containment checks remain safe when `V` owns storage.
bool function map_contains<K, V>(borrow ptr HashMap<K, V> map, K key, int hash) {
    var int slot = hashmap.map_slot(hash, (*map).capacity);
    var int probes = 0;
    while (probes < (*map).capacity) {
        if (!(*map).entries[slot].used) {
            return false;
        }
        if ((*map).entries[slot].hash == hash &&
            (*map).entries[slot].key == key) {
            return true;
        }
        slot = (slot + 1) % (*map).capacity;
        probes = probes + 1;
    }
    return false;
}

// The value under `key`, or the fallback when there is none.
V function map_get_or<K, V>(borrow ptr HashMap<K, V> map, K key, int hash,
                            V fallback) {
    return match hashmap.map_get<K, V>(map, key, hash) {
        option.Option.Some(found) => found,
        option.Option.None => fallback
    };
}

bool function map_remove<K, V>(borrow mut ptr HashMap<K, V> map, K key,
                               int hash) {
    var int slot = hashmap.map_slot(hash, (*map).capacity);
    var int probes = 0;
    while (probes < (*map).capacity) {
        if (!(*map).entries[slot].used) {
            return false;
        }
        if ((*map).entries[slot].hash == hash &&
            (*map).entries[slot].key == key) {
            drop.in_place<K>(&(*map).entries[slot].key);
            drop.in_place<V>(&(*map).entries[slot].value);
            (*map).entries[slot].used = false;
            (*map).count = (*map).count - 1;
            return true;
        }
        slot = (slot + 1) % (*map).capacity;
        probes = probes + 1;
    }
    return false;
}

int function map_len<K, V>(borrow ptr HashMap<K, V> map) {
    return (*map).count;
}

int function map_capacity<K, V>(borrow ptr HashMap<K, V> map) {
    return (*map).capacity;
}

// Hash functions for the key types a program usually stores. They are ordinary
// functions, so a program with its own key type writes its own hash and passes it
// to the same map.
int function hash_int(int value) {
    var int mixed = value;
    if (mixed < 0) {
        mixed = -mixed;
    }
    return mixed;
}

int function hash_bool(bool value) {
    if (value) {
        return 1;
    }
    return 0;
}

int function hash_text(string value) {
    var int total = 0;
    var int index = 0;
    while (index < value.length) {
        total = (total * 31 + (value[index] as int)) % 1000003;
        index = index + 1;
    }
    return total;
}

int function hash_owned_text(borrow ptr string_owned value) {
    var int total = 0;
    var int index = 0;
    while (index < (*value).length) {
        total = (total * 31 + ((*value)[index] as int)) % 1000003;
        index = index + 1;
    }
    return total;
}
```

<a id="s19-3"></a>
### 19.3 `lib/std/collections/set.nrqba` (`import set;`)

Generic hash set `Set<T>` with `Drop` element teardown.

**Authoritative Standard Library Source (`1.0-stable`):**

```nirqoba
module set;

// A set of `T`.
//
// An entry is the element itself plus the flag that says the slot is taken. The
// table is one owned block, so the CDMM field walk releases it with the set; the
// elements are compared with the language's own `==`, which is concrete by the
// time a call is instantiated. The capacity is fixed at construction.
struct SetEntry<T> {
    public bool used;
    public int hash;
    public T value;
}

struct Set<T> {
    public owned ptr SetEntry<T> entries;
    public int capacity;
    public int count;
}

impl<T> Drop for Set<T> {
    void function drop() {
        var int index = 0;
        while (index < self.capacity) {
            if (self.entries[index].used) {
                drop.in_place<T>(&self.entries[index].value);
            }
            index = index + 1;
        }
    }
}

Set<T> function set_new<T>(int capacity) {
    var int room = capacity;
    if (room < 1) {
        room = 1;
    }
    var ptr SetEntry<T> block =
        memory.allocate<SetEntry<T>>(sizeof(SetEntry<T>) * room);
    var int index = 0;
    while (index < room) {
        block[index].used = false;
        index = index + 1;
    }
    return Set<T> { entries: block, capacity: room, count: 0 };
}

int function set_slot(int hash, int capacity) {
    var int slot = hash % capacity;
    if (slot < 0) {
        slot = slot + capacity;
    }
    return slot;
}

bool function set_contains<T>(borrow ptr Set<T> set, T value, int hash) {
    var int slot = set.set_slot(hash, (*set).capacity);
    var int probes = 0;
    while (probes < (*set).capacity) {
        if (!(*set).entries[slot].used) {
            return false;
        }
        if ((*set).entries[slot].hash == hash &&
            (*set).entries[slot].value == value) {
            return true;
        }
        slot = (slot + 1) % (*set).capacity;
        probes = probes + 1;
    }
    return false;
}

// True when the value was added; false when it was already there or the table is
// full.
bool function set_add<T>(borrow mut ptr Set<T> set, T value, int hash) {
    var int slot = set.set_slot(hash, (*set).capacity);
    var int probes = 0;
    while (probes < (*set).capacity) {
        if (!(*set).entries[slot].used) {
            if ((*set).count * 2 >= (*set).capacity) {
                return false;
            }
            (*set).entries[slot].used = true;
            (*set).entries[slot].hash = hash;
            (*set).entries[slot].value = value;
            (*set).count = (*set).count + 1;
            return true;
        }
        if ((*set).entries[slot].hash == hash &&
            (*set).entries[slot].value == value) {
            return false;
        }
        slot = (slot + 1) % (*set).capacity;
        probes = probes + 1;
    }
    return false;
}

bool function set_remove<T>(borrow mut ptr Set<T> set, T value, int hash) {
    var int slot = set.set_slot(hash, (*set).capacity);
    var int probes = 0;
    while (probes < (*set).capacity) {
        if (!(*set).entries[slot].used) {
            return false;
        }
        if ((*set).entries[slot].hash == hash &&
            (*set).entries[slot].value == value) {
            drop.in_place<T>(&(*set).entries[slot].value);
            (*set).entries[slot].used = false;
            (*set).count = (*set).count - 1;
            return true;
        }
        slot = (slot + 1) % (*set).capacity;
        probes = probes + 1;
    }
    return false;
}

int function set_len<T>(borrow ptr Set<T> set) {
    return (*set).count;
}

int function set_capacity<T>(borrow ptr Set<T> set) {
    return (*set).capacity;
}
```

<a id="s19-4"></a>
### 19.4 `lib/std/collections/text_map.nrqba` (`import text_map;`)

Convenience string-keyed wrapper over `hashmap.HashMap<string, V>`.

**Authoritative Standard Library Source (`1.0-stable`):**

```nirqoba
module text_map;

import hashmap;
import option;

// The text-keyed facade over the open-addressed table: `K` is fixed to `string`,
// so a caller never writes the hash by hand. The table is the same `HashMap`, and
// the hash is the one `hashmap.hash_text` defines, so a key has one hash on
// every path.

bool function text_map_put<V>(borrow mut ptr hashmap.HashMap<string, V> map,
                              string key, V value) {
    return hashmap.map_put<string, V>(map, key, hashmap.hash_text(key), value);
}

option.Option<V> function text_map_get<V>(borrow ptr hashmap.HashMap<string, V> map,
                                          string key) {
    return hashmap.map_get<string, V>(map, key, hashmap.hash_text(key));
}

bool function text_map_contains<V>(borrow ptr hashmap.HashMap<string, V> map,
                                   string key) {
    return match text_map.text_map_get<V>(map, key) {
        option.Option.Some(found) => true,
        option.Option.None => false
    };
}

V function text_map_get_or<V>(borrow ptr hashmap.HashMap<string, V> map,
                               string key, V fallback) {
    return match text_map.text_map_get<V>(map, key) {
        option.Option.Some(found) => found,
        option.Option.None => fallback
    };
}

int function text_map_len<V>(borrow ptr hashmap.HashMap<string, V> map) {
    return hashmap.map_len<string, V>(map);
}
```

<a id="s19-5"></a>
### 19.5 `lib/std/string.nrqba` (`import string;`)

Owned/borrowed UTF-8 string utilities (`split`, `join`, `to_lower`, `to_upper`, `starts_with`, `ends_with`, `replace`, `code_points`).

**Authoritative Standard Library Source (`1.0-stable`):**

```nirqoba
module string;
import list;

// The standard text surface on top of the compiler's `string` builtins.
//
// A `string` is a borrowed view and a `string_owned` is a buffer this program
// owns; every function here that produces text returns the owned form, so the
// caller's scope releases it exactly once. The functions that only inspect
// text take the borrowed view and return a plain value, so they allocate
// nothing the caller must release.
//
// The case folds and affix tests are ASCII; bytes outside `A`..`Z` / `a`..`z`
// pass through unchanged, so Unicode case mapping is a documented gap of this
// phase rather than a silent corruption of the text.

// Splits `text` at every occurrence of `delimiter`. The parts are copies, so
// the result never aliases the input and the list owns each part until its
// own `Drop` runs. An empty delimiter yields the whole text as one part, and a
// trailing delimiter yields a final empty part: `split("a,", ",")` has two
// parts, `"a"` and `""`.
list.List<string_owned> function split(string text, string delimiter) {
    var int count = text.split_count(text, delimiter);
    var list.List<string_owned> parts = list.list_new<string_owned>(count);
    var int index = 0;
    while (index < count) {
        list.list_push<string_owned>(&parts, text.split_at(text, delimiter, index));
        index = index + 1;
    }
    return parts;
}

// Joins the parts with `separator` between them, into a newly owned buffer.
// The runtime reads the list's storage directly, so no element is moved out of
// it and the list still releases every part exactly once.
string_owned function join(borrow ptr list.List<string_owned> parts, string separator) {
    return text.join_list(parts, separator);
}

// The `index`th part as a borrowed view. Reading through this never transfers
// ownership, so the list keeps releasing every part and the caller must not
// release the view.
string function at(borrow ptr list.List<string_owned> parts, int index) {
    return text.element(parts, index);
}

// ASCII lower case of `text`, newly owned.
string_owned function to_lower(string text) {
    return text.lower(text);
}

// ASCII upper case of `text`, newly owned.
string_owned function to_upper(string text) {
    return text.upper(text);
}

// 1 when `text` begins with `prefix`. The empty prefix matches every string.
bool function starts_with(string text, string prefix) {
    return text.starts_with(text, prefix);
}

// 1 when `text` ends with `suffix`. The empty suffix matches every string.
bool function ends_with(string text, string suffix) {
    return text.ends_with(text, suffix);
}

// Every occurrence of `old` replaced by `new`, newly owned. An empty `old`
// replaces nothing and yields a copy of `text`: an empty string occurs between
// every two bytes, and replacing each occurrence has no finite answer.
string_owned function replace(string text, string old, string new) {
    return text.replace(text, old, new);
}

// The UTF-8 code points of an owned buffer, read through the same decoder.
list.List<int> function code_points_owned(string_owned text) {
    var int count = text.code_point_count(text);
    var list.List<int> points = list.list_new<int>(count);
    var int index = 0;
    while (index < count) {
        list.list_push<int>(&points, text.code_point_at(text, index));
        index = index + 1;
    }
    return points;
}

// The UTF-8 code points of `text`, decoded from the bytes. A byte that does not
// begin a well-formed sequence - a stray continuation byte, an overlong or
// truncated lead - is one U+FFFD, so every byte belongs to exactly one answer
// and iteration terminates.
list.List<int> function code_points(string text) {
    var int count = text.code_point_count(text);
    var list.List<int> points = list.list_new<int>(count);
    var int index = 0;
    while (index < count) {
        list.list_push<int>(&points, text.code_point_at(text, index));
        index = index + 1;
    }
    return points;
}
```

<a id="s19-6"></a>
### 19.6 `lib/std/file.nrqba` (`import file;`)

RAII `File` handle with `Drop` + `Result`-returning filesystem operations (`remove`, `rename`, `mkdir`, `list_dir`, `metadata`).

**Authoritative Standard Library Source (`1.0-stable`):**

```nirqoba
module file;
import list;
import result;

// The standard file surface on top of the compiler's `file` builtins.
//
// Every fallible operation wraps the Win32 error code in the standard `Result`
// from `result.nrqba`: no failure panics, so a caller either reads the value
// or handles the error code. A successful operation returns `Ok`, and a failure
// returns `Err` with the code from `fs.last_error`.

// What `metadata` reports: the length in bytes and the last-write time as Unix
// milliseconds.
struct Metadata {
    int64 size;
    int64 modified_time;
}

// A file resource this module owns. The field carries the `file` cleanup domain,
// so the CDMM knows the handle must be closed, and `Drop` below is the close
// step: the owned field's walk feeds the handle to `file.close` when the value
// leaves its scope - including the unwinding of a failure path, which is what
// makes a leaked handle impossible.
struct File {
    owned file ptr byte handle;
}

impl Drop for File {
    void function drop() {
    }
}

// Opens `path` for reading, or for writing when `writable` is true. The handle
// this returns is owned by the `File`, so `Drop` closes it exactly once.
File function open(string path, bool writable) {
    return File { handle: file.open(path, writable) };
}

// Deletes `path`, a file or an empty directory.
result.Result<bool, int> function remove(string path) {
    var int code = fs.remove(path);
    if (code == 0) {
        return result.ok(true);
    }
    return result.err(code);
}

// Renames `from` to `to`, replacing `to` when it exists.
result.Result<bool, int> function rename(string from, string to) {
    var int code = fs.rename(from, to);
    if (code == 0) {
        return result.ok(true);
    }
    return result.err(code);
}

// Creates `path` as a directory.
result.Result<bool, int> function mkdir(string path) {
    var int code = fs.mkdir(path);
    if (code == 0) {
        return result.ok(true);
    }
    return result.err(code);
}

// The number of entries the directory at `path` holds, without `.` and `..`.
result.Result<int, int> function list_dir_count(string path) {
    var int count = fs.list_count(path);
    if (count < 0) {
        return result.err(fs.last_error());
    }
    return result.ok(count);
}

// The `index`th entry name of the directory at `path`, without `.` and `..`,
// as an owned copy. The name is bounded by `list_dir_count`, and an index
// outside it reads as the empty string rather than past the listing.
result.Result<string_owned, int> function list_dir_entry(string path, int index) {
    var int count = fs.list_count(path);
    if (count < 0) {
        return result.err(fs.last_error());
    }
    if (index < 0 || index >= count) {
        return result.err(-1);
    }
    return result.ok(fs.list_name(path, index));
}

// Every entry name of the directory at `path`, in listing order, as owned
// copies. The whole listing is one value: the `List` owns each name, so an
// unwrapped directory hands the caller a collection that releases every name and
// its backing block exactly once.
result.Result<list.List<string_owned>, int> function list_dir(string path) {
    var int count = fs.list_count(path);
    if (count < 0) {
        return result.err(fs.last_error());
    }
    var list.List<string_owned> names = list.list_new<string_owned>(count);
    var int index = 0;
    while (index < count) {
        list.list_push<string_owned>(&names, fs.list_name(path, index));
        index = index + 1;
    }
    return result.ok(names);
}

// The size and last-write time of `path`.
// The fields of a `Metadata` value, read through the module so a program never
// has to spell the imported struct's qualified name to reach them.
int64 function size_of(borrow ptr Metadata value) {
    return value.size;
}

int64 function modified_time_of(borrow ptr Metadata value) {
    return value.modified_time;
}

result.Result<Metadata, int> function metadata(string path) {
    var int64 size = fs.size(path);
    if (size < 0) {
        return result.err(fs.last_error());
    }
    var int64 modified = fs.modified_time(path);
    if (modified < 0) {
        return result.err(fs.last_error());
    }
    return result.ok(Metadata { size: size, modified_time: modified });
}
```

<a id="s19-7"></a>
### 19.7 `lib/std/env.nrqba` (`import env;`)

Process environment: `env.args() -> List<string_owned>`, `env.var(name) -> Result<string_owned, int>`, `env.exit(code)`.

**Authoritative Standard Library Source (`1.0-stable`):**

```nirqoba
module env;
import list;
import result;

// The environment surface a program reads from the process it runs in.
//
// The three operations bridge the safe language to the operating system:
//
//   `args()`    returns every CLI argument after the executable path, in order,
//               as an owned `List<string_owned>`.
//   `var(name)` returns `Ok(value)` for a defined environment variable, or
//               `Err(203)` (Win32 ERROR_ENVVAR_NOT_FOUND) when unset.
//   `exit(code)` terminates the process immediately with `code` as its OS exit
//               status without unwinding remaining frames.

int function variable_missing_error() {
    return 203;
}

extern "C" void function nrq_env_exit(int code);

public void function exit(int code) {
    nrq_env_exit(code);
}

public list.List<string_owned> function args() {
    var list.List<string_owned> table = list.list_new<string_owned>(0);
    var int index = 0;
    var view = env.argument_table();
    while (index < view.length) {
        list.list_push<string_owned>(&table, "" + view[index]);
        index = index + 1;
    }
    return table;
}

public result.Result<string_owned, int> function var(string name) {
    if (!env.has(name)) {
        return result.err(variable_missing_error());
    }
    var string value = env.variable(name);
    return result.ok("" + value);
}
```

<a id="s19-8"></a>
### 19.8 `lib/std/option.nrqba` (`import option;`)

Canonical `Option<T>` (`Some(T)`, `None`) and `option_unwrap_or<T>`.

**Authoritative Standard Library Source (`1.0-stable`):**

```nirqoba
// A value that may be absent. The collections answer lookups with this enum, so a
// caller either reads the element or is told there is none, and never reads a
// sentinel that a real element could also hold.
enum Option<T> {
    Some(T),
    None
}

// The payload, or the fallback when there is none.
T function option_unwrap_or<T>(Option<T> value, T fallback) {
    return match value {
        option.Option.Some(payload) => payload,
        option.Option.None => fallback
    };
}
```

<a id="s19-9"></a>
### 19.9 `lib/std/result.nrqba` (`import result;`)

Canonical `Result<T, E>` (`Ok(T)`, `Err(E)`) and `result_unwrap_or<T, E>`.

**Authoritative Standard Library Source (`1.0-stable`):**

```nirqoba
// The canonical fallible result.
//
// `attempt`, `fetch_error`, `?` and the standard library all speak this one enum:
// there is no compiler-created box behind it. A program that writes `Result<T, E>`
// imports this module, and `import result;` is the whole setup.
enum Result<T, E> {
    Ok(T),
    Err(E)
}

// The payload, or the fallback when the value is an error. The argument is
// consumed: whichever half is not returned is torn down with the enum.
T function result_unwrap_or<T, E>(Result<T, E> value, T fallback) {
    return match value {
        Result.Ok(payload) => payload,
        Result.Err(error) => fallback
    };
}
```

<a id="s19-10"></a>
### 19.10 `lib/std/time.nrqba` (`import time;`)

Synchronous OS thread sleep (`time.sleep_ms(int32 ms)` backed by Win32 `Sleep`), distinct from asynchronous coroutine suspension (`await task.sleep(ms)`).

<a id="s19-11"></a>
### 19.11 `lib/std/random.nrqba` (`import random;`)

Deterministic PCG32 (XSH-RR) PRNG class `random.Rng`:
- Constructors: `Rng.new(uint64 seed) -> Rng`, `Rng.with_stream(uint64 seed, uint64 stream) -> Rng`.
- Methods: `next_u32() -> uint32`, `next_u64() -> uint64`, `next_int() -> int`, `range(int min_val, int max_val) -> int`, `next_double() -> double`, `next_bool() -> bool`.

<a id="s19-12"></a>
### 19.12 `lib/std/terminal.nrqba` (`import terminal;`)

Win32 Console API raw-mode controller (`terminal.Terminal`) and keyboard event wrapper (`terminal.KeyEvent`) for TUI apps and TrueColor console games (`Terminal.new()`, `is_tty()`, `is_raw_mode()`, `enable_raw_mode()`, `disable_raw_mode()`, `poll_key() -> KeyEvent`, `write_ansi(string)`, `clear_screen()`, `move_cursor(int32, int32)`, `set_fg_rgb(int32, int32, int32)`, `set_bg_rgb(int32, int32, int32)`, `reset_style()`, `hide_cursor()`, `show_cursor()`, `flush()`).

<a id="s19-13"></a>
### 19.13 `lib/std/math.nrqba` (`import math;`)

C math library (`ucrt`/`libm`) bindings and 2D physics primitives:
- Constants: `PI`, `TAU`, `HALF_PI`, `E`, `DEG_TO_RAD`, `RAD_TO_DEG`.
- Double functions: `sin`, `cos`, `tan`, `sqrt`, `atan2`, `pow`, `abs` (via `fabs`), `floor`, `ceil`, `round`, `fmod`.
- Float32 functions: `sinf`, `cosf`, `tanf`, `sqrtf`, `atan2f`, `powf`, `absf`, `floorf`, `ceilf`.
- Helpers: `deg_to_rad`, `rad_to_deg`, `clamp`, `clamp_f32`, `lerp`, `lerp_f32`, `min`, `max`, `min_int`, `max_int`, `abs_int`.
- 2D vectors: `struct Vec2 { public double x; public double y; }` with `vec2_new`, `vec2_add`, `vec2_sub`, `vec2_scale`, `vec2_dot`, `vec2_length_sq`, `vec2_length`, `vec2_normalize`.

<a id="s19-14"></a>
### 19.14 `lib/std/io.nrqba`, `fs.nrqba`, `env`, `path`, `glob`, `process` — System Programming (`import fs;`)

Windows system-programming foundation backed by UTF-16 Win32 runtime APIs; all public paths, environment values, argv, and captured output are UTF-8 and every fallible operation returns a Win32 error code in `Result<T, int>` (with structured `SpawnError` for `process.run`).
- **`io`** (`lib/std/io.nrqba`): `write_stdout(string) -> bool` and `write_stderr(string) -> bool` write exact bytes directly to the current standard handle (unbuffered, no added newline, empty string succeeds as a no-op, returns false on failure without panicking), with per-stream serialization for concurrent calls. See [docs/io.md](io.md).

- **`fs`** (`lib/std/fs.nrqba`): whole-file `read_bytes`, `write_bytes`, `read_text`, `write_text`, `append_text`, `append_bytes`; existence/type `exists`, `is_file`, `is_dir`, `file_size`, `file_type`; directories `create_dir`, `create_dir_all`, `remove_dir`, `remove_dir_all`, `list_dir`, `walk`; file ops `remove_file`, `rename`, `copy_file`, `move_file` with overwrite policies; metadata `FileMetadata`, `WalkEntry`, `metadata`, `modified_time_ms`, `set_readonly`, attribute/open/seek constants; temp helpers `temp_dir`, `create_temp_file`, `create_temp_dir`; `current_dir`, `error_message`; and streaming `fs.File` (`open`, `open_existing`, `read_chunk`, `write_bytes`, `write_text`, `flush`, `seek`, `tell`, `size`, `close`, `Drop`).
- **`env`** (`lib/std/env.nrqba`): `Entry`, `args`, `exists`, `var` (missing = `Err(203)`), `set`, `remove`, `entries`, `exit`. Process-scoped mutation; child isolation through `process.Command`.
- **`path`** (`lib/std/path.nrqba`): lexical `is_unc`, `is_absolute`, `drive`, `join`, `join_all`, `normalize` (emits `/`, preserves UNC roots), `absolute`, `dirname`, `basename`, `stem`, `extension`, `with_extension`, `relative`. Normalization is lexical, not filesystem canonicalization.
- **`glob`** (`lib/std/glob.nrqba`): `matches`, `glob`, `glob_excluding`, `glob_many` with `*`, `?`, whole-component `**`, exclusions, hidden policy, deterministic sorted duplicate-free results, Unicode-aware `?`, and one shared directory-listing cache per request.
- **`process`** (`lib/std/process.nrqba`): `Command` (`new`, `arg`, `args`, `working_directory`, `inherit_environment`, `set_env`, `remove_env`, `set_stdio`, `spawn`, `run`, `Drop`), `Process` (`wait`, `is_running`, `exit_status`, `terminate`, `write_stdin`, `write_stdin_text`, `close_stdin`, `stdout_text`, `stderr_text`, `stdout_bytes`, `stderr_bytes`, `close`, `Drop`), `Output` (`exit_code`, `stdout`, `stderr`), `SpawnError` (`ProgramNotFound`, `PermissionDenied`, `InvalidWorkingDirectory`, `IoError(int)`), free `process.run(borrow ptr Command)`, `ExitStatus`, `current_executable`, `error_message`, and stdio/stream constants. Launches directly through `CreateProcessW` without a shell; stdout/stderr pipes are drained by reader threads so concurrent large output does not deadlock. `run()`/`process.run()` set stdin to the null device and capture separate stdout/stderr text with structured startup errors; non-zero exit codes are successful `Ok(Output)` results.

See [docs/system-programming.md](system-programming.md) and [docs/io.md](io.md) for complete signatures, parameters, error behavior, ownership rules, examples, Windows limitations, distribution root cause, Altair integration contract, and future cross-platform contracts.

<a id="s19-15"></a>
### 19.15 `lib/win32/` Native Windows App & 2D Game Engine Foundation

Add `win32 = { path = "<path>/lib/win32" }` to `[dependencies]` in `Nirqoba.toml` (auto-links `user32`, `kernel32`, `gdi32`, and `winmm`):
- `lib/win32/types.nrqba` (`import types;`): Win32 x64 type aliases (`HWND`, `HDC`, `HINSTANCE`, `UINT`, `DWORD`, `WORD`, `BOOL`, `LONG`, `WPARAM`, `LPARAM`, `LRESULT`, `LPCSTR`, `LPVOID`, `WNDPROC`), message/GDI constants (`WM_DESTROY`, `WM_CLOSE`, `WM_QUIT`, `WM_MOUSEMOVE`, `WM_LBUTTONDOWN`, `WM_LBUTTONUP`, `PM_REMOVE`, `GWLP_USERDATA`, `BI_RGB`, `DIB_RGB_COLORS`, `SRCCOPY`, `COLORONCOLOR`, `HALFTONE`), and exact `@repr(C)` structs (`POINT` = 8B, `RECT` = 16B, `BITMAPINFOHEADER` = 40B, `BITMAPINFO` = 44B, `MSG` = 48B, `WNDCLASSEXA` = 80B). Visibility (`public`/`private`) may be placed either before or after `@repr(C)`.
- `lib/win32/user32.nrqba` (`import user32;`): Windowing, DC, and input bindings (`GetModuleHandleA`, `RegisterClassExA`, `UnregisterClassA`, `CreateWindowExA`, `DestroyWindow`, `ShowWindow`, `PeekMessageA`, `TranslateMessage`, `DispatchMessageA`, `DefWindowProcA`, `PostMessageA`, `SendMessageA`, `PostQuitMessage`, `GetWindowLongPtrA`, `SetWindowLongPtrA`, `GetAsyncKeyState`, `GetDC`, `ReleaseDC`, `GetClientRect`), `VK_*` constants, and `is_key_down(int32 vk) -> bool`.
- `lib/win32/kernel32.nrqba` (`import kernel32;`) & `lib/win32/time.nrqba` (`import time;`): `QueryPerformanceCounter`/`QueryPerformanceFrequency` wrapped by `time.Timer` (`create`, `tick_seconds`, `tick_ms`, `elapsed_seconds`, `frequency`, `reset`).
- `lib/win32/gdi32.nrqba` (`import gdi32;`) & `lib/win32/graphics.nrqba` (`import graphics;`): `SetDIBitsToDevice`, `SetStretchBltMode`, `StretchDIBits`, and CDMM-owned `graphics.PixelBuffer` (`create`, `pack_rgb`, `pack_argb`, `clear`, `set_pixel`, `get_pixel`, `fill_rect`, `draw_circle`, `fill_gradient`, `blit_alpha`, `data`, `data_mut`, `resize`, `present`, `present_scaled`, `present_rect`, `width`, `height`, `pixel_count`).
- `lib/win32/audio.nrqba` (`import audio;`): `winmm.dll` `PlaySoundA`, `SND_FILENAME`, `SND_ASYNC`, `SND_NODEFAULT`, `SND_LOOP`, `play_sound(string)`, `play_sound_loop(string)`, and `stop_sound()`.
- `lib/win32/window.nrqba` (`import win32;`): `win32.window_proc` (handles `WM_DESTROY`, `WM_MOUSEMOVE`, `WM_LBUTTONDOWN`, `WM_LBUTTONUP`) and `win32.NativeWindow` (`create`, `is_valid`, `handle`, `show`, `destroy`, `request_close`, `poll_events`, `mouse_x`, `mouse_y`, `is_mouse_down`, `post_mouse_move`, `post_mouse_button`).
- `lib/win32/vulkan.nrqba` (`import win32_vulkan;`): `VK_KHR_SURFACE_EXTENSION_NAME`, `VK_KHR_WIN32_SURFACE_EXTENSION_NAME`, `VK_KHR_SWAPCHAIN_EXTENSION_NAME`, `@repr(C)` `VkWin32SurfaceCreateInfoKHR` (40B), `PFN_vkCreateWin32SurfaceKHR`, `load_create_win32_surface`, `create_win32_surface_hwnd`, and `create_win32_surface`.

See [docs/win32-game-engine.md](win32-game-engine.md) for 2D game loop walkthroughs and [docs/win32-api-reference.md](win32-api-reference.md) for full FFI & struct signatures.

<a id="s19-16"></a>
### 19.16 `lib/std/math3d.nrqba` (`import math3d;`)

Column-major 32-bit float linear algebra matching GLSL/SPIR-V memory layouts:
- `@repr(C)` structs: `Vec3` (`float x, y, z`, 12B), `Vec4` (`float x, y, z, w`, 16B), `Mat4` (`float[16] data`, 64B column-major `data[col * 4 + row]`).
- Vector ops: `vec3_new`, `vec3_zero`, `vec3_add`, `vec3_sub`, `vec3_neg`, `vec3_scale`, `vec3_dot`, `vec3_cross`, `vec3_length_sq`, `vec3_length`, `vec3_normalize`, `vec3_lerp`, `vec3_distance`; `vec4_new`, `vec4_from_vec3`, `vec4_dot`, `vec4_add`, `vec4_scale`, `vec4_length`, `vec4_normalize`.
- Matrix & Vulkan camera ops: `mat4_zero`, `mat4_identity`, `mat4_get`, `mat4_set`, `mat4_transpose`, `mat4_mul`, `mat4_mul_vec4`, `mat4_translate`, `mat4_scale`, `mat4_rotate_x`, `mat4_rotate_y`, `mat4_rotate_z`, `mat4_rotate_axis`, `perspective_vk(fov_rad, aspect, near_z, far_z)` (Y-inverted clip space, `[0.0, 1.0]` depth), and `look_at_vk(eye, center, up)`.

<a id="s19-17"></a>
### 19.17 `lib/vulkan/` Hardware-Accelerated 3D Foundation

Add `win32 = { path = "<path>/lib/win32" }` and `vulkan = { path = "<path>/lib/vulkan" }` to `[dependencies]` in `Nirqoba.toml` (auto-links `vulkan-1` via `%VULKAN_SDK%\Lib` or the bundled `lib/vulkan/vulkan-1.lib`):
- `lib/vulkan/types.nrqba` (`import vulkan_types;`): core scalar aliases (`VkResult`, `VkBool32`, `VkFlags`, `VkDeviceSize`, `VkStructureType`, `CStr`), 20 opaque `ptr void` handles (`VkInstance`, `VkPhysicalDevice`, `VkDevice`, `VkQueue`, `VkCommandBuffer`, `VkSurfaceKHR`, `VkSwapchainKHR`, `VkImage`, `VkImageView`, `VkShaderModule`, `VkPipelineLayout`, `VkRenderPass`, `VkPipeline`, `VkFramebuffer`, `VkCommandPool`, `VkSemaphore`, `VkFence`, etc.), `vk_make_api_version`, `VK_WAIT_INFINITE`, `VK_*` constants, and 46 exact x64 `@repr(C)` structs (`VkApplicationInfo` 48B, `VkInstanceCreateInfo` 64B, `VkSwapchainCreateInfoKHR` 104B, `VkGraphicsPipelineCreateInfo` 144B, etc.).
- `lib/vulkan/loader.nrqba` (`import vulkan;`): `vkGetInstanceProcAddr` / `vkGetDeviceProcAddr` bindings, `PFN_*` C function pointer typedefs, `VulkanGlobal`, `VulkanInstance`, and `VulkanDevice`.
- `lib/vulkan/swapchain.nrqba` (`import swapchain;`): `clamp_u32`, `choose_surface_format`, and `Swapchain` (`create`, `is_valid`, `handle`, `format`, `width`, `height`, `image_count`, `image_view`, `destroy`).
- `lib/vulkan/pipeline.nrqba` (`import pipeline;`): `load_shader_module` (loads binary `.spv` files via `fs.read_bytes`), `create_color_render_pass`, `GraphicsPipeline` (64-byte vertex `Mat4` push constants + dynamic viewport/scissor), `create_framebuffers`, and `destroy_framebuffers`.

See [docs/vulkan-reference.md](vulkan-reference.md) for the complete Vulkan 3D API reference, shader setup, and teardown order.

---

<a id="part-20"></a>
## Part 20: Compiler CLI, Optimization Pipelines, and `--debug` LLVM Translation

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 19](#part-19) | [Next: Part 21: Diagnostic Code Catalog](#part-21)

<a id="s20-1"></a>
### 20.1 Subcommands & Common Workflows

```powershell
# Version & target info (outputs: Nirqoba version 1.0-stable ...)
nirqoba --version

# Scaffold a new multi-module project
nirqoba new my_project

# Syntax + semantic check with Rust-style debug diagnostics and `= help:` hints
nirqoba check main.nrqba --debug

# Build and run with runtime argument forwarding and native Windows system libraries
nirqoba run main.nrqba alpha beta
nirqoba run main.nrqba --link-lib user32 --link-lib gdi32 --link-lib vulkan-1 --link-arg /NOLOGO
nirqoba run main.nrqba -O2 -- --flag value

# Run all project tests under tests/
nirqoba test -- --verbose

# Build optimized release binary (default: -O2, zero debug metadata overhead)
nirqoba build main.nrqba -O3 --native -o app.exe

# Build with verified LLVM DIBuilder debug metadata (!dbg, DICompileUnit, DISubprogram)
nirqoba build main.nrqba --debug -O0 -o app_debug.exe
nirqoba build main.nrqba --debug --emit=llvm
```

For native Vulkan linking (`vulkan-1`), Nirqoba automatically appends `/LIBPATH:%VULKAN_SDK%\Lib` (when set) and falls back to the bundled `lib/vulkan` directory (`vulkan-1.lib`) relative to the compiler executable.

<a id="s20-2"></a>
### 20.2 `--debug` vs `--debug-enabled`

| Flag | Purpose | Runtime Linked | Release-Path Impact |
|---|---|---|---|
| *(neither)* | Production release build | `nirqoba_runtime.lib` | Zero debug metadata, zero `DIBuilder`, zero TIR/MLIR locations, compact diagnostics |
| `--debug` | Emits relocatable TIR/MLIR locations + verified LLVM `DIBuilder` metadata (`DICompileUnit`, `DISubprogram`, `!dbg`) + Rust-style diagnostics | `nirqoba_runtime.lib` | Strictly isolated to `--debug` |
| `--debug-enabled` | Development GC instrumentation (allocation-site tags, GC event logs, root snapshots) + Rust-style diagnostics | `nirqoba_runtime_debug.lib` | Strictly isolated to `--debug-enabled` |

<a id="s20-3"></a>
### 20.3 Optimization, IPO, PGO, Target & Inspection Flags

- **Optimization levels:** `-O0`, `-O1`, `-O2` (default), `-O3`, `-Os`, `-Oz` (`--opt-level=<level>`).
- **Whole-program IPO:** `--ipo=standard` (default), `--ipo=aggressive` (deeper Attributor analysis), `--ipo=minimal` (no inlining).
- **PGO:** `--pgo-generate`, `--pgo-use=<file.profdata>`, `--pgo-sample=<file>`, `--pgo-cold=default|optsize|minsize|optnone`.
- **Target profiles:** `--target-profile=portable` (default), `--native`, `--target-profile=explicit --target <triple> --target-cpu <cpu> --target-features <feats>`.
- **Inspection:** `--emit=ast|layout|tir|mlir|llvm|llvm-raw|obj`, `--inspect-cdmm`, `--remarks=all|missed|<pass>`, `--fast-math`, `--verbose`.

---

<a id="part-21"></a>
## Part 21: Complete Diagnostic Code Catalog (`NRQ1005`–`NRQ5014`)

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 20](#part-20) | [Next: Part 22: Verified Reference Corpus](#part-22)

<a id="s21-1"></a>
### 21.1 Master Diagnostic Table

| Code | Stage | Meaning | Recommended Fix |
|---|---|---|---|
| `NRQ1005` | Lexer | Empty source file (no non-trivia tokens). | Add at least one declaration (e.g., `int function main() { return 0; }`). |
| `NRQ1006` | Lexer | Unknown escape sequence in string or char literal. | Use valid escapes: `\n`, `\r`, `\t`, `\\`, `\"`, `\'`, `\0`. |
| `NRQ1007` | Lexer | Unterminated string literal or `/* ... */` block comment. | Close the matching `"` or `*/` delimiter. |
| `NRQ1008` | Lexer | Unexpected character in source. | Remove invalid symbol or stray Unicode punctuation. |
| `NRQ1009` | Lexer / Sema | Integer literal exceeds its suffix type’s range, or an unsuffixed literal exceeds signed 64-bit range without an explicit `uint64` cast or `INT64_MIN` negation. | Use a suffix that fits, reduce the value, or add an explicit permitted cast. |
| `NRQ1010` | Lexer | Invalid floating-point literal. | Ensure digits appear before/after `.` and after `e`/`E`. |
| `NRQ1011` | Lexer | Unterminated character literal. | Close single-quoted literal `'x'`. |
| `NRQ1013` | Lexer | Embedded NUL byte in a string literal. | Use a `char` literal for `'\0'` or avoid embedding NUL in text. |
| `NRQ1014` | Lexer | Malformed numeric digit separator. | Keep `_` only between digits of the same numeric component. |
| `NRQ2001` | Parser | Unexpected token in declaration/statement/expression. | Check Nirqoba syntax: return type before `function`, type before variable name, `register` before `let`/`var`. |
| `NRQ2002` | Parser | Expected specific token (e.g., `;`, `}`, `)`). | Add missing delimiter or condition parentheses. |
| `NRQ2003` | Parser | Unknown type name. | Import the defining module or use canonical type spelling (`int32`, `float`, `double`). |
| `NRQ2004` | Parser | Source nesting exceeds the parser's recursion bound. | Split the expression, statement or type into smaller pieces. |
| `NRQ2100` | Parser | Reserved future construct. | Replace with supported `1.0-stable` construct. |
| `NRQ3001` | Sema | Missing entry point `main`. | Define `int function main()` or `void function main()`. |
| `NRQ3002` | Sema | Duplicate definition of `main`. | Keep only one `main` function across entry modules. |
| `NRQ3003` | Sema | Invalid return type for `main`. | Return `int` or `void` from `main`. |
| `NRQ3004` | Sema | Parameters not allowed on `main`. | Write `int function main()` and read CLI args via `import env; env.args()`. |
| `NRQ3005` | Sema | `void` function returns a value. | Use bare `return;` or change the function's return type. |
| `NRQ3006` | Sema | Non-`void` function may reach end without returning. | Ensure every control-flow branch ends with `return expr;`. |
| `NRQ3010` | Sema | Invalid argument type for `print`. | Pass a printable scalar, `bool`, `char`, `string`, or `string_owned`. |
| `NRQ3011` | Sema | Use of undeclared identifier. | Declare the variable/function or add the required `import`. |
| `NRQ3012` | Sema | Duplicate variable declaration in the same block. | Rename or reassign (`x = ...;`) instead of redeclaring. |
| `NRQ3013` | Sema | Expression is not callable. | Verify the callee is a function, method, or `fn(...) -> T` closure. |
| `NRQ3014` | Sema | Assignment to immutable `let` or `const` binding. | Declare the binding with `var` if mutation is needed. |
| `NRQ3015` | Sema | Type mismatch. | Add explicit `as TargetType` cast or match expected types. |
| `NRQ3016` | Sema | Duplicate function definition. | Rename one of the conflicting functions. |
| `NRQ3017` | Sema | Return statement missing value in non-`void` function. | Provide a return expression matching the return type. |
| `NRQ3018` | Sema | Incorrect number of arguments in call. | Pass the exact parameter count required by the signature. |
| `NRQ3019` | Sema | Non-constant initializer in `const` declaration. | Use literals and constant expressions, or switch to `let`. |
| `NRQ3020` | Sema | Variable read before definite initialization. | Initialize the variable at declaration or on every prior branch. |
| `NRQ3021` | Sema | Division or modulo by constant zero. | Guard divisor against zero before dividing. |
| `NRQ3022` | Sema | `break` used outside of a loop. | Use `break` only inside `while`, `for`, or `do-while`. |
| `NRQ3023` | Sema | `continue` used outside of a loop. | Use `continue` only inside loops. |
| `NRQ3025` | Sema | Unknown struct/class field name. | Check field spelling and struct definition. |
| `NRQ3026` | Sema | Compile-time constant array index out of bounds. | Keep index in `0 .. N - 1`. |
| `NRQ3027` | Sema | Tuple destructuring arity/type mismatch. | Match exact element count and types. |
| `NRQ3028` | Sema | Imported module not found. | Check filename `<module>.nrqba` and `--module-path`. |
| `NRQ3029` | Sema | Cyclic module dependency. | Break the cycle by extracting shared types into a third module. |
| `NRQ3030` | Sema | Private member or declaration accessed from another module. | Mark the API `public` or use a public constructor/method. |
| `NRQ3031` | Sema | Duplicate module declaration. | Ensure each module name is declared once. |
| `NRQ3032` | Sema | Duplicate or conflicting import binding / alias in module. | Rename the conflicting `as` alias or local declaration. |
| `NRQ3033` | Sema | Use-after-free / use-after-move / lifetime violation. | Pass by `borrow ptr` if caller needs to keep using the value. |
| `NRQ3034` | Sema | Construct parsed but not yet lowered. | Use an implemented equivalent. |
| `NRQ3035` | Sema | Invalid `goto` target or skipped initialization. | Ensure label is in the same function and does not skip init. |
| `NRQ3036` | Sema | Reserved post-1.0 keyword (`trait`). | Use `interface` and `impl Interface for Type`. |
| `NRQ3037` | Sema | Non-exhaustive `switch` or `match` over `bool` or `enum`. | Cover all variants or add `default:` / `_ => ...`. |
| `NRQ3038` | Sema | Invalid `await` outside `async` context. | Mark the enclosing function `async` or run inside `task_scope`. |
| `NRQ3039` | Sema | Unsupported `async` state-machine construct. | Keep non-copyable/unspilled borrows scoped away from `await`. |
| `NRQ3040` | Sema | Unsupported closure lowering shape. | Check closure signature and capture rules. |
| `NRQ3041` | Sema | Generic instantiation did not reach a bounded fixed point. | Avoid unbounded polymorphic recursion that grows its own type argument. |
| `NRQ3042` | Sema | Ambiguous unqualified import: multiple imported modules expose the same public name at the same priority. | Use a selective import (`import module.item;`), an alias, or qualified access (`module.name`); the diagnostic lists the competing modules. |
| `NRQ3045` | Sema | Checked AST nesting exceeds the semantic analysis recursion bound. | Split deeply nested statements or expressions into smaller functions or blocks. |
| `NRQ3046` | TIR | Checked AST nesting exceeds the TIR lowering recursion bound. | Split deeply nested statements or expressions into smaller functions or blocks. |
| `NRQ4001` (warning, High) | Sema | Redundant module qualification: `module.symbol` / `alias.symbol` names a public symbol already available unqualified through an imported module. | Remove the module prefix; use the replacement suggestion. Qualification stays warning-free when it disambiguates, reaches a non-exported symbol or is shadowed. See `docs/warnings.md`. |
| `NRQ4002` (warning, Medium) | Sema | Redundant module alias: `import foo as foo;` repeats the module's existing name. | Remove the `as <alias>` clause. |
| `NRQ4003` (warning, Low) | Sema | Duplicate selective import (`import module.item;` written more than once). | Delete the repeated selective import. |
| `NRQ4001–NRQ4008` (error) | TIR / MLIR | Internal TIR/MLIR verification or ownership/borrow/drop contract failure. | Inspect with `--emit=tir --debug` and report if triggered by valid code. |
| `NRQ5001–NRQ5014` | Driver / Linker | File I/O, CLI usage, toolchain, link, extension (`.nrqba`), PGO, manifest (`Nirqoba.toml`), or test failure. | Check CLI flags, `.nrqba` extension, `Nirqoba.toml`, and linker output. |

<a id="s21-2"></a>
### 21.2 Enabling Rust-Style Debug Diagnostics (`= help:`)

Pass `--debug` or `--debug-enabled` to `nirqoba check`, `nirqoba build`, or `nirqoba run` to enable relocatable `-->` source snippets, line gutters, caret underlines, and contextual `= help:` fix suggestions.

Warnings use the same source snippets and caret underlines. Select warnings with
`--warnings=<spec>`, `--warning-level=low|medium|high` or `--no-warnings`, and
control the High-severity confirmation prompt with
`--warning-confirm=auto|always|never` (see `nirqoba help warnings` and
`docs/warnings.md`).

<a id="s21-3"></a>
### 21.3 Compiler-Verified Anti-Pattern & Rejection Gallery

Every snippet below is **intentionally invalid Nirqoba** from the compiler's negative regression suite (`tests/integration/negative/`). AI agents must avoid generating these patterns.

#### Rejected Pattern: `adt_non_exhaustive_switch`: Expected: `enum 'Option<int>'`

```nirqoba
// INVALID: Rejected by compiler (`enum 'Option<int>'`)
enum Option<T> {
    Some(T),
    None
}

int function main() {
    let Option<int> o = Option.Some(5);
    switch (o) {
        case Option.Some(v): { return v; }
    }
    return 0;
}
```

#### Rejected Pattern: `aggregate_borrow_alias_copy`: Expected: `an aggregate with a mutable borrowed field cannot be copied`

```nirqoba
// INVALID: Rejected by compiler (`an aggregate with a mutable borrowed field cannot be copied`)
struct P { int x; }
struct Doc { borrow mut ptr int value; }

int function main() {
    var p = P { x: 1 };
    var d = Doc { value: &p.x };
    var e = d;
    e.value[0] = 8;
    print(e.value[0]);
    return 0;
}
```

#### Rejected Pattern: `aggregate_borrow_call`: Expected: `an aggregate holding borrowed references cannot escape through a call`

```nirqoba
// INVALID: Rejected by compiler (`an aggregate holding borrowed references cannot escape through a call`)
struct Doc { borrow ptr int value; }

void function consume(Doc doc) { }

int function main() {
    var x = 5;
    consume(Doc { value: &x });
    return 0;
}
```

#### Rejected Pattern: `aggregate_borrow_field_storage`: Expected: `an aggregate holding borrowed references cannot be stored in aggregate or allocated memory`

```nirqoba
// INVALID: Rejected by compiler (`an aggregate holding borrowed references cannot be stored in aggregate or allocated memory`)
struct Doc { borrow ptr int value; }
struct Wrapper { Doc doc; }

int function main() {
    var x = 5;
    var d = Doc { value: &x };
    var w = Wrapper { doc: Doc { value: &x } };
    w.doc = d;
    return 0;
}
```

#### Rejected Pattern: `aggregate_borrow_inner_escape`: Expected: `an aggregate holding a borrow of 'inner' cannot outlive that owner`

```nirqoba
// INVALID: Rejected by compiler (`an aggregate holding a borrow of 'inner' cannot outlive that owner`)
struct Doc { borrow ptr int value; }

int function main() {
    var outer = 1;
    var d = Doc { value: &outer };
    {
        var inner = 2;
        var e = Doc { value: &inner };
        d = e;
    }
    return 0;
}
```

#### Rejected Pattern: `aggregate_borrow_nested_return`: Expected: `an aggregate holding borrowed references cannot escape through a return value`

```nirqoba
// INVALID: Rejected by compiler (`an aggregate holding borrowed references cannot escape through a return value`)
struct Inner { borrow ptr int value; }
struct Outer { Inner inner; }

Outer function make(borrow int* source) {
    return Outer { inner: Inner { value: source } };
}

int function main() {
    var x = 5;
    var o = make(&x);
    return 0;
}
```

#### Rejected Pattern: `aggregate_borrow_owner_replacement`: Expected: `cannot replace an aggregate while a borrow of one of its fields is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot replace an aggregate while a borrow of one of its fields is live`)
struct S { int value; }
struct Doc { borrow ptr int value; }

int function main() {
    var owner = S { value: 5 };
    var d = Doc { value: &owner.value };
    owner = S { value: 6 };
    return 0;
}
```

#### Rejected Pattern: `aggregate_borrow_return`: Expected: `an aggregate holding borrowed references cannot escape through a return value`

```nirqoba
// INVALID: Rejected by compiler (`an aggregate holding borrowed references cannot escape through a return value`)
struct Doc { borrow ptr int value; }

Doc function make(borrow int* source) {
    return Doc { value: source };
}

int function main() {
    var x = 5;
    var d = make(&x);
    return 0;
}
```

#### Rejected Pattern: `aggregate_borrow_self_conflict`: Expected: `borrowed fields in one aggregate cannot create conflicting aliases`

```nirqoba
// INVALID: Rejected by compiler (`borrowed fields in one aggregate cannot create conflicting aliases`)
struct Doc { borrow ptr int read_value; borrow mut ptr int write_value; }

int function main() {
    var x = 5;
    var d = Doc { read_value: &x, write_value: &x };
    d.write_value[0] = 9;
    print(d.read_value[0]);
    return 0;
}
```

#### Rejected Pattern: `allocation_use_after_move`: Expected: `after its allocation was deallocated`

```nirqoba
// INVALID: Rejected by compiler (`after its allocation was deallocated`)
int function main() {
    let allocation = memory.allocate<byte>(8);
    let owner = allocation;
    memory.allocate<byte>(1);
    allocation[0] = 1;
    defer memory.deallocate(owner);
    return 0;
}
```

#### Rejected Pattern: `allocator_owned_array_invalid_arity`: Expected: `takes an element count and an optional allocator handle`

```nirqoba
// INVALID: Rejected by compiler (`takes an element count and an optional allocator handle`)
int function main() {
    var arena = memory.arena_allocator(4096);
    defer memory.destroy_allocator(arena);
    var values = memory.owned_array<int>(4, arena, 123);
    return 0;
}
```

#### Rejected Pattern: `allocator_owned_array_non_integer_handle`: Expected: `owned array allocator handle must be an integer`

```nirqoba
// INVALID: Rejected by compiler (`owned array allocator handle must be an integer`)
int function main() {
    var values = memory.owned_array<int>(4, "not_an_int");
    return 0;
}
```

#### Rejected Pattern: `array_view_aggregate_escape`: Expected: `borrowed array views cannot be stored in aggregates`

```nirqoba
// INVALID: Rejected by compiler (`borrowed array views cannot be stored in aggregates`)
struct SavedView {
    array_view<int> view;
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `array_view_of_released_block`: Expected: `use of 'block' after its allocation was deallocated`

```nirqoba
// INVALID: Rejected by compiler (`use of 'block' after its allocation was deallocated`)
// A view borrows storage without owning it, so the block it names has to outlive
// it. Releasing the block and then viewing it would hand out a pointer into freed
// memory that nothing in the type system could take back, so the checker refuses
// the argument where the release already made the block unusable.
int function main() {
    var block = memory.allocate<int>(2);
    block[0] = 1;
    memory.deallocate(block);
    var view = memory.array_view<int>(block, 2);
    print(view.length);
    return 0;
}
```

#### Rejected Pattern: `assignment_use_after_move`: Expected: `after its allocation was deallocated`

```nirqoba
// INVALID: Rejected by compiler (`after its allocation was deallocated`)
int function main() {
    var first = memory.allocate<byte>(8);
    var second = memory.allocate<byte>(8);
    memory.deallocate(first);
    first = second;
    second[0] = 1u8;
    memory.deallocate(first);
    return 0;
}
```

#### Rejected Pattern: `async_select_heterogeneous`: Expected: `'task.select' needs homogeneous handles`

```nirqoba
// INVALID: Rejected by compiler (`'task.select' needs homogeneous handles`)
// `task.select` races handles that must all produce the same type: the winner is
// read without knowing which handle it is, so the tuple can only name one type.

async int function produce_int() {
    await task.sleep(1);
    return 1;
}

async double function produce_double() {
    await task.sleep(1);
    return 2.0;
}

async int function race() {
    Task<int> whole = launch produce_int();
    Task<double> half = launch produce_double();
    (int, int) winner = await task.select(whole, half);
    return winner.1;
}

int function main() {
    task_scope {
        Task<int> raced = launch race();
        print(await raced);
    }
    return 0;
}
```

#### Rejected Pattern: `attempt_arm_falls_through`: Expected: `must leave control`

```nirqoba
// INVALID: Rejected by compiler (`must leave control`)
// An arm that neither yields a value, returns, nor panics would leave the
// assignment unresolved, so it is rejected.
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum FileError {
    FileDoesNotExist,
    AccessDenied
}

Result<int, FileError> function read_value() {
    return Result<int, FileError>.Err(FileError.AccessDenied);
}

int function main() {
    let int value = attempt read_value() fetch_error {
        error_type FileDoesNotExist: fallback 7;
        error_type AccessDenied: print("handled");
    };
    return value;
}
```

#### Rejected Pattern: `attempt_block_arm_falls_out`: Expected: `must leave control`

```nirqoba
// INVALID: Rejected by compiler (`must leave control`)
enum Result<T, E> { Ok(T), Err(E) }
enum E1 { A, B }

Result<int, E1> function step() {
    return Result<int, E1>.Ok(1);
}

int function f() {
    let int v = attempt {
        resolve attempt step();
    } fetch_error {
        error_type default: print(7);
    };
    return v;
}

int function main() { return 0; }
```

#### Rejected Pattern: `attempt_block_missing_prefix`: Expected: `inside an attempt block write 'attempt`

```nirqoba
// INVALID: Rejected by compiler (`inside an attempt block write 'attempt`)
enum Result<T, E> { Ok(T), Err(E) }
enum E1 { A, B }

Result<int, E1> function step() {
    return Result<int, E1>.Ok(1);
}

void function f() {
    attempt {
        let int v = step();
        print(v);
    } fetch_error {
        error_type default: return;
    };
}

int function main() { return 0; }
```

#### Rejected Pattern: `attempt_block_missing_prefix_statement`: Expected: `inside an attempt block write 'attempt`

```nirqoba
// INVALID: Rejected by compiler (`inside an attempt block write 'attempt`)
enum Result<T, E> { Ok(T), Err(E) }
enum E1 { A, B }

Result<int, E1> function step() {
    return Result<int, E1>.Ok(1);
}

void function f() {
    attempt {
        step();
    } fetch_error {
        error_type default: return;
    };
}

int function main() { return 0; }
```

#### Rejected Pattern: `attempt_block_statement_fallback`: Expected: `needs an 'attempt' that produces a value`

```nirqoba
// INVALID: Rejected by compiler (`needs an 'attempt' that produces a value`)
enum Result<T, E> { Ok(T), Err(E) }
enum E1 { A, B }

Result<int, E1> function step() {
    return Result<int, E1>.Ok(1);
}

void function f() {
    attempt {
        attempt step();
    } fetch_error {
        error_type default: fallback 3;
    };
}

int function main() { return 0; }
```

#### Rejected Pattern: `attempt_non_exhaustive`: Expected: `does not handle 'error_type AccessDenied'`

```nirqoba
// INVALID: Rejected by compiler (`does not handle 'error_type AccessDenied'`)
// Every error variant must be handled, either by name or by 'error_type default'.
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum FileError {
    FileDoesNotExist,
    AccessDenied
}

Result<int, FileError> function read_value() {
    return Result<int, FileError>.Err(FileError.AccessDenied);
}

int function main() {
    let int value = attempt read_value() fetch_error {
        error_type FileDoesNotExist: fallback 7;
    };
    return value;
}
```

#### Rejected Pattern: `await_for_outside_async`: Expected: `[NRQ3038]`

```nirqoba
// INVALID: Rejected by compiler (`[NRQ3038]`)
int function main() {
    var s = stream.create<int>(1);
    defer stream.release(s);
    await for item in s {
        print(item);
    }
    return 0;
}
```

#### Rejected Pattern: `await_not_statement`: Expected: `[NRQ3038]`

```nirqoba
// INVALID: Rejected by compiler (`[NRQ3038]`)
int function stage() {
    return 1;
}

async int function fetch() {
    int value = await stage();
    return value;
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `await_outside_async`: Expected: `[NRQ3038]`

```nirqoba
// INVALID: Rejected by compiler (`[NRQ3038]`)
int function stage() {
    return 1;
}

int function main() {
    await stage();
    return 0;
}
```

#### Rejected Pattern: `borrow_alias_conflict`: Expected: `conflicting borrows`

```nirqoba
// INVALID: Rejected by compiler (`conflicting borrows`)
void function conflict(borrow byte* first, borrow mut byte* second) { }
int function main() {
    var buffer = memory.allocate<byte>(8);
    conflict(buffer, buffer);
    memory.deallocate(buffer);
    return 0;
}
```

#### Rejected Pattern: `borrow_deallocate`: Expected: `borrowed pointers cannot be deallocated`

```nirqoba
// INVALID: Rejected by compiler (`borrowed pointers cannot be deallocated`)
void function release(borrow byte* input) {
    memory.deallocate(input);
}
int function main() { return 0; }
```

#### Rejected Pattern: `borrow_escape`: Expected: `borrowed pointer cannot escape`

```nirqoba
// INVALID: Rejected by compiler (`borrowed pointer cannot escape`)
byte* function escape(borrow byte* input) {
    return input;
}
int function main() {
    return 0;
}
```

#### Rejected Pattern: `borrow_field_aggregate_replacement`: Expected: `cannot write to 'p' while borrow 'p.x' is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot write to 'p' while borrow 'p.x' is live`)
struct P {
    int x;
    int y;
}

int function main() {
    var p = P { x: 1, y: 2 };
    let x = &p.x;
    p = P { x: 3, y: 4 };
    return *x;
}
```

#### Rejected Pattern: `borrow_field_compound_replacement`: Expected: `cannot replace aggregate field 'x' while a borrow of it is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot replace aggregate field 'x' while a borrow of it is live`)
struct P {
    int x;
    int y;
}

int function main() {
    var p = P { x: 1, y: 2 };
    let x = &p.x;
    p.x += 1;
    return *x;
}
```

#### Rejected Pattern: `borrow_field_forwarded_replacement`: Expected: `cannot replace aggregate field 'x' while a borrow of it is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot replace aggregate field 'x' while a borrow of it is live`)
struct P {
    int x;
    int y;
}

borrow source int* function alias(borrow int* source) {
    return source;
}

borrow source int* function forward(borrow int* source) {
    return alias(source);
}

int function main() {
    var p = P { x: 1, y: 2 };
    let x = forward(&p.x);
    p.x = 9;
    return *x;
}
```

#### Rejected Pattern: `borrow_field_nested_replacement`: Expected: `cannot replace aggregate field 'inner' while a borrow of it is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot replace aggregate field 'inner' while a borrow of it is live`)
struct Inner {
    int value;
}

struct Outer {
    Inner inner;
    int other;
}

int function main() {
    var o = Outer { inner: Inner { value: 1 }, other: 2 };
    let value = &o.inner.value;
    o.inner = Inner { value: 9 };
    return *value;
}
```

#### Rejected Pattern: `borrow_field_owned_field_move`: Expected: `cannot move an owned field while an array view is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot move an owned field while an array view is live`)
struct Holder {
    owned_array<int> data;
    int tag;
}

int function main() {
    var h = Holder { data: memory.owned_array<int>(1), tag: 5 };
    let tag = &h.tag;
    let moved = h.data;
    return *tag;
}
```

#### Rejected Pattern: `borrow_field_owner_escape`: Expected: `borrow of 'p' cannot outlive its owner`

```nirqoba
// INVALID: Rejected by compiler (`borrow of 'p' cannot outlive its owner`)
struct P {
    int x;
}

int function main() {
    @Nullable var ptr int escaped = nullptr;
    {
        var p = P { x: 3 };
        escaped = &p.x;
    }
    return 0;
}
```

#### Rejected Pattern: `borrow_field_owner_move`: Expected: `cannot move an owner while an array view is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot move an owner while an array view is live`)
struct Holder {
    owned_array<int> data;
    int tag;
}

int function main() {
    var h = Holder { data: memory.owned_array<int>(1), tag: 5 };
    let tag = &h.tag;
    let moved = h;
    return *tag;
}
```

#### Rejected Pattern: `borrow_field_replacement`: Expected: `cannot replace aggregate field 'x' while a borrow of it is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot replace aggregate field 'x' while a borrow of it is live`)
struct P {
    int x;
    int y;
}

int function main() {
    var p = P { x: 1, y: 2 };
    let x = &p.x;
    p.x = 9;
    return *x;
}
```

#### Rejected Pattern: `borrow_immutable_source`: Expected: `mutable borrowing requires a mutable binding`

```nirqoba
// INVALID: Rejected by compiler (`mutable borrowing requires a mutable binding`)
void function clear_first(borrow mut byte* buffer) { buffer[0] = 0u8; }
int function main() {
    let buffer = memory.allocate<byte>(8);
    clear_first(buffer);
    memory.deallocate(buffer);
    return 0;
}
```

#### Rejected Pattern: `borrow_lifetime_escape_call`: Expected: `cannot outlive its owner`

```nirqoba
// INVALID: Rejected by compiler (`cannot outlive its owner`)
borrow source int* function alias(borrow int* source) {
    return source;
}

int function main() {
    var outer = 1;
    var escaped = &outer;
    {
        var inner = 2;
        var borrowed = &inner;
        escaped = alias(borrowed);
    }
    print(*escaped);
    return 0;
}
```

#### Rejected Pattern: `borrow_struct_immutable_write`: Expected: `cannot write through immutable borrowed pointer 'p'`

```nirqoba
// INVALID: Rejected by compiler (`cannot write through immutable borrowed pointer 'p'`)
// Writing a field through an immutable `borrow T*` parameter is rejected.
struct Point {
    int x;
    int y;
}

void function bad_write(borrow Point* p) {
    p.x = 10;
}

int function main() {
    var Point pt = Point { x: 1, y: 2 };
    bad_write(&pt);
    return 0;
}
```

#### Rejected Pattern: `borrow_struct_mut_requires_var`: Expected: `mutable borrowing requires a mutable binding`

```nirqoba
// INVALID: Rejected by compiler (`mutable borrowing requires a mutable binding`)
// Passing `&s` to a `borrow mut T*` parameter requires a mutable (`var`) binding.
struct Point {
    int x;
    int y;
}

void function mutate(borrow mut Point* p) {
    p.x = 42;
}

int function main() {
    let Point pt = Point { x: 1, y: 2 };
    mutate(&pt);
    return 0;
}
```

#### Rejected Pattern: `borrowed_array_view_return_owner_move`: Expected: `cannot move an owner while an array view is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot move an owner while an array view is live`)
borrow source array_view<int> function identity_view(borrow array_view<int> source) {
    return source;
}

int function main() {
    var values = memory.owned_array<int>(1);
    let view = memory.array_view<int>(values, 0, 1);
    let returned = identity_view(view);
    let moved = values;
    return returned[0] + moved[0];
}
```

#### Rejected Pattern: `borrowed_array_view_subview_owner_move`: Expected: `cannot move an owner while an array view is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot move an owner while an array view is live`)
borrow source array_view<int> function first_value(borrow array_view<int> source) {
    return memory.array_view<int>(source, 1, 1);
}

int function main() {
    var values = memory.owned_array<int>(3);
    let selected = first_value(memory.array_view<int>(values, 0, 3));
    let moved = values;
    return selected[0];
}
```

#### Rejected Pattern: `borrowed_array_view_subview_wrong_source`: Expected: `returned borrow must come from the declared source parameter 'source'`

```nirqoba
// INVALID: Rejected by compiler (`returned borrow must come from the declared source parameter 'source'`)
borrow source array_view<int> function invalid(
    borrow array_view<int> source,
    borrow array_view<int> other
) {
    return memory.array_view<int>(other, 0, 1);
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `borrowed_array_view_wrong_source`: Expected: `returned borrow must come from the declared source parameter 'source'`

```nirqoba
// INVALID: Rejected by compiler (`returned borrow must come from the declared source parameter 'source'`)
borrow source array_view<int> function invalid_view(borrow array_view<int> source) {
    var local_values = memory.owned_array<int>(1);
    let local_view = memory.array_view<int>(local_values, 0, 1);
    return local_view;
}

int function main() {
    var values = memory.owned_array<int>(1);
    let view = memory.array_view<int>(values, 0, 1);
    let returned = invalid_view(view);
    return returned[0];
}
```

#### Rejected Pattern: `borrowed_field_addressof`: Expected: `cannot take an address through immutable borrowed field 'value'`

```nirqoba
// INVALID: Rejected by compiler (`cannot take an address through immutable borrowed field 'value'`)
struct Doc { borrow ptr int value; }

int function main() {
    var x = 5;
    var d = Doc { value: &x };
    var ptr int p = &*d.value;
    *p = 9;
    return 0;
}
```

#### Rejected Pattern: `borrowed_field_deref_write`: Expected: `cannot write through borrowed field 'value'; declare it 'borrow mut'`

```nirqoba
// INVALID: Rejected by compiler (`cannot write through borrowed field 'value'; declare it 'borrow mut'`)
struct Doc { borrow ptr int value; }

int function main() {
    var x = 5;
    var d = Doc { value: &x };
    *d.value = 9;
    return 0;
}
```

#### Rejected Pattern: `borrowed_field_extract`: Expected: `a borrowed field cannot be extracted as an independent pointer`

```nirqoba
// INVALID: Rejected by compiler (`a borrowed field cannot be extracted as an independent pointer`)
struct Doc { borrow ptr int value; }

int function main() {
    @Nullable var ptr int escaped = nullptr;
    {
        var x = 5;
        var d = Doc { value: &x };
        escaped = d.value;
    }
    if (escaped == nullptr) {
        return 1;
    }
    print(*escaped);
    return 0;
}
```

#### Rejected Pattern: `borrowed_field_non_pointer`: Expected: `borrowed field 'value' must be a raw pointer type`

```nirqoba
// INVALID: Rejected by compiler (`borrowed field 'value' must be a raw pointer type`)
// A borrowed field must reference something; it cannot be a plain value.
struct Doc {
    borrow int value;
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `borrowed_field_write`: Expected: `cannot write through borrowed field 'value'; declare it 'borrow mut'`

```nirqoba
// INVALID: Rejected by compiler (`cannot write through borrowed field 'value'; declare it 'borrow mut'`)
// An immutable borrowed field is read-only through the borrow.
struct Doc {
    borrow ptr int value;
}

int function main() {
    var int x = 5;
    var d = Doc { value: &x };
    d.value[0] = 9;
    return 0;
}
```

#### Rejected Pattern: `borrowed_pointer_deref_write`: Expected: `cannot write through immutable borrowed pointer 'source'`

```nirqoba
// INVALID: Rejected by compiler (`cannot write through immutable borrowed pointer 'source'`)
void function mutate(borrow ptr int source) {
    *source = 9;
}

int function main() {
    var x = 5;
    mutate(&x);
    return 0;
}
```

#### Rejected Pattern: `borrowed_pointer_index_write`: Expected: `cannot write through immutable borrowed pointer 'view'`

```nirqoba
// INVALID: Rejected by compiler (`cannot write through immutable borrowed pointer 'view'`)
borrow source int* function alias(borrow int* source) {
    return source;
}

int function main() {
    var x = 5;
    var view = alias(&x);
    view[0] = 9;
    return 0;
}
```

#### Rejected Pattern: `borrowed_resource_domain_mismatch`: Expected: `borrow parameter requires a 'socket' resource handle`

```nirqoba
// INVALID: Rejected by compiler (`borrow parameter requires a 'socket' resource handle`)
void function use_as_socket(borrow socket byte* handle) { }

int function main() {
    var handle = file.open("NUL", true);
    use_as_socket(handle);
    file.close(handle);
    return 0;
}
```

#### Rejected Pattern: `borrowed_resource_domain_use`: Expected: `socket.send requires a socket or borrowed socket handle`

```nirqoba
// INVALID: Rejected by compiler (`socket.send requires a socket or borrowed socket handle`)
void function use_file_as_socket(borrow file byte* handle) {
    socket.send(handle, "wrong domain");
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_expired_source`: Expected: `cannot outlive its owner`

```nirqoba
// INVALID: Rejected by compiler (`cannot outlive its owner`)
borrow source byte* function alias(borrow byte* source) {
    return source;
}

int function main() {
    @Nullable var ptr byte escaped = nullptr;
    {
        var inner = memory.allocate<byte>(1);
        escaped = alias(inner);
    }
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_local_owner`: Expected: `returned borrow must come from the declared source parameter`

```nirqoba
// INVALID: Rejected by compiler (`returned borrow must come from the declared source parameter`)
borrow source byte* function invalid(borrow byte* source) {
    var local = 7u8;
    return &local;
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_moved_source`: Expected: `borrow return requires a named live source argument`

```nirqoba
// INVALID: Rejected by compiler (`borrow return requires a named live source argument`)
borrow source byte* function alias(borrow byte* source) {
    return source;
}

int function main() {
    var owner = memory.allocate<byte>(1);
    var moved = owner;
    let view = alias(owner);
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_mutability_escalation`: Expected: `mutable borrow return requires the declared mutable source`

```nirqoba
// INVALID: Rejected by compiler (`mutable borrow return requires the declared mutable source`)
borrow source byte* function readonly(borrow byte* source) {
    return source;
}

borrow mut source byte* function invalid(borrow mut byte* source) {
    return readonly(source);
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_owner_conflict`: Expected: `cannot deallocate an owner while a borrow is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot deallocate an owner while a borrow is live`)
borrow source byte* function alias(borrow byte* source) {
    return source;
}

int function main() {
    var owner = memory.allocate<byte>(1);
    let view = alias(owner);
    memory.deallocate(owner);
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_owner_move_call`: Expected: `cannot transfer an owner while a borrow is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot transfer an owner while a borrow is live`)
borrow source byte* function alias(borrow byte* source) {
    return source;
}

void function take(byte* value) {
}

int function main() {
    var owner = memory.allocate<byte>(1);
    let view = alias(owner);
    take(owner);
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_selected_parameter_owner`: Expected: `cannot deallocate an owner while a borrow is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot deallocate an owner while a borrow is live`)
borrow backing byte* function select(borrow byte* other, borrow byte* backing) {
    return backing;
}

int function main() {
    var unrelated = memory.allocate<byte>(1);
    var owner = memory.allocate<byte>(1);
    let result = select(unrelated, owner);
    memory.deallocate(unrelated);
    memory.deallocate(owner);
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_temporary_owner`: Expected: `returned borrow must come from the declared source parameter`

```nirqoba
// INVALID: Rejected by compiler (`returned borrow must come from the declared source parameter`)
borrow source byte* function invalid(borrow byte* source) {
    return memory.allocate<byte>(1);
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_wrong_parameter`: Expected: `returned borrow must come from the declared source parameter`

```nirqoba
// INVALID: Rejected by compiler (`returned borrow must come from the declared source parameter`)
borrow source byte* function invalid(borrow byte* source, borrow byte* other) {
    return other;
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `borrowed_return_wrong_source`: Expected: `returned borrow must come from the declared source parameter`

```nirqoba
// INVALID: Rejected by compiler (`returned borrow must come from the declared source parameter`)
borrow source byte* function invalid(borrow byte* source) {
    let local = memory.allocate<byte>(1);
    return local;
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `borrowed_view_pointer_store`: Expected: `owned, shared, and borrowed pointers cannot be stored in aggregate fields`

```nirqoba
// INVALID: Rejected by compiler (`owned, shared, and borrowed pointers cannot be stored in aggregate fields`)
// The escape analysis assumes a borrowed view can only be used to move plain
// data out to the caller, never to publish a pointer into it. That is a promise
// the checker makes, so it is pinned here: storing a pointer through a borrowed
// view is rejected before lowering.
void function stash(borrow mut array_view<int*> slot, borrow int* value) {
    slot[0] = value;
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `brace_initializer_requires_struct`: Expected: `a brace initializer requires a struct type, not 'int*'`

```nirqoba
// INVALID: Rejected by compiler (`a brace initializer requires a struct type, not 'int*'`)
// A bare brace initializer needs a struct type; a pointer has no field list.
int function main() {
    ptr int p = {1};
    return 0;
}
```

#### Rejected Pattern: `branch_borrow_paths_alias_conflict`: Expected: `'p.x' or 'p.y'`

```nirqoba
// INVALID: Rejected by compiler (`'p.x' or 'p.y'`)
struct P {
    int x;
    int y;
    int z;
}

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    {
        let seed = &p.x;
    }
    @Nullable var ptr int forwarded = nullptr;
    {
        @Nullable var ptr int view = nullptr;
        if (p.x == 1) {
            view = writable(&p.x);
        } else {
            view = writable(&p.y);
        }
        forwarded = writable(view);
    }
    var x = writable(&p.x);
    return *x;
}
```

#### Rejected Pattern: `branch_borrow_paths_call_overlap`: Expected: `cannot create a borrow of 'p.x' while a mutable borrow is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot create a borrow of 'p.x' while a mutable borrow is live`)
struct P {
    int x;
    int y;
    int z;
}

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

void function pair(borrow mut int* first, borrow mut int* second) { }

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    {
        let seed = &p.x;
    }
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) {
        view = writable(&p.x);
    } else {
        view = writable(&p.y);
    }
    pair(writable(view), &p.x);
    return 0;
}
```

#### Rejected Pattern: `branch_borrow_paths_nested_overlap`: Expected: `cannot create a borrow of 'o.inner.a' while a mutable borrow is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot create a borrow of 'o.inner.a' while a mutable borrow is live`)
struct Inner {
    int a;
    int b;
}

struct Outer {
    Inner inner;
    int z;
}

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var o = Outer { inner: Inner { a: 1, b: 2 }, z: 3 };
    {
        let seed = &o.inner.a;
    }
    @Nullable var ptr int view = nullptr;
    if (o.inner.a == 1) {
        view = writable(&o.inner.a);
    } else {
        view = writable(&o.inner.b);
    }
    var a = writable(&o.inner.a);
    return *a;
}
```

#### Rejected Pattern: `branch_borrow_paths_overlap`: Expected: `cannot create a borrow of 'p.x' while a mutable borrow is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot create a borrow of 'p.x' while a mutable borrow is live`)
struct P {
    int x;
    int y;
    int z;
}

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    {
        let seed = &p.x;
    }
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) {
        view = writable(&p.x);
    } else {
        view = writable(&p.y);
    }
    var x = writable(&p.x);
    return *x;
}
```

#### Rejected Pattern: `branch_borrow_paths_read_overlap`: Expected: `cannot read aggregate field 'x' while a mutable borrow of it is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot read aggregate field 'x' while a mutable borrow of it is live`)
struct P {
    int x;
    int y;
    int z;
}

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    {
        let seed = &p.x;
    }
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) {
        view = writable(&p.x);
    } else {
        view = writable(&p.y);
    }
    print(p.x);
    return 0;
}
```

#### Rejected Pattern: `branch_owner_identity_alias`: Expected: `borrow of 'view' selects between multiple owners`

```nirqoba
// INVALID: Rejected by compiler (`borrow of 'view' selects between multiple owners`)
struct P { int x; int y; int z; }

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    var q = P { x: 4, y: 5, z: 6 };
    { let seed_p = &p.x; }
    { let seed_q = &q.x; }
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) {
        view = writable(&p.x);
    } else {
        view = writable(&q.x);
    }
    var alias = view;
    return 0;
}
```

#### Rejected Pattern: `branch_owner_identity_primary_conflict`: Expected: `cannot create a borrow of 'p.x' while a mutable borrow is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot create a borrow of 'p.x' while a mutable borrow is live`)
struct P { int x; int y; int z; }

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    var q = P { x: 4, y: 5, z: 6 };
    { let seed_p = &p.x; }
    { let seed_q = &q.x; }
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) {
        view = writable(&p.x);
    } else {
        view = writable(&q.x);
    }
    var px = writable(&p.x);
    return 0;
}
```

#### Rejected Pattern: `branch_owner_identity_secondary_conflict`: Expected: `cannot create a borrow of 'q.x' while a mutable borrow is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot create a borrow of 'q.x' while a mutable borrow is live`)
struct P { int x; int y; int z; }

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    var q = P { x: 4, y: 5, z: 6 };
    { let seed_p = &p.x; }
    { let seed_q = &q.x; }
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) {
        view = writable(&p.x);
    } else {
        view = writable(&q.x);
    }
    var qx = writable(&q.x);
    return 0;
}
```

#### Rejected Pattern: `c_style_uninitialized`: Expected: `must be initialized`

```nirqoba
// INVALID: Rejected by compiler (`must be initialized`)
// A declaration still requires an initializer.
int function main() {
    int x;
    return 0;
}
```

#### Rejected Pattern: `channel_create_bad_element`: Expected: `[NRQ3015]`

```nirqoba
// INVALID: Rejected by compiler (`[NRQ3015]`)
int function main() {
    var ch = channel.create<string>(1);
    defer channel.release(ch);
    return 0;
}
```

#### Rejected Pattern: `channel_receive_slot`: Expected: `[NRQ3015]`

```nirqoba
// INVALID: Rejected by compiler (`[NRQ3015]`)
int function main() {
    var ch = channel.create<int>(1);
    defer channel.release(ch);
    bool got = await channel.receive(ch, 1);
    return 0;
}
```

#### Rejected Pattern: `channel_wrong_element`: Expected: `[NRQ3015]`

```nirqoba
// INVALID: Rejected by compiler (`[NRQ3015]`)
async int function producer(Channel<int> ch) {
    bool ok = await channel.send(ch, "not an int");
    return 0;
}

int function main() {
    var ch = channel.create<int>(1);
    defer channel.release(ch);
    return 0;
}
```

#### Rejected Pattern: `class_unknown_method`: Expected: `[NRQ3025]`

```nirqoba
// INVALID: Rejected by compiler (`[NRQ3025]`)
class Point {
    int x;

    int function sum() {
        return self.x;
    }
}

int function main() {
    var Point p = Point { x: 3 };
    print(p.difference());
    return 0;
}
```

#### Rejected Pattern: `closure_capturing_to_ffi`: Expected: `capturing closure cannot degrade to a C function pointer`

```nirqoba
// INVALID: Rejected by compiler (`capturing closure cannot degrade to a C function pointer`)
// A capturing closure has an environment pointer and cannot degrade into a
// plain C function pointer for C-FFI callbacks.
extern void function qsort(ptr int base, uint64 num, uint64 size, ptr function cmp);

int function main() {
    let direction = 1;
    var arr = [2, 1];
    qsort(&arr[0], 2u64, 8u64, fn (a: ptr int, b: ptr int) -> int32 {
        if (*a < *b) { return -1i32; }
        return direction as int32;
    });
    return 0;
}
```

#### Rejected Pattern: `closure_immutable_capture_mutation`: Expected: `declared as let and cannot be mutated`

```nirqoba
// INVALID: Rejected by compiler (`declared as let and cannot be mutated`)
// Mutating a captured immutable `let` binding inside a closure is rejected.
int function main() {
    let k = 7;
    let f = fn () -> int {
        k = 8;
        return k;
    };
    return f();
}
```

#### Rejected Pattern: `conditional_borrow_fallthrough`: Expected: `borrow of 'view' may not be live on every branch`

```nirqoba
// INVALID: Rejected by compiler (`borrow of 'view' may not be live on every branch`)
struct P {
    int x;
    int y;
    int z;
}

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    {
        let seed = &p.x;
    }
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) {
        view = writable(&p.x);
    }
    if (view != nullptr) {
        print(*view);
    }
    var alias = view;
    return 0;
}
```

#### Rejected Pattern: `conditional_borrow_null_path`: Expected: `borrow of 'view' may not be live on every branch`

```nirqoba
// INVALID: Rejected by compiler (`borrow of 'view' may not be live on every branch`)
struct P {
    int x;
    int y;
    int z;
}

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    {
        let seed = &p.x;
    }
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) {
        view = writable(&p.x);
    }
    if (view == nullptr) {
        var alias = view;
    }
    return 0;
}
```

#### Rejected Pattern: `conditional_borrow_refined_overlap`: Expected: `cannot create a borrow of 'p.x' while a mutable borrow is live`

```nirqoba
// INVALID: Rejected by compiler (`cannot create a borrow of 'p.x' while a mutable borrow is live`)
struct P {
    int x;
    int y;
    int z;
}

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    {
        let seed = &p.x;
    }
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) {
        view = writable(&p.x);
    }
    if (view != nullptr) {
        var x = writable(&p.x);
    }
    return 0;
}
```

#### Rejected Pattern: `conditional_borrow_short_circuit_and`: Expected: `borrow of 'view' may not be live on every branch`

```nirqoba
// INVALID: Rejected by compiler (`borrow of 'view' may not be live on every branch`)
struct P { int x; int y; int z; }

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    { let seed = &p.x; }
    var flag = false;
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) { view = writable(&p.x); }
    if (!(view != nullptr && flag)) {
        var alias = view;
    }
    return 0;
}
```

#### Rejected Pattern: `conditional_borrow_short_circuit_or`: Expected: `borrow of 'view' may not be live on every branch`

```nirqoba
// INVALID: Rejected by compiler (`borrow of 'view' may not be live on every branch`)
struct P { int x; int y; int z; }

borrow mut source int* function writable(borrow mut int* source) {
    return source;
}

int function main() {
    var p = P { x: 1, y: 2, z: 3 };
    { let seed = &p.x; }
    var flag = true;
    @Nullable var ptr int view = nullptr;
    if (p.x == 1) { view = writable(&p.x); }
    if (view == nullptr || flag) {
        var alias = view;
    }
    return 0;
}
```

#### Rejected Pattern: `defer_then_call_transfer`: Expected: `NRQ3033`, `after a defer scheduled its cleanup`

```nirqoba
// INVALID: Rejected by compiler (`NRQ3033`, `after a defer scheduled its cleanup`)
void function consume(byte* buffer) {
}

int function main() {
    let buffer = memory.allocate<byte>(8);
    defer memory.deallocate(buffer);
    consume(buffer);
    return 0;
}
```

#### Rejected Pattern: `defer_then_move`: Expected: `NRQ3033`, `after a defer scheduled its cleanup`

```nirqoba
// INVALID: Rejected by compiler (`NRQ3033`, `after a defer scheduled its cleanup`)
int function main() {
    let buffer = memory.allocate<byte>(8);
    defer memory.deallocate(buffer);
    let owner = buffer;
    return 0;
}
```

#### Rejected Pattern: `defer_then_return`: Expected: `NRQ3033`, `after a defer scheduled its cleanup`

```nirqoba
// INVALID: Rejected by compiler (`NRQ3033`, `after a defer scheduled its cleanup`)
byte* function make_buffer() {
    let buffer = memory.allocate<byte>(8);
    defer memory.deallocate(buffer);
    return buffer;
}

int function main() {
    return 0;
}
```

#### Rejected Pattern: `deferred_double_free`: Expected: `NRQ3033`, `deferred cleanup releases an allocation that was already released`

```nirqoba
// INVALID: Rejected by compiler (`NRQ3033`, `deferred cleanup releases an allocation that was already released`)
int function main() {
    var buffer = memory.allocate<byte>(8);
    defer memory.deallocate(buffer);
    memory.deallocate(buffer);
    return 0;
}
```

#### Rejected Pattern: `deferred_use_after_scope`: Expected: `NRQ3033`, `after its allocation was deallocated`

```nirqoba
// INVALID: Rejected by compiler (`NRQ3033`, `after its allocation was deallocated`)
int function main() {
    var buffer = memory.allocate<byte>(8);
    {
        defer memory.deallocate(buffer);
    }
    print(buffer[0] as int);
    return 0;
}
```

---

<a id="part-22"></a>
## Part 22: Compiler-Verified Reference Corpus & Idiomatic Cookbook

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 21](#part-21) | [Next: Part 23: Cross-Language Migration & Anti-Patterns](#part-23)

Every single `.nrqba` program in Part 22 is drawn directly from Nirqoba `1.008-beta`'s passing integration and memory-model verification suites (`1,125/1,125` green). Humans and AI agents can treat every pattern here as 100% compiler-verified ground truth.

<a id="s22-1"></a>
### 22.1 Numerics, Custom Bit-Widths, Quantization & `register`

Verified passing Nirqoba `1.0-stable` examples (7 compiler-tested programs):

#### Example: `numeric_widths`

Source: `tests/integration/positive/numeric_widths/` | Mode: `build_and_run`

```nirqoba
// The 0.963-beta spellings. Every width names the same value it stores, and
// `sizeof` reports the whole bytes a lone value occupies: `int4` one byte,
// `int12` two, `int24` three.
int function main() {
    let int8 small = 7 as int8;
    let int16 medium = small as int16;
    let int32 word = medium as int32;
    let int64 wide = word as int64;
    let uint count = 3 as uint;
    let uint8 octet = 255 as uint8;
    let int4 nibble = 5 as int4;
    let int12 dozen = 300 as int12;
    let int24 wide24 = 70000 as int24;
    let t1 ternary = 1 as t1;

    print(medium);
    print(word);
    print(wide);
    print(count);
    print(octet);
    print(nibble);
    print(dozen);
    print(wide24);
    print(ternary);
    print(sizeof(int4));
    print(sizeof(int12));
    print(sizeof(int24));
    print(sizeof(t1));
    print(sizeof(float16));

    let float single = 1.5 as float;
    let double both = single as double;
    let float16 half = 1.25 as float16;
    print(both);
    print(half as float);
    return 0;
}
```

**Expected Output:**

```text
7
7
7
3
255
5
300
70000
1
1
2
3
1
2
1.5
1.25
```

#### Example: `packed_int4_arrays`

Source: `tests/integration/positive/packed_int4_arrays/` | Mode: `build_and_run`

```nirqoba
// Two `int4` per byte: a four-element array is two bytes, and a 16-element
// array is eight. The values read back exactly, both positive and negative.
int function main() {
    print(sizeof(int4[4]));
    print(sizeof(int4[16]));
    print(sizeof(int4[1024]));

    var int4[4] nibbles = [1 as int4, 2 as int4, 3 as int4, 4 as int4];
    print(nibbles[0] as int);
    print(nibbles[1] as int);
    print(nibbles[2] as int);
    print(nibbles[3] as int);

    nibbles[0] = 7 as int4;
    nibbles[3] = 0 as int4;
    print(nibbles[0] as int);
    print(nibbles[1] as int);
    print(nibbles[2] as int);
    print(nibbles[3] as int);

    // A nibble is signed: -1 packs as 0xF and reads back as -1, not 15.
    var int4[2] negative = [(0 - 1) as int4, (0 - 8) as int4];
    print(negative[0] as int);
    print(negative[1] as int);
    print(negative[0] as int4 as int);

    var uint4[2] unsigned = [15 as uint4, 9 as uint4];
    print(unsigned[0] as uint);
    print(unsigned[1] as uint);
    return 0;
}
```

**Expected Output:**

```text
2
8
512
1
2
3
4
7
2
3
0
-1
-8
-1
15
9
```

#### Example: `packed_ternary_arrays`

Source: `tests/integration/positive/packed_ternary_arrays/` | Mode: `build_and_run`

```nirqoba
// Four `t1` per byte: an eight-element array is two bytes. The ternary values
// are -1, 0 and 1, stored as two-bit two's complement.
int function main() {
    print(sizeof(t1[8]));
    print(sizeof(t1[64]));
    print(sizeof(t1[100]));

    var t1[8] trits = [0 as t1, 1 as t1, 1 as t1, 0 as t1,
                       0 as t1, 1 as t1, 0 as t1, 0 as t1];
    print(trits[0] as int);
    print(trits[1] as int);
    print(trits[2] as int);
    print(trits[3] as int);
    print(trits[5] as int);

    trits[3] = 1 as t1;
    trits[5] = 0 as t1;
    print(trits[3] as int);
    print(trits[5] as int);

    // -1 is the third two-bit pattern; it reads back as a negative value.
    var t1[4] negative = [0 as t1, (0 - 1) as t1, 1 as t1, (0 - 1) as t1];
    print(negative[1] as int);
    print(negative[3] as int);
    print(negative[2] as int);
    return 0;
}
```

**Expected Output:**

```text
2
16
25
0
1
1
0
1
1
0
-1
-1
1
```

#### Example: `register_bindings`

Source: `tests/integration/positive/register_bindings/` | Mode: `build_and_run`

```nirqoba
// `register` bindings are plain values: they add, update and pass by value like
// any other binding. What they cannot do is be addressed, which is what keeps
// them out of the stack.
int function total(int left, int right) {
    return left + right;
}

int function main() {
    register let base = 40;
    register var count = 0;
    count = count + base;
    count = count + total(1, 1);
    print(count);
    print(base);
    return 0;
}
```

**Expected Output:**

```text
42
40
```

#### Example: `ternary_conditional`

Source: `tests/integration/positive/ternary_conditional/` | Mode: `build_and_run`

```nirqoba
// `cond ? a : b` is an expression, not a statement: it yields one of two values of
// the same type and can be used wherever a value is expected.
int function classify(int value) {
    return value < 0 ? -1 : value == 0 ? 0 : 1;
}

int function main() {
    print(classify(-7));
    print(classify(0));
    print(classify(9));

    // The false branch is itself a conditional, so `?:` associates to the right:
    // the second `?` belongs to the branch, not to the outer condition.
    var grade = 74;
    var label = grade >= 90 ? "excellent" : grade >= 70 ? "good" : "needs work";
    print(label);

    // Both branches may name pointers; the result is one pointer either way.
    var low = 4;
    var high = 9;
    ptr int picked = grade > 50 ? &low : &high;
    print(*picked);

    // The result is an ordinary value: it can be printed, stored and compared.
    print((low < high ? low : high) + 1);
    return 0;
}
```

**Expected Output:**

```text
-1
0
1
good
4
5
```

#### Example: `ternary_result_propagation`

Source: `tests/integration/positive/ternary_result_propagation/` | Mode: `build_and_run`

```nirqoba
import result;
// `?` means two things and the parser tells them apart: after a value it is
// propagation, and at the top of an expression with a `:` to pair with it is a
// conditional. Both spellings appear in the same expression here.
result.Result<int, string> function checked(int a, int b) {
    if (b == 0) {
        return result.err("division by zero");
    }
    return result.ok(a / b);
}

result.Result<int, string> function scaled(int a, int b, bool double_it) {
    var quotient = checked(a, b)?;
    return result.ok(double_it ? quotient * 2 : quotient);
}

result.Result<string, string> function describe(int a, int b) {
    // A propagated call inside a branch: the `?` yields a plain value to the
    // conditional, and a failure leaves the function before the branch is chosen.
    var label = checked(a, b)? > 0 ? "positive" : "not positive";
    return result.ok(label == "positive" ? "ok" : "still ok");
}

int function main() {
    var doubled = scaled(20, 4, true);
    print(doubled.unwrap());

    var plain = scaled(20, 4, false);
    print(plain.unwrap());

    var text = describe(9, 3);
    print(text.unwrap());

    var failed = scaled(1, 0, true);
    print(failed.is_err());
    print(failed.unwrap_err());

    var stopped = describe(1, 0);
    print(stopped.is_err());
    return 0;
}
```

**Expected Output:**

```text
10
5
ok
true
division by zero
true
```

#### Example: `ternary_short_circuit`

Source: `tests/integration/positive/ternary_short_circuit/` | Mode: `build_and_run`

```nirqoba
// Only the selected branch runs. The untaken side is not a value that gets
// computed and discarded: it is a block that was never entered, so its calls,
// its allocations and its side effects never happen.
int function expensive(int value, string tag) {
    print(tag);
    return value * 2;
}

int function main() {
    var pick = 1;
    print(pick == 1 ? expensive(21, "true branch") : expensive(99, "false branch"));

    pick = 2;
    print(pick == 1 ? expensive(21, "true branch") : expensive(50, "false branch"));

    // The condition itself is evaluated once, before either branch.
    var seen = 0;
    var value = seen == 0 ? 10 : 20;
    print(value);
    return 0;
}
```

**Expected Output:**

```text
true branch
42
false branch
100
10
```

<a id="s22-2"></a>
### 22.2 Control Flow, `switch`, `match`, `defer` & `goto`

Verified passing Nirqoba `1.0-stable` examples (29 compiler-tested programs):

#### Example: `defer_owner_supersedes_cleanup`

Source: `tests/integration/positive/defer_owner_supersedes_cleanup/` | Mode: `build_and_run`

```nirqoba
int function main() {
    let buffer = memory.shared_allocate<byte>(8);
    defer memory.shared_release(buffer);
    return 0;
}
```

#### Example: `defer_parameter_cleanup`

Source: `tests/integration/positive/defer_parameter_cleanup/` | Mode: `build_and_run`

```nirqoba
void function release(byte* buffer) {
    defer memory.deallocate(buffer);
}

int function main() {
    let buffer = memory.allocate<byte>(8);
    release(buffer);
    return 0;
}
```

#### Example: `do_while_basic`

Source: `tests/integration/positive/do_while_basic/` | Mode: `build_and_run`

```nirqoba
// A `do ... while` loop reads its condition after the body, so the body runs once
// even when the condition is false from the start, and the counter reaches the
// value that made the condition false.
int function main() {
    var int i = 0;
    do {
        i = i + 1;
        print(i);
    } while (i < 3);
    print(i);
    return 0;
}
```

**Expected Output:**

```text
1
2
3
3
```

#### Example: `do_while_break_continue`

Source: `tests/integration/positive/do_while_break_continue/` | Mode: `build_and_run`

```nirqoba
// Inside a `do` block, `continue` belongs to the condition, which is where the
// next iteration is decided, and `break` leaves without testing it. The values
// printed show both: 2 is skipped but still counted, and the loop stops at 5.
int function main() {
    var int i = 0;
    do {
        i = i + 1;
        if (i == 2) { continue; }
        if (i > 4) { break; }
        print(i);
    } while (i < 10);
    print(i);
    return 0;
}
```

**Expected Output:**

```text
1
3
4
5
```

#### Example: `for_in_arrays_and_views`

Source: `tests/integration/positive/for_in_arrays_and_views/` | Mode: `build_and_run`

```nirqoba
// `for item in container` iterates over fixed arrays, dynamic arrays,
// owned arrays, and array views, binding each element as an immutable local.
struct Pair {
    int a;
    int b;
}

int function main() {
    let int[4] fixed = [1, 2, 3, 4];
    var int sum = 0;
    for x in fixed {
        sum = sum + x;
    }
    print(sum);

    var rows = memory.dynamic_array<int>();
    memory.array_append(rows, 10);
    memory.array_append(rows, 20);
    memory.array_append(rows, 30);
    memory.array_append(rows, 40);
    var int dyn_sum = 0;
    for v in rows {
        dyn_sum = dyn_sum + v;
    }
    print(dyn_sum);

    let view = memory.array_view<int>(rows, 1, 2);
    var int view_sum = 0;
    for v in view {
        view_sum = view_sum + v;
    }
    print(view_sum);

    var owned = memory.owned_array<int>(3);
    owned[0] = 7;
    owned[1] = 8;
    owned[2] = 9;
    var int owned_sum = 0;
    for n in owned {
        owned_sum = owned_sum + n;
    }
    print(owned_sum);

    let Pair[2] pairs = [Pair { a: 2, b: 3 }, Pair { a: 4, b: 5 }];
    var int prod_sum = 0;
    for p in pairs {
        prod_sum = prod_sum + p.a * p.b;
    }
    print(prod_sum);

    return 0;
}
```

**Expected Output:**

```text
10
100
50
24
26
```

#### Example: `for_in_break_continue`

Source: `tests/integration/positive/for_in_break_continue/` | Mode: `build_and_run`

```nirqoba
// `continue` inside `for-in` routes to the index increment block rather than
// re-reading the same element, and `break` exits the loop cleanly.
int function main() {
    let int[6] nums = [1, 2, 3, 4, 5, 6];
    for n in nums {
        if (n == 2) { continue; }
        if (n == 5) { break; }
        print(n);
    }

    var rows = memory.dynamic_array<int>();
    memory.array_append(rows, 10);
    memory.array_append(rows, 20);
    memory.array_append(rows, 30);
    memory.array_append(rows, 40);
    for v in rows {
        if (v == 20) { continue; }
        if (v == 40) { break; }
        print(v);
    }
    return 0;
}
```

**Expected Output:**

```text
1
3
4
10
30
```

#### Example: `for_in_parenthesized`

Source: `tests/integration/positive/for_in_parenthesized/` | Mode: `build_and_run`

```nirqoba
// Parenthesized `for (item in container)` syntax is accepted alongside `for item in container`.
int function main() {
    let int[3] vals = [4, 5, 6];
    var int total = 0;
    for (v in vals) {
        total = total + v;
    }
    print(total);
    return 0;
}
```

**Expected Output:**

```text
15
```

#### Example: `for_initializer_cleanup`

Source: `tests/integration/positive/for_initializer_cleanup/` | Mode: `build_and_run`

```nirqoba
int function main() {
    var index = 0;
    for (var buffer = memory.shared_allocate<byte>(8); index < 0; index += 1) {
    }
    print(index);
    return 0;
}
```

**Expected Output:**

```text
0
```

#### Example: `for_initializer_resource`

Source: `tests/integration/positive/for_initializer_resource/` | Mode: `build_and_run`

```nirqoba
int function main() {
    for (var handle = file.open("NUL", true); false; ) {
    }
    print("loop resource closed");
    return 0;
}
```

**Expected Output:**

```text
loop resource closed
```

#### Example: `goto_forward_backward`

Source: `tests/integration/positive/goto_forward_backward/` | Mode: `build_and_run`

```nirqoba
// A label names the statement that follows it. `goto start` jumps backwards to
// build the loop, and `goto done` jumps forwards past a statement that therefore
// never runs; the label's own block still exists and runs when reached.
int function main() {
    var int i = 0;
    start:
    i = i + 1;
    if (i < 3) { goto start; }
    print(i);
    goto done;
    print(99);
    done:
    print(7);
    print(i);
    return 0;
}
```

**Expected Output:**

```text
3
7
3
```

#### Example: `locals_in_loops`

Source: `tests/integration/positive/locals_in_loops/` | Mode: `build_and_run`

```nirqoba
// Regression: a local declared inside a loop body must not grow the stack once
// per iteration. The former lowering emitted `alloca` in the loop block, so a
// few tens of thousands of iterations exhausted the stack and the process died.
int function main() {
    var checksum = 0;
    for (var i = 0; i < 200000; i += 1) {
        var local = i % 97;
        var block = memory.allocate<byte>(32);
        block[0] = local as byte;
        checksum += block[0] as int;
        memory.deallocate(block);
    }
    print(checksum);
    return 0;
}
```

**Expected Output:**

```text
9599419
```

#### Example: `loop_stack_slot_reuse`

Source: `tests/integration/positive/loop_stack_slot_reuse/` | Mode: `build_and_run`

```nirqoba
// Every stack slot is allocated in the entry block, so a loop that allocates
// and profiles does not extend its frame once per iteration. Allocating these
// slots at their use site made this program exhaust its stack, which is why the
// iteration count is part of the test: 200000 iterations times the profiler
// slot alone is far more than a default 1 MiB frame.

struct Node {
    int value;
    managed<Node> next;
}

int function main() {
    var total = 0;
    var i = 0;
    while (i < 200000) {
        var node = array.allocate<Node>(1);
        node[0].value = 1;
        var profile = memory.profiler.capture();
        total += node[0].value;
        i += 1;
    }
    print(total);
    return 0;
}
```

**Expected Output:**

```text
200000
```

#### Example: `match_adt_payload_binding`

Source: `tests/integration/positive/match_adt_payload_binding/` | Mode: `build_and_run`

```nirqoba
// Each arm binds the payload its own variant carries: `r` exists only in the
// circle arm and `w`/`h` only in the rectangle arm.
enum Shape {
    Circle(int),
    Rect(int, int),
    Point
}

int function area(Shape s) {
    return match s {
        Shape.Circle(r) => r * r * 3,
        Shape.Rect(w, h) => w * h,
        Shape.Point => 0
    };
}

string function describe(Shape s) {
    return match s {
        Circle(r) if r > 5 => "big circle",
        Circle(r) => "small circle",
        Rect(w, h) => "rect",
        Point => "point"
    };
}

int function main() {
    print(area(Shape.Circle(2)));
    print(area(Shape.Rect(4, 5)));
    print(area(Shape.Point));
    print(describe(Shape.Circle(9)));
    print(describe(Shape.Circle(2)));
    print(describe(Shape.Rect(1, 1)));
    print(describe(Shape.Point));
    return 0;
}
```

**Expected Output:**

```text
12
20
0
big circle
small circle
rect
point
```

#### Example: `match_arm_scope_shadowing`

Source: `tests/integration/positive/match_arm_scope_shadowing/` | Mode: `build_and_run`

```nirqoba
// Each arm opens its own scope: a payload may shadow an outer binding, and two
// arms may bind the same name without either seeing the other's value. The outer
// binding is unchanged once the match is over.
enum Option<T> {
    Some(T),
    None
}

int function main() {
    let int v = 99;
    let int picked = match Option.Some(5) {
        Some(v) => v + 1,
        None => v
    };
    print(picked);
    print(v);

    let Option<int> none_value = Option.None;
    let int second = match none_value {
        Some(v) => v,
        None => v
    };
    print(second);
    return 0;
}
```

**Expected Output:**

```text
6
99
99
```

#### Example: `match_call_subject`

Source: `tests/integration/positive/match_call_subject/` | Mode: `build_and_run`

```nirqoba
// The subject may be a temporary: the value is produced once, the arm reads what
// it needs, and nothing outlives the expression.
enum Option<T> {
    Some(T),
    None
}

Option<int> function make(int value) {
    if (value > 0) {
        return Option.Some(value);
    }
    return Option.None;
}

int function main() {
    print(match make(4) {
        Some(v) => v,
        None => 0
    });
    print(match make(0) {
        Some(v) => v,
        None => -1
    });
    print(match Option.Some(3) {
        Some(v) => v * v,
        None => 0
    });
    return 0;
}
```

**Expected Output:**

```text
4
-1
9
```

#### Example: `match_enum_exhaustive`

Source: `tests/integration/positive/match_enum_exhaustive/` | Mode: `build_and_run`

```nirqoba
// A `match` over an enum names every enumerator and yields a value, so it is the
// body of a return and the initializer of a binding. The last arm uses the bare
// enumerator, which is resolved against the subject's own type.
enum Color { Red, Green, Blue }

int function name_of(Color c) {
    return match c {
        Color.Red => 1,
        Color.Green => 2,
        Color.Blue => 3
    };
}

int function main() {
    let Color c = Color.Green;
    print(name_of(c));
    print(name_of(Color.Blue));
    let int red = match Color.Red {
        Red => 10,
        Green => 20,
        Blue => 30
    };
    print(red);
    return 0;
}
```

**Expected Output:**

```text
2
3
10
```

#### Example: `match_enum_explicit_values`

Source: `tests/integration/positive/match_enum_explicit_values/` | Mode: `build_and_run`

```nirqoba
// An enum with explicit values is still matched by enumerator: the arm compares
// the value the enumerator stands for, not its position.
enum Priority {
    Low = 5,
    High,
    Critical = 20,
    Last
}

int function weight(Priority p) {
    return match p {
        Priority.Low => 1,
        Priority.High => 2,
        Priority.Critical => 3,
        Priority.Last => 4
    };
}

int function main() {
    print(weight(Priority.Low));
    print(weight(Priority.High));
    print(weight(Priority.Critical));
    print(weight(Priority.Last));
    return 0;
}
```

**Expected Output:**

```text
1
2
3
4
```

#### Example: `match_guard_clause`

Source: `tests/integration/positive/match_guard_clause/` | Mode: `build_and_run`

```nirqoba
// A guard runs after the pattern matched and sees what it bound. When the guard
// fails the search continues with the next arm, so a guarded arm alone never
// makes the match complete.
enum Option<T> {
    Some(T),
    None
}

bool function noisy(int value) {
    print(value * 100);
    return value > 2;
}

int function check(Option<int> value) {
    return match value {
        Some(v) if noisy(v) => v,
        Some(v) => -v,
        None => 0
    };
}

int function main() {
    print(check(Option.Some(5)));
    print(check(Option.Some(1)));
    print(check(Option.None));
    return 0;
}
```

**Expected Output:**

```text
500
5
100
-1
0
```

#### Example: `match_nested_expression`

Source: `tests/integration/positive/match_nested_expression/` | Mode: `build_and_run`

```nirqoba
// A match is an expression, so it nests inside another match's arm and inside
// arithmetic without a temporary binding.
enum Option<T> {
    Some(T),
    None
}

int function depth(Option<Option<int>> value) {
    return 10 + match value {
        Some(inner) => 1 + match inner {
            Some(n) => n,
            None => 100
        },
        None => 1000
    };
}

int function main() {
    print(depth(Option.Some(Option.Some(5))));
    print(depth(Option.Some(Option.None)));
    print(depth(Option.None));
    print(match 2 {
        1 => "one",
        2 => "two",
        _ => "many"
    });
    return 0;
}
```

**Expected Output:**

```text
16
111
1010
two
```

#### Example: `match_payload_drop_walk`

Source: `tests/integration/positive/match_payload_drop_walk/` | Mode: `build_and_run`

```nirqoba
// The arm that binds a payload owns it: it is released when the arm ends, so a
// match inside a loop costs one buffer per iteration instead of leaking one. A
// matching arm that binds nothing releases the subject the same way.
enum Holder {
    Item(string_owned),
    Empty
}

void function exercise() {
    var int i = 0;
    while (i < 3) {
        let int size = match Holder.Item(string.from_int(i)) {
            Holder.Item(s) => s.length,
            Holder.Empty => 0
        };
        print(size);
        i = i + 1;
    }
    print(file.text_live_count());

    let Holder empty = Holder.Empty;
    let int zero = match empty {
        Holder.Item(s) => s.length,
        Holder.Empty => 0
    };
    print(zero);
}

int function main() {
    exercise();
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
1
1
1
0
0
0
```

#### Example: `match_payload_of_adt`

Source: `tests/integration/positive/match_payload_of_adt/` | Mode: `build_and_run`

```nirqoba
// A payload may itself be an ADT: the arm binds it and a nested match reads it,
// so the value produced by one arm is another match's subject.
enum Option<T> {
    Some(T),
    None
}

enum Pair {
    Both(Option<int>, Option<int>),
    Empty
}

int function total(Pair p) {
    return match p {
        Pair.Both(left, right) => match left {
            Some(a) => a,
            None => 0
        } + match right {
            Some(b) => b,
            None => 0
        },
        Pair.Empty => -1
    };
}

int function main() {
    print(total(Pair.Both(Option.Some(2), Option.Some(3))));
    print(total(Pair.Both(Option.Some(4), Option.None)));
    print(total(Pair.Both(Option.None, Option.None)));
    print(total(Pair.Empty));
    return 0;
}
```

**Expected Output:**

```text
5
4
0
-1
```

#### Example: `match_payload_ownership_transfer`

Source: `tests/integration/positive/match_payload_ownership_transfer/` | Mode: `build_and_run`

```nirqoba
// A payload the arm hands back leaves with the match's value: the arm must not
// free what the receiver now owns, and the receiver frees it once.
enum Holder {
    Item(string_owned),
    Empty
}

void function exercise() {
    let string_owned moved = match Holder.Item("delta" + "-four") {
        Holder.Item(s) => s,
        Holder.Empty => "none" + "-value"
    };
    print(moved);
    print(file.text_live_count());

    let string_owned empty_arm = match Holder.Empty {
        Holder.Item(s) => s,
        Holder.Empty => "empty" + "-text"
    };
    print(empty_arm);
}

int function main() {
    exercise();
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
delta-four
1
empty-text
0
```

#### Example: `match_pointer_payload`

Source: `tests/integration/positive/match_pointer_payload/` | Mode: `build_and_run`

```nirqoba
// A payload that owns storage is owned by the arm that binds it, and the arm
// releases it when it is done: the moved subject is not released a second time.
enum Slot {
    Full(ptr int),
    Empty
}

int function main() {
    let ptr int cell = memory.allocate<int>(sizeof(int));
    *cell = 7;
    let Slot filled = Slot.Full(cell);
    let int got = match filled {
        Slot.Full(p) => *p,
        Slot.Empty => 0
    };
    print(got);

    let Slot blank = Slot.Empty;
    print(match blank {
        Slot.Full(p) => *p,
        Slot.Empty => -1
    });
    return 0;
}
```

**Expected Output:**

```text
7
-1
```

#### Example: `match_struct_result`

Source: `tests/integration/positive/match_struct_result/` | Mode: `build_and_run`

```nirqoba
// Every arm produces the same type, and that type is the type of the match: here
// both arms build a struct, and the result is usable as one.
enum Option<T> {
    Some(T),
    None
}

struct Point {
    int x;
    int y;
}

Point function origin_or(Option<Point> value) {
    return match value {
        Some(p) => p,
        None => Point { x: 0, y: 0 }
    };
}

int function main() {
    let Point found = origin_or(Option.Some(Point { x: 3, y: 4 }));
    print(found.x);
    print(found.y);
    let Point empty = origin_or(Option.None);
    print(empty.x);
    print(empty.y);
    return 0;
}
```

**Expected Output:**

```text
3
4
0
0
```

#### Example: `match_wildcard_fallback`

Source: `tests/integration/positive/match_wildcard_fallback/` | Mode: `build_and_run`

```nirqoba
// Open value sets need a `_` arm: integers, chars and text have no finite list of
// patterns that could cover them. A `bool` has exactly two values, so naming both
// is complete on its own.
string function word(int value) {
    return match value {
        0 => "zero",
        1 => "one",
        -1 => "minus one",
        _ => "many"
    };
}

int function code(string method) {
    return match method {
        "get" => 1,
        "post" => 2,
        _ => 0
    };
}

bool function identity(bool value) {
    return match value {
        true => true,
        false => false
    };
}

int function digit(char c) {
    return match c {
        '0' => 0,
        '1' => 1,
        _ => -1
    };
}

int function main() {
    print(word(0));
    print(word(1));
    print(word(-1));
    print(word(7));
    print(code("get"));
    print(code("put"));
    print(identity(true));
    print(digit('1'));
    print(digit('9'));
    return 0;
}
```

**Expected Output:**

```text
zero
one
minus one
many
1
0
true
1
-1
```

#### Example: `switch_arm_cleanup`

Source: `tests/integration/positive/switch_arm_cleanup/` | Mode: `build_and_run`

```nirqoba
// The arm that runs owns what it declares. Leaving it - by reaching its end, by
// `break`, or by returning - unwinds its scope in reverse order, exactly like any
// other block, so a `defer` in one arm cannot fire for a different arm.
int function main() {
    var code = 2;
    switch (code) {
        case 1: {
            print("arm one");
        }
        case 2: {
            var string_owned text = string.from_int(42);
            defer print("arm two finished");
            defer file.free_text(text);
            print(text);
        }
        default: {
            print("default arm");
        }
    }
    print(file.text_live_count());

    // A `break` inside an arm runs that arm's cleanups before leaving the switch.
    switch (code) {
        case 2: {
            var string_owned again = string.from_int(7);
            defer print("arm two broke out");
            defer file.free_text(again);
            print(again);
            break;
        }
        default: {
            print("not reached");
        }
    }
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
42
arm two finished
0
7
arm two broke out
0
```

#### Example: `switch_bool_exhaustive`

Source: `tests/integration/positive/switch_bool_exhaustive/` | Mode: `build_and_run`

```nirqoba
// `bool` has exactly two values, so naming both makes the switch complete without
// a `default` arm.
int function main() {
    var bool flag = true;
    switch (flag) {
        case true: { print(1); }
        case false: { print(0); }
    }
    return 0;
}
```

**Expected Output:**

```text
1
```

#### Example: `switch_integer_dispatch`

Source: `tests/integration/positive/switch_integer_dispatch/` | Mode: `build_and_run`

```nirqoba
// `switch` picks one arm and runs it. An arm is a block with its own scope, and it
// never falls through into the arm written after it, so a missing assignment in one
// arm cannot leave the next arm's value in place.
int function main() {
    var total = 0;
    for (var i = 0; i < 5; i++) {
        var points = 0;
        switch (i) {
            case 0: {
                points = 5;
            }
            case 1: {
                points = 10;
            }
            case 3: {
                points = 20;
            }
            default: {
                points = -1;
            }
        }
        total += points;
    }
    print(total);

    // A negative label is still a constant.
    var sign = 0 - 1;
    switch (sign) {
        case -1: {
            print("minus one");
        }
        case 1: {
            print("one");
        }
        default: {
            print("other");
        }
    }

    // `break` leaves the switch, not the loop around it: the loop keeps going.
    for (var i = 0; i < 4; i++) {
        switch (i) {
            case 2: {
                break;
            }
            default: {
                print(i);
            }
        }
    }
    print("done");
    return 0;
}
```

**Expected Output:**

```text
33
minus one
0
1
3
done
```

#### Example: `switch_string_and_char`

Source: `tests/integration/positive/switch_string_and_char/` | Mode: `build_and_run`

```nirqoba
// The subject decides what a label may be: a char selects on characters, text on
// text content, and a bool on its two values. Text compares by content, so the
// same bytes written in a different place still match.
int function rank(char letter) {
    switch (letter) {
        case 'a': {
            return 1;
        }
        case 'b': {
            return 2;
        }
        default: {
            return 0;
        }
    }
    return 0;
}

int function main() {
    print(rank('b'));
    print(rank('a'));
    print(rank('z'));

    var name = "beta";
    switch (name) {
        case "alpha": {
            print("alpha");
        }
        case "beta": {
            print("beta");
        }
        default: {
            print("unknown");
        }
    }

    var flag = true;
    switch (flag) {
        case true: {
            print("yes");
        }
        case false: {
            print("no");
        }
    }
    return 0;
}
```

**Expected Output:**

```text
2
1
0
beta
yes
```

<a id="s22-3"></a>
### 22.3 Structs, Layout, Classes & OOP Encapsulation

Verified passing Nirqoba `1.0-stable` examples (11 compiler-tested programs):

#### Example: `class_method_call`

Source: `tests/integration/positive/class_method_call/` | Mode: `build_and_run`

```nirqoba
// A method is a function whose first parameter is the instance: `p.sum()` passes
// the address of `p`, so the method reads the caller's object rather than a copy.
class Point {
    int x;
    int y;

    int function sum() {
        return self.x + self.y;
    }

    int function scaled(int factor) {
        return self.sum() * factor;
    }
}

int function main() {
    var Point p = Point { x: 3, y: 4 };
    print(p.sum());
    print(p.scaled(2));
    return 0;
}
```

**Expected Output:**

```text
7
14
```

#### Example: `class_method_mutates`

Source: `tests/integration/positive/class_method_mutates/` | Mode: `build_and_run`

```nirqoba
// `self` is a mutable borrow of the caller's instance, so a method writes the
// object it was called on rather than a copy of it. The borrow is also what keeps
// the method from releasing storage its caller still owns.
class Counter {
    int value;

    void function bump() {
        self.value = self.value + 1;
    }

    void function add(int amount) {
        self.value = self.value + amount;
    }
}

int function main() {
    var Counter counter = Counter { value: 1 };
    counter.bump();
    counter.add(10);
    print(counter.value);
    return 0;
}
```

**Expected Output:**

```text
12
```

#### Example: `encapsulation_constructor`

Source: `tests/integration/positive/encapsulation_constructor/` | Mode: `build_and_run`

```nirqoba
import bank;

// `Account` keeps its fields and its `freeze` operation private, so the only
// way to build one is its constructor and the only way to move the balance is
// `deposit` and `withdraw`. The opener cannot touch `balance` at all, even
// though it holds the instance.
int function main() {
    // `Type.new(...)` is a static method: the name before the dot is the class,
    // and the call has no receiver.
    var account = bank.Account.new(10, 5);
    print(account.current());
    print(account.deposit(4));
    print(account.withdraw(25));
    print(account.withdraw(6));
    print(account.current());
    return 0;
}
```

**Expected Output:**

```text
10
14
-1
8
8
```

#### Example: `generic_class_constructor`

Source: `tests/integration/positive/generic_class_constructor/` | Mode: `build_and_run`

```nirqoba
// `Box<T>` is a generic class: it declares type parameters exactly like a
// struct, and each `Box<S>` is one concrete type the program lays out and
// monomorphizes its methods for. The field is private, so `new` is the only
// way to fill it, and `Box<T> { ... }` below is only legal because it is
// written in the module that declares `Box`.
class Box<T> {
    private T value;

    public static function new(T value) -> Box<T> {
        return Box<T> {
            value: value
        };
    }

    public function get() -> T {
        return self.value;
    }

    public function replace(T next) -> T {
        var T previous = self.value;
        self.value = next;
        return previous;
    }
}

int function main() {
    var numbers = Box<int>.new(7);
    print(numbers.get());
    print(numbers.replace(9));
    print(numbers.get());
    var labels = Box<string>.new("one");
    print(labels.get());
    print(labels.replace("two"));
    print(labels.get());
    return 0;
}
```

**Expected Output:**

```text
7
7
9
one
one
two
```

#### Example: `realloc_impl_method`

Source: `tests/integration/positive/realloc_impl_method/` | Mode: `build_and_run`

```nirqoba
// Exercises both Phase 0.951-beta capabilities together: mixed-width struct
// fields accessed through an impl method receiver (`self`) while dynamically
// reallocating an owned pointer field inside that method.
interface Growable {
    void function set(int index, int value);
    void function grow();
    int function sum();
}

struct MixedBuffer {
    bool active;
    owned ptr int items;
    int len;
    int cap;
}

impl Growable for MixedBuffer {
    void function set(int index, int value) {
        self.items[index] = value;
    }

    void function grow() {
        var int bigger = self.cap * 2;
        var ptr int block = memory.allocate<int>(sizeof(int) * bigger);
        var int i = 0;
        while (i < self.len) {
            block[i] = self.items[i];
            i = i + 1;
        }
        self.items = block;
        self.cap = bigger;
    }

    int function sum() {
        var int total = 0;
        var int i = 0;
        while (i < self.len) {
            total = total + self.items[i];
            i = i + 1;
        }
        return total;
    }
}

int function main() {
    var MixedBuffer buf = MixedBuffer {
        active: true,
        items: memory.allocate<int>(sizeof(int) * 2),
        len: 2,
        cap: 2
    };
    buf.set(0, 15);
    buf.set(1, 27);

    buf.grow();
    buf.set(2, 8);
    buf.len = 3;

    print(buf.active);
    print(buf.cap);
    print(buf.sum());
    return 0;
}
```

**Expected Output:**

```text
true
4
50
```

#### Example: `struct_layout_correctness`

Source: `tests/integration/positive/struct_layout_correctness/` | Mode: `build_and_run` | Flags: `-O0 -- a`

```nirqoba
// Every field must still read back its own value after the physical layout is
// chosen by the compiler: scalars of mixed width, a nested struct, a fixed
// array field and a tuple inside a struct. A wrong field offset would swap two
// values here instead of crashing, so the program prints all of them.
struct Inner {
    int high;
    bool low;
}

struct Outer {
    bool flag;
    Inner inner;
    char tag;
    int[3] counts;
    int total;
}

struct Pair {
    int left;
    int right;
}

Outer function bump(Outer o, int delta) {
    o.total = o.total + delta;
    o.counts[1] = o.counts[1] + delta;
    o.inner.high = o.inner.high * 2;
    return o;
}

int function main(string[] args) {
    var zero = 0;
    var o = Outer {
        flag: args.length > zero,
        inner: Inner { high: 5, low: true },
        tag: 'q',
        counts: [1, 2, 3],
        total: 10
    };
    var p = Pair { left: 4, right: 7 };
    var bumped = bump(o, 3);
    print(bumped.total);
    print(bumped.counts[1]);
    print(bumped.counts[0] + bumped.counts[2]);
    print(bumped.inner.high);
    print(bumped.flag);
    print(bumped.inner.low);
    print(bumped.tag);
    print(p.left * 10 + p.right);
    return 0;
}
```

#### Example: `struct_layout_gc_reference`

Source: `tests/integration/positive/struct_layout_gc_reference/` | Mode: `build_and_run` | Flags: `-O2 --`

```nirqoba
// A struct that holds managed references is laid out by the same physical
// order, so the GC reference offsets must follow the reordered fields. `tag`
// and `visited` are declared before `child`, which pushes the single reference
// to the end of the physical layout; a stale offset would either trace a scalar
// as a pointer or miss the reference and collect a node that is still
// reachable. A collection runs in the middle of the chain build.
struct Node {
    int tag;
    bool visited;
    managed<Node> child;
}

int function main() {
    gc.set_threshold(4096);
    gc.enable();
    var head = array.allocate<Node>(1);
    head[0].tag = 1;
    head[0].visited = true;
    var cursor = head;
    var built = 1;
    while (built < 32) {
        var next = array.allocate<Node>(1);
        next[0].tag = cursor[0].tag + 1;
        next[0].visited = false;
        cursor[0].child = next;
        cursor = next;
        built += 1;
    }
    gc.collect();
    var total = 0;
    var walk = head;
    var remaining = 32;
    while (remaining > 0) {
        total += walk[0].tag;
        walk = walk[0].child;
        remaining -= 1;
    }
    gc.disable();
    print(total);
    return 0;
}
```

#### Example: `struct_layout_no_interior_padding`

Source: `tests/integration/positive/struct_layout_no_interior_padding/` | Mode: `build` | Flags: `--emit=layout`

```nirqoba
// Widest-alignment-first ordering with descending power-of-two alignments leaves
// no interior gap: every field's offset is a multiple of its own alignment. What
// remains is trailing padding, which is what makes the stride a multiple of the
// struct's alignment. This test pins that claim, so an ordering change that starts
// inserting interior padding is caught here rather than in a profile.
struct Mix {
    bool small;
    char letter;
    int wide;
    bool trailing;
}

int function main(string[] args) {
    var m = Mix { small: args.length > 0, letter: 'm', wide: 7, trailing: false };
    print(m.wide);
    return 0;
}
```

#### Example: `struct_layout_report`

Source: `tests/integration/positive/struct_layout_report/` | Mode: `build` | Flags: `--emit=layout`

```nirqoba
// `--emit=layout` prints the layout the compiler chose, so the padding a
// struct costs and the bytes the physical order removed are inspectable. `Wide`
// interleaves short scalars between wide ones: declaration order costs 32 bytes
// with 11 bytes of padding, the physical order costs 24.
struct Wide {
    bool flag;
    int first;
    char tag;
    int second;
}

struct Nested {
    char marker;
    Wide wide;
}

int function main(string[] args) {
    var w = Wide { flag: args.length > 0, first: 1, tag: 'w', second: 2 };
    var n = Nested { marker: 'n', wide: w };
    print(n.wide.first + n.wide.second);
    return 0;
}
```

#### Example: `struct_locals`

Source: `tests/integration/positive/struct_locals/` | Mode: `build_and_run`

```nirqoba
// Regression: struct-typed annotations lost their field layout, so a struct
// local was an "unsized type" that could not be allocated or indexed, and a
// member read on a struct value crashed the compiler.


/*

  Expected output:  
  25
  8
  6
  33
  0
  true

*/
struct Point {
    int x;
    int y;
}

int function distance_squared(Point a, Point b) {
    let dx = a.x - b.x;
    let dy = a.y - b.y;
    return dx * dx + dy * dy;
}

// A parameter is assignable inside the body. Aggregate arguments are values, so
// the callee fills its own copy and returns the result; the caller's array is
// untouched (see docs/readiness.md).
int function fill(int[3] buffer, int seed) {
    buffer[0] = seed;
    buffer[1] = seed + 1;
    buffer[2] = seed + 2;
    return buffer[0] + buffer[1] + buffer[2];
}

int function main() {
    var Point origin = Point {0, 0};
    var Point corner = Point {x: 3, y: 4};
    print(distance_squared(origin, corner));

    var Point[2] points = [Point {1, 2}, Point {7, 8}];
    print(points[1].y);

    // Nested array dimensions read left to right: two rows of three.
    var int[2][3] grid = [[1, 2, 3], [4, 5, 6]];
    print(grid[1][2]);

    var int[3] buffer = [0, 0, 0];
    print(fill(buffer, 10));
    print(buffer[0] + buffer[1] + buffer[2]);

    print('m' >= 'a');
    return 0;
}
```

**Expected Output:**

```text
25
8
6
33
0
true
```

#### Example: `struct_owned_field_release`

Source: `tests/integration/positive/struct_owned_field_release/` | Mode: `build` | Flags: `--emit=llvm-raw`

```nirqoba
// A struct owns the managed fields it holds. `get_c_string` is a C function, so
// the buffer it returns was allocated by C: the field's release is the FFI
// deallocator, and the binding's destruction is one release of that field rather
// than a release of the aggregate, whose memory is the binding's own frame slot.
extern string_owned function get_c_string();

struct Holder {
    string_owned name;
}

int function main() {
    var holder = Holder { name: get_c_string() };
    print(holder.name);
    return 0;
}
```

<a id="s22-4"></a>
### 22.4 Generics, Interfaces, `impl`, Operator Traits & `Drop`

Verified passing Nirqoba `1.0-stable` examples (35 compiler-tested programs):

#### Example: `adt_cdmm_drop_walk`

Source: `tests/integration/positive/adt_cdmm_drop_walk/` | Mode: `build_and_run`

```nirqoba
enum Option<T> {
    Some(T),
    None
}

enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum List<T> {
    Cons(T, owned ptr List<T>),
    Nil
}

void function exercise_drops() {
    let Option<string_owned> some_txt = Option.Some("alpha" + "-one");
    let Option<string_owned> none_txt = Option.None;
    print(some_txt.is_some());
    print(none_txt.is_none());

    let Result<string_owned, int> ok_res = Result.Ok("beta" + "-two");
    let Result<string_owned, int> err_res = Result.Err(404);
    switch (ok_res) {
        case Result.Ok(msg): { print(msg); }
        case Result.Err(code): { print(code); }
    }
    switch (err_res) {
        case Result.Ok(msg): { print(msg); }
        case Result.Err(code): { print(code); }
    }

    // Reassigning an active Option drops the prior payload cleanly without double-free.
    var mutable_opt = Option<string_owned>.Some("first" + "-buf");
    mutable_opt = Option.None;
    print(mutable_opt.unwrap_or("fallback" + "-ok"));

    // Recursive ADT with owned pointer chain holding owned strings.
    var tail_node = memory.allocate<List<string_owned>>(sizeof(List<string_owned>));
    *tail_node = List<string_owned>.Cons("tail" + "-node", nullptr);
    let List<string_owned> head = List.Cons("head" + "-node", tail_node);
    switch (head) {
        case List.Cons(label, rest): {
            print(label);
        }
        case List.Nil: {
            print("nil");
        }
    }
}

int function main() {
    exercise_drops();
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
true
true
beta-two
404
fallback-ok
head-node
0
```

#### Example: `drop_arena_payload`

Source: `tests/integration/positive/drop_arena_payload/` | Mode: `build_and_run`

```nirqoba
// Storage a call-site arena owns is released in bulk, so the arena registers the
// payload's destructor when it allocates and runs it when the chunk is destroyed.
struct Node {
    int id;
}

impl Drop for Node {
    void function drop() {
        print(self.id);
    }
}

Node* function build(int id) {
    var node = memory.allocate<Node>(sizeof(Node));
    *node = Node { id: id };
    return node;
}

int function main() {
    var root = build(21);
    print((*root).id);
    return 0;
}
```

**Expected Output:**

```text
21
21
```

#### Example: `drop_attempt_failure`

Source: `tests/integration/positive/drop_attempt_failure/` | Mode: `build_and_run`

```nirqoba
// A failed `attempt` releases everything the block owned up to that point, and
// that release runs the destructor before the failure arm is entered.
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum Failure {
    Broken
}

struct Marker {
    int id;
}

impl Drop for Marker {
    void function drop() {
        print(self.id);
    }
}

Result<int, Failure> function step(int mode) {
    if (mode == 0) {
        return Result<int, Failure>.Ok(5);
    }
    return Result<int, Failure>.Err(Failure.Broken);
}

int function main() {
    attempt {
        let Marker live = Marker { id: 9 };
        let int value = attempt step(1);
        print(value);
    } fetch_error {
        error_type Broken: print(3);
    };
    return 0;
}
```

**Expected Output:**

```text
9
3
```

#### Example: `drop_basic_scope`

Source: `tests/integration/positive/drop_basic_scope/` | Mode: `build_and_run`

```nirqoba
// `impl Drop for T` gives a struct a destructor of its own. The CDMM drop walk
// runs it before the struct's fields are released, so the program's teardown is
// the last code that sees the value whole.
struct Tracker {
    int id;
}

impl Drop for Tracker {
    void function drop() {
        print("drop");
        print(self.id);
    }
}

int function main() {
    let Tracker first = Tracker { id: 1 };
    {
        let Tracker second = Tracker { id: 2 };
        print("inner");
    }
    print("after inner");
    return 0;
}
```

**Expected Output:**

```text
inner
drop
2
after inner
drop
1
```

#### Example: `drop_before_field_release`

Source: `tests/integration/positive/drop_before_field_release/` | Mode: `build_and_run`

```nirqoba
// The destructor runs before the fields the aggregate owns are released, so it is
// still allowed to read them. The owned pointer's block is freed afterwards.
struct Holder {
    owned ptr int data;
    int tag;
}

impl Drop for Holder {
    void function drop() {
        print(self.tag);
        print(*self.data);
    }
}

int function main() {
    var holder = Holder { data: memory.allocate<int>(4), tag: 8 };
    *holder.data = 3;
    print(0);
    return 0;
}
```

**Expected Output:**

```text
0
8
3
```

#### Example: `drop_declaration_order`

Source: `tests/integration/positive/drop_declaration_order/` | Mode: `build_and_run`

```nirqoba
// Locals of a type with a destructor are destroyed in reverse declaration order,
// the same order an aggregate's fields are released in.
struct Marker {
    int id;
}

impl Drop for Marker {
    void function drop() {
        print(self.id);
    }
}

int function main() {
    let Marker first = Marker { id: 1 };
    let Marker second = Marker { id: 2 };
    let Marker third = Marker { id: 3 };
    print(0);
    return 0;
}
```

**Expected Output:**

```text
0
3
2
1
```

#### Example: `drop_early_return`

Source: `tests/integration/positive/drop_early_return/` | Mode: `build_and_run`

```nirqoba
// An early return destroys the locals it leaves behind before the frame ends, so
// a destructor runs on the returning path exactly as it does at the closing brace.
struct Marker {
    int id;
}

impl Drop for Marker {
    void function drop() {
        print(self.id);
    }
}

int function stop(int mode) {
    let Marker live = Marker { id: 7 };
    if (mode == 1) {
        print(1);
        return 0;
    }
    print(2);
    return 1;
}

int function main() {
    print(stop(1));
    print(stop(0));
    return 0;
}
```

**Expected Output:**

```text
1
7
0
2
7
1
```

#### Example: `drop_in_place_owned_resources`

Source: `tests/integration/positive/drop_in_place_owned_resources/` | Mode: `build_and_run`

```nirqoba
import list;

// `drop.in_place<T>` on non-Drop owning types (`string_owned` and structs with
// nested `Drop` and owning fields), plus heap-allocated `ptr List<Leaf>`
// running `List<Leaf>::drop` automatically via `payload_drop_function`.
struct Leaf {
    int code;
}

impl Drop for Leaf {
    void function drop() {
        print("leaf");
        print(self.code);
    }
}

struct Envelope {
    Leaf inner;
    string_owned note;
}

int function main() {
    {
        var ptr string_owned slot =
            memory.allocate<string_owned>(sizeof(string_owned));
        slot[0] = "hello" + "-heap";
        print(file.text_live_count());
        drop.in_place<string_owned>(&slot[0]);
        print(file.text_live_count());
    }
    {
        var ptr Envelope box = memory.allocate<Envelope>(sizeof(Envelope));
        box[0] = Envelope { inner: Leaf { code: 7 }, note: "env" + "-text" };
        print(file.text_live_count());
        drop.in_place<Envelope>(&box[0]);
        print(file.text_live_count());
    }
    {
        var ptr list.List<Leaf> heap_list =
            memory.allocate<list.List<Leaf>>(sizeof(list.List<Leaf>));
        (*heap_list).items = memory.allocate<Leaf>(sizeof(Leaf));
        (*heap_list).len = 0;
        (*heap_list).cap = 1;
        list.list_push<Leaf>(heap_list, Leaf { code: 11 });
        list.list_push<Leaf>(heap_list, Leaf { code: 22 });
        print("heap");
    }
    print("end");
    return 0;
}
```

**Expected Output:**

```text
1
0
1
leaf
7
0
heap
leaf
11
leaf
22
end
```

#### Example: `drop_in_place_primitive`

Source: `tests/integration/positive/drop_in_place_primitive/` | Mode: `build_and_run`

```nirqoba
// `drop.in_place<T>(&value)` destroys the value in storage the caller owns. A type
// with a destructor runs it; a type that owns nothing makes the call a no-op.
struct Cell {
    int id;
}

impl Drop for Cell {
    void function drop() {
        print("cell");
        print(self.id);
    }
}

int function main() {
    var ptr Cell heap = memory.allocate<Cell>(sizeof(Cell));
    (*heap).id = 7;
    drop.in_place<Cell>(heap);
    var int number = 6;
    drop.in_place<int>(&number);
    print("after");
    return 0;
}
```

**Expected Output:**

```text
cell
7
after
```

#### Example: `drop_interface_heap`

Source: `tests/integration/positive/drop_interface_heap/` | Mode: `build_and_run`

```nirqoba
// An object allocated straight into an interface has no binding of its own, so
// the interface owns it. The table's drop entry calls the program's destructor
// and then releases the object's storage.
interface Sized {
    int function size();
}

struct Payload {
    int value;
}

impl Sized for Payload {
    int function size() {
        return 42;
    }
}

impl Drop for Payload {
    void function drop() {
        print(11);
    }
}

int function main() {
    {
        let Sized owned = memory.allocate<Payload>(sizeof(Payload));
        print(owned.size());
    }
    print(0);
    return 0;
}
```

**Expected Output:**

```text
42
11
0
```

#### Example: `drop_loop_iteration`

Source: `tests/integration/positive/drop_loop_iteration/` | Mode: `build_and_run`

```nirqoba
// A loop body is a scope of its own: each iteration's binding is destroyed at the
// end of that iteration, not when the loop finishes.
struct Marker {
    int id;
}

impl Drop for Marker {
    void function drop() {
        print(self.id);
    }
}

int function main() {
    for (var index = 0; index < 3; index = index + 1) {
        let Marker each = Marker { id: index };
        print(each.id);
    }
    print(9);
    return 0;
}
```

**Expected Output:**

```text
0
0
1
1
2
2
9
```

#### Example: `drop_parameter`

Source: `tests/integration/positive/drop_parameter/` | Mode: `build_and_run`

```nirqoba
// An owned parameter is the callee's value, so its destructor runs where the
// callee's frame ends.
struct Marker {
    int id;
}

impl Drop for Marker {
    void function drop() {
        print(self.id);
    }
}

void function consume(Marker value) {
    print(value.id);
}

int function main() {
    let Marker outer = Marker { id: 5 };
    consume(outer);
    print(0);
    return 0;
}
```

**Expected Output:**

```text
5
5
0
5
```

#### Example: `drop_return_transfer`

Source: `tests/integration/positive/drop_return_transfer/` | Mode: `build_and_run`

```nirqoba
// A returned value is handed to the caller, so the frame that produced it does
// not destroy it as well: that would release what the caller now owns.
struct Marker {
    int id;
}

impl Drop for Marker {
    void function drop() {
        print(self.id);
    }
}

Marker function make() {
    let made = Marker { id: 6 };
    return made;
}

int function main() {
    let value = make();
    print(0);
    return 0;
}
```

**Expected Output:**

```text
0
6
```

#### Example: `drop_shared_payload`

Source: `tests/integration/positive/drop_shared_payload/` | Mode: `build_and_run`

```nirqoba
// A shared payload's final release is its destruction. The destructor runs there,
// and a release that only decrements the count leaves it alone.
struct Tracker {
    int id;
}

impl Drop for Tracker {
    void function drop() {
        print(self.id);
    }
}

int function main() {
    var payload = memory.shared_allocate<Tracker>(sizeof(Tracker));
    *payload = Tracker { id: 4 };
    var copy = memory.shared_retain(payload);
    print(memory.shared_count(payload));
    memory.shared_release(copy);
    print(memory.shared_count(payload));
    memory.shared_release(payload);
    print(0);
    return 0;
}
```

**Expected Output:**

```text
2
1
4
0
```

#### Example: `generic_function_basic`

Source: `tests/integration/positive/generic_function_basic/` | Mode: `build_and_run`

```nirqoba
// A generic function is a template: one declaration, one concrete function per
// set of type arguments a call site names.
T function identity<T>(T value) {
    return value;
}

int function twice(int value) {
    return value * 2;
}

int function main() {
    print(identity<int>(21));
    print(identity<bool>(true));
    print(identity<string>("text"));
    print(twice(4));
    return 0;
}
```

**Expected Output:**

```text
21
true
text
8
```

#### Example: `generic_function_bound_dispatch`

Source: `tests/integration/positive/generic_function_bound_dispatch/` | Mode: `build_and_run`

```nirqoba
// A bound is a promise about the type argument: `T: Describable` is checked at
// the call site, before the body is monomorphized, and inside the instance the
// call to `label` resolves to the concrete type's `impl`.
interface Describable {
    string function label();
}

struct Celsius {
    int degrees;
}

impl Describable for Celsius {
    string function label() {
        return "celsius";
    }
}

struct Metres {
    int length;
}

impl Describable for Metres {
    string function label() {
        return "metres";
    }
}

string function describe<T>(T value) where T: Describable {
    return value.label();
}

int function main() {
    let Celsius warm = Celsius { degrees: 30 };
    let Metres long_room = Metres { length: 12 };
    print(describe<Celsius>(warm));
    print(describe<Metres>(long_room));
    return 0;
}
```

**Expected Output:**

```text
celsius
metres
```

#### Example: `generic_function_bound_pair`

Source: `tests/integration/positive/generic_function_bound_pair/` | Mode: `build_and_run`

```nirqoba
// One `where` clause may constrain several parameters, and each bound is checked
// against the type the call site wrote for that parameter.
interface Describable {
    string function label();
}

struct Celsius {
    int degrees;
}

impl Describable for Celsius {
    string function label() {
        return "celsius";
    }
}

struct Metres {
    int length;
}

impl Describable for Metres {
    string function label() {
        return "metres";
    }
}

string_owned function merge<T, U>(T first, U second)
    where T: Describable, U: Describable {
    return first.label() + "/" + second.label();
}

int function main() {
    let Celsius warm = Celsius { degrees: 20 };
    let Metres wide = Metres { length: 4 };
    print(merge<Celsius, Metres>(warm, wide));
    print(merge<Metres, Celsius>(wide, warm));
    return 0;
}
```

**Expected Output:**

```text
celsius/metres
metres/celsius
```

#### Example: `generic_function_cdmm_drop`

Source: `tests/integration/positive/generic_function_cdmm_drop/` | Mode: `build_and_run`

```nirqoba
// The instance is the template's body with `T` replaced, so every aggregate it
// builds is a concrete type and its drop walk frees that type's fields. The
// instance's pointer parameter is the same concrete `ptr Node` a hand-written
// function would take, so the release it performs is the checked deallocator.
struct Record {
    int id;
    string_owned label;
}

Record function make_record<T>(T seed) {
    let Record record = Record { id: 3, label: "gamma" + "-three" };
    print(seed);
    return record;
}

void function exercise<T>(T seed) {
    let Record record = Record { id: 1, label: "alpha" + "-one" };
    print(record.label);
    let string_owned local = "beta" + "-two";
    print(local);
    print(seed);
}

struct Node {
    int value;
}

void function consume<T>(ptr T node) {
    print(node.value);
    memory.deallocate(node);
}

int function main() {
    exercise<int>(9);
    // Every buffer the instance owned is gone: the aggregate's field and the
    // local text both ran their concrete drop walk on scope exit.
    print(file.text_live_count());

    let Record made = make_record<int>(4);
    print(made.label);

    var cell = memory.allocate<Node>(sizeof(Node));
    *cell = Node { value: 11 };
    consume<Node>(cell);

    var other = memory.allocate<Node>(sizeof(Node));
    *other = Node { value: 12 };
    consume<Node>(other);
    return 0;
}
```

**Expected Output:**

```text
alpha-one
beta-two
9
0
4
gamma-three
11
12
```

#### Example: `generic_function_generic_struct`

Source: `tests/integration/positive/generic_function_generic_struct/` | Mode: `build_and_run`

```nirqoba
// The type arguments travel through a generic `struct` as well: the instance's
// local annotation `Box<T>` becomes `Box<int>` and its layout is the concrete one.
struct Box<T> {
    T value;
}

Box<T> function wrap<T>(T value) {
    return Box<T> { value: value };
}

T function unwrap<T>(Box<T> box) {
    return box.value;
}

int function main() {
    let Box<int> number = wrap<int>(7);
    print(unwrap<int>(number));
    let Box<string> text = wrap<string>("wrapped");
    print(unwrap<string>(text));
    return 0;
}
```

**Expected Output:**

```text
7
wrapped
```

#### Example: `generic_function_managed_reference`

Source: `tests/integration/positive/generic_function_managed_reference/` | Mode: `build_and_run`

```nirqoba
// A managed reference is a concrete type in the instance: `array.allocate<T>`
// becomes `array.allocate<int>`, the value the instance returns is rooted by its
// caller's frame, and the collector traces it like any hand-written return.
managed<T> function allocate_cell<T>(T seed) {
    var cell = array.allocate<T>(1);
    cell[0] = seed;
    return cell;
}

int function main() {
    let number_cell = allocate_cell<int>(64);
    print(number_cell[0]);
    let text_cell = allocate_cell<string>("managed");
    print(text_cell[0]);
    gc.collect();
    print(number_cell[0]);
    print(text_cell[0]);
    return 0;
}
```

**Expected Output:**

```text
64
managed
64
managed
```

#### Example: `generic_function_multi_module`

Source: `tests/integration/positive/generic_function_multi_module/` | Mode: `build_and_run`

*File: `alpha.nrqba`*

```nirqoba
module alpha;

// The template belongs to this module. A caller in another module instantiates it,
// and the instance keeps this module's symbol even though it is emitted beside its
// caller.
public T function identity<T>(T value) {
    return value;
}

public T function larger<T>(T a, T b) {
    if (a > b) {
        return a;
    }
    return b;
}
```

*File: `main.nrqba`*

```nirqoba
import alpha;

int function main() {
    print(alpha.identity<int>(31));
    print(alpha.identity<string>("module"));
    print(alpha.larger<int>(4, 9));
    return 0;
}
```

**Expected Output:**

```text
31
module
9
```

#### Example: `generic_function_multi_parameter`

Source: `tests/integration/positive/generic_function_multi_parameter/` | Mode: `build_and_run`

```nirqoba
// Two type parameters, one instance per distinct pair. The `Pair<A, B>` the body
// builds is a two-argument generic struct, so both arguments have to be replaced
// for the aggregate to have a layout.
struct Pair<A, B> {
    A first;
    B second;
}

Pair<A, B> function pair<A, B>(A first, B second) {
    return Pair<A, B> { first: first, second: second };
}

void function show<A, B>(A first, B second) {
    print(first);
    print(second);
}

int function main() {
    let Pair<int, string> both = pair<int, string>(3, "three");
    print(both.first);
    print(both.second);
    show<int, double>(7, 1.5);
    return 0;
}
```

**Expected Output:**

```text
3
three
7
1.5
```

#### Example: `generic_function_nested_arguments`

Source: `tests/integration/positive/generic_function_nested_arguments/` | Mode: `build_and_run`

```nirqoba
// A type argument may itself be a generic struct, so `unwrap<Box<int>>` builds an
// instance whose `T` is the concrete `Box<int>` and whose body returns that layout.
struct Box<T> {
    T value;
}

T function unwrap<T>(Box<T> box) {
    return box.value;
}

Box<T> function rewrap<T>(Box<T> box) {
    return Box<T> { value: box.value };
}

int function main() {
    let Box<Box<int>> nested = Box<Box<int>> { value: Box<int> { value: 5 } };
    let Box<int> inner = unwrap<Box<int>>(nested);
    print(inner.value);
    let Box<int> again = rewrap<int>(inner);
    print(again.value);
    return 0;
}
```

**Expected Output:**

```text
5
5
```

#### Example: `generic_function_nested_call`

Source: `tests/integration/positive/generic_function_nested_call/` | Mode: `build_and_run`

```nirqoba
// The type argument of the inner call is the outer instance's parameter, so the
// copy the checker produces names the concrete type in the call's angle brackets
// as well as in its annotations.
T function identity<T>(T value) {
    return value;
}

T function twice<T>(T value) {
    return identity<T>(value);
}

int function width<T>() {
    return sizeof(T);
}

int function main() {
    print(twice<int>(21));
    print(twice<string>("nested"));
    // A parameter that appears only in the return type still needs the call site to
    // name it: `sizeof(T)` is what the instance measures.
    print(width<int32>());
    print(width<double>());
    return 0;
}
```

**Expected Output:**

```text
21
nested
4
8
```

#### Example: `generic_function_recursion`

Source: `tests/integration/positive/generic_function_recursion/` | Mode: `build_and_run`

```nirqoba
// A generic instance may call the template it came from: the instance's signature
// is registered before its body is checked, so the recursion resolves to the
// function already being built instead of instantiating forever.
int function factorial<T>(int n) {
    if (n <= 1) {
        return 1;
    }
    return n * factorial<T>(n - 1);
}

T function pick<T>(T a, T b) {
    if (a > b) {
        return a;
    }
    return b;
}

int function larger_int(int a, int b) {
    // A non-generic function may instantiate a generic one for a concrete type.
    return pick<int>(a, b);
}

int function main() {
    print(factorial<int>(5));
    print(larger_int(3, 9));
    print(pick<double>(1.5, 2.25));
    return 0;
}
```

**Expected Output:**

```text
120
9
2.25
```

#### Example: `generic_impl_drop`

Source: `tests/integration/positive/generic_impl_drop/` | Mode: `build_and_run`

```nirqoba
// `impl<T> Drop for Registry<T>` is a template. `Registry<int>` and
// `Registry<Cell>` each get their own destructor clone, and the clone's receiver
// is the concrete aggregate, so `self.items[index]` indexes the right layout.
struct Cell {
    int id;
}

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
        print("registry");
        print(self.len);
    }
}

int function main() {
    {
        var Registry<int> numbers = Registry<int> {
            items: memory.allocate<int>(sizeof(int) * 2),
            len: 2
        };
        print("numbers");
    }
    {
        var Registry<Cell> cells = Registry<Cell> {
            items: memory.allocate<Cell>(sizeof(Cell)),
            len: 0
        };
        print("cells");
    }
    return 0;
}
```

**Expected Output:**

```text
numbers
registry
2
cells
registry
0
```

#### Example: `generic_impl_method`

Source: `tests/integration/positive/generic_impl_method/` | Mode: `build_and_run`

```nirqoba
// A generic `impl` block contributes methods to every concrete target, and a call
// written after the instantiation resolves against the clone built for it.
interface Sized {
    int function size();
}

struct Cell {
    int id;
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

int function main() {
    let Box<Cell> cells = Box<Cell> { value: Cell { id: 1 }, count: 5 };
    print(cells.size());
    let Box<int> numbers = Box<int> { value: 3, count: 4 };
    print(numbers.size());
    return 0;
}
```

**Expected Output:**

```text
5
4
```

#### Example: `generic_interface_dispatch`

Source: `tests/integration/positive/generic_interface_dispatch/` | Mode: `build_and_run`

```nirqoba
import string;

// `interface Into<T>` is a template. Every `impl Into<...> for Feet` instantiates
// it for one concrete target type, and the instantiated return type is what the
// call site sees.
interface Into<T> {
    T function into();
}

struct Feet {
    int amount;
}

struct Grams {
    int amount;
}

struct Kilos {
    int amount;
}

impl Into<Grams> for Feet {
    Grams function into() {
        return Grams { amount: self.amount * 304 };
    }
}


impl Into<Grams> for Kilos {
    Grams function into() {
        return Grams { amount: self.amount * 1000 };
    }
}

int function main() {
    let Feet twelve = Feet { amount: 12 };
    let Grams grams = twelve.into();
    print(grams.amount);
    let Kilos heavy = Kilos { amount: 4 };
    let Grams converted = heavy.into();
    print(converted.amount);
    return 0;
}
```

**Expected Output:**

```text
3648
4000
```

#### Example: `generic_interface_multiple_impls`

Source: `tests/integration/positive/generic_interface_multiple_impls/` | Mode: `build_and_run`

```nirqoba
// `Into<T>` is a template, so each concrete target is a separate interface and
// one type can implement several of them. The interface object carries the
// vtable of the impl the binding was made from, so `into` dispatches to the
// monomorphized method for that argument rather than to whichever came last.
interface Into<T> {
    T function into();
}

struct Meters {
    int amount;
}

impl Into<int> for Meters {
    int function into() {
        return self.amount;
    }
}

impl Into<double> for Meters {
    double function into() {
        return (self.amount as double) / 1000.0;
    }
}

int function main() {
    let Meters m = Meters { amount: 2500 };
    let Into<int> whole = m;
    print(whole.into());
    let Meters n = Meters { amount: 3000 };
    let Into<double> part = n;
    print(part.into());
    return 0;
}
```

**Expected Output:**

```text
2500
3
```

#### Example: `interface_argument_coercion`

Source: `tests/integration/positive/interface_argument_coercion/` | Mode: `build_and_run`

```nirqoba
trait Named {
    string function name();
}

struct Dog {
    string title;
}

impl Named for Dog {
    string function name() {
        return self.title;
    }
}

string function greet(Named thing) {
    return thing.name();
}

int function main() {
    let Dog d = Dog { title: "fido" };
    print(greet(d));
    return 0;
}
```

**Expected Output:**

```text
fido
```

#### Example: `interface_dispatch_loop`

Source: `tests/integration/positive/interface_dispatch_loop/` | Mode: `build_and_run`

```nirqoba
// Repeated coercion dispatches through one table per type, so the loop is a
// multiply and an indirect call rather than a table built on every pass.
struct Counter {
    int base;
}

interface Scale {
    int function scaled();
}

impl Scale for Counter {
    int function scaled() {
        return self.base * 2;
    }
}

int function main() {
    let Counter counter = Counter { base: 3 };
    var total = 0;
    var i = 0;
    while (i < 20000) {
        let Scale scale = counter;
        total = total + scale.scaled();
        i = i + 1;
    }
    print(total);
    return 0;
}
```

**Expected Output:**

```text
120000
```

#### Example: `interface_drop_heap_lifetime`

Source: `tests/integration/positive/interface_drop_heap_lifetime/` | Mode: `build_and_run`

```nirqoba
// An object allocated straight into an interface has no binding of its own, so
// the interface owns it: the table's drop entry releases the object's storage
// when the interface leaves scope. A coercion of a named binding leaves ownership
// with that binding, which is why the same object is never released twice.
struct Payload {
    int value;
}

interface Sized {
    int function size();
}

impl Sized for Payload {
    int function size() {
        return 42;
    }
}

int function main() {
    let Payload named = Payload { value: 3 };
    let Sized borrowed = named;
    print(borrowed.size());

    {
        let Sized owned = memory.allocate<Payload>(sizeof(Payload));
        print(owned.size());
    }
    print(named.value);

    var again = memory.allocate<Payload>(sizeof(Payload));
    *again = Payload { value: 7 };
    print(again.value);
    return 0;
}
```

**Expected Output:**

```text
42
42
3
7
```

#### Example: `interface_dynamic_dispatch`

Source: `tests/integration/positive/interface_dynamic_dispatch/` | Mode: `build_and_run`

```nirqoba
// Two types implement one interface; a call through the interface reaches the
// method of whichever type the value was made from.
interface Shape {
    int function area();
    string function label();
}

struct Rect {
    int width;
    int height;
}

struct Square {
    int side;
}

impl Shape for Rect {
    int function area() {
        return self.width * self.height;
    }

    string function label() {
        return "rect";
    }
}

impl Shape for Square {
    int function area() {
        return self.side * self.side;
    }

    string function label() {
        return "square";
    }
}

void function describe(Shape shape) {
    print(shape.label());
    print(shape.area());
}

int function main() {
    let Rect r = Rect { width: 2, height: 3 };
    let Square q = Square { side: 4 };
    let Shape a = r;
    let Shape b = q;
    describe(a);
    describe(b);
    return 0;
}
```

**Expected Output:**

```text
rect
6
square
16
```

#### Example: `interface_local_dispatch`

Source: `tests/integration/positive/interface_local_dispatch/` | Mode: `build_and_run`

```nirqoba
interface Shape {
    int function area();
}

struct Square {
    int side;
}

impl Shape for Square {
    int function area() {
        return self.side * self.side;
    }
}

int function main() {
    let Square q = Square { side: 4 };
    let Shape s = q;
    print(s.area());
    return 0;
}
```

**Expected Output:**

```text
16
```

#### Example: `operator_traits`

Source: `tests/integration/positive/operator_traits/` | Mode: `build_and_run`

```nirqoba
// `+`, `-` and `==` on a struct are the standard traits: `a + b` is `a.add(b)`.
// The compiler rewrites the operator into the method call, so the operands follow
// the same ownership and borrow rules a written call would.

struct Meters {
    int value;
}

impl Add for Meters {
    Meters function add(Meters rhs) {
        return Meters { value: self.value + rhs.value };
    }
}

impl Sub for Meters {
    Meters function sub(Meters rhs) {
        return Meters { value: self.value - rhs.value };
    }
}

impl Eq for Meters {
    bool function eq(Meters rhs) {
        return self.value == rhs.value;
    }
}

int function main() {
    let Meters a = Meters { value: 7 };
    let Meters b = Meters { value: 3 };
    let Meters sum = a + b;
    print(sum.value);
    let Meters difference = sum - Meters { value: 2 };
    print(difference.value);
    let Meters same = Meters { value: 7 };
    print(a == same);
    print(a == Meters { value: 8 });
    return 0;
}
```

**Expected Output:**

```text
10
8
true
false
```

<a id="s22-5"></a>
### 22.5 Error Handling (`Result`, `Option`, `?`, `attempt`)

Verified passing Nirqoba `1.0-stable` examples (13 compiler-tested programs):

#### Example: `attempt_block_drop_walk`

Source: `tests/integration/positive/attempt_block_drop_walk/` | Mode: `build_and_run`

```nirqoba
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum FileError {
    Missing,
    Denied
}

Result<int, FileError> function step(int mode) {
    if (mode == 0) {
        return Result<int, FileError>.Ok(5);
    }
    return Result<int, FileError>.Err(FileError.Denied);
}

void function load(int mode) {
    attempt {
        let text = file.read_text_owned("tests/integration/positive/file_owned_annotation/data.txt");
        print(file.text_live_count());
        let int v = attempt step(mode);
        print(v);
    } fetch_error {
        error_type Denied: print(99);
        error_type Missing: print(98);
    };
    print(file.text_live_count());
}

int function main() {
    load(0);
    load(1);
    return 0;
}
```

**Expected Output:**

```text
1
5
0
1
99
0
```

#### Example: `attempt_block_nested_drop_walk`

Source: `tests/integration/positive/attempt_block_nested_drop_walk/` | Mode: `build_and_run`

```nirqoba
enum Result<T, E> { Ok(T), Err(E) }
enum E1 { Missing, Denied }

Result<int, E1> function step(int mode) {
    if (mode == 0) { return Result<int, E1>.Ok(5); }
    return Result<int, E1>.Err(E1.Denied);
}

void function run() {
    attempt {
        let outer = file.read_text_owned("tests/integration/positive/file_owned_annotation/data.txt");
        print(file.text_live_count());
        let int inner = attempt {
            let nested = file.read_text_owned("tests/integration/positive/file_owned_annotation/data.txt");
            print(file.text_live_count());
            resolve attempt step(1);
        } fetch_error {
            error_type Denied: fallback 7;
            error_type Missing: fallback 8;
        };
        print(file.text_live_count());
        print(inner);
        let int after = attempt step(0);
        print(after);
    } fetch_error {
        error_type Denied: print(80);
        error_type Missing: print(81);
    };
    print(file.text_live_count());
}

int function main() {
    run();
    return 0;
}
```

**Expected Output:**

```text
1
2
1
7
5
0
```

#### Example: `attempt_default_arm`

Source: `tests/integration/positive/attempt_default_arm/` | Mode: `build_and_run`

```nirqoba
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum FileError {
    FileDoesNotExist,
    AccessDenied
}

Result<int, FileError> function read_value(int mode) {
    if (mode == 0) {
        return Result<int, FileError>.Ok(12);
    }
    if (mode == 1) {
        return Result<int, FileError>.Err(FileError.AccessDenied);
    }
    return Result<int, FileError>.Err(FileError.FileDoesNotExist);
}

int function main() {
    // `error_type default` routes every remaining variant, so the block needs no
    // per-variant arm. An attempt is an expression, so it fits an assignment as well
    // as a declaration.
    var int recovered = 0;
    recovered = attempt read_value(1) fetch_error {
        error_type default: fallback 30;
    };
    let int ok_value = attempt read_value(0) fetch_error {
        error_type default: fallback 0;
    };
    print(recovered + ok_value);
    return 0;
}
```

**Expected Output:**

```text
42
```

#### Example: `attempt_fetch_error`

Source: `tests/integration/positive/attempt_fetch_error/` | Mode: `build_and_run`

```nirqoba
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum FileError {
    FileDoesNotExist,
    AccessDenied,
    SecurityRejected
}

Result<int, FileError> function read_value(int mode) {
    if (mode == 0) {
        return Result<int, FileError>.Ok(41);
    }
    if (mode == 1) {
        return Result<int, FileError>.Err(FileError.AccessDenied);
    }
    return Result<int, FileError>.Err(FileError.FileDoesNotExist);
}

// The assignment is complete on every path: the Ok edge carries the payload, and
// each handled error edge yields a replacement through `fallback`.
int function resolve(int mode) {
    let int value = attempt read_value(mode) fetch_error {
        error_type FileDoesNotExist: fallback 7;
        error_type AccessDenied OR SecurityRejected: fallback 9;
    };
    return value;
}

int function main() {
    print(resolve(0));
    print(resolve(1));
    print(resolve(2));
    return 0;
}
```

**Expected Output:**

```text
41
9
7
```

#### Example: `grouped_attempt_arm_resolve`

Source: `tests/integration/positive/grouped_attempt_arm_resolve/` | Mode: `build_and_run`

```nirqoba
enum Result<T, E> { Ok(T), Err(E) }
enum FileError { Missing, Denied }

Result<int, FileError> function step(int mode) {
    if (mode == 0) { return Result<int, FileError>.Ok(4); }
    return Result<int, FileError>.Err(FileError.Denied);
}

int function run(int mode) {
    let int v = attempt {
        resolve attempt step(mode);
    } fetch_error {
        error_type Denied: resolve 40;
        error_type Missing: fallback 41;
    };
    return v;
}

int function main() {
    print(run(0));
    print(run(1));
    return 0;
}
```

**Expected Output:**

```text
4
40
```

#### Example: `grouped_attempt_nested`

Source: `tests/integration/positive/grouped_attempt_nested/` | Mode: `build_and_run`

```nirqoba
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum AppError {
    Timeout,
    Fatal
}

Result<int, AppError> function fragile(int mode) {
    if (mode == 0) {
        return Result<int, AppError>.Ok(5);
    }
    if (mode == 1) {
        return Result<int, AppError>.Err(AppError.Timeout);
    }
    return Result<int, AppError>.Err(AppError.Fatal);
}

int function run(int mode) {
    var int extra = 0;
    let int outer = attempt {
        let int inner = attempt {
            resolve attempt fragile(mode);
        } fetch_error {
            error_type Timeout: fallback 7;
            error_type Fatal: return -2;
        };
        extra = 3;
        resolve inner + extra;
    } fetch_error {
    };
    return outer;
}

int function main() {
    print(run(0));
    print(run(1));
    print(run(2));
    return 0;
}
```

**Expected Output:**

```text
8
10
-2
```

#### Example: `grouped_attempt_resolve`

Source: `tests/integration/positive/grouped_attempt_resolve/` | Mode: `build_and_run`

```nirqoba
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum FileError {
    FileDoesNotExist,
    AccessDenied,
    ParseError
}

Result<int, FileError> function step(int mode) {
    if (mode == 0) {
        return Result<int, FileError>.Ok(10);
    }
    if (mode == 1) {
        return Result<int, FileError>.Err(FileError.AccessDenied);
    }
    return Result<int, FileError>.Err(FileError.FileDoesNotExist);
}

int function run(int mode) {
    let int total = attempt {
        let int a = attempt step(mode);
        let int b = attempt step(0);
        resolve a + b;
    } fetch_error {
        error_type AccessDenied: fallback 100;
        error_type FileDoesNotExist OR ParseError: return -1;
    };
    return total;
}

int function main() {
    print(run(0));
    print(run(1));
    print(run(2));
    return 0;
}
```

**Expected Output:**

```text
20
100
-1
```

#### Example: `grouped_attempt_statement`

Source: `tests/integration/positive/grouped_attempt_statement/` | Mode: `build_and_run`

```nirqoba
enum Result<T, E> {
    Ok(T),
    Err(E)
}

enum FileError {
    FileDoesNotExist,
    AccessDenied
}

Result<int, FileError> function step(int mode) {
    if (mode == 0) {
        return Result<int, FileError>.Ok(10);
    }
    return Result<int, FileError>.Err(FileError.AccessDenied);
}

void function work(int mode) {
    attempt {
        attempt step(mode);
        attempt step(0);
    } fetch_error {
        error_type FileDoesNotExist: print(1);
        error_type AccessDenied: print(2);
    };
    print(3);
}

int function main() {
    work(0);
    work(1);
    return 0;
}
```

**Expected Output:**

```text
3
2
3
```

#### Example: `result_construction_inspection`

Source: `tests/integration/positive/result_construction_inspection/` | Mode: `build_and_run`

```nirqoba
import result;
// A `result.Result<T, E>` is one of two outcomes in one stack slot: a value, or an error.
// The tag says which, the other half is always zero-filled, and the four
// operations read it without allocating anything.
//
//   ok:     result.ok(value)   is_ok()   unwrap()      -> the value
//   err:    result.err(error)  is_err()  unwrap_err()  -> the error
//
// `result.ok` and `result.err` take their T and E from the binding's type, so the
// destination is the only place the types are written.
result.Result<int, string> function divide(int a, int b) {
    if (b == 0) {
        return result.err("division by zero");
    }
    return result.ok(a / b);
}

int function main() {
    var good = divide(10, 2);
    print(good.is_ok());
    print(good.unwrap());

    var bad = divide(1, 0);
    print(bad.is_err());
    print(bad.unwrap_err());

    // The payload and the error are independent types; neither is constrained to
    // a message or an integer.
    result.Result<int, int> coded = result.err(404);
    print(coded.unwrap_err());
    return 0;
}
```

**Expected Output:**

```text
true
5
true
division by zero
404
```

#### Example: `result_method_chaining`

Source: `tests/integration/positive/result_method_chaining/` | Mode: `build_and_run`

```nirqoba
import result;
// A `Result` is a value, so the call that produced it can be inspected directly.
// Naming a value only to read it once is not required any more:
//
//   divide(10, 2).unwrap()      the payload of what the call just returned
//   divide(10, 0).is_err()      whether that call failed
//
// `?` works the same way on a binding: `outcome?` propagates the Result the
// program stored, so an early return needs no temporary call site.
result.Result<int, string> function divide(int a, int b) {
    if (b == 0) {
        return result.err("division by zero");
    }
    return result.ok(a / b);
}

result.Result<int, string> function doubled(int a, int b) {
    var outcome = divide(a, b);
    var quotient = outcome?;
    return result.ok(quotient * 2);
}

int function main() {
    print(divide(10, 2).unwrap());
    print(divide(10, 2).is_ok());
    print(divide(10, 0).is_err());
    print(divide(10, 0).unwrap_err());

    print(doubled(9, 3).unwrap());

    var failed = doubled(1, 0);
    print(failed.is_err());
    print(failed.unwrap_err());
    return 0;
}
```

**Expected Output:**

```text
5
true
true
division by zero
6
true
division by zero
```

#### Example: `result_payload_collection`

Source: `tests/integration/positive/result_payload_collection/` | Mode: `build_and_run`

```nirqoba
import list;
import result;
import string;

// A `Result` may carry an owning collection. The payload leaves the box on
// `unwrap`, so the list is released exactly once; a box that is never unwrapped
// releases its live half when the binding dies, delegating to the list's own
// `Drop` for the elements before the backing block goes back.
result.Result<list.List<string_owned>, int> function names(int count) {
    var list.List<string_owned> made = list.list_new<string_owned>(count);
    var int index = 0;
    while (index < count) {
        list.list_push<string_owned>(&made, string.from_int(index) + "-name");
        index = index + 1;
    }
    return result.ok(made);
}

int function main() {
    {
        var made = names(2);
        print(file.text_live_count());
    }
    // Leaving the block released both names and the backing block.
    print(file.text_live_count());

    var kept = names(3);
    var unwrapped = kept.unwrap();
    print(list.list_len<string_owned>(&unwrapped));
    print(string.at(&unwrapped, 2));

    var result.Result<string_owned, int> failed = result.err(7);
    print(failed.unwrap_err());
    return 0;
}
```

**Expected Output:**

```text
2
0
3
2-name
7
```

#### Example: `result_propagation_defer_stress`

Source: `tests/integration/positive/result_propagation_defer_stress/` | Mode: `build_and_run`

```nirqoba
import result;
// The invariant behind `?`: an early error return is a return. Everything the
// frame owns must be released, in the order a plain `return` would take.
//
// `middle` holds three things at the point where the error can arrive:
//
//   * an owned text buffer, released by a `defer`;
//   * two more `defer` calls, so the output shows the order they run in;
//   * an owned array, released by its own binding's destructor;
//   * and, once the propagated value comes back, a CDMM-routed `Box` payload.
//
// The three `defer` prints are the LIFO evidence: they were written 1 then 2 and
// leave as 2 then 1, on the success path and on the error path alike. The live
// counts are the leak evidence: both allocators are empty after each call, so the
// early return released the text and the array exactly as the ordinary return did.
struct Box {
    int total;
    owned ptr Box next;
}

result.Result<int, string> function leaf(int v) {
    if (v < 0) {
        return result.err("negative input");
    }
    return result.ok(v * 3);
}

result.Result<int, string> function middle(int v) {
    var text = file.read_text_owned("tests/integration/positive/file_owned_annotation/data.txt");
    defer file.free_text(text);
    defer print(1);
    defer print(2);

    var values = memory.owned_array<int>(3);
    values[0] = 5;

    // An error here leaves the function without reaching the code below it.
    var tripled = leaf(v)?;

    var node = memory.allocate<Box>(4);
    *node = Box { total: tripled + values[0], next: nullptr };
    return result.ok((*node).total);
}

int function main() {
    var ok = middle(2);
    print(ok.unwrap());
    print(file.text_live_count());
    print(memory.array_live_count());

    var bad = middle(-1);
    if (bad.is_err()) {
        print(bad.unwrap_err());
    }
    print(file.text_live_count());
    print(memory.array_live_count());
    return 0;
}
```

**Expected Output:**

```text
2
1
11
0
0
2
1
negative input
0
0
```

#### Example: `result_propagation_nested`

Source: `tests/integration/positive/result_propagation_nested/` | Mode: `build_and_run`

```nirqoba
import result;
// `value?` is the whole error-handling statement: the payload continues as a plain
// value, and an error leaves through the enclosing function's own return path.
//
// The chain is three calls deep. `outer` propagates from `middle`, which propagates
// from `leaf`. The failure from the bottom leaves each frame in turn - none of them
// mentions the error, and none of them can forget to check it, because the type
// forces the value to be propagated before it can be used.
result.Result<int, string> function leaf(int v) {
    if (v < 0) {
        return result.err("negative input");
    }
    return result.ok(v * 2);
}

result.Result<int, string> function middle(int v) {
    var doubled = leaf(v)?;
    return result.ok(doubled + 1);
}

result.Result<int, string> function outer(int v) {
    var adjusted = middle(v)?;
    return result.ok(adjusted * 10);
}

int function main() {
    var good = outer(3);
    print(good.unwrap());

    // The same chain, failing at the bottom: nothing above it ran, and the error
    // arrives intact.
    var bad = outer(-2);
    if (bad.is_err()) {
        print(bad.unwrap_err());
    }
    return 0;
}
```

**Expected Output:**

```text
70
negative input
```

<a id="s22-6"></a>
### 22.6 Standard Library: Collections, Strings, Files & Environment

Verified passing Nirqoba `1.0-stable` examples (35 compiler-tested programs):

#### Example: `collections_hashmap`

Source: `tests/integration/positive/collections_hashmap/` | Mode: `build_and_run`

```nirqoba
import hashmap;

// A `HashMap<K, V>` from the standard library. Lookups answer with `Option`, and
// `map_contains` reads that answer through `match`; the table is one owned block,
// released by the CDMM field walk with the map.
int function main() {
    var ptr hashmap.HashMap<string, int> ages =
        memory.allocate<hashmap.HashMap<string, int>>(
            sizeof(hashmap.HashMap<string, int>));
    (*ages).entries = memory.allocate<hashmap.MapEntry<string, int>>(
        sizeof(hashmap.MapEntry<string, int>) * 8);
    (*ages).capacity = 8;
    (*ages).count = 0;

    print(hashmap.map_put<string, int>(ages, "ada", hashmap.hash_text("ada"), 36));
    print(hashmap.map_put<string, int>(ages, "grace",
                                       hashmap.hash_text("grace"), 45));
    print(hashmap.map_get_or<string, int>(ages, "grace",
                                          hashmap.hash_text("grace"), -1));
    print(hashmap.map_contains<string, int>(ages, "alan",
                                           hashmap.hash_text("alan")));
    print(hashmap.map_contains<string, int>(ages, "ada",
                                           hashmap.hash_text("ada")));
    print(hashmap.map_remove<string, int>(ages, "ada",
                                          hashmap.hash_text("ada")));
    print(hashmap.map_len<string, int>(ages));
    print(hashmap.map_get_or<string, int>(ages, "ada",
                                          hashmap.hash_text("ada"), -1));
    return 0;
}
```

**Expected Output:**

```text
true
true
45
false
true
true
1
-1
```

#### Example: `collections_hashmap_owned_strings`

Source: `tests/integration/positive/collections_hashmap_owned_strings/` | Mode: `build_and_run`

```nirqoba
import hashmap;

// `HashMap<string_owned, string_owned>`: every live bucket owns both its key
// and value strings. Overwriting a key drops the previous value and the
// duplicate key argument, removing a key drops both stored strings, and leaving
// scope invokes `HashMap<K, V>::drop` over all occupied buckets so
// `file.text_live_count()` returns to zero.
int function main() {
    {
        var hashmap.HashMap<string_owned, string_owned> table =
            hashmap.map_new<string_owned, string_owned>(8);
        var string_owned k1 = "lang" + "-1";
        var int h1 = hashmap.hash_owned_text(&k1);
        hashmap.map_put<string_owned, string_owned>(&table, k1, h1, "nirq" + "oba");

        var string_owned k2 = "mode" + "-2";
        var int h2 = hashmap.hash_owned_text(&k2);
        hashmap.map_put<string_owned, string_owned>(&table, k2, h2, "cd" + "mm");

        print(hashmap.map_len<string_owned, string_owned>(&table));
        print(file.text_live_count());

        // Overwrite existing key: previous value and duplicate key are freed.
        var string_owned k1_dup = "lang" + "-1";
        var int h1_dup = hashmap.hash_owned_text(&k1_dup);
        hashmap.map_put<string_owned, string_owned>(&table, k1_dup, h1_dup, "v0" + ".953");
        print(file.text_live_count());

        var string_owned probe = "lang" + "-1";
        var int h_probe = hashmap.hash_owned_text(&probe);
        print(hashmap.map_contains<string_owned, string_owned>(&table, probe, h_probe));
        print(file.text_live_count());

        var string_owned rem = "mode" + "-2";
        var int h_rem = hashmap.hash_owned_text(&rem);
        print(hashmap.map_remove<string_owned, string_owned>(&table, rem, h_rem));
        print(hashmap.map_len<string_owned, string_owned>(&table));
        print(file.text_live_count());
    }
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
2
4
4
true
4
true
1
2
0
```

#### Example: `collections_list`

Source: `tests/integration/positive/collections_list/` | Mode: `build_and_run`

```nirqoba
import list;

// A `List<T>` from the standard library. The block belongs to the list, so the
// CDMM field walk releases it when the list is destroyed; a push into the full
// list says so instead of growing.
int function main() {
    var ptr list.List<int> numbers =
        memory.allocate<list.List<int>>(sizeof(list.List<int>));
    (*numbers).items = memory.allocate<int>(sizeof(int) * 3);
    (*numbers).len = 0;
    (*numbers).cap = 3;

    print(list.list_push<int>(numbers, 10));
    print(list.list_push<int>(numbers, 20));
    print(list.list_push<int>(numbers, 30));
    print(list.list_len<int>(numbers));
    print(list.list_get<int>(numbers, 2));

    list.list_set<int>(numbers, 0, 40);
    print(list.list_index_of<int>(numbers, 20).unwrap());
    print(list.list_get_checked<int>(numbers, 3).is_none());
    print(list.list_push<int>(numbers, 50));
    list.list_clear<int>(numbers);
    print(list.list_is_empty<int>(numbers));
    return 0;
}
```

**Expected Output:**

```text
true
true
true
3
30
1
true
true
true
```

#### Example: `collections_list_drop_elements`

Source: `tests/integration/positive/collections_list_drop_elements/` | Mode: `build_and_run`

```nirqoba
import list;

// A `List<T>` holding structs that implement `Drop`. Pushing past capacity grows
// the buffer without invoking element destructors; `list_set` tears down the
// replaced element; scope exit runs `List<T>::drop` over live slots before
// freeing the backing block.
struct DropCell {
    int id;
}

impl Drop for DropCell {
    void function drop() {
        print("drop");
        print(self.id);
    }
}

int function main() {
    {
        var list.List<DropCell> items = list.list_new<DropCell>(1);
        list.list_push<DropCell>(&items, DropCell { id: 10 });
        list.list_push<DropCell>(&items, DropCell { id: 20 });
        list.list_push<DropCell>(&items, DropCell { id: 30 });
        print("pushed");
        print(list.list_len<DropCell>(&items));
        print(list.list_capacity<DropCell>(&items));
        list.list_set<DropCell>(&items, 1, DropCell { id: 99 });
        print("replaced");
    }
    print("done");
    return 0;
}
```

**Expected Output:**

```text
pushed
3
4
drop
20
replaced
drop
10
drop
99
drop
30
done
```

#### Example: `collections_list_growth`

Source: `tests/integration/positive/collections_list_growth/` | Mode: `build_and_run`

```nirqoba
import list;

// A list grows: pushing past the capacity allocates a bigger block, carries the
// live elements over, and re-points the field. The store releases the block the
// list held, so the copy has to run first - which is what this checks by reading
// the values back after four growth steps.
int function main() {
    var ptr list.List<int> numbers =
        memory.allocate<list.List<int>>(sizeof(list.List<int>));
    (*numbers).items = memory.allocate<int>(sizeof(int));
    (*numbers).len = 0;
    (*numbers).cap = 1;

    var int index = 0;
    while (index < 5) {
        list.list_push<int>(numbers, index * 10);
        index = index + 1;
    }

    print(list.list_capacity<int>(numbers));
    print(list.list_len<int>(numbers));
    print(list.list_get<int>(numbers, 0));
    print(list.list_get<int>(numbers, 2));
    print(list.list_get<int>(numbers, 4));
    return 0;
}
```

**Expected Output:**

```text
8
5
0
20
40
```

#### Example: `collections_list_owned_strings`

Source: `tests/integration/positive/collections_list_owned_strings/` | Mode: `build_and_run`

```nirqoba
import list;

// `List<string_owned>`: pushing dynamically allocated strings grows the buffer
// without freeing live strings, `list_set` releases only the overwritten string,
// `list_clear` drops all live strings immediately, and scope exit drops the
// remaining entries so `file.text_live_count()` returns to zero.
int function main() {
    {
        var list.List<string_owned> words = list.list_new<string_owned>(1);
        list.list_push<string_owned>(&words, "alpha" + "-1");
        list.list_push<string_owned>(&words, "beta" + "-2");
        list.list_push<string_owned>(&words, "gamma" + "-3");
        print(list.list_len<string_owned>(&words));
        print(file.text_live_count());
        list.list_set<string_owned>(&words, 1, "delta" + "-4");
        print(file.text_live_count());
        list.list_clear<string_owned>(&words);
        print(list.list_len<string_owned>(&words));
        print(file.text_live_count());
        list.list_push<string_owned>(&words, "omega" + "-5");
        print(file.text_live_count());
    }
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
3
3
3
0
0
1
0
```

#### Example: `collections_nested_list_drop`

Source: `tests/integration/positive/collections_nested_list_drop/` | Mode: `build_and_run`

```nirqoba
import list;

// Nested `List<List<int>>`: pushing inner lists past capacity grows the outer
// buffer without tearing down moved inner lists. Leaving scope executes the
// cascading drop walk: outer `Drop` calls `drop.in_place<List<int>>` on each
// inner list (releasing each inner backing block once), then the outer CDMM
// field walk releases the outer backing block once.
int function cell_at(borrow ptr list.List<list.List<int>> m, int r, int c) {
    return (*m).items[r].items[c];
}

int function main() {
    {
        var list.List<list.List<int>> matrix = list.list_new<list.List<int>>(1);

        var list.List<int> row0 = list.list_new<int>(1);
        list.list_push<int>(&row0, 10);
        list.list_push<int>(&row0, 20);
        list.list_push<list.List<int>>(&matrix, row0);

        var list.List<int> row1 = list.list_new<int>(1);
        list.list_push<int>(&row1, 30);
        list.list_push<int>(&row1, 40);
        list.list_push<int>(&row1, 50);
        list.list_push<list.List<int>>(&matrix, row1);

        var list.List<int> row2 = list.list_new<int>(1);
        list.list_push<int>(&row2, 60);
        list.list_push<list.List<int>>(&matrix, row2);

        print(list.list_len<list.List<int>>(&matrix));
        print(list.list_capacity<list.List<int>>(&matrix));
        print(cell_at(&matrix, 0, 0) + cell_at(&matrix, 0, 1));
        print(cell_at(&matrix, 1, 0) + cell_at(&matrix, 1, 2));
        print(cell_at(&matrix, 2, 0));
    }
    print("clean");
    return 0;
}
```

**Expected Output:**

```text
3
4
30
80
60
clean
```

#### Example: `collections_nested_list_owned_strings`

Source: `tests/integration/positive/collections_nested_list_owned_strings/` | Mode: `build_and_run`

```nirqoba
import list;

// Three-level ownership cascade: `List<List<string_owned>>` growing at both
// levels. Exiting the scope drops every inner list, which in turn drops every
// owned string before freeing each inner buffer and finally the outer buffer.
int function main() {
    {
        var list.List<list.List<string_owned>> groups =
            list.list_new<list.List<string_owned>>(1);

        var list.List<string_owned> g0 = list.list_new<string_owned>(1);
        list.list_push<string_owned>(&g0, "one" + "-a");
        list.list_push<string_owned>(&g0, "two" + "-b");
        list.list_push<list.List<string_owned>>(&groups, g0);

        var list.List<string_owned> g1 = list.list_new<string_owned>(1);
        list.list_push<string_owned>(&g1, "three" + "-c");
        list.list_push<string_owned>(&g1, "four" + "-d");
        list.list_push<string_owned>(&g1, "five" + "-e");
        list.list_push<list.List<string_owned>>(&groups, g1);

        print(list.list_len<list.List<string_owned>>(&groups));
        print(file.text_live_count());
    }
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
2
5
0
```

#### Example: `collections_set`

Source: `tests/integration/positive/collections_set/` | Mode: `build_and_run`

```nirqoba
import set;
import hashmap;

// A `Set<T>` from the standard library. An entry carries the element itself, and
// the table is released by the CDMM field walk with the set.
int function main() {
    var ptr set.Set<int> seen =
        memory.allocate<set.Set<int>>(sizeof(set.Set<int>));
    (*seen).entries = memory.allocate<set.SetEntry<int>>(
        sizeof(set.SetEntry<int>) * 8);
    (*seen).capacity = 8;
    (*seen).count = 0;

    print(set.set_add<int>(seen, 7, hashmap.hash_int(7)));
    print(set.set_add<int>(seen, 7, hashmap.hash_int(7)));
    print(set.set_add<int>(seen, 11, hashmap.hash_int(11)));
    print(set.set_len<int>(seen));
    print(set.set_contains<int>(seen, 7, hashmap.hash_int(7)));
    print(set.set_contains<int>(seen, 9, hashmap.hash_int(9)));
    print(set.set_remove<int>(seen, 7, hashmap.hash_int(7)));
    print(set.set_len<int>(seen));
    return 0;
}
```

**Expected Output:**

```text
true
false
true
2
true
false
true
1
```

#### Example: `collections_set_owned_strings`

Source: `tests/integration/positive/collections_set_owned_strings/` | Mode: `build_and_run`

```nirqoba
import set;
import hashmap;

// `Set<string_owned>`: adding owns the element in the occupied bucket, a
// duplicate add drops the unstored argument, `set_remove` tears down the
// removed slot in place, and leaving scope runs `Set<T>::drop` over all
// remaining occupied slots.
int function main() {
    {
        var set.Set<string_owned> seen = set.set_new<string_owned>(8);

        var string_owned first = "red" + "-1";
        var int h1 = hashmap.hash_owned_text(&first);
        print(set.set_add<string_owned>(&seen, first, h1));

        var string_owned second = "blue" + "-2";
        var int h2 = hashmap.hash_owned_text(&second);
        print(set.set_add<string_owned>(&seen, second, h2));

        var string_owned dup = "red" + "-1";
        var int h_dup = hashmap.hash_owned_text(&dup);
        print(set.set_add<string_owned>(&seen, dup, h_dup));

        print(set.set_len<string_owned>(&seen));
        print(file.text_live_count());

        var string_owned check = "blue" + "-2";
        var int h_check = hashmap.hash_owned_text(&check);
        print(set.set_contains<string_owned>(&seen, check, h_check));
        print(file.text_live_count());

        var string_owned rem = "red" + "-1";
        var int h_rem = hashmap.hash_owned_text(&rem);
        print(set.set_remove<string_owned>(&seen, rem, h_rem));
        print(set.set_len<string_owned>(&seen));
        print(file.text_live_count());
    }
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
true
true
false
2
2
true
2
true
1
1
0
```

#### Example: `collections_text_map`

Source: `tests/integration/positive/collections_text_map/` | Mode: `build_and_run`

```nirqoba
import hashmap;
import text_map;

// The text-keyed facade fixes the key type to `string`, so the caller never
// writes a hash by hand; the table it wraps is the same open-addressed
// `HashMap`.
int function main() {
    var ptr hashmap.HashMap<string, int> ages =
        memory.allocate<hashmap.HashMap<string, int>>(
            sizeof(hashmap.HashMap<string, int>));
    (*ages).entries = memory.allocate<hashmap.MapEntry<string, int>>(
        sizeof(hashmap.MapEntry<string, int>) * 8);
    (*ages).capacity = 8;
    (*ages).count = 0;

    print(text_map.text_map_put<int>(ages, "ada", 36));
    print(text_map.text_map_put<int>(ages, "grace", 45));
    print(text_map.text_map_get_or<int>(ages, "ada", -1));
    print(text_map.text_map_contains<int>(ages, "grace"));
    print(text_map.text_map_contains<int>(ages, "alan"));
    print(text_map.text_map_len<int>(ages));
    return 0;
}
```

**Expected Output:**

```text
true
true
36
true
false
2
```

#### Example: `env_args_accessor`

Source: `tests/integration/positive/env_args_accessor/` | Mode: `build_and_run` | Flags: `-- alpha beta`

```nirqoba
// `env.args()` is the process arguments as a view over the table the runtime
// built at startup. Because the storage belongs to the process, nothing is copied
// and nothing is released, which is what makes the arguments readable from any
// function rather than only from `main` - and readable twice, since a view never
// moves.
int function total_letters(array_view<string> words) {
    var total = 0;
    for (var i = 0; i < words.length; i += 1) {
        total += words[i].length;
    }
    return total;
}

int function main() {
    var args = env.args();
    print(args.length);
    print(args[0]);
    print(total_letters(args));
    var again = env.args();
    print(again.length);
    print(again[1] == "beta");
    return 0;
}
```

**Expected Output:**

```text
2
alpha
9
2
true
```

#### Example: `env_get`

Source: `tests/integration/positive/env_get/` | Mode: `build_and_run`

```nirqoba
// `env.get` borrows the value the process environment holds, so the answer needs
// no release and an unset variable reads as the empty string rather than null.
int function main() {
    var path = env.get("PATH");
    print(path.length > 0);
    var missing = env.get("NRQ_SURELY_UNSET_16B");
    print(missing.length);
    print(missing == "");
    return 0;
}
```

**Expected Output:**

```text
true
0
true
```

#### Example: `env_std_args`

Source: `tests/integration/positive/env_std_args/` | Mode: `build_and_run` | Flags: `-- alpha beta 42`

```nirqoba
import env;
import list;
import string;

int function main() {
    var list.List<string_owned> argv = env.args();
    print(argv.len);
    var int index = 0;
    while (index < argv.len) {
        print(string.at(&argv, index));
        index = index + 1;
    }
    return 0;
}
```

**Expected Output:**

```text
3
alpha
beta
42
```

#### Example: `env_std_args_direct`

Source: `tests/integration/positive/env_std_args_direct/` | Mode: `build_and_run` | Flags: `hello world --flag`

```nirqoba
import env;
import list;
import string;

int function main() {
    var list.List<string_owned> argv = env.args();
    print(argv.len);
    var int index = 0;
    while (index < argv.len) {
        print(string.at(&argv, index));
        index = index + 1;
    }
    return 0;
}
```

**Expected Output:**

```text
3
hello
world
--flag
```

#### Example: `env_std_var`

Source: `tests/integration/positive/env_std_var/` | Mode: `build_and_run`

```nirqoba
import env;
import result;

int function main() {
    var present = env.var("NRQ_TEST_ENV_VAR");
    if (!present.is_ok()) {
        print("FAIL_PRESENT");
        return 1;
    }
    var string_owned value = present.unwrap();
    if (value != "nirqoba_0989") {
        print("FAIL_VALUE");
        return 1;
    }
    print(value);

    var missing = env.var("NRQ_TEST_ENV_UNSET_0989");
    if (!missing.is_err()) {
        print("FAIL_MISSING");
        return 1;
    }
    var int code = missing.unwrap_err();
    print(code);
    return 0;
}
```

**Expected Output:**

```text
nirqoba_0989
203
```

#### Example: `file_handle_drop`

Source: `tests/integration/positive/file_handle_drop/` | Mode: `build_and_run`

```nirqoba
import file;
import result;

// `File` owns its handle: `drop` feeds it to `file.close` on scope exit, so a
// loop that opens a file and leaves the scope closes every handle. Opening
// more than the process can hold would fail with `Err` rather than leak, which
// is what a missing `Drop` would eventually do.
int function main() {
    var int index = 0;
    var int failures = 0;
    while (index < 64) {
        {
            var opened = file.open("build/tmp-969/handle.txt", true);
            if (!file.exists("build/tmp-969/handle.txt")) {
                failures = failures + 1;
            }
        }
        index = index + 1;
    }
    print(failures);
    print(file.exists("build/tmp-969/handle.txt"));

    // Every scope above closed its handle, so the file can be removed: a handle
    // still open would keep it locked.
    var removed = file.remove("build/tmp-969/handle.txt");
    print(removed.is_err());
    return 0;
}
```

**Expected Output:**

```text
0
true
false
```

#### Example: `file_operations`

Source: `tests/integration/positive/file_operations/` | Mode: `build_and_run`

```nirqoba
import file;
import result;
import string;
import list;

// Every fallible call answers a `Result`: a failure is an `Err` carrying the
// Win32 error code, never a panic. The fixture walks a scratch directory:
// create it, write a file, measure it, rename it, list it, and remove it all.
int function main() {
    // A missing path is an error, not a crash.
    var missing = file.remove("build/tmp-969/absent.txt");
    print(missing.is_err());
    if (missing.is_err()) {
        print(missing.unwrap_err());
    }

    var created = file.mkdir("build/tmp-969/scratch");
    print(created.is_err());

    var written = file.write_text("build/tmp-969/scratch/data.txt", "seven!!");
    print(written);
    var measured = file.metadata("build/tmp-969/scratch/data.txt");
    print(measured.is_err());
    var info = measured.unwrap();
    print(file.size_of(&info));
    print(file.modified_time_of(&info) > 0);

    var listed = file.list_dir_count("build/tmp-969/scratch");
    print(listed.unwrap());
    print(file.list_dir_entry("build/tmp-969/scratch", 9).unwrap_err());

    // The whole listing arrives as one owning collection, so the names travel
    // as a `List` payload inside the `Result` and leave it on unwrap.
    var names = file.list_dir("build/tmp-969/scratch").unwrap();
    print(list.list_len<string_owned>(&names));
    print(string.at(&names, 0));

    var renamed = file.rename("build/tmp-969/scratch/data.txt",
                              "build/tmp-969/scratch/renamed.txt");
    print(renamed.is_err());
    var renamed_names = file.list_dir("build/tmp-969/scratch").unwrap();
    print(string.at(&renamed_names, 0));

    var removed = file.remove("build/tmp-969/scratch/renamed.txt");
    print(removed.is_err());
    print(file.list_dir_count("build/tmp-969/scratch").unwrap());

    var removed_dir = file.remove("build/tmp-969/scratch");
    print(removed_dir.is_err());
    return 0;
}
```

**Expected Output:**

```text
true
2
false
0
false
7
true
1
-1
1
data.txt
false
renamed.txt
false
0
false
```

#### Example: `file_owned_annotation`

Source: `tests/integration/positive/file_owned_annotation/` | Mode: `build_and_run`

```nirqoba
// `string_owned` is now a type a program can write. The annotation is what makes
// an owned buffer expressible as a field, parameter or return type later, and it
// is what forces the value to be an owned one rather than any string.
int function main() {
    let string_owned text = file.read_text_owned("tests/integration/positive/file_owned_annotation/data.txt");
    print(text.length);
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
6
1
```

#### Example: `file_owned_parameter`

Source: `tests/integration/positive/file_owned_parameter/` | Mode: `build_and_run`

```nirqoba
// The callee owns the buffer it is given, so the caller must not free it and the
// callee must free it exactly once at its own scope exit.
int function consume(string_owned text) {
    print(text.length);
    return 0;
}

int function main() {
    let owned = file.read_text_owned("tests/integration/positive/file_owned_parameter/data.txt");
    consume(owned);
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
6
0
```

#### Example: `file_read_owned_alias`

Source: `tests/integration/positive/file_read_owned_alias/` | Mode: `build_and_run`

```nirqoba
int function main() {
    // Borrowed text keeps its old contract: the buffer is owned by the runtime,
    // so a second binding is a free alias of the same pointer, not a move.
    let borrowed = file.read_text("tests/integration/positive/file_read_owned_alias/data.txt");
    let alias = borrowed;
    // Owned text is tracked separately; the two never share a release path.
    let owned = file.read_text_owned("tests/integration/positive/file_read_owned_alias/data.txt");
    print(alias.length);
    print(owned.length);
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
6
6
1
```

#### Example: `file_read_owned_loop`

Source: `tests/integration/positive/file_read_owned_loop/` | Mode: `build_and_run`

```nirqoba
int function main() {
    var index = 0;
    var total = 0;
    // Every iteration owns the text it reads and releases it at the end of the
    // loop body. If the destructor never ran, the live count below would be 3000.
    while (index < 3000) {
        let text = file.read_text_owned("tests/integration/positive/file_read_owned_loop/data.txt");
        total = total + text.length;
        index = index + 1;
    }
    print(total);
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
18000
0
```

#### Example: `file_read_repeated`

Source: `tests/integration/positive/file_read_repeated/` | Mode: `build_and_run`

```nirqoba
int function main() {
    let first = file.read_text("tests/integration/positive/file_read_repeated/data.txt");
    let second = file.read_text("tests/integration/positive/file_read_repeated/data.txt");
    print(first);
    print(second);
    print(first.length);
    return 0;
}
```

**Expected Output:**

```text
phase7-runtime-read
phase7-runtime-read
19
```

#### Example: `file_read_text_lifetime`

Source: `tests/integration/positive/file_read_text_lifetime/` | Mode: `build_and_run`

```nirqoba
struct TextHolder {
    string text;
}

string function load_text(string path) {
    return file.read_text(path);
}

int function main() {
    let original = file.read_text("tests/integration/positive/file_read_text_lifetime/data.txt");
    let copy = original;
    let holder = TextHolder { text: copy };
    let shared = holder.text;
    print(original);
    print(copy);
    print(holder.text);
    print(shared);
    print(original.length);
    print(load_text("tests/integration/positive/file_read_text_lifetime/data.txt"));
    return 0;
}
```

**Expected Output:**

```text
phase7-lifetime
phase7-lifetime
phase7-lifetime
phase7-lifetime
15
phase7-lifetime
```

#### Example: `file_resource`

Source: `tests/integration/positive/file_resource/` | Mode: `build_and_run`

```nirqoba
int function main() {
    let resource = file.open("NUL", true);
    let owner = resource;
    defer file.close(owner);
    print(file.write(owner, "nirqoba"));
    return 0;
}
```

**Expected Output:**

```text
0
```

#### Example: `file_resource_read`

Source: `tests/integration/positive/file_resource_read/` | Mode: `build_and_run`

```nirqoba
int function main() {
    let resource = file.open("tests/integration/positive/file_resource_read/expect.json", false);
    defer file.close(resource);
    let bytes = memory.allocate<byte>(1);
    defer memory.deallocate(bytes);
    print(file.read(resource, bytes, 1));
    print(bytes[0] as int);
    return 0;
}
```

**Expected Output:**

```text
1
123
```

#### Example: `string_builder_append`

Source: `tests/integration/positive/string_builder_append/` | Mode: `build_and_run`

```nirqoba
// A builder appends in amortized constant time and copies once at the end, so
// assembling a string from many pieces stays linear in the number of pieces
// instead of re-copying the whole prefix on every `+`.
int function main() {
    var builder = string_builder.new();
    var i = 0;
    while (i < 5) {
        string_builder.append(builder, string.from_int(i));
        string_builder.append(builder, "-");
        i = i + 1;
    }
    var text = string_builder.build(builder);
    print(text);
    print(text.length);
    return 0;
}
```

**Expected Output:**

```text
0-1-2-3-4-
10
```

#### Example: `string_case_affixes_replace`

Source: `tests/integration/positive/string_case_affixes_replace/` | Mode: `build_and_run`

```nirqoba
import string;

// The case folds are ASCII: bytes outside `A`..`Z` / `a`..`z` pass through
// unchanged. The affix tests are exact, and the empty affix matches every
// string. An empty needle replaces nothing: it occurs between every two bytes,
// so replacing each occurrence has no finite answer.
int function main() {
    var text = "Hello, Nirqoba!";
    print(string.to_lower(text));
    print(string.to_upper(text));
    print(string.starts_with(text, "Hello"));
    print(string.starts_with(text, "hello"));
    print(string.ends_with(text, "qoba!"));
    print(string.ends_with(text, ""));
    print(string.replace(text, "l", "L"));
    print(string.replace(text, "", "-"));
    print(string.replace(text, "missing", "x"));
    print(string.starts_with("", ""));
    print(string.ends_with("", ""));
    return 0;
}
```

**Expected Output:**

```text
hello, nirqoba!
HELLO, NIRQOBA!
true
false
true
true
HeLLo, Nirqoba!
Hello, Nirqoba!
Hello, Nirqoba!
true
true
```

#### Example: `string_code_point_iteration`

Source: `tests/integration/positive/string_code_point_iteration/` | Mode: `build_and_run`

```nirqoba
import string;
import list;

// `a` is one byte, `é` two, `€` three and `😀` four, so the text is ten bytes
// and four code points. A byte that does not begin a well-formed sequence is
// one U+FFFD, so a truncated sequence still belongs to exactly one answer.
int function main() {
    var text = "aé€😀";
    print(text.length);
    var list.List<int> points = string.code_points(text);
    print(list.list_len<int>(&points));
    var int index = 0;
    while (index < list.list_len<int>(&points)) {
        print(list.list_get<int>(&points, index));
        index = index + 1;
    }

    // A lone continuation byte is one replacement character.
    var broken = string.slice("é", 0, 1);
    print(broken.length);
    var list.List<int> replacements = string.code_points_owned(string.slice("�", 0, 1));
    print(list.list_len<int>(&replacements));
    print(list.list_get<int>(&replacements, 0));
    return 0;
}
```

**Expected Output:**

```text
10
4
97
233
8364
128512
1
1
65533
```

#### Example: `string_concat_lifetime`

Source: `tests/integration/positive/string_concat_lifetime/` | Mode: `build_and_run`

```nirqoba
// `+` on text builds a new owned buffer. Three lifetimes are at stake, and the
// live count after each one is what proves them:
//
//   * `a + b` bound to a name lives until its scope ends;
//   * `a + b + c` produces an intermediate that no name holds, so the outer
//     concatenation releases it once the bytes are copied;
//   * a concatenation passed straight to `print` is released after the write.
//
// The loop is the regression: before the intermediate was released, every
// iteration leaked one buffer and the count grew with the trip count.
int function main() {
    var first = "abc";
    var second = "def";
    var joined = first + second;
    print(joined);
    print(joined.length);
    var chained = first + " " + second + "!";
    print(chained);
    print(chained.length);
    print(first + "|" + second);
    print(file.text_live_count());
    var trip = 0;
    while (trip < 3) {
        var scratch = first + second;
        print(scratch.length);
        trip += 1;
    }
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
abcdef
6
abc def!
8
abc|def
2
6
6
6
2
```

#### Example: `string_equality`

Source: `tests/integration/positive/string_equality/` | Mode: `build_and_run`

```nirqoba
// `==` and `!=` on text compare bytes, not addresses. Two literals that happen to
// be the same buffer would pass an address comparison by accident, so the decisive
// case here is a concatenation compared with a literal: `"ab" + "c"` is a fresh
// buffer on the heap and still equals "abc".
//
// The owned kind compares against the borrowed one: both name byte sequences, and
// ownership is a lifetime question rather than a value question.
int function main() {
    var left = "abc";
    var right = "abc";
    print(left == right);
    print(left != right);
    var joined = "ab" + "c";
    print(joined == left);
    print(joined != right);
    print(left == "abd");
    var string_owned owned = string.from_int(7);
    print(owned == "7");
    print(owned != left);
    return 0;
}
```

**Expected Output:**

```text
true
false
true
false
false
true
true
```

#### Example: `string_length_and_index`

Source: `tests/integration/positive/string_length_and_index/` | Mode: `build_and_run`

```nirqoba
// A string is a byte buffer with a length word's worth of meaning, not an
// aggregate: `.length` asks the runtime how many bytes precede the terminator and
// `s[i]` reads one byte and widens it to the language's `char`.
//
// The owned kind reads the same way, because ownership is about who releases the
// buffer and never about how it is indexed.
int function main() {
    var text = "hello";
    print(text.length);
    print(text[0]);
    print(text[4]);
    print(text[1] == 'e');
    print(text[text.length - 1]);
    var string_owned owned = string.from_int(1234);
    print(owned.length);
    print(owned[0]);
    print(owned[owned.length - 1]);
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
5
h
o
true
o
4
1
4
1
```

#### Example: `string_scalar_conversion`

Source: `tests/integration/positive/string_scalar_conversion/` | Mode: `build_and_run`

```nirqoba
// Formatting and parsing between the scalar types and text. The constructors
// return owned buffers, so the live count after the block of them is zero once
// each binding's scope has ended; the parsers are total and answer 0 for text that
// holds no number, which is the only answer that cannot strand a caller.
int function main() {
    print(string.from_int(-42));
    print(string.from_float(2.5));
    print(string.to_int("1234"));
    print(string.to_int("   -7"));
    print(string.to_int("no digits"));
    print(string.to_float("1.5"));
    print(string.to_float("junk"));
    print(string.slice("abcdef", 1, 4));
    print(string.slice("abcdef", 4, 99));
    print(string.slice("abc", 2, 1));
    print(string.to_int(string.from_int(99)));
    return 0;
}
```

**Expected Output:**

```text
-42
2.5
1234
-7
0
1.5
0
bcd
ef

99
```

#### Example: `string_search_and_trim`

Source: `tests/integration/positive/string_search_and_trim/` | Mode: `build_and_run`

```nirqoba
// `string.contains` and `string.find` answer the same walk two ways: the bool
// and the byte index, with -1 for "absent". `string.trim` returns a fresh copy
// with leading and trailing whitespace removed, so the original is untouched.
int function main() {
    var text = "  Hello, Nirqoba!  ";
    var trimmed = string.trim(text);
    print(trimmed);
    print(trimmed.length);
    print(string.contains(trimmed, "Nirqoba"));
    print(string.contains(trimmed, "nirqoba"));
    print(string.find(trimmed, ","));
    print(string.find(trimmed, "zzz"));
    print(string.contains(trimmed, ""));
    print(string.trim("   ").length);
    return 0;
}
```

**Expected Output:**

```text
Hello, Nirqoba!
15
true
false
5
-1
true
0
```

#### Example: `string_split_and_join`

Source: `tests/integration/positive/string_split_and_join/` | Mode: `build_and_run`

```nirqoba
import string;
import list;

// `string.split` copies each part, so the list owns them; `string.join` builds
// the result through the builder, so many parts do not copy the whole each time.
// An empty delimiter is one part (the whole text) and a trailing delimiter
// leaves a final empty part.
int function main() {
    {
        var list.List<string_owned> parts = string.split("alpha,beta,,gamma", ",");
        print(list.list_len<string_owned>(&parts));
        print(string.at(&parts, 0));
        print(string.at(&parts, 2).length);
        print(string.at(&parts, 3));
        print(string.join(&parts, "|"));

        var list.List<string_owned> whole = string.split("no-delimiter", "");
        print(list.list_len<string_owned>(&whole));
        print(string.at(&whole, 0));

        var list.List<string_owned> empty = string.split("", ",");
        print(list.list_len<string_owned>(&empty));
        print(string.at(&empty, 0).length);
    }
    // The list's own Drop releases every part and the joined result.
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
4
alpha
0
gamma
alpha|beta||gamma
1
no-delimiter
1
0
0
```

<a id="s22-7"></a>
### 22.7 Closures & First-Class Functions

Verified passing Nirqoba `1.0-stable` examples (5 compiler-tested programs):

#### Example: `closure_capture_mutation`

Source: `tests/integration/positive/closure_capture_mutation/` | Mode: `build_and_run`

```nirqoba
// Mutation of captured variables works both for non-escaping closures sharing
// a mutable local with their enclosing frame (CDMM arena-allocated) and for
// escaping stateful closures (GC-allocated and traced across collections).
fn() -> int function make_counter(int start) {
    var count = start;
    return fn () -> int {
        count = count + 1;
        return count;
    };
}

int function main() {
    // In-frame mutation visible to both closure and enclosing scope.
    var total = 0;
    let accumulate = fn (x: int) -> void {
        total += x;
    };
    let read_total = || -> int {
        return total;
    };
    accumulate(10);
    accumulate(25);
    print(total);
    print(read_total());

    // Escaping stateful counter surviving GC cycles.
    let counter = make_counter(10);
    gc.collect();
    print(counter());
    gc.collect();
    print(counter());
    print(counter());
    return 0;
}
```

**Expected Output:**

```text
35
35
11
12
13
```

#### Example: `closure_escaping_gc`

Source: `tests/integration/positive/closure_escaping_gc/` | Mode: `build_and_run`

```nirqoba
// Escaping closures returned from a function allocate their synthesized
// ClosureEnv_N on the GC heap so the environment outlives the defining frame
// and survives garbage collection cycles.
fn(int) -> int function make_adder(int delta) {
    return fn (x: int) -> int {
        return x + delta;
    };
}

int function main() {
    let add100 = make_adder(100);
    let add7 = make_adder(7);
    gc.collect();
    print(add100(23));
    print(add7(8));
    print(make_adder(5)(6));
    return 0;
}
```

**Expected Output:**

```text
123
15
11
```

#### Example: `closure_ffi_qsort`

Source: `tests/integration/positive/closure_ffi_qsort/` | Mode: `build_and_run`

```nirqoba
// Capture-free closures degrade into standard C function pointers so they can
// be passed directly to C-FFI functions like `qsort` with zero allocations.
extern void function qsort(ptr int base, uint64 num, uint64 size, fn(ptr int, ptr int) -> int32 cmp);

int function main() {
    var arr = [40, 10, 30, 20];
    qsort(&arr[0], 4u64, 8u64, fn (a: ptr int, b: ptr int) -> int32 {
        if (*a < *b) { return -1i32; }
        if (*a > *b) { return 1i32; }
        return 0i32;
    });
    print(arr[0]);
    print(arr[1]);
    print(arr[2]);
    print(arr[3]);

    // A capture-free closure bound to a C function pointer type can also be
    // called directly through an indirect call.
    let ptr fn(int) -> int dec = fn (x: int) -> int { return x - 1; };
    print(dec(50));
    return 0;
}
```

**Expected Output:**

```text
10
20
30
40
49
```

#### Example: `closure_nested_and_first_class`

Source: `tests/integration/positive/closure_nested_and_first_class/` | Mode: `build_and_run`

```nirqoba
// Nested closures, first-class named functions, higher-order functions, pipe
// closure syntax, and struct-stored closure callbacks.
fn(int) -> fn(int) -> int function make_nested(int a) {
    var b = a * 2;
    return fn (c: int) -> fn(int) -> int {
        b = b + c;
        return fn (d: int) -> int {
            b = b + 1;
            return a + b + c + d;
        };
    };
}

int function apply(fn(int) -> int f, int x) {
    return f(x);
}

int function double_it(int x) {
    return x * 2;
}

struct Handler {
    fn(int) -> int cb;
}

int function main() {
    let mid = make_nested(10);
    gc.collect();
    let inner = mid(5);
    gc.collect();
    print(inner(3));
    print(inner(3));

    print(apply(double_it, 21));
    print(apply(|x: int| -> int { return x + 100; }, 5));

    var h = Handler { cb: fn (x: int) -> int { return x * 3; } };
    print(h.cb(9));
    return 0;
}
```

**Expected Output:**

```text
44
45
42
105
27
```

#### Example: `closure_non_escaping_arena`

Source: `tests/integration/positive/closure_non_escaping_arena/` | Mode: `build_and_run`

```nirqoba
// Non-escaping closures capture outer bindings into a synthesized ClosureEnv_N
// allocated in the frame's CDMM arena (zero GC allocations).
int function main() {
    let base = 10;
    let factor = 3;
    let fn(int) -> int affine = fn (x: int) -> int {
        return x * factor + base;
    };
    print(affine(4));
    print(affine(10));
    return 0;
}
```

**Expected Output:**

```text
22
40
```

<a id="s22-8"></a>
### 22.8 Asynchronous Concurrency, Channels, Streams, Mutex & Timeouts

Verified passing Nirqoba `1.0-stable` examples (21 compiler-tested programs):

#### Example: `async_cancel_drops_owned`

Source: `tests/integration/positive/async_cancel_drops_owned/` | Mode: `build_and_run`

```nirqoba
enum List<T> {
    Cons(T, owned ptr List<T>),
    Nil
}

// A task cancelled while it is parked releases the owning state it hoisted. The
// text and the list are fields of its frame, so the drop walk frees them as the
// frame goes. A cancellation before the assignment would meet a null owner and
// free nothing.
async int function hoard() {
    var string_owned text = "timed" + "-out";
    var List<int> numbers = List<int>.Cons(1, nullptr);
    await task.sleep(200);
    print(text);
    return 0;
}

int function main() {
    with_timeout(10) {
        task_scope {
            Task<int> job = launch hoard();
            print(await job);
        }
    }
    print(file.text_live_count());
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
0
0
0
```

#### Example: `async_channel_backpressure`

Source: `tests/integration/positive/async_channel_backpressure/` | Mode: `build_and_run`

```nirqoba
async int function producer(Channel<int> ch) {
    print(channel.length(ch));
    bool ok = await channel.send(ch, 41);
    print(ok);
    print(channel.length(ch));
    bool ok2 = await channel.send(ch, 42);
    print(ok2);
    print(channel.length(ch));
    return 1;
}
int function main() {
    var ch = channel.create<int>(2);
    print(channel.length(ch));
    print(channel.is_closed(ch));
    task_scope {
        Task<int> p = launch producer(ch);
        int code = await p;
        print(code);
        print(channel.length(ch));
        var value = 0;
        int got = channel.try_receive(ch, &value);
        print(got);
        print(value);
    }
    return 0;
}
```

**Expected Output:**

```text
0
false
0
true
1
true
2
1
2
1
41
```

#### Example: `async_channel_fifo_close`

Source: `tests/integration/positive/async_channel_fifo_close/` | Mode: `build_and_run`

```nirqoba
async int function producer(Channel<int> ch) {
    bool first = await channel.send(ch, 41);
    bool second = await channel.send(ch, 42);
    channel.close(ch);
    return 1;
}

int function main() {
    var ch = channel.create<int>(2);
    defer channel.release(ch);
    task_scope {
        Task<int> p = launch producer(ch);
        var value = 0;
        bool got = await channel.receive(ch, &value);
        print(value);
        got = await channel.receive(ch, &value);
        print(value);
        got = await channel.receive(ch, &value);
        print(got);
        int code = await p;
        print(code);
    }
    return 0;
}
```

**Expected Output:**

```text
41
42
false
1
```

#### Example: `async_class_method_state`

Source: `tests/integration/positive/async_class_method_state/` | Mode: `build_and_run`

```nirqoba
// The machine of an `async` method keeps the receiver in its own state struct,
// so `self` survives every suspension and each mutation reaches the instance.

class Counter {
    int value;

    int function bump(int step) {
        self.value = self.value + step;
        return self.value;
    }

    async int function step_twice(int step) {
        self.value = self.value + step;
        await task.sleep(5);
        self.value = self.value + 1;
        await task.sleep(5);
        self.value = self.value + 1;
        return self.value;
    }
}

int function main() {
    var Counter counter = Counter { value: 0 };
    task_scope {
        Task<int> running = launch counter.step_twice(5);
        int total = await running;
        print(total);
    }
    print(counter.value);
    return 0;
}
```

**Expected Output:**

```text
7
7
```

#### Example: `async_io_nonblocking_pool`

Source: `tests/integration/positive/async_io_nonblocking_pool/` | Mode: `build_and_run`

```nirqoba
async int function async_io_job(int id) {
    int out = await task.io_work(40, id);
    return out;
}

int function main() {
    // Only 2 CPU workers and 2 I/O workers, yet 24 concurrent 40ms async I/O
    // jobs must run concurrently without blocking OS worker threads.
    // Blocking 24 * 40ms / 2 workers would take >= 480ms; non-blocking timer
    // reactor finishes in ~40-150ms.
    task.configure(2, 2);
    int start = time.now();
    int sum = 0;
    task_scope {
        var handles = memory.dynamic_array<Task<int>>();
        for (var i = 1; i <= 24; i += 1) {
            memory.array_append(handles, launch async_io_job(i));
        }
        for (var i = 0; i < handles.length; i += 1) {
            Task<int> h = handles[i];
            sum = sum + (await h);
            task.release(h);
        }
    }
    int elapsed = time.now() - start;
    // Sum 1..24 = 300
    print(sum);
    print(elapsed < 450);
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
300
true
0
```

#### Example: `async_join_combinator`

Source: `tests/integration/positive/async_join_combinator/` | Mode: `build_and_run`

```nirqoba
// `task.join` waits for every handle in the list and yields their results in
// the order written, even when the tasks produce different types.

async int function add_later(int base, int extra) {
    await task.sleep(2);
    return base + extra;
}

async double function scale_later(int value) {
    await task.sleep(1);
    return (value as double) * 0.5;
}

async (int, double) function gather(int base) {
    Task<int> numbers = launch add_later(base, 7);
    Task<double> ratio = launch_io scale_later(base);
    (int, double) both = await task.join(numbers, ratio);
    print(both.0);
    print(both.1);
    return both;
}

int function main() {
    task.configure(2, 2);
    task_scope {
        Task<(int, double)> job = launch gather(9);
        (int, double) out = await job;
        print(out.0);
        print(out.1);
    }
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
16
4.5
16
4.5
0
```

#### Example: `async_multi_task_suspend_resume`

Source: `tests/integration/positive/async_multi_task_suspend_resume/` | Mode: `build_and_run`

```nirqoba
async int function double_async(int x) {
    int io = await task.io_work(10, x * 2);
    return io + 1;
}

async double function half_async(int x) {
    await task.sleep(10);
    double scaled = (x as double) * 0.5;
    return scaled;
}

async bool function is_even_async(int x) {
    await task.sleep(5);
    return (x % 2) == 0;
}

async int function compose(int a, int b) {
    Task<int> first = launch double_async(a);
    Task<int> t2 = launch_io double_async(b);
    int r1 = await first;
    int r2 = await t2;
    return r1 + r2;
}

int function main() {
    task.configure(2, 2);
    task_scope {
        Task<int> c = launch compose(5, 10);
        Task<double> h = launch half_async(9);
        Task<bool> e = launch_io is_even_async(42);

        int cv = await c;
        double hv = await h;
        bool ev = await e;

        print(cv);
        print(hv);
        print(ev);
        print(task.status(c));
    }
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
32
4.5
true
1
0
```

#### Example: `async_mutex_semaphore`

Source: `tests/integration/positive/async_mutex_semaphore/` | Mode: `build_and_run`

```nirqoba
async int function worker(Mutex m, Semaphore sem, int id) {
    await mutex.lock(m);
    mutex.unlock(m);
    await semaphore.acquire(sem);
    semaphore.release(sem);
    return id;
}

int function main() {
    var m = Mutex.create();
    var sem = Semaphore.create(1);
    defer mutex.release(m);
    defer semaphore.destroy(sem);
    await mutex.lock(m);
    print(mutex.is_locked(m));
    mutex.unlock(m);
    print(mutex.is_locked(m));
    print(semaphore.count(sem));
    task_scope {
        Task<int> a = launch worker(m, sem, 1);
        Task<int> b = launch worker(m, sem, 2);
        int first = await a;
        int second = await b;
        print(first + second);
    }
    return 0;
}
```

**Expected Output:**

```text
true
false
1
3
```

#### Example: `async_no_await`

Source: `tests/integration/positive/async_no_await/` | Mode: `build_and_run`

```nirqoba
// A body with no suspension point still becomes a machine, so the call site reads
// the same shape either way: one `resume` runs it to the end. A body that runs off
// its last statement finishes the machine the way a `return;` does.

void function note() {
    print(42);
}

async void function announce() {
    note();
}

int function main() {
    var AsyncState_announce machine = announce();
    print(machine.async_state);

    machine.resume();
    print(machine.async_state);

    return 0;
}
```

**Expected Output:**

```text
0
42
-1
```

#### Example: `async_owned_tuple_local`

Source: `tests/integration/positive/async_owned_tuple_local/` | Mode: `build_and_run`

```nirqoba
// An owning element hoisted into an async machine starts as a null owner, so
// the machine's initial state is well defined before the body assigns the real
// value. The tuple survives the suspension and the text is still there after it.

async int function count_text() {
    var (string_owned, int) pair = ("async" + "-owned", 1);
    await task.sleep(1);
    pair.1 = pair.1 + 2;
    print(pair.0);
    print(pair.1);
    return pair.1;
}

int function main() {
    task_scope {
        Task<int> job = launch count_text();
        print(await job);
    }
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
async-owned
3
3
0
```

#### Example: `async_select_combinator`

Source: `tests/integration/positive/async_select_combinator/` | Mode: `build_and_run`

```nirqoba
// `task.select` resumes on the first handle to finish and yields the index that
// won together with its result. The losing task is untouched and stays
// awaitable, so a race does not throw work away.

async int function slow_value(int value) {
    await task.sleep(40);
    return value;
}

async int function quick_value(int value) {
    await task.sleep(1);
    return value;
}

async int function race() {
    Task<int> slow = launch slow_value(10);
    Task<int> fast = launch_io quick_value(20);
    (int, int) winner = await task.select(slow, fast);
    print(winner.0);
    print(winner.1);
    int loser = await slow;
    print(loser);
    return winner.1;
}

int function main() {
    task.configure(2, 2);
    task_scope {
        Task<int> raced = launch race();
        print(await raced);
    }
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
1
20
10
20
0
```

#### Example: `async_sequential_resume`

Source: `tests/integration/positive/async_sequential_resume/` | Mode: `build_and_run`

```nirqoba
// What a resumption writes, the next one reads: the bindings an `async` body
// declares are fields of the machine, not stack slots of a frame that returns at
// every `await`. The loop before the first suspension runs in one piece, and the
// value it produced survives both returns.

int function checkpoint() {
    return 0;
}

async int function accumulate(int limit) {
    int total = 0;
    for (var index = 0; index < limit; index += 1) {
        total = total + index;
    }
    await checkpoint();
    total = total + 100;
    await checkpoint();
    total = total + 1000;
    return total;
}

int function main() {
    var AsyncState_accumulate machine = accumulate(4);

    machine.resume();
    print(machine.total);

    machine.resume();
    print(machine.total);

    machine.resume();
    print(machine.async_result);
    print(machine.async_state);

    return 0;
}
```

**Expected Output:**

```text
6
106
1106
-1
```

#### Example: `async_state_machine`

Source: `tests/integration/positive/async_state_machine/` | Mode: `build_and_run`

```nirqoba
// An `async` function is lowered into a state machine class. The declaration
// still names one call: `fetch(1)` builds the machine, and each `resume` runs the
// body up to the next `await`, saving where it stopped in `async_state`. Zero
// means "not started", the suspension points are numbered, and a finished machine
// holds the value the body returned.

int function stage() {
    return 0;
}

async int function fetch(int seed) {
    int first = seed + 1;
    await stage();
    int second = first + 10;
    await stage();
    return second * 2;
}

int function main() {
    var AsyncState_fetch machine = fetch(1);
    print(machine.async_state);

    machine.resume();
    print(machine.async_state);
    print(machine.first);

    machine.resume();
    print(machine.async_state);
    print(machine.second);

    machine.resume();
    print(machine.async_result);
    print(machine.async_state);

    return 0;
}
```

**Expected Output:**

```text
0
1
2
2
12
24
-1
```

#### Example: `async_stream_await_for`

Source: `tests/integration/positive/async_stream_await_for/` | Mode: `build_and_run`

```nirqoba
async int function producer(Stream<int> s) {
    await stream.push(s, 1);
    await stream.push(s, 2);
    await stream.push(s, 3);
    stream.close(s);
    return 0;
}

async int function consumer(Stream<int> s) {
    var int total = 0;
    await for item in s {
        total = total + item;
        print(item);
    }
    print(total);
    return total;
}

int function main() {
    var s = stream.create<int>(1);
    defer stream.release(s);
    var sum = 0;
    task_scope {
        Task<int> p = launch producer(s);
        Task<int> c = launch consumer(s);
        int csum = await c;
        int pcode = await p;
        sum = csum;
        print(pcode);
    }
    print(sum);
    return 0;
}
```

**Expected Output:**

```text
1
2
3
6
0
6
```

#### Example: `async_stress_thousands_tasks`

Source: `tests/integration/positive/async_stress_thousands_tasks/` | Mode: `build_and_run`

```nirqoba
int function tick() {
    return 0;
}

async int function lightweight_task(int id) {
    int acc = id;
    await tick();
    acc = acc + 1;
    await tick();
    return acc;
}

int function main() {
    task.configure(4, 2);
    int count = 2000;
    int sum = 0;

    task_scope {
        var handles = memory.dynamic_array<Task<int>>();
        for (var i = 1; i <= count; i += 1) {
            if ((i % 2) == 0) {
                memory.array_append(handles, launch lightweight_task(i));
            } else {
                memory.array_append(handles, launch_io lightweight_task(i));
            }
        }
        for (var i = 0; i < handles.length; i += 1) {
            Task<int> h = handles[i];
            sum = sum + (await h);
            task.release(h);
        }
    }

    // Sum_{i=1..2000} (i + 1) = 2000*2001/2 + 2000 = 2003000
    print(sum);
    print(task.active_count());
    print(task.completed_count() >= count);
    return 0;
}
```

**Expected Output:**

```text
2003000
0
true
```

#### Example: `async_timeout_region`

Source: `tests/integration/positive/async_timeout_region/` | Mode: `build_and_run`

```nirqoba
async int function bounded() {
    with_timeout(10) {
        await task.sleep(200);
        print(111);
    }
    print(777);
    return 1;
}

async int function within() {
    with_timeout(5000) {
        await task.sleep(5);
        print(222);
    }
    print(333);
    return 5;
}

int function main() {
    task_scope {
        Task<int> b = launch bounded();
        print(await b);
    }
    print(task.scope_error());
    task_scope {
        Task<int> w = launch within();
        print(await w);
    }
    return 0;
}
```

**Expected Output:**

```text
0
124
222
333
5
```

#### Example: `async_tuple_local`

Source: `tests/integration/positive/async_tuple_local/` | Mode: `build_and_run`

```nirqoba
// A tuple binding belongs to the async state machine, so both elements survive
// each suspension and later reads see the values written before it.

async int function accumulate(int start) {
    var (int, int) pair = (start, 0);
    await task.sleep(1);
    pair.0 = pair.0 + 1;
    pair.1 = pair.0 * 2;
    await task.sleep(1);
    pair.0 = pair.0 + 1;
    return pair.0 + pair.1;
}

int function main() {
    task_scope {
        Task<int> running = launch accumulate(3);
        int total = await running;
        print(total);
    }
    return 0;
}
```

**Expected Output:**

```text
13
```

#### Example: `concurrency_collections_cyclic_gc_stress`

Source: `tests/integration/positive/concurrency_collections_cyclic_gc_stress/` | Mode: `build_and_run`

```nirqoba
import list;
import hashmap;

struct CycleNode {
    int value;
    shared ptr CycleNode next;
}

int function cell_at(borrow ptr list.List<list.List<int>> m, int r, int c) {
    return (*m).items[r].items[c];
}

list.List<int> function make_row(int r, int cols) {
    var list.List<int> row = list.list_new<int>(1);
    var int c = 0;
    while (c < cols) {
        list.list_push<int>(&row, r + c);
        c = c + 1;
    }
    return row;
}

void function put_owned_entry(
    borrow mut ptr hashmap.HashMap<string_owned, string_owned> table,
    string_owned key, string_owned val) {
    var int h = hashmap.hash_owned_text(&key);
    hashmap.map_put<string_owned, string_owned>(table, key, h, val);
}

int function combined_round(int worker_id, int round) {
    var int acc = 0;

    // 1. High-churn GC-managed cyclic nodes exercising H0 TLAB inline bump.
    var kept = memory.dynamic_array<CycleNode*>();
    var int n = 0;
    while (n < 500) {
        var node = memory.allocate<CycleNode>(sizeof(CycleNode));
        *node = CycleNode { value: n, next: nullptr };
        memory.array_append(kept, node);
        acc = acc + (*node).value;
        n = n + 1;
    }
    kept = memory.dynamic_array<CycleNode*>();

    // 2. Nested List<List<int>> dynamic growth and cascading drop.
    {
        var list.List<list.List<int>> matrix = list.list_new<list.List<int>>(1);
        var int r = 0;
        while (r < 4) {
            list.list_push<list.List<int>>(&matrix, make_row(r, 4));
            r = r + 1;
        }
        var int i = 0;
        while (i < 4) {
            var int j = 0;
            while (j < 4) {
                acc = acc + cell_at(&matrix, i, j);
                j = j + 1;
            }
            i = i + 1;
        }
    }

    // 3. HashMap<string_owned, string_owned> allocation, overwrite, and drop.
    {
        var hashmap.HashMap<string_owned, string_owned> table =
            hashmap.map_new<string_owned, string_owned>(16);
        var int k = 0;
        while (k < 6) {
            put_owned_entry(
                &table,
                "w" + string.from_int(worker_id) + "-r" + string.from_int(round) + "-k" + string.from_int(k),
                "val-" + string.from_int(k));
            k = k + 1;
        }
        acc = acc + hashmap.map_len<string_owned, string_owned>(&table);
    }

    return acc;
}

async int function gauntlet_worker(int worker_id, Channel<int> ch) {
    var int total = 0;
    var int round = 0;
    while (round < 4) {
        var int part = combined_round(worker_id, round);
        total = total + part;
        gc.collect();
        bool sent = await channel.send(ch, part);
        if (!sent) {
            return -1;
        }
        round = round + 1;
    }
    return total;
}

int function main() {
    task.configure(4, 2);
    var ch = channel.create<int>(16);
    defer channel.release(ch);

    var int chan_total = 0;
    var int task_total = 0;
    task_scope {
        var handles = memory.dynamic_array<Task<int>>();
        var int w = 1;
        while (w <= 4) {
            memory.array_append(handles, launch gauntlet_worker(w, ch));
            w = w + 1;
        }
        var int got = 0;
        while (got < 16) {
            var int msg = 0;
            bool ok = await channel.receive(ch, &msg);
            if (ok) {
                chan_total = chan_total + msg;
            }
            got = got + 1;
        }
        var int idx = 0;
        while (idx < handles.length) {
            Task<int> h = handles[idx];
            task_total = task_total + (await h);
            task.release(h);
            idx = idx + 1;
        }
    }
    gc.collect();
    gc.collect();
    print(chan_total);
    print(task_total);
    print(file.text_live_count());
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
1996864
1996864
0
0
```

#### Example: `concurrency_hashmap_owned_stress`

Source: `tests/integration/positive/concurrency_hashmap_owned_stress/` | Mode: `build_and_run`

```nirqoba
import hashmap;

void function put_owned_entry(
    borrow mut ptr hashmap.HashMap<string_owned, string_owned> table,
    string_owned key, string_owned val) {
    var int h = hashmap.hash_owned_text(&key);
    hashmap.map_put<string_owned, string_owned>(table, key, h, val);
}

bool function remove_owned_entry(
    borrow mut ptr hashmap.HashMap<string_owned, string_owned> table,
    string_owned key) {
    var int h = hashmap.hash_owned_text(&key);
    return hashmap.map_remove<string_owned, string_owned>(table, key, h);
}

int function hashmap_round(int worker_id, int round) {
    var int score = 0;
    {
        var hashmap.HashMap<string_owned, string_owned> table =
            hashmap.map_new<string_owned, string_owned>(32);
        var int i = 0;
        while (i < 12) {
            put_owned_entry(
                &table,
                "k-" + string.from_int(worker_id) + "-" + string.from_int(round) + "-" + string.from_int(i),
                "v-" + string.from_int(i));
            i = i + 1;
        }
        // Overwrite even keys to exercise owned-value drop during mutation.
        i = 0;
        while (i < 12) {
            put_owned_entry(
                &table,
                "k-" + string.from_int(worker_id) + "-" + string.from_int(round) + "-" + string.from_int(i),
                "u-" + string.from_int(i));
            i = i + 2;
        }
        var string_owned probe =
            "k-" + string.from_int(worker_id) + "-" + string.from_int(round) + "-0";
        var int hp = hashmap.hash_owned_text(&probe);
        if (hashmap.map_contains<string_owned, string_owned>(&table, probe, hp)) {
            score = score + 1;
        }
        // Remove 4 odd keys.
        var int r = 1;
        while (r < 8) {
            if (remove_owned_entry(
                    &table,
                    "k-" + string.from_int(worker_id) + "-" + string.from_int(round) + "-" + string.from_int(r))) {
                score = score + 1;
            }
            r = r + 2;
        }
        score = score + hashmap.map_len<string_owned, string_owned>(&table);
    }
    return score;
}

async int function map_worker(int worker_id, Channel<int> ch) {
    var int total = 0;
    var int round = 0;
    while (round < 5) {
        var int part = hashmap_round(worker_id, round);
        total = total + part;
        gc.collect();
        bool sent = await channel.send(ch, part);
        if (!sent) {
            return -1;
        }
        round = round + 1;
    }
    return total;
}

int function main() {
    task.configure(4, 2);
    var ch = channel.create<int>(12);
    defer channel.release(ch);

    var int task_total = 0;
    var int chan_total = 0;
    task_scope {
        var handles = memory.dynamic_array<Task<int>>();
        var int w = 1;
        while (w <= 6) {
            memory.array_append(handles, launch map_worker(w, ch));
            w = w + 1;
        }
        var int received = 0;
        while (received < 30) {
            var int msg = 0;
            bool ok = await channel.receive(ch, &msg);
            if (ok) {
                chan_total = chan_total + msg;
            }
            received = received + 1;
        }
        var int idx = 0;
        while (idx < handles.length) {
            Task<int> h = handles[idx];
            task_total = task_total + (await h);
            task.release(h);
            idx = idx + 1;
        }
    }
    gc.collect();
    print(chan_total);
    print(task_total);
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
390
390
0
```

#### Example: `concurrency_inline_stw_safepoint`

Source: `tests/integration/positive/concurrency_inline_stw_safepoint/` | Mode: `build_and_run`

```nirqoba
int function tight_loop_body(int seed) {
    // Hold a GC-managed allocation so the function enters the mutator region
    // and emits inline stw_requested safepoint polls in its loop.
    var buf = array.allocate<byte>(8);
    var int acc = seed;
    var int i = 0;
    while (i < 400000) {
        acc = acc + (i & 3);
        i = i + 1;
    }
    return acc;
}

async int function tight_loop_worker(int seed) {
    return tight_loop_body(seed);
}

int function main() {
    task.configure(4, 2);
    var int total = 0;
    task_scope {
        var handles = memory.dynamic_array<Task<int>>();
        var int w = 1;
        while (w <= 4) {
            memory.array_append(handles, launch tight_loop_worker(w));
            w = w + 1;
        }
        var int c = 0;
        while (c < 25) {
            gc.collect();
            c = c + 1;
        }
        var int idx = 0;
        while (idx < handles.length) {
            Task<int> h = handles[idx];
            total = total + (await h);
            task.release(h);
            idx = idx + 1;
        }
    }
    gc.collect();
    print(total);
    return 0;
}
```

**Expected Output:**

```text
2400010
```

#### Example: `concurrency_list_matrix_gc_stress`

Source: `tests/integration/positive/concurrency_list_matrix_gc_stress/` | Mode: `build_and_run`

```nirqoba
import list;

int function cell_at(borrow ptr list.List<list.List<int>> m, int r, int c) {
    return (*m).items[r].items[c];
}

list.List<int> function make_row(int base, int cols) {
    var list.List<int> row = list.list_new<int>(1);
    var int c = 0;
    while (c < cols) {
        list.list_push<int>(&row, base + c);
        c = c + 1;
    }
    return row;
}

int function matrix_round(int worker_id, int round) {
    var int acc = 0;
    {
        var list.List<list.List<int>> matrix = list.list_new<list.List<int>>(1);
        var int r = 0;
        while (r < 8) {
            list.list_push<list.List<int>>(&matrix, make_row(worker_id + round + r, 8));
            r = r + 1;
        }
        var int i = 0;
        while (i < 8) {
            var int j = 0;
            while (j < 8) {
                acc = acc + cell_at(&matrix, i, j);
                j = j + 1;
            }
            i = i + 1;
        }
    }
    return acc;
}

async int function matrix_worker(int worker_id, Channel<int> ch) {
    var int total = 0;
    var int round = 0;
    while (round < 6) {
        var int part = matrix_round(worker_id, round);
        total = total + part;
        if ((round % 2) == 0) {
            gc.collect();
        }
        bool sent = await channel.send(ch, part);
        if (!sent) {
            return -1;
        }
        round = round + 1;
    }
    return total;
}

int function main() {
    task.configure(4, 2);
    var ch = channel.create<int>(16);
    defer channel.release(ch);

    var int task_total = 0;
    var int chan_total = 0;
    task_scope {
        var handles = memory.dynamic_array<Task<int>>();
        var int w = 1;
        while (w <= 8) {
            memory.array_append(handles, launch matrix_worker(w, ch));
            w = w + 1;
        }
        var int received = 0;
        while (received < 48) {
            var int msg = 0;
            bool ok = await channel.receive(ch, &msg);
            if (ok) {
                chan_total = chan_total + msg;
            }
            received = received + 1;
        }
        var int idx = 0;
        while (idx < handles.length) {
            Task<int> h = handles[idx];
            task_total = task_total + (await h);
            task.release(h);
            idx = idx + 1;
        }
    }
    print(chan_total);
    print(task_total);
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
43008
43008
0
```

<a id="s22-9"></a>
### 22.9 C Foreign Function Interface (FFI), `@repr(C)` & Variadics

Verified passing Nirqoba `1.0-stable` examples (11 compiler-tested programs):

#### Example: `extern_c_string_return`

Source: `tests/integration/positive/extern_c_string_return/` | Mode: `build_and_run`

```nirqoba
// A C function that returns a byte pointer gives Nirqoba a readable string.
//
// `strchr` answers with a pointer *into* the buffer it was given - storage this
// language did not allocate and must not free. Binding the result as a `string`
// borrows those bytes: the termination and the representation are the same thing a
// string already is, so nothing is copied and no release is registered.
extern ptr uint8 function strchr(ptr byte text, int ch);

int function main() {
    var string start = strchr("nirqoba", 113);
    print(start);
    var ptr uint8 missing = strchr("nirqoba", 122);
    print(missing == nullptr);
    return 0;
}
```

**Expected Output:**

```text
qoba
true
```

#### Example: `extern_int_call`

Source: `tests/integration/positive/extern_int_call/` | Mode: `build_and_run`

```nirqoba
// A C symbol declared with an integer parameter is called with an integer.
//
// `abs` is also the name of a math builtin, and the builtin used to win the name
// resolution even when the program had declared the C function: the call was typed
// as `double` and lowering then had an int64 argument for an double parameter. A
// declaration is the stronger statement, so it is the one that is used, and the
// builtin stays reachable as `math.abs`.
extern int function abs(int value);

int function main() {
    var x = -9;
    print(abs(-7));
    print(abs(x));
    return 0;
}
```

**Expected Output:**

```text
7
9
```

#### Example: `extern_string_arg`

Source: `tests/integration/positive/extern_string_arg/` | Mode: `build_and_run`

```nirqoba
// Text crosses the C boundary as its byte pointer.
//
// A Nirqoba string is one null-terminated buffer - the same thing a C `char*`
// parameter reads - so a byte-pointer parameter borrows it. Nothing transfers and
// nothing is freed: the buffer is process-lifetime storage either way.
extern int64 function strlen(ptr byte text);

int function main() {
    var text = "hello ffi";
    print(strlen(text));
    print(strlen("abc"));
    return 0;
}
```

**Expected Output:**

```text
9
3
```

#### Example: `ffi_out_array`

Source: `tests/integration/positive/ffi_out_array/` | Mode: `build` | Flags: `--emit=llvm-raw`

```nirqoba
// An aggregate C constructs. C cannot return a `{ptr, length, capacity}` header by
// value, so the declaration asks for the address of the caller's binding and
// fills it in place. Nothing leaves Nirqoba: the binding stays the owner, and the
// length it reports is whatever C wrote.
//
// The buffer C installed came from the foreign allocator, so the scope exit
// releases it with `nrq_ffi_free` rather than the array allocator's release,
// which would reject a pointer it never handed out.
extern void function populate(out dynamic_array<int> values);

int function main() {
    var dynamic_array<int> values = memory.dynamic_array<int>();
    populate(values);
    print(values.length);
    return 0;
}
```

#### Example: `ffi_owned_handoff`

Source: `tests/integration/positive/ffi_owned_handoff/` | Mode: `build_and_run`

```nirqoba
// The FFI handoff. `nrq_array_free` stands in for `void consume_buffer(void*)`:
// it is the C side's owner of an array buffer, and it is not a Nirqoba function.
// Passing the aggregate to its `ptr int` parameter hands the buffer over, so C
// releases it and Nirqoba's scope-exit destruction is discharged rather than
// performed. The live count is the runtime proof (1 before, 0 after) and the
// single @nrq_array_free call in the module is the structural one: the only
// release is the explicit handoff, so a second, automatic release cannot exist.
extern void function nrq_array_free(ptr int buffer);

int function main() {
    var dynamic_array<int> values = memory.dynamic_array<int>();
    memory.array_append(values, 42);
    print(memory.array_live_count());
    nrq_array_free(values);
    print(memory.array_live_count());
    return 0;
}
```

**Expected Output:**

```text
1
0
```

#### Example: `ffi_owned_return`

Source: `tests/integration/positive/ffi_owned_return/` | Mode: `build` | Flags: `--emit=llvm-raw`

```nirqoba
// Ownership coming back across the boundary. `get_c_string` is a C function, so
// the buffer it returns was allocated by C. The binding is an owner like any
// other, but its destructor is the FFI deallocator: the runtime's text release
// hands a pointer back to the deterministic allocator that issued it and would
// abort on storage it never handed out.
extern string_owned function get_c_string();

int function main() {
    var string_owned text = get_c_string();
    print(text);
    return 0;
}
```

#### Example: `ffi_repr_c_struct`

Source: `tests/integration/positive/ffi_repr_c_struct/` | Mode: `build_and_run`

```nirqoba
// A C struct crosses the boundary by value. `@repr(C)` stores the fields in
// declaration order with the C ABI's padding, so the bytes the C function
// reads are the bytes this program wrote.
@repr(C)
struct Sample {
    int32 number;
    float scale;
}

extern "C" float function nrq_ffi_sample_scale(Sample sample);

int function main() {
    var Sample sample = Sample { number: 6 as int32, scale: 1.5 as float };
    print(nrq_ffi_sample_scale(sample));
    return 0;
}
```

**Expected Output:**

```text
9
```

#### Example: `ffi_span_destructuring`

Source: `tests/integration/positive/ffi_span_destructuring/` | Mode: `build` | Flags: `--emit=llvm-raw`

```nirqoba
// FFI argument destructuring. The declaration asks for the container itself, so
// the ABI is the three-word header rather than one opaque pointer: the callee
// receives the buffer, the length and the capacity as separate scalars, which is
// what lets C respect the bounds it is handed. The transfer still removes the
// storage from Nirqoba, so no release is emitted on this side.
extern void function consume_span(dynamic_array<int> values);

int function main() {
    var dynamic_array<int> values = memory.dynamic_array<int>();
    memory.array_append(values, 42);
    consume_span(values);
    return 0;
}
```

#### Example: `ffi_struct_ownership`

Source: `tests/integration/positive/ffi_struct_ownership/` | Mode: `build_and_run`

```nirqoba
// A struct of owned text crosses the boundary by value: C owns the fields from
// the call on, so this frame's drop walk must not release the text when it
// exits. The C side releases it once and the live count proves both halves.
@repr(C)
struct Held {
    string_owned text;
}

extern "C" int32 function nrq_ffi_text_hold(Held value);
extern "C" void function nrq_ffi_text_release();

int function main() {
    var Held held = Held { text: "handed" + "-to-c" };
    print(file.text_live_count());
    print(nrq_ffi_text_hold(held));
    print(file.text_live_count());
    nrq_ffi_text_release();
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
1
11
1
0
```

#### Example: `ffi_struct_return_ownership`

Source: `tests/integration/positive/ffi_struct_return_ownership/` | Mode: `build_and_run`

```nirqoba
// A C function returns a struct containing owned text. The language takes the
// fields over, and its own drop walk releases them when the value leaves scope.
@repr(C)
struct OwnedText {
    string_owned text;
}

extern "C" OwnedText function nrq_ffi_text_make(ptr byte text);

int function main() {
    {
        var OwnedText value = nrq_ffi_text_make("returned");
        print(value.text);
        print(file.text_live_count());
    }
    // The scope exited, so the drop walk has released the returned buffer.
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
returned
1
0
```

#### Example: `ffi_variadic_printf`

Source: `tests/integration/positive/ffi_variadic_printf/` | Mode: `build_and_run`

```nirqoba
// `...` lets a declaration describe a C variadic function. The format is the
// fixed prefix; every argument past it carries its own type, promoted the way a
// C call promotes it, because the callee has no parameter to read a type from.
extern "C" int32 function printf(ptr byte format, ...);

int function main() {
    var int32 count = 42 as int32;
    var double ratio = 1.5;
    // A `float` widens to `double` in the tail: `%.1f` reads that promoted
    // value, not the four-byte one the variable holds.
    var float single = 2.5 as float;
    printf("%d %s %.2f %.1f", count, "variadic", ratio, single);
    return 0;
}
```

**Expected Output:**

```text
42 variadic 1.50 2.5
```

<a id="s22-10"></a>
### 22.10 Hybrid Memory Model, Arenas, Pools & CDMM Ownership

Verified passing Nirqoba `1.0-stable` examples (54 compiler-tested programs):

#### Example: `arena_array_field_ast`

Source: `tests/integration/positive/arena_array_field_ast/` | Mode: `build_and_run`

```nirqoba
// The complete AST shape: a node whose children are a dynamic array.
//
// The array owns a buffer, so the chunk's bulk release cannot reclaim it. The
// allocation registers a field teardown with the arena (kind 3, the array
// release), and `nrq_cdmm_arena_destroy` runs all three records before it
// releases the chunks that held the nodes.
//
// The live counts are the proof: three buffers are alive while the chain holds
// them, and none afterwards.
struct AstNode {
    dynamic_array<int> children;
    owned ptr AstNode next;
}

AstNode* function build_ast(int depth) {
    var node = memory.allocate<AstNode>(32);
    var items = memory.dynamic_array<int>();
    memory.array_append(items, depth);
    if (depth > 0) {
        var child = build_ast(depth - 1);
        *node = AstNode { children: items, next: child };
    } else {
        *node = AstNode { children: items, next: nullptr };
    }
    return node;
}

int function use_ast() {
    var root = build_ast(2);
    print(memory.array_live_count());
    print((*root).children.length);
    return 0;
}

int function main() {
    use_ast();
    print(memory.array_live_count());
    return 0;
}
```

**Expected Output:**

```text
3
1
0
```

#### Example: `arena_complete_registry`

Source: `tests/integration/positive/arena_complete_registry/` | Mode: `build_and_run`

```nirqoba
// The teardown registry names every release a payload's fields need: a dynamic
// array's buffer, an owned array's buffer and a file resource's handle. All three
// run when the arena is destroyed - after the last use and never before it.
struct Payload {
    dynamic_array<int> children;
    owned_array<int> cells;
    owned file ptr byte handle;
}

Payload* function build_payload() {
    var node = memory.allocate<Payload>(64);
    var children = memory.dynamic_array<int>();
    memory.array_append(children, 7);
    var cells = memory.owned_array<int>(3);
    var handle = file.open("tests/integration/positive/hello/expect.json", false);
    *node = Payload { children: children, cells: cells, handle: handle };
    return node;
}

int function use_payload() {
    var root = build_payload();
    print(memory.array_live_count());
    print((*root).cells.length);
    return 0;
}

int function main() {
    use_payload();
    print(memory.array_live_count());
    return 0;
}
```

**Expected Output:**

```text
1
3
0
```

#### Example: `arena_hybrid_payload_ast`

Source: `tests/integration/positive/arena_hybrid_payload_ast/` | Mode: `build` | Flags: `--emit=llvm-raw`

```nirqoba
// A payload with a managed field, allocated in an arena.
//
// `AstNode` holds owned text and a pointer to the next node. The text owns a
// buffer, so the chunk's bulk release cannot reclaim it: the arena registers a
// teardown for the field, and `nrq_cdmm_arena_destroy` runs it before it releases
// the chunk. Each node is its own registration, so the three-node chain made here
// produces three teardowns from one allocation site.
//
// The release is the FFI deallocator: `get_c_string` is C code, so the buffer came
// from C and goes back to C. That is the kind recorded in the registration.
extern string_owned function get_c_string();

struct AstNode {
    string_owned identifier;
    owned ptr AstNode next;
}

AstNode* function build_ast(int depth) {
    var node = memory.allocate<AstNode>(32);
    if (depth > 0) {
        var child = build_ast(depth - 1);
        *node = AstNode { identifier: get_c_string(), next: child };
    } else {
        *node = AstNode { identifier: get_c_string(), next: nullptr };
    }
    return node;
}

int function main() {
    var root = build_ast(2);
    print((*root).identifier);
    return 0;
}
```

#### Example: `arena_hybrid_payload_text`

Source: `tests/integration/positive/arena_hybrid_payload_text/` | Mode: `build_and_run`

```nirqoba
// The same hybrid payload, runnable: the field's storage comes from the language,
// so the registration names the runtime's own text release and the arena destroy
// hands each buffer back before the chunk goes.
//
// The live counts are the proof. Three texts are alive while the chain holds them,
// and none afterwards: the arena's bulk release reclaimed the nodes, and the three
// registered teardowns reclaimed the fields they owned.
struct Node {
    string_owned name;
    owned ptr Node next;
}

Node* function build_chain(int depth) {
    var node = memory.allocate<Node>(32);
    var string_owned text = file.read_text_owned("tests/integration/positive/arena_hybrid_payload_text/a.txt");
    if (depth > 0) {
        var child = build_chain(depth - 1);
        *node = Node { name: text, next: child };
    } else {
        *node = Node { name: text, next: nullptr };
    }
    return node;
}

int function use_chain() {
    var root = build_chain(2);
    print(file.text_live_count());
    print((*root).name.length);
    return 0;
}

int function main() {
    use_chain();
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
3
6
0
```

#### Example: `arena_linked_list`

Source: `tests/integration/positive/arena_linked_list/` | Mode: `build_and_run`

```nirqoba
// A recursive struct in one arena.
//
// `Node` holds an owned pointer to another `Node`, which used to make it
// ineligible for bulk storage: an arena frees a chunk, and a payload whose fields
// own storage sounded like something only a destructor walk could reclaim. It is
// not: every node is itself arena storage, so the chunk owns the whole list and
// destroying it once reclaims every node. What an arena cannot hold is a payload
// with a release of its own - owned text, a container, a shared token, a resource
// handle - and `Node` has none.
//
// The child is stored into the parent's field. That is not an escape: the parent
// is this activation's returned storage, so both live in the same chunk. The
// activation therefore passes its own handle to the recursive call and allocates
// from it, which is why `main` creates one arena, one destroy frees the list, and
// the general allocator never appears.
struct Node {
    int value;
    owned ptr Node next;
}

Node* function build_list(int depth) {
    var node = memory.allocate<Node>(16);
    if (depth > 0) {
        var child = build_list(depth - 1);
        *node = Node { value: depth, next: child };
    } else {
        *node = Node { value: depth, next: nullptr };
    }
    return node;
}

int function main() {
    var root = build_list(5);
    print((*root).value);
    return 0;
}
```

**Expected Output:**

```text
5
```

#### Example: `debug_build_and_run`

Source: `tests/integration/positive/debug_build_and_run/` | Mode: `build_and_run` | Flags: `--debug`

```nirqoba
struct Pair {
    public int left;
    public int right;
}

int function combine(Pair p) {
    return p.left * 10 + p.right;
}

int function main() {
    var int sum = 0;
    var int i = 1;
    while (i <= 5) {
        var Pair p = Pair { left: i, right: i + 1 };
        sum = sum + combine(p);
        i = i + 1;
    }
    print(sum);
    return 0;
}
```

**Expected Output:**

```text
170
```

#### Example: `debug_build_and_run_o0`

Source: `tests/integration/positive/debug_build_and_run_o0/` | Mode: `build_and_run` | Flags: `--debug -O0`

```nirqoba
int function triple(int n) {
    return n * 3;
}

int function main() {
    var int acc = 0;
    var int i = 1;
    while (i <= 4) {
        acc = acc + triple(i);
        i = i + 1;
    }
    print(acc);
    return 0;
}
```

**Expected Output:**

```text
30
```

#### Example: `hybrid_arena_selection`

Source: `tests/integration/positive/hybrid_arena_selection/` | Mode: `build_and_run`

```nirqoba
// Automated strategy selection, bounded side.
//
// The buffer never leaves `main`: no return, no callee, no external store. Its
// payload is plain data, the programmer wrote no release, and the byte count is
// computed rather than constant, so neither the stack promotion nor a hand
// written allocator applies. Automated selection therefore puts it in the
// activation's scratch arena, which is created at entry and destroyed on the way
// out.
//
// The emitted IR is the proof: one `nrq_cdmm_arena_allocate`, one create, one
// destroy, and no general-allocator call at all.
int function main() {
    var count = 4;
    var value = memory.allocate<int>(count * 8);
    value[0] = 10;
    value[1] = 20;
    value[2] = 30;
    value[3] = 40;
    print(value[0] + value[1] + value[2] + value[3]);
    return 0;
}
```

**Expected Output:**

```text
100
```

#### Example: `hybrid_escape_fallback`

Source: `tests/integration/positive/hybrid_escape_fallback/` | Mode: `build_and_run`

```nirqoba
// Automated strategy selection, escaping side.
//
// `make` returns its pointer, so the storage outlives the activation. An arena
// is released with its frame and would hand the caller dangling memory, so the
// classifier refuses the site and lowering keeps the general allocator.
int* function make(int count) {
    var value = memory.allocate<int>(count * 8);
    value[0] = 21;
    value[1] = 21;
    return value;
}

int function main() {
    var shared = make(2);
    print(shared[0] + shared[1]);
    memory.deallocate(shared);
    return 0;
}
```

**Expected Output:**

```text
42
```

#### Example: `hybrid_loop_arena`

Source: `tests/integration/positive/hybrid_loop_arena/` | Mode: `build_and_run`

```nirqoba
// Lexical scoping, loop shape: the flat loop test.
//
// The site is bounded (nothing leaves the activation) and plain, but its byte
// count is a variable, so no pool can own a fixed slot and the stack cannot
// measure it. Psi-2 would have prepared one arena for the whole frame and held
// every iteration's block until the function returned. Here the arena is created
// on the edge into the loop and destroyed on the edge out of it, so the loop's
// storage dies with the loop.
//
// The `if` before the loop is deliberate: it makes the loop's preheader a block
// of its own, so the create cannot be mistaken for entry-block prologue code.
int function main() {
    var total = 0;
    var index = 0;
    var count = 8192;
    if (total == 0) {
        print(0);
    }
    while (index < 4) {
        var value = memory.allocate<int>(count);
        value[0] = index;
        total = total + value[0];
        index = index + 1;
    }
    print(total);
    return 0;
}
```

**Expected Output:**

```text
0
6
```

#### Example: `hybrid_loop_frame_anchor`

Source: `tests/integration/positive/hybrid_loop_frame_anchor/` | Mode: `build_and_run`

```nirqoba
// Lexical scoping, both answers in one body.
//
// `kept` is allocated before the loop and read after it, so its uses span blocks
// and no loop encloses them: it keeps the frame's arena and dies at return. The
// loop's own site never escapes the loop, so it gets an arena of its own that is
// created on the loop's entry edge and destroyed on its exit edge. Two scopes,
// two regions, two create/destroy pairs.
int function main() {
    var total = 0;
    var index = 0;
    var count = 8192;
    var kept = memory.allocate<int>(count);
    kept[0] = 7;
    while (index < 3) {
        var value = memory.allocate<int>(count);
        value[0] = index;
        total = total + value[0];
        index = index + 1;
    }
    print(total + kept[0]);
    return 0;
}
```

**Expected Output:**

```text
10
```

#### Example: `hybrid_loop_scope_markers`

Source: `tests/integration/positive/hybrid_loop_scope_markers/` | Mode: `build` | Flags: `--emit=mlir`

```nirqoba
// Lexical scoping, as the compiler records it.
//
// The lowered module names the scope on every region it creates, so the decision
// is visible to the pass that audits it and to anyone reading the IR. This body
// has both: `kept` is read after the loop and keeps the frame's arena, `value`
// never leaves the loop and gets an arena created on the loop's entry edge.
int function main() {
    var total = 0;
    var index = 0;
    var count = 8192;
    var kept = memory.allocate<int>(count);
    kept[0] = 7;
    while (index < 3) {
        var value = memory.allocate<int>(count);
        value[0] = index;
        total = total + value[0];
        index = index + 1;
    }
    print(total + kept[0]);
    return 0;
}
```

#### Example: `hybrid_manual_hint`

Source: `tests/integration/positive/hybrid_manual_hint/` | Mode: `build_and_run`

```nirqoba
// A hand-written allocator hint stays authoritative.
//
// The site is bounded and could be arena-selected, but the programmer passed an
// arena handle, which is the existing manual hint. Automated selection must not
// replace a decision the source states: the allocation goes to that arena, and no
// scratch arena is created for the frame.
int function main() {
    var arena = memory.arena_allocator(4096);
    var count = 4;
    var value = memory.allocate<int>(count * 8, arena);
    value[0] = 9;
    print(value[0]);
    memory.destroy_allocator(arena);
    return 0;
}
```

**Expected Output:**

```text
9
```

#### Example: `hybrid_nested_loop_scopes`

Source: `tests/integration/positive/hybrid_nested_loop_scopes/` | Mode: `build_and_run`

```nirqoba
// Lexical scoping, nested loops.
//
// `outer_value` is allocated and read inside the outer loop but never inside the
// inner one, so the outer loop is its narrowest scope. `value` belongs to the
// inner loop. Each region is created on its own loop's entry edge and destroyed
// on its own loop's exit edge, which means the inner region dies once per outer
// iteration and the outer one dies when the outer loop finishes.
int function main() {
    var total = 0;
    var outer = 0;
    var count = 8192;
    while (outer < 2) {
        var outer_value = memory.allocate<int>(count);
        outer_value[0] = outer;
        total = total + outer_value[0];
        var index = 0;
        while (index < 3) {
            var value = memory.allocate<int>(count);
            value[0] = index;
            total = total + value[0];
            index = index + 1;
        }
        outer = outer + 1;
    }
    print(total);
    return 0;
}
```

**Expected Output:**

```text
7
```

#### Example: `hybrid_pool_loop`

Source: `tests/integration/positive/hybrid_pool_loop/` | Mode: `build_and_run`

```nirqoba
// Bulk pooling, loop shape.
//
// One site, executed once per iteration. It is bounded and plain, but a 8 KiB
// slot is larger than the stack promotion's per-allocation limit, and a bump
// arena would grow a fresh 8 KiB per iteration for the whole frame. A pool hands
// the same slot back at the end of each iteration, so the loop holds one slot for
// all four passes and the frame owns one chunk.
int function main() {
    var total = 0;
    var index = 0;
    while (index < 4) {
        var value = memory.allocate<int>(8192);
        value[0] = index;
        total = total + value[0];
        index = index + 1;
    }
    print(total);
    return 0;
}
```

**Expected Output:**

```text
6
```

#### Example: `hybrid_pool_threshold_above`

Source: `tests/integration/positive/hybrid_pool_threshold_above/` | Mode: `build_and_run`

```nirqoba
// Bulk pooling, at the threshold.
//
// Five identical 8 KiB sites: the group is now worth a shared chunk, so every site
// takes its slot from one pool and each release hands the slot back.
int function main() {
    var a = memory.allocate<int>(8192);
    var b = memory.allocate<int>(8192);
    var c = memory.allocate<int>(8192);
    var d = memory.allocate<int>(8192);
    var e = memory.allocate<int>(8192);
    a[0] = 1;
    b[0] = 2;
    c[0] = 3;
    d[0] = 4;
    e[0] = 5;
    print(a[0] + b[0] + c[0] + d[0] + e[0]);
    return 0;
}
```

**Expected Output:**

```text
15
```

#### Example: `hybrid_pool_threshold_below`

Source: `tests/integration/positive/hybrid_pool_threshold_below/` | Mode: `build_and_run`

```nirqoba
// Bulk pooling, below the threshold.
//
// Three identical 8 KiB sites are not repeated work: they are three objects alive
// at once. The frame's scratch arena already serves them from one bump region, so
// the pool would add bookkeeping for nothing.
int function main() {
    var a = memory.allocate<int>(8192);
    var b = memory.allocate<int>(8192);
    var c = memory.allocate<int>(8192);
    a[0] = 1;
    b[0] = 2;
    c[0] = 3;
    print(a[0] + b[0] + c[0]);
    return 0;
}
```

**Expected Output:**

```text
6
```

#### Example: `implicit_promotion_owned_field`

Source: `tests/integration/positive/implicit_promotion_owned_field/` | Mode: `build_and_run`

```nirqoba
struct Payload {
    int value;
    dynamic_array<int> items;
}

Payload* function build_items() {
    var items = memory.dynamic_array<int>();
    memory.array_append(items, 4);
    var p = Payload { value: 9, items: items };
    return p;
}

int function main() {
    var built = build_items();
    print((*built).value);
    print((*built).items.length);
    print((*built).items[0]);
    return 0;
}
```

**Expected Output:**

```text
9
1
4
```

#### Example: `implicit_promotion_return`

Source: `tests/integration/positive/implicit_promotion_return/` | Mode: `build_and_run`

```nirqoba
struct AstNode {
    int value;
}

AstNode* function build() {
    var root = AstNode { value: 42 };
    return root;
}

int function main() {
    var node = build();
    print((*node).value);
    return 0;
}
```

**Expected Output:**

```text
42
```

#### Example: `interprocedural_arena_loop`

Source: `tests/integration/positive/interprocedural_arena_loop/` | Mode: `build_and_run`

```nirqoba
// A promoted call inside a loop gets a loop-scoped arena.
//
// `alloc_and_return` returns fresh storage, and `main` keeps every result inside
// one iteration: the binding is declared in the body, printed there and dropped
// there. The classifier can therefore bound the storage to the loop rather than to
// the frame, and lowering creates the arena on the loop's entry edge and releases
// it on the exit edge. Three iterations use one arena's worth of memory, not three.
int* function alloc_and_return() {
    var node = memory.allocate<int>(8);
    node[0] = 42;
    return node;
}

int function main() {
    print(1);
    var i = 0;
    while (i < 3) {
        var n = alloc_and_return();
        print(n[0]);
        i = i + 1;
    }
    print(2);
    return 0;
}
```

**Expected Output:**

```text
1
42
42
42
2
```

#### Example: `interprocedural_arena_loop_break`

Source: `tests/integration/positive/interprocedural_arena_loop_break/` | Mode: `build_and_run`

```nirqoba
// Every exit edge owns a destroy.
//
// The loop leaves in two ways: the condition turns false, or `break` jumps out.
// A loop-scoped arena is released on each of them, so the create runs once on the
// way in and exactly one destroy runs on whatever path leaves. Missing either edge
// would leak the whole chunk.
int* function alloc_and_return() {
    var node = memory.allocate<int>(8);
    node[0] = 42;
    return node;
}

int function main() {
    var i = 0;
    while (i < 10) {
        var n = alloc_and_return();
        print(n[0]);
        if (i == 1) {
            break;
        }
        i = i + 1;
    }
    print(7);
    return 0;
}
```

**Expected Output:**

```text
42
42
7
```

#### Example: `interprocedural_arena_mixed`

Source: `tests/integration/positive/interprocedural_arena_mixed/` | Mode: `build_and_run`

```nirqoba
// One callee, two call sites, two allocators.
//
// `alloc_and_return` hands fresh storage back to its caller. The first call site
// keeps the result in `main`'s frame, so `main` creates an arena, passes the handle
// and releases the chunk on the way out. The second call site gives the storage
// away - `keep` takes ownership and releases it - so no arena can own it: that site
// passes null and the same callee body falls back to the general allocator.
//
// The callee gained the trailing handle once, and both calls supply it. Neither
// caller's decision erases the other's, which is the whole point of the nullable
// argument.
int* function alloc_and_return() {
    var node = memory.allocate<int>(8);
    node[0] = 42;
    return node;
}

void function keep(int* pointer) {
    print(pointer[0]);
}

int function main() {
    var bounded = alloc_and_return();
    print(bounded[0]);

    var escaped = alloc_and_return();
    keep(escaped);
    return 0;
}
```

**Expected Output:**

```text
42
42
```

#### Example: `interprocedural_arena_promotion`

Source: `tests/integration/positive/interprocedural_arena_promotion/` | Mode: `build_and_run`

```nirqoba
// Call-site arena promotion.
//
// `alloc_and_return` hands fresh storage back to its caller, so on its own the
// classifier would have to call it escaping and let it fall back to the general
// allocator. The caller is the one that knows the answer: `main` prints the value
// and lets the binding die with the frame, so the storage never leaves it.
//
// Every call to the callee bounds the result, so every call passes a real handle.
// Because no call site anywhere passes null, the callee is promoted without being
// partial and its body needs no general-allocator arm at all: the handle is the
// only home its storage has. `main` creates the arena once, passes it, and
// releases the whole chunk on the way out.
int* function alloc_and_return() {
    var node = memory.allocate<int>(8);
    node[0] = 42;
    return node;
}

int function main() {
    var n = alloc_and_return();
    print(n[0]);
    return 0;
}
```

**Expected Output:**

```text
42
```

#### Example: `interprocedural_arena_recursion`

Source: `tests/integration/positive/interprocedural_arena_recursion/` | Mode: `build_and_run`

```nirqoba
// Recursive handle forwarding.
//
// `build_list` returns fresh storage, so it gains a trailing arena handle as soon
// as `main` bounds the result. Its own recursive call returns what the activation
// returns: the storage that call fills is the storage this activation hands back,
// so the call forwards the handle it was given instead of passing null. The whole
// chain is one chunk, created once in `main` and released once on the way out.
//
// The parent node allocated before the recursion is not on every return path, so
// its release stays: the release runs only when the handle was null, where the
// general allocator really did hand the storage out. The arena frees it in bulk.
int* function build_list(int depth) {
    var node = memory.allocate<int>(8);
    node[0] = depth;
    if (depth > 0) {
        return build_list(depth - 1);
    }
    return node;
}

int function main() {
    var root = build_list(5);
    print(root[0]);
    return 0;
}
```

**Expected Output:**

```text
0
```

#### Example: `owned_array_owning_elements`

Source: `tests/integration/positive/owned_array_owning_elements/` | Mode: `build_and_run`

```nirqoba
// `owned_array<T>` instantiated with owning elements (`string_owned` and a
// `Drop`-implementing struct). CDMM release of `owned_array<T>` frees only the
// backing buffer block, relying on the enclosing container's `Drop`
// implementation to tear down the valid prefix via `drop.in_place<T>`.
struct Tag {
    int id;
    string_owned label;
}

impl Drop for Tag {
    void function drop() {
        print("tag");
        print(self.id);
    }
}

struct OwnedSlab<T> {
    owned_array<T> slots;
    int len;
}

impl<T> Drop for OwnedSlab<T> {
    void function drop() {
        var int index = 0;
        while (index < self.len) {
            drop.in_place<T>(&self.slots[index]);
            index = index + 1;
        }
    }
}

void function slab_push<T>(borrow mut ptr OwnedSlab<T> slab, T value) {
    (*slab).slots[(*slab).len] = value;
    (*slab).len = (*slab).len + 1;
}

int function main() {
    {
        var OwnedSlab<Tag> tags = OwnedSlab<Tag> {
            slots: memory.owned_array<Tag>(4),
            len: 0
        };
        slab_push<Tag>(&tags, Tag { id: 1, label: "first" + "-tag" });
        slab_push<Tag>(&tags, Tag { id: 2, label: "second" + "-tag" });
        print(file.text_live_count());
    }
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
2
tag
1
tag
2
0
```

#### Example: `owned_array_return_gc_isolation`

Source: `tests/integration/positive/owned_array_return_gc_isolation/` | Mode: `build_and_run`

```nirqoba
owned_array<int> function make_values() {
    var values = memory.owned_array<int>(2);
    values[0] = 9;
    values[1] = 4;
    return values;
}

int function main() {
    var values = make_values();
    print(values[0] + values[1]);
    return 0;
}
```

**Expected Output:**

```text
13
```

#### Example: `owned_array_return_gc_isolation_o2`

Source: `tests/integration/positive/owned_array_return_gc_isolation_o2/` | Mode: `build_and_run` | Flags: `-O2`

```nirqoba
owned_array<int> function make_values() {
    var values = memory.owned_array<int>(2);
    values[0] = 9;
    values[1] = 4;
    return values;
}

int function main() {
    var values = make_values();
    print(values[0] + values[1]);
    return 0;
}
```

**Expected Output:**

```text
13
```

#### Example: `owned_field_destruction`

Source: `tests/integration/positive/owned_field_destruction/` | Mode: `build_and_run`

```nirqoba
// Owned pointer fields take ownership at construction and are released when the
// aggregate dies. They are also move-only: transferring into another aggregate
// invalidates the source.
struct Holder {
    owned ptr int data;
    int tag;
}

int function main() {
    var h = Holder { data: memory.allocate<int>(4), tag: 7 };
    *h.data = 5;
    print(*h.data + h.tag);

    var source = memory.allocate<int>(2);
    source[0] = 3;
    var moved = Holder { data: source, tag: 0 };
    print(*moved.data);
    return 0;
}
```

#### Example: `owned_field_nested_destruction`

Source: `tests/integration/positive/owned_field_nested_destruction/` | Mode: `build_and_run`

```nirqoba
// Destruction recurses through nested aggregates that own pointer fields.
struct Inner { owned ptr int data; }
struct Outer { Inner inner; int tag; }
int function main() {
    var o = Outer { inner: Inner { data: memory.allocate<int>(2) }, tag: 3 };
    *o.inner.data = 7;
    print(*o.inner.data + o.tag);
    return 0;
}
```

#### Example: `owned_field_reinitialization`

Source: `tests/integration/positive/owned_field_reinitialization/` | Mode: `build_and_run`

```nirqoba
// A moved owned field can be reinitialized from a fresh allocation.
struct Holder { owned ptr int data; int tag; }
int function main() {
    var h = Holder { data: memory.allocate<int>(4), tag: 1 };
    *h.data = 4;
    var moved = h.data;
    h.data = memory.allocate<int>(2);
    *h.data = 6;
    print(*moved + *h.data + h.tag);
    return 0;
}
```

#### Example: `owned_function_parameter`

Source: `tests/integration/positive/owned_function_parameter/` | Mode: `build_and_run`

```nirqoba
void function release(byte* buffer) {
    memory.deallocate(buffer);
}
int function main() {
    let buffer = memory.allocate<byte>(16);
    release(buffer);
    return 0;
}
```

#### Example: `owned_function_return`

Source: `tests/integration/positive/owned_function_return/` | Mode: `build_and_run`

```nirqoba
byte* function make_buffer() {
    return memory.allocate<byte>(16);
}
int function main() {
    let buffer = make_buffer();
    defer memory.deallocate(buffer);
    return 0;
}
```

#### Example: `owned_heap_pointer_gc_isolation`

Source: `tests/integration/positive/owned_heap_pointer_gc_isolation/` | Mode: `build_and_run`

```nirqoba
byte* function make_buffer() {
    var buffer = memory.allocate<byte>(8);
    buffer[0] = 7u8;
    return buffer;
}

int function main() {
    let buffer = make_buffer();
    print(buffer[0] as int);
    memory.deallocate(buffer);
    return 0;
}
```

**Expected Output:**

```text
7
```

#### Example: `owned_heap_pointer_gc_isolation_o2`

Source: `tests/integration/positive/owned_heap_pointer_gc_isolation_o2/` | Mode: `build_and_run` | Flags: `-O2`

```nirqoba
byte* function make_buffer() {
    var buffer = memory.allocate<byte>(8);
    buffer[0] = 7u8;
    return buffer;
}

int function main() {
    let buffer = make_buffer();
    print(buffer[0] as int);
    memory.deallocate(buffer);
    return 0;
}
```

**Expected Output:**

```text
7
```

#### Example: `owned_parameter_drop`

Source: `tests/integration/positive/owned_parameter_drop/` | Mode: `build_and_run`

```nirqoba
void function consume(byte* buffer) {
}

int function main() {
    memory.profiler.start();
    let buffer = memory.allocate<byte>(8);
    consume(buffer);
    let report = memory.profiler.capture();
    print(report.current_bytes);
    memory.profiler.stop();
    return 0;
}
```

**Expected Output:**

```text
0
```

#### Example: `owned_pointer_cleanup_gc_roots`

Source: `tests/integration/positive/owned_pointer_cleanup_gc_roots/` | Mode: `build_and_run`

```nirqoba
// Returning from a lexical scope releases the owned pointer. The typed root
// registered for its managed field must be removed before the next collection.
struct Node {
    int value;
    managed<Node> child;
}

managed<Node> function make_child() {
    var child = array.allocate<Node>(1);
    child[0].value = 73;
    return child;
}

int function drop_early() {
    var holder = memory.allocate<Node>(64);
    (*holder).child = make_child();
    gc.collect();
    gc.collect();
    var live = gc.get_statistics();
    print(live.live_objects);
    print((*holder).child[0].value);
    return 7;
}

int function main() {
    print(drop_early());
    gc.collect();
    var reclaimed = gc.get_statistics();
    print(reclaimed.live_objects);
    return 0;
}
```

#### Example: `owned_pointer_gc_isolation_o0`

Source: `tests/integration/positive/owned_pointer_gc_isolation_o0/` | Mode: `build_and_run` | Flags: `-O0`

```nirqoba
int function main(string[] args) {
    var pointer = memory.allocate<int>(args.length + 16);
    pointer[0] = 7;
    memory.deallocate(pointer);
    return 0;
}
```

#### Example: `owned_pointer_gc_isolation_o2`

Source: `tests/integration/positive/owned_pointer_gc_isolation_o2/` | Mode: `build_and_run` | Flags: `-O2`

```nirqoba
int function main(string[] args) {
    var pointer = memory.allocate<int>(args.length + 16);
    pointer[0] = 7;
    memory.deallocate(pointer);
    return 0;
}
```

#### Example: `owned_pointer_gc_reallocation`

Source: `tests/integration/positive/owned_pointer_gc_reallocation/` | Mode: `build_and_run`

```nirqoba
// Reallocation may move the owned block. The old address must stop being a
// root and the replacement must be registered before the next collection.
struct Node {
    int value;
    managed<Node> child;
}

managed<Node> function make_child() {
    var child = array.allocate<Node>(1);
    child[0].value = 73;
    return child;
}

int function main() {
    var bytes = (memory.cpu_count() * (64 as int32)) as int;
    var holder = memory.allocate<Node>(bytes);
    (*holder).child = make_child();
    holder = memory.reallocate<Node>(holder, bytes * 2);
    gc.collect();
    gc.collect();
    var stats = gc.get_statistics();
    print(stats.live_objects);
    print((*holder).child[0].value);
    return 0;
}
```

#### Example: `owned_pointer_gc_roots`

Source: `tests/integration/positive/owned_pointer_gc_roots/` | Mode: `build_and_run`

```nirqoba
// Explicitly owned storage is outside the collector heap, but a managed field
// inside it still has to be traced. The returned child is reachable only through
// the owned pointer; without a typed root registration the collector reclaims it.
struct Node {
    int value;
    managed<Node> child;
}

managed<Node> function make_child() {
    var child = array.allocate<Node>(1);
    child[0].value = 73;
    return child;
}

int function main() {
    var bytes = (memory.cpu_count() * (64 as int32)) as int;
    var holder = memory.allocate<Node>(bytes);
    (*holder).child = make_child();
    gc.collect();
    gc.collect();
    var stats = gc.get_statistics();
    print(stats.live_objects);
    print((*holder).child[0].value);
    return 0;
}
```

#### Example: `owned_pointer_root_elision`

Source: `tests/integration/positive/owned_pointer_root_elision/` | Mode: `build_and_run` | Flags: `-O2`

```nirqoba
struct Child { int value; }
struct Node { int value; managed<Child> child; }
int function work(managed<Child> child) {
    var holder = memory.allocate<Node>(64);
    (*holder).child = child;
    print((*holder).child[0].value);
    return 0;
}
int function main() {
    var child = array.allocate<Child>(1);
    child[0].value = 73;
    return work(child);
}
```

#### Example: `owned_pointer_root_elision_ir`

Source: `tests/integration/positive/owned_pointer_root_elision_ir/` | Mode: `build_and_run` | Flags: `--emit=llvm -O2`

```nirqoba
struct Child { int value; }
struct Node { int value; managed<Child> child; }
int function work(managed<Child> child) {
    var holder = memory.allocate<Node>(64);
    (*holder).child = child;
    print((*holder).child[0].value);
    return 0;
}
int function main() {
    var child = array.allocate<Child>(1);
    child[0].value = 73;
    return work(child);
}
```

#### Example: `owned_pointer_root_elision_o0`

Source: `tests/integration/positive/owned_pointer_root_elision_o0/` | Mode: `build_and_run` | Flags: `-O0`

```nirqoba
struct Child { int value; }
struct Node { int value; managed<Child> child; }
int function work(managed<Child> child) {
    var holder = memory.allocate<Node>(64);
    (*holder).child = child;
    print((*holder).child[0].value);
    return 0;
}
int function main() {
    var child = array.allocate<Child>(1);
    child[0].value = 73;
    return work(child);
}
```

#### Example: `owned_resource_factories`

Source: `tests/integration/positive/owned_resource_factories/` | Mode: `build_and_run`

```nirqoba
owned file byte* function open_readonly_file(string path) {
    return file.open(path, false);
}

owned file byte* function forward_file(owned file byte* handle) {
    return handle;
}

owned mutex byte* function create_lock() {
    return mutex.create();
}

owned mutex byte* function forward_lock(owned mutex byte* handle) {
    return handle;
}

owned mapping byte* function map_readonly_file(string path) {
    return memory.map_file(path, false);
}

owned mapping byte* function forward_mapping(owned mapping byte* handle) {
    return handle;
}

int function main() {
    var file_handle = forward_file(
        open_readonly_file("tests/integration/positive/hello/expect.json"));
    var lock_handle = forward_lock(create_lock());
    var mapping_handle = forward_mapping(
        map_readonly_file("tests/integration/positive/hello/expect.json"));

    file.close(file_handle);
    mutex.destroy(lock_handle);
    memory.unmap_file(mapping_handle);
    return 0;
}
```

#### Example: `owned_scope_drop`

Source: `tests/integration/positive/owned_scope_drop/` | Mode: `build_and_run`

```nirqoba
int function main() {
    memory.profiler.start();
    {
        let first = memory.allocate<byte>(8);
        let second = memory.shared_allocate<byte>(16);
        memory.deallocate(first);
        let replacement = memory.allocate<byte>(12);
    }
    return_owner_early();
    owner_cleanup_on_loop_exits();
    conditional_release(false);
    conditional_release(true);
    let report = memory.profiler.capture();
    print(report.current_bytes);
    memory.profiler.stop();
    return 0;
}

void function owner_cleanup_on_loop_exits() {
    var iteration = 0;
    while (iteration < 2) {
        let buffer = memory.allocate<byte>(8);
        iteration += 1;
        if (iteration == 1) {
            continue;
        }
        break;
    }
}

void function return_owner_early() {
    let value = memory.allocate<byte>(24);
    return;
}

void function conditional_release(bool release) {
    let value = memory.allocate<byte>(8);
    if (release) {
        memory.deallocate(value);
    }
}
```

**Expected Output:**

```text
0
```

#### Example: `ownership_branch_merge`

Source: `tests/integration/positive/ownership_branch_merge/` | Mode: `build_and_run`

```nirqoba
int function consume(owned_array<int> values) {
    return values[0];
}

int function main() {
    var values = memory.owned_array<int>(1);
    values[0] = 9;
    if (true) {
        consume(values);
    } else {
        consume(values);
    }
    return 0;
}
```

#### Example: `ownership_for_continue_preserve`

Source: `tests/integration/positive/ownership_for_continue_preserve/` | Mode: `build_and_run`

```nirqoba
int function main() {
    var buffer = memory.allocate<byte>(8);
    for (var index = 0; index < 2; index += 1) {
        continue;
    }
    memory.deallocate(buffer);
    return 0;
}
```

#### Example: `ownership_loop_break_preserve`

Source: `tests/integration/positive/ownership_loop_break_preserve/` | Mode: `build_and_run`

```nirqoba
int function main() {
    var buffer = memory.allocate<byte>(8);
    while (true) {
        break;
    }
    memory.deallocate(buffer);
    return 0;
}
```

#### Example: `ownership_loop_return`

Source: `tests/integration/positive/ownership_loop_return/` | Mode: `build_and_run`

```nirqoba
int function main() {
    var values = memory.owned_array<int>(1);
    values[0] = 12;
    while (true) {
        array.owned_release(values);
        return 0;
    }
    return values[0];
}
```

#### Example: `ownership_move_chain`

Source: `tests/integration/positive/ownership_move_chain/` | Mode: `build_and_run`

```nirqoba
int* function make() {
    var buffer = memory.allocate<int>(4);
    buffer[0] = 9;
    return buffer;
}

int function main() {
    let first = make();
    let second = first;
    print(second[0]);
    memory.deallocate(second);
    var value = 4;
    let pointer = &value;
    print(*pointer);
    return 0;
}
```

**Expected Output:**

```text
9
4
```

#### Example: `pool_loop_scoped`

Source: `tests/integration/positive/pool_loop_scoped/` | Mode: `build_and_run`

```nirqoba
// A pooled allocation inside a loop.
//
// The classifier claims `node` as a loop-scoped pool: created on the edge into
// the loop's header, one slot handed out per iteration, and destroyed on the edge
// out of the loop, so the loop's peak is one iteration's payload and the chunks do
// not survive the loop. The induction variable is plain assignment: Nirqoba has no
// `++` operator, so `++i` here would parse as two unary pluses and the loop would
// never advance.
struct Cell {
    dynamic_array<int> items;
}

int function fill(int count) {
    var total = 0;
    for (var i = 0; i < count; i = i + 1) {
        var node = memory.allocate<Cell>(8192);
        var items = memory.dynamic_array<int>();
        memory.array_append(items, i);
        *node = Cell { items: items };
        total += (*node).items.length;
        print(memory.array_live_count());
    }
    return total;
}

int function main() {
    print(fill(4));
    print(memory.array_live_count());
    return 0;
}
```

**Expected Output:**

```text
1
1
1
1
4
0
```

#### Example: `pool_managed_payload`

Source: `tests/integration/positive/pool_managed_payload/` | Mode: `build_and_run`

```nirqoba
// Repeated identical payload sites are what the classifier pools. Four sites of
// one layout cannot all sit in the frame, so the pool claims them: each slot is
// handed out by the pool, registers its field teardown, and the pool destroys
// what the live slots still own before it releases its chunks.
struct Cell {
    dynamic_array<int> items;
}

int function fill() {
    var first = memory.allocate<Cell>(8192);
    var a = memory.dynamic_array<int>();
    memory.array_append(a, 1);
    *first = Cell { items: a };
    var second = memory.allocate<Cell>(8192);
    var b = memory.dynamic_array<int>();
    memory.array_append(b, 2);
    *second = Cell { items: b };
    var third = memory.allocate<Cell>(8192);
    var c = memory.dynamic_array<int>();
    memory.array_append(c, 3);
    *third = Cell { items: c };
    var fourth = memory.allocate<Cell>(8192);
    var d = memory.dynamic_array<int>();
    memory.array_append(d, 4);
    *fourth = Cell { items: d };
    print(memory.array_live_count());
    return (*first).items.length + (*second).items.length +
           (*third).items.length + (*fourth).items.length;
}

int function main() {
    print(fill());
    print(memory.array_live_count());
    return 0;
}
```

**Expected Output:**

```text
4
4
0
```

#### Example: `stack_promoted_struct_loop`

Source: `tests/integration/positive/stack_promoted_struct_loop/` | Mode: `build_and_run` | Flags: `--inspect-cdmm`

```nirqoba
// A three-field struct promoted to a loop's stack slot is rewritten on every
// iteration, not once per frame.
//
// The slot is one alloca for the whole loop, so the proof that it works is that
// a value written in iteration `i` is read back in iteration `i` and nowhere
// else: the sum below is only 45 if all three fields survive every pass.
struct Vec3 {
    int x;
    int y;
    int z;
}

int function main() {
    var total = 0;
    var i = 0;
    while (i < 5) {
        var v = memory.allocate<Vec3>(24);
        v[0].x = i;
        v[0].y = i + 1;
        v[0].z = i + 2;
        total = total + v[0].x + v[0].y + v[0].z;
        i = i + 1;
    }
    print(total);
    return 0;
}
```

**Expected Output:**

```text
45
```

#### Example: `tuple_owned_string_drop`

Source: `tests/integration/positive/tuple_owned_string_drop/` | Mode: `build_and_run`

```nirqoba
// An owning element inside a tuple belongs to the tuple: the drop walk frees it
// when the tuple's scope ends, and reassigning the tuple frees the old one.

enum List<T> {
    Cons(T, owned ptr List<T>),
    Nil
}

void function exercise() {
    let (int, string_owned) first = (1, "alpha" + "-one");
    print(first.0);
    print(first.1);
    print(file.text_live_count());

    var (string_owned, int) mutable_pair = ("beta" + "-two", 2);
    print(mutable_pair.0);
    mutable_pair = ("gamma" + "-three", 3);
    print(mutable_pair.0);
    print(file.text_live_count());

    // A tuple also carries a recursive ADT element, which owns a node of its own.
    let (string_owned, List<int>) nested = ("delta" + "-four", List<int>.Cons(4, nullptr));
    switch (nested.1) {
        case List.Cons(value, rest): { print(value); }
        case List.Nil: { print(0); }
    }
    print(nested.0);
    print(file.text_live_count());
}

// An owning tuple returned from a function moves its release to the caller.
(int, string_owned) function make_pair(int value) {
    return (value, "made" + "-text");
}

void function exercise_returned() {
    let (int, string_owned) made = make_pair(3);
    print(made.0);
    print(made.1);
    print(file.text_live_count());
}

int function main() {
    exercise();
    print(file.text_live_count());
    exercise_returned();
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
1
alpha-one
1
beta-two
gamma-three
2
4
delta-four
3
0
3
made-text
1
0
```

<a id="s22-11"></a>
### 22.11 Memory-Model Contract Suite (`tests/memory_model/`)

Verified passing Nirqoba `1.0-stable` examples (17 compiler-tested programs):

#### Example: `arena_cleanup_payload`

Source: `tests/memory_model/arena_cleanup_payload/` | Mode: `check`

```nirqoba
// An arena payload may hold an owned array: the registry records the field's
// release when the payload is allocated, so destroying the arena frees the
// buffer instead of leaving it behind. The payload is filled by the callee, so
// the caller's frame owns the arena that served it.
struct OwnedPayload {
    owned_array<int> items;
}

OwnedPayload* function make_payload() {
    var value = memory.allocate<OwnedPayload>(32);
    var items = memory.owned_array<int>(2);
    *value = OwnedPayload { items: items };
    return value;
}

int function main() {
    var root = make_payload();
    print((*root).items.length);
    return 0;
}
```

#### Example: `collections_owning_drop_walk`

Source: `tests/memory_model/collections_owning_drop_walk/` | Mode: `build_and_run`

```nirqoba
import list;
import hashmap;
import set;

// Memory-model check: `HashMap<string_owned, List<string_owned>>`,
// `Set<string_owned>`, and `List<List<int>>` execute a full cascading drop walk
// on scope exit without leaking owned strings or double-freeing backing blocks.
int function main() {
    {
        var hashmap.HashMap<string_owned, list.List<string_owned>> buckets =
            hashmap.map_new<string_owned, list.List<string_owned>>(8);

        var list.List<string_owned> b0 = list.list_new<string_owned>(1);
        list.list_push<string_owned>(&b0, "v" + "1");
        list.list_push<string_owned>(&b0, "v" + "2");
        var string_owned k0 = "k" + "0";
        var int h0 = hashmap.hash_owned_text(&k0);
        hashmap.map_put<string_owned, list.List<string_owned>>(&buckets, k0, h0, b0);

        var list.List<string_owned> b1 = list.list_new<string_owned>(1);
        list.list_push<string_owned>(&b1, "v" + "3");
        var string_owned k1 = "k" + "1";
        var int h1 = hashmap.hash_owned_text(&k1);
        hashmap.map_put<string_owned, list.List<string_owned>>(&buckets, k1, h1, b1);

        // Overwrite `k0` with a new 1-element list: drops the previous 2-element
        // list (and its two owned strings) plus the duplicate key string.
        var list.List<string_owned> b0_next = list.list_new<string_owned>(1);
        list.list_push<string_owned>(&b0_next, "v" + "4");
        var string_owned k0_dup = "k" + "0";
        var int h0_dup = hashmap.hash_owned_text(&k0_dup);
        hashmap.map_put<string_owned, list.List<string_owned>>(&buckets, k0_dup, h0_dup, b0_next);

        var set.Set<string_owned> labels = set.set_new<string_owned>(8);
        var string_owned s0 = "tag" + "-a";
        var int hs0 = hashmap.hash_owned_text(&s0);
        set.set_add<string_owned>(&labels, s0, hs0);

        // Live owned strings: k0, v4, k1, v3, tag-a = 5.
        print(file.text_live_count());
    }
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
5
0
```

#### Example: `concurrency_hashmap_owned_gc_stress`

Source: `tests/memory_model/concurrency_hashmap_owned_gc_stress/` | Mode: `build_and_run`

```nirqoba
import hashmap;

void function put_owned_entry(
    borrow mut ptr hashmap.HashMap<string_owned, string_owned> table,
    string_owned key, string_owned val) {
    var int h = hashmap.hash_owned_text(&key);
    hashmap.map_put<string_owned, string_owned>(table, key, h, val);
}

void function remove_owned_entry(
    borrow mut ptr hashmap.HashMap<string_owned, string_owned> table,
    string_owned key) {
    var int h = hashmap.hash_owned_text(&key);
    hashmap.map_remove<string_owned, string_owned>(table, key, h);
}

int function run_owned_map_churn(int tid, int round) {
    var int final_len = 0;
    {
        var hashmap.HashMap<string_owned, string_owned> table =
            hashmap.map_new<string_owned, string_owned>(32);
        var int i = 0;
        while (i < 10) {
            put_owned_entry(
                &table,
                "t" + string.from_int(tid) + "-r" + string.from_int(round) + "-" + string.from_int(i),
                "v-" + string.from_int(i));
            i = i + 1;
        }
        i = 0;
        while (i < 10) {
            put_owned_entry(
                &table,
                "t" + string.from_int(tid) + "-r" + string.from_int(round) + "-" + string.from_int(i),
                "new-" + string.from_int(i));
            i = i + 2;
        }
        var int rem = 0;
        while (rem < 3) {
            remove_owned_entry(
                &table,
                "t" + string.from_int(tid) + "-r" + string.from_int(round) + "-" + string.from_int(rem));
            rem = rem + 1;
        }
        final_len = hashmap.map_len<string_owned, string_owned>(&table);
    }
    return final_len;
}

async int function map_churn_task(int tid, Channel<int> ch) {
    var int sum = 0;
    var int round = 0;
    while (round < 6) {
        var int len = run_owned_map_churn(tid, round);
        sum = sum + len;
        gc.collect();
        await channel.send(ch, len);
        round = round + 1;
    }
    return sum;
}

int function main() {
    task.configure(4, 2);
    var ch = channel.create<int>(8);
    defer channel.release(ch);

    var int total = 0;
    task_scope {
        var handles = memory.dynamic_array<Task<int>>();
        var int t = 1;
        while (t <= 4) {
            memory.array_append(handles, launch map_churn_task(t, ch));
            t = t + 1;
        }
        var int n = 0;
        while (n < 24) {
            var int msg = 0;
            if (await channel.receive(ch, &msg)) {
                total = total + msg;
            }
            n = n + 1;
        }
        var int k = 0;
        while (k < handles.length) {
            Task<int> h = handles[k];
            await h;
            task.release(h);
            k = k + 1;
        }
    }
    gc.collect();
    print(total);
    print(file.text_live_count());
    print(memory.array_live_count());
    return 0;
}
```

**Expected Output:**

```text
168
0
0
```

#### Example: `concurrency_list_channel_gc_stress`

Source: `tests/memory_model/concurrency_list_channel_gc_stress/` | Mode: `build_and_run`

```nirqoba
import list;

int function cell_at(borrow ptr list.List<list.List<int>> m, int r, int c) {
    return (*m).items[r].items[c];
}

list.List<int> function make_row(int r, int cols) {
    var list.List<int> row = list.list_new<int>(1);
    var int c = 0;
    while (c < cols) {
        list.list_push<int>(&row, r * cols + c);
        c = c + 1;
    }
    return row;
}

int function run_nested_list_churn() {
    var int sum = 0;
    {
        var list.List<list.List<int>> grid = list.list_new<list.List<int>>(1);
        var int r = 0;
        while (r < 5) {
            list.list_push<list.List<int>>(&grid, make_row(r, 5));
            r = r + 1;
        }
        var int i = 0;
        while (i < 5) {
            var int j = 0;
            while (j < 5) {
                sum = sum + cell_at(&grid, i, j);
                j = j + 1;
            }
            i = i + 1;
        }
    }
    return sum;
}

async int function list_churn_task(Channel<int> ch) {
    var int total = 0;
    var int round = 0;
    while (round < 5) {
        var int s = run_nested_list_churn();
        total = total + s;
        gc.collect();
        await channel.send(ch, s);
        round = round + 1;
    }
    return total;
}

int function main() {
    task.configure(4, 2);
    var ch = channel.create<int>(8);
    defer channel.release(ch);

    var int received_sum = 0;
    task_scope {
        var handles = memory.dynamic_array<Task<int>>();
        var int i = 0;
        while (i < 4) {
            memory.array_append(handles, launch list_churn_task(ch));
            i = i + 1;
        }
        var int n = 0;
        while (n < 20) {
            var int val = 0;
            if (await channel.receive(ch, &val)) {
                received_sum = received_sum + val;
            }
            n = n + 1;
        }
        var int k = 0;
        while (k < handles.length) {
            Task<int> h = handles[k];
            await h;
            task.release(h);
            k = k + 1;
        }
    }
    gc.collect();
    print(received_sum);
    print(memory.array_live_count());
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
6000
0
0
```

#### Example: `field_reassignment_count`

Source: `tests/memory_model/field_reassignment_count/` | Mode: `build_and_run`

```nirqoba
// A shared reference stored into a field is the field's count, and the sweep is
// what gives it back.
//
// `build` stores its parameter into the node's field, so the field takes a count
// of its own; `keep` holds a second. The node then becomes unreachable and is
// collected, and the count drops to one - the field's share, returned by the
// collector's finalizer - while `keep` stays valid.
struct Node {
    int value;
    shared ptr Node next;
    shared ptr int counter;
}

int function build(shared ptr int counter) {
    var kept = memory.dynamic_array<Node*>();
    var node = memory.allocate<Node>(16);
    *node = Node { value: 1, next: nullptr, counter: nullptr };
    (*node).counter = counter;
    memory.array_append(kept, node);
    return kept.length;
}

int function main() {
    var counter = memory.shared_allocate<int>(8);
    *counter = 7;
    print(memory.shared_count(counter));
    var keep = memory.shared_retain(counter);
    print(memory.shared_count(keep));
    print(build(counter));
    print(memory.shared_count(keep));
    gc.collect();
    gc.collect();
    print(memory.shared_count(keep));
    return 0;
}
```

**Expected Output:**

```text
1
2
1
2
1
```

#### Example: `gc_h0_tlab_shared_fields`

Source: `tests/memory_model/gc_h0_tlab_shared_fields/` | Mode: `build_and_run`

```nirqoba
struct CycleNode {
    int value;
    shared ptr CycleNode next;
}

int function allocate_cycle_burst(int count) {
    var kept = memory.dynamic_array<CycleNode*>();
    var int acc = 0;
    var int i = 0;
    while (i < count) {
        var node = memory.allocate<CycleNode>(sizeof(CycleNode));
        *node = CycleNode { value: i, next: nullptr };
        memory.array_append(kept, node);
        acc = acc + (*node).value;
        i = i + 1;
    }
    kept = memory.dynamic_array<CycleNode*>();
    return acc;
}

async int function cycle_worker(Channel<int> ch) {
    var int a = allocate_cycle_burst(2000);
    gc.collect();
    await channel.send(ch, a);
    var int b = allocate_cycle_burst(2000);
    gc.collect();
    await channel.send(ch, b);
    return a + b;
}

int function main() {
    task.configure(4, 2);
    var ch = channel.create<int>(16);
    defer channel.release(ch);

    var int total = 0;
    task_scope {
        var handles = memory.dynamic_array<Task<int>>();
        var int w = 0;
        while (w < 4) {
            memory.array_append(handles, launch cycle_worker(ch));
            w = w + 1;
        }
        var int n = 0;
        while (n < 8) {
            var int part = 0;
            if (await channel.receive(ch, &part)) {
                total = total + part;
            }
            n = n + 1;
        }
        var int k = 0;
        while (k < handles.length) {
            Task<int> h = handles[k];
            await h;
            task.release(h);
            k = k + 1;
        }
    }
    gc.collect();
    gc.collect();
    print(total);
    print(memory.array_live_count());
    print(task.active_count());
    return 0;
}
```

**Expected Output:**

```text
15992000
0
0
```

#### Example: `list_grow_owning_transfer`

Source: `tests/memory_model/list_grow_owning_transfer/` | Mode: `build_and_run`

```nirqoba
import list;

// Memory-model check: growing a `List<Tracked>` across multiple reallocations
// transfers owning elements into each new backing block without invoking their
// destructors or freeing their owned strings. Every element is dropped exactly
// once when the list leaves scope.
struct Tracked {
    int id;
    string_owned payload;
}

impl Drop for Tracked {
    void function drop() {
        print(self.id);
    }
}

int function main() {
    {
        var list.List<Tracked> items = list.list_new<Tracked>(1);
        var int i = 0;
        while (i < 9) {
            list.list_push<Tracked>(&items, Tracked {
                id: i + 1,
                payload: "item-" + string.from_int(i + 1)
            });
            i = i + 1;
        }
        print(list.list_capacity<Tracked>(&items));
        print(list.list_len<Tracked>(&items));
        print(file.text_live_count());
    }
    print(file.text_live_count());
    return 0;
}
```

**Expected Output:**

```text
16
9
9
1
2
3
4
5
6
7
8
9
0
```

#### Example: `manual_automatic_cleanup`

Source: `tests/memory_model/manual_automatic_cleanup/` | Mode: `check` | Flags: `--emit=tir`

```nirqoba
int function main() {
    var value = memory.manual_allocate<int>(4);
    *value = 9;
    print(*value);
    return 42;
}
```

#### Example: `realloc_owned_field`

Source: `tests/memory_model/realloc_owned_field/` | Mode: `build_and_run`

```nirqoba
// Replacing the block an owned field holds: the new block is filled first, the
// store releases the old one, and the field owns what it points at afterwards.
// The runtime aborts on a double free, so a clean exit is the check.
struct Buffer {
    owned ptr int items;
    int len;
    int cap;
}

void function grow(borrow mut ptr Buffer buffer) {
    var int bigger = (*buffer).cap * 2;
    var ptr int block = memory.allocate<int>(sizeof(int) * bigger);
    var int index = 0;
    while (index < (*buffer).len) {
        block[index] = (*buffer).items[index];
        index = index + 1;
    }
    (*buffer).items = block;
    (*buffer).cap = bigger;
}

void function set(borrow mut ptr Buffer buffer, int index, int value) {
    (*buffer).items[index] = value;
}

int function main() {
    var ptr Buffer buffer = memory.allocate<Buffer>(sizeof(Buffer));
    (*buffer).items = memory.allocate<int>(sizeof(int) * 2);
    (*buffer).len = 2;
    (*buffer).cap = 2;
    set(buffer, 0, 11);
    set(buffer, 1, 22);

    grow(buffer);
    grow(buffer);
    grow(buffer);

    print((*buffer).cap);
    print((*buffer).items[0]);
    print((*buffer).items[1]);
    return 0;
}
```

**Expected Output:**

```text
16
11
22
```

#### Example: `reverse_destruction_order`

Source: `tests/memory_model/reverse_destruction_order/` | Mode: `check` | Flags: `--emit=tir`

```nirqoba
int function main() {
    let first = memory.allocate<byte>(8);
    let second = memory.shared_allocate<byte>(8);
    return 0;
}
```

#### Example: `shared_aggregate_move_no_retain`

Source: `tests/memory_model/shared_aggregate_move_no_retain/` | Mode: `build_and_run`

```nirqoba
struct Mixed { owned ptr int buffer; shared ptr int data; }

int function main() {
    var source = Mixed {
        buffer: memory.allocate<int>(1),
        data: memory.shared_allocate<int>(1)
    };
    var moved = source;
    *moved.data = 17;
    print(memory.shared_count(moved.data) as int);
    print(*moved.data);
    return 0;
}
```

**Expected Output:**

```text
1
17
```

#### Example: `shared_allocation_shared_field`

Source: `tests/memory_model/shared_allocation_shared_field/` | Mode: `build_and_run`

```nirqoba
// A shared payload may hold a shared pointer, which is what makes a cycle of them
// expressible: each node's field takes a count of the other.
struct Node {
    int value;
    shared ptr Node next;
}

int function main() {
    var a = memory.shared_allocate<Node>(16);
    var b = memory.shared_allocate<Node>(16);
    *a = Node { value: 1, next: nullptr };
    *b = Node { value: 2, next: nullptr };
    (*a).next = b;
    (*b).next = a;
    print(memory.shared_count(a));
    print(memory.shared_count(b));
    print((*(*a).next).value);
    memory.shared_release(a);
    memory.shared_release(b);
    return 0;
}
```

**Expected Output:**

```text
2
2
2
```

#### Example: `shared_borrow_scope`

Source: `tests/memory_model/shared_borrow_scope/` | Mode: `build_and_run`

```nirqoba
int function main() {
    let owner = memory.shared_allocate<int>(4);
    {
        let borrow = &*owner;
        *borrow = 23;
    }
    print(*owner);
    print(memory.shared_count(owner) as int);
    memory.shared_release(owner);
    return 0;
}
```

**Expected Output:**

```text
23
1
```

#### Example: `shared_copy_retains`

Source: `tests/memory_model/shared_copy_retains/` | Mode: `build_and_run`

```nirqoba
struct Holder { shared ptr int data; }

int function main() {
    var first = Holder { data: memory.shared_allocate<int>(1) };
    *first.data = 8;
    {
        var copy = first;
        print(memory.shared_count(copy.data) as int);
        print(*copy.data);
    }
    print(memory.shared_count(first.data) as int);
    return 0;
}
```

**Expected Output:**

```text
2
8
1
```

#### Example: `shared_loop_scope`

Source: `tests/memory_model/shared_loop_scope/` | Mode: `build_and_run`

```nirqoba
int function main() {
    var total = 0;
    for (var index = 0; index < 5; index += 1) {
        let value = memory.shared_allocate<int>(4);
        *value = index;
        total += *value;
        memory.shared_release(value);
    }
    print(total);
    return 0;
}
```

**Expected Output:**

```text
10
```

#### Example: `shared_nested_aggregate_copy`

Source: `tests/memory_model/shared_nested_aggregate_copy/` | Mode: `build_and_run`

```nirqoba
struct Inner { shared ptr int data; }
struct Outer { Inner inner; int tag; }

int function main() {
    var first = Outer { inner: Inner { data: memory.shared_allocate<int>(1) }, tag: 3 };
    {
        var second = first;
        print(memory.shared_count(second.inner.data) as int);
        print(*second.inner.data + second.tag);
    }
    print(memory.shared_count(first.inner.data) as int);
    return 0;
}
```

**Expected Output:**

```text
2
3
1
```

#### Example: `shared_parameter_release`

Source: `tests/memory_model/shared_parameter_release/` | Mode: `build_and_run`

```nirqoba
void function consume(shared int* value) {
    print(memory.shared_count(value) as int);
    memory.shared_release(value);
}

int function main() {
    let owner = memory.shared_allocate<int>(4);
    let second = memory.shared_retain(owner);
    consume(second);
    print(memory.shared_count(owner) as int);
    memory.shared_release(owner);
    return 0;
}
```

**Expected Output:**

```text
2
1
```

---

<a id="part-23"></a>
## Part 23: Cross-Language Migration & Anti-Patterns

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 22](#part-22) | [Next: Part 24: Consolidated EBNF Grammar](#part-24)

AI agents trained heavily on Rust, C++, TypeScript, Python, or Go frequently slip into foreign syntax. Use this translation table to avoid every common mistake:

<a id="s23-1"></a>
### 23.1 Coming from Rust

| Rust Pattern (DO NOT WRITE) | Nirqoba Equivalent (WRITE THIS) |
|---|---|
| `fn add(a: i32, b: i32) -> i32` | `int32 function add(int32 a, int32 b)` |
| `let mut x: i32 = 0;` | `var int32 x = 0 as int32;` |
| `let x: i32 = 5;` | `let int32 x = 5 as int32;` |
| `if x > 0 { ... }` | `if (x > 0) { ... }` |
| `while i < n { ... }` | `while (i < n) { ... }` |
| `Vec::new()` / `v.push(x)` | `import list; var xs = list.list_new<int>(8); list.list_push<int>(&xs, x);` |
| `Option::Some(v)` / `Result::Ok(v)` | `option.Option<int>.Some(v)` / `result.ok(v)` |
| `impl Foo { fn bar(&self) -> i32 { ... } }` | `class Foo { public int32 function bar() { return self.x; } }` |
| `println!("{}", x);` | `print(x);` |
| `trait Foo { ... }` | `interface Foo { ... }` |
| `&mut T` / `&T` | `borrow mut ptr T` / `borrow ptr T` |

<a id="s23-2"></a>
### 23.2 Coming from C / C++

| C / C++ Pattern (DO NOT WRITE) | Nirqoba Equivalent (WRITE THIS) |
|---|---|
| `int* p = &x;` | `var ptr int p = &x;` |
| `int arr[4] = {1, 2, 3, 4};` | `var int[4] arr = [1, 2, 3, 4];` |
| `int add(int a, int b) { ... }` | `int function add(int a, int b) { ... }` |
| `struct Point p = {1, 2};` | `var Point p = Point { x: 1, y: 2 };` |
| `double d = my_int;` (implicit) | `let double d = my_int as double;` |
| `try { ... } catch (...) { ... }` | `attempt expr fetch_error { error_type E: fallback v; };` |
| `int main(int argc, char** argv)` | `int function main()` + `import env; env.args()` |
| `register int i = 0;` | `register var i = 0;` |

<a id="s23-3"></a>
### 23.3 Coming from Python / TypeScript / Go

| Python / TS / Go Pattern (DO NOT WRITE) | Nirqoba Equivalent (WRITE THIS) |
|---|---|
| `def f(x: int) -> int:` | `int function f(int x) { ... }` |
| `function f(x: number): number` | `int function f(int x) { ... }` |
| `const x: string = "hi"` | `let string x = "hi";` (or `const string` if compile-time) |
| `if cond:` (indentation blocks) | `if (cond) { ... }` (braces + parens required) |
| `f"val={x}"` / `` `val=${x}` `` | Print separately or concatenate strings with `+` |
| `arr.push(x)` / `arr.append(x)` | `list.list_push<T>(&arr, x);` |
| `null` / `None` / `undefined` | `option.Option<T>.None` |

---

<a id="part-24"></a>
## Part 24: Consolidated EBNF Grammar Reference

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 23](#part-23) | [Next: Part 25: AI Agent Checklist & Index](#part-25)

```ebnf
Program         ::= ModuleDecl? ImportDecl* TopLevelDecl*

ModuleDecl      ::= 'module' Identifier ';'
ImportDecl      ::= 'import' (Identifier | StringLiteral) ('as' Identifier)? ';'

TopLevelDecl    ::= FuncDecl
                  | ExternDecl
                  | StructDecl
                  | ClassDecl
                  | EnumDecl
                  | InterfaceDecl
                  | ImplDecl
                  | TypeAliasDecl
                  | ConstDecl
                  | StaticAssertDecl

Visibility      ::= 'public' | 'private' | 'protected'
GenericParams   ::= '<' GenericParam (',' GenericParam)* '>'
GenericParam    ::= Identifier | 'const' Identifier ':' 'int'
GenericArgs     ::= '<' GenericArg (',' GenericArg)* '>'
GenericArg      ::= Type | ConstExpr
CallArgOrder    ::= Type | ValueExpr   (parsed heuristically in call position)
WhereClause     ::= 'where' GenericBound (',' GenericBound)*
GenericBound    ::= Identifier ':' Type

FuncDecl        ::= Visibility? 'comptime'? 'async'? Type 'function' Identifier GenericParams?
                    '(' ParamList? ')' WhereClause? Block
StaticAssertDecl ::= 'static_assert' '(' Expr (',' StringLiteral)? ')' ';'
ExternDecl      ::= 'extern' AbiString? CallConv? ReturnType CallConv? 'function' CallConv? Identifier
                    '(' ParamList? (',' '...')? ')' ';'
ParamList       ::= Param (',' Param)*
Param           ::= ParamQual* Type Identifier
ParamQual       ::= 'borrow' | 'mut' | 'owned' | 'shared' | 'managed' | 'manual' | Identifier

StructDecl      ::= (('@repr' '(' 'C' ')') Visibility? | Visibility? ('@repr' '(' 'C' ')')?)
                    'struct' Identifier GenericParams? '{' FieldDecl* '}'
FieldDecl       ::= Visibility? OwnershipQual* Type Identifier ';'
OwnershipQual   ::= 'owned' | 'shared' | 'managed' | 'manual' | 'file'

ClassDecl       ::= Visibility? 'class' Identifier GenericParams? '{' ClassMember* '}'
ClassMember     ::= FieldDecl
                  | Visibility? 'static'? 'async'? Type 'function' Identifier
                    GenericParams? '(' ParamList? ')' WhereClause? Block

EnumDecl        ::= Visibility? 'enum' Identifier GenericParams? '{' EnumVariant (',' EnumVariant)* ','? '}'
EnumVariant     ::= Identifier ('(' Type (',' Type)* ')' | '=' ConstExpr)?

InterfaceDecl   ::= Visibility? 'interface' Identifier GenericParams? '{' MethodSig* '}'
MethodSig       ::= Type 'function' Identifier GenericParams? '(' ParamList? ')' ';'

ImplDecl        ::= 'impl' GenericParams? Type 'for' Type WhereClause? '{' MethodDecl* '}'
TypeAliasDecl   ::= Visibility? 'type' Identifier GenericParams? '=' Type ';'

Type            ::= PrimitiveType
                  | 'ptr' Type
                  | 'borrow' 'mut'? ('ptr' Type | Identifier? 'array_view' '<' Type '>')
                  | 'owned' Identifier? 'ptr' Type
                  | 'fn' '(' (Type (',' Type)*)? ')' '->' Type
                  | '(' Type (',' Type)+ ')'
                  | QualifiedIdent GenericArgs?
                  | Type '[' ConstExpr ']'        (ConstExpr may be a value-parameter symbol inside a generic signature)

Block           ::= '{' Stmt* '}'
Stmt            ::= VarDecl
                  | ConstDecl
                  | IfStmt
                  | WhileStmt
                  | DoWhileStmt
                  | ForStmt
                  | SwitchStmt
                  | ReturnStmt
                  | BreakStmt
                  | ContinueStmt
                  | DeferStmt
                  | GotoStmt
                  | LabelStmt
                  | TaskScopeStmt
                  | WithTimeoutStmt
                  | AwaitForStmt
                  | StaticAssertStmt
                  | Expr ';'
                  | Block
StaticAssertStmt ::= 'static_assert' '(' Expr (',' Expr)? ')' ';'

VarDecl         ::= 'register'? ('let' | 'var') Type? Identifier ('=' Expr)? ';'
ConstDecl       ::= 'const' Type Identifier '=' ConstExpr ';'
IfStmt          ::= 'if' '(' Expr ')' Block ('else' (IfStmt | Block))?
WhileStmt       ::= 'while' '(' Expr ')' Block
DoWhileStmt     ::= 'do' Block 'while' '(' Expr ')' ';'
ForStmt         ::= 'for' '(' (VarDecl | Expr? ';') Expr? ';' Expr? ')' Block
SwitchStmt      ::= 'switch' '(' Expr ')' '{' ('case' Pattern ':' Stmt* | 'default' ':' Stmt*)* '}'
ReturnStmt      ::= 'return' Expr? ';'
DeferStmt       ::= 'defer' Stmt
GotoStmt        ::= 'goto' Identifier ';'
LabelStmt       ::= Identifier ':'
TaskScopeStmt   ::= 'task_scope' Block
WithTimeoutStmt ::= 'with_timeout' '(' Expr ')' Block
AwaitForStmt    ::= 'await' 'for' '(' Type Identifier 'in' Expr ')' Block

MatchExpr       ::= 'match' Expr '{' MatchArm (',' MatchArm)* ','? '}'
MatchArm        ::= Pattern ('if' Expr)? '=>' (Expr | Block)

AttemptExpr     ::= 'attempt' (Expr | Block) 'fetch_error' '{' ErrorArm+ '}'
ErrorArm        ::= ('error_type' Identifier ('OR' Identifier)* | 'default') ':'
                    ('fallback' Expr ';' | 'return' Expr? ';' | Stmt)

ClosureExpr     ::= ('fn' '(' ClosureParams? ')' | '|' ClosureParams? '|') '->' Type Block
ClosureParams   ::= Identifier ':' Type (',' Identifier ':' Type)*
```

---

<a id="part-25"></a>
## Part 25: AI Agent Pre-Output Verification Checklist

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 24](#part-24)

Before returning or saving any `.nrqba` file, verify all 18 checkpoints:

1. **Extension:** Filename ends in `.nrqba`.
2. **Function headers:** Every function uses `ReturnType function name(ParamType param)`: never `fn name(...) -> T` or `function name(...)`.
3. **Variable declarations:** Type precedes name (`let int x = 1;`, `var string_owned s = ...;`) or is inferred (`let x = 1;`). Never `let x: int = 1;`.
4. **`register` placement:** `register let` / `register var`: never `var register`. Never take `&` of a `register` binding.
5. **Canonical numeric types & casts:** Use `int`, `int8`..`int64`, `uint`, `uint8`..`uint64`, `float`, `double`, `float16`, `int4`, `t1`. Cast EVERY cross-width or int/float conversion explicitly with `as`.
6. **Control flow syntax:** Parentheses around `if (...)`, `while (...)`, `for (...)`, `switch (...)`. No parentheses required on `match x { ... }`.
7. **Semicolons:** Present on all statements, declarations, `return`, `defer`, `type`, `extern`, and `let x = match ... { ... };` / `let x = attempt ... fetch_error { ... };`.
8. **Pointers & borrows:** Use `ptr T`, `borrow ptr T`, `borrow mut ptr T`: never `T*`, `&T`, `&mut T`.
9. **Implicit `self`:** Inside `class` and `impl` instance methods, omit `self` from the parameter list and read/write `self.field` directly.
10. **Standard collections:** Import `list`, `hashmap`, `set`, `text_map` and call module functions (`list.list_new<T>`, `list.list_push<T>(&xs, v)`, `hashmap.map_put<K, V>(&m, k, h, v)`).
11. **Enums & ADTs:** Construct with dot (`Enum.Variant(...)`); exhaustively cover all variants in `switch` / `match`.
12. **Error handling:** Never write `try`/`catch`. Use `Result<T, E>`, `Option<T>`, `?`, or `attempt ... fetch_error`.
13. **Closures:** Parameter syntax in closures IS `name: Type` (`fn (x: int) -> int { ... }` or `|x: int| -> int { ... }`).
14. **Entry point `main`:** Returns `int` or `void`, takes zero parameters; CLI args come from `import env; env.args()`.
15. **Null pointers & opaque handles:** Annotate `nullptr`-initialized local pointers with `@Nullable` (`@Nullable var ptr void raw = nullptr;`); use `nullptr` (never `null`). Opaque `ptr void` handles (`HWND`, `HDC`) are unowned FFI pointers.
16. **Statement `switch` vs expression `match`:** Use `switch (val) { case Result.Ok(T x): { ... } case Result.Err(E e): { ... } }` for multi-statement ADT branching; use `match val { ... }` for expression values.
17. **Extern calling conventions & linking:** Use `extern "C" __stdcall` for Win32 APIs and `extern "C" __cdecl` for C variadics; declare native libraries in `Nirqoba.toml` under `[build] link_libs = [...]` or via `--link-lib`.
18. **Compiler check:** When tools are available, verify with `nirqoba check <file.nrqba> --debug`.
