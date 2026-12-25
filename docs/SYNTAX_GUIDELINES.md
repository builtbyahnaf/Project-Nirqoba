<a id="nirqoba-syntax-guidelines--complete-language-reference"></a>
# Nirqoba Syntax Guidelines: Complete Language Reference

> **Release:** `1.1-stable` (LLVM/MLIR 23.1.4)  
> **Audience:** Human Developers & AI Coding Agents  
> **Companion Drop-In File:** [docs/CODING_AGENTS.md](CODING_AGENTS.md) | **Implementation & Operations Companion (`1.1-stable`):** [docs/NIRQOBA_DOCUMENTATION_FOR_AGENTS.md](NIRQOBA_DOCUMENTATION_FOR_AGENTS.md)  
> **Graphics References:** [docs/win32-api-reference.md](win32-api-reference.md) | [docs/vulkan-reference.md](vulkan-reference.md)  
> **Verification Status:** Every grammar rule, standard library signature, Win32 & Vulkan binding, diagnostic code, and reference program in this document is verified against the `1.1-stable` compiler on Windows x64 (`992/992` unit tests, `1,520/1,520` integration & memory-model fixtures, `0` failed, `0` skipped, `452` runtime-check parity checks) and natively on Linux x86_64 (Zorin OS 18.2, Linux `7.0.0-44-generic`, GCC `13.3.0`, LLVM/MLIR `23.1.4`: `1,010/1,010` unit tests, `1,504/1,520` integration & memory-model fixtures, `0` failed, `16` skipped — `15` `win32`-target fixtures and `1` Vulkan ICD fixture, skips not counted as passes — plus both PGO fixtures `2/2`). macOS is unsupported. Content added after `1.0-stable` is validated on both Windows x64 and Linux x86_64 unless a section states otherwise.

---

## How to Navigate This Reference

- **New to Nirqoba or writing code right now?** Start with **[Part 0: Quick-Reference Syntax Cheat Sheet](#part-0)** and **[Part 25: AI Agent Verification Checklist](#part-25)**.
- **Looking up a specific construct?** Use the **Master Table of Contents** below or search by anchor (`#part-0` through `#part-25`, plus V2 subsection anchors `#s0-3`, `#s2-8`, `#s7-4`, `#s11-4`, `#s12-5`, `#s13-5`, `#s14-5`, `#s16-5`, `#s17-3`, `#s19-18`–`#s19-25`, `#s20-4`, `#s21-4`).
- **Debugging a compiler error or warning?** Jump directly to **[Part 21: Complete Diagnostic Code Catalog (`NRQ1005`–`NRQ5014`, incl. warnings)](#part-21)** and **[21.4 Compiler Warning System Reference](#s21-4)**.
- **Using V2 (`1.003-beta` → `1.1-stable`) features?** Start with **[0.3 V2 Syntax Rules at a Glance](#s0-3)**; full V2 language references live in 2.8 (comptime), 7.4 (closures), 11.4 (patterns), 12.5 (generics), 13.5 (propagation), 14.5 (`readonly`/working values), 16.5 (concurrency builtins), 17.3 (imports), and the V2 stdlib references in 19.18–19.25.
- **Need a real, compiler-verified example?** Browse **[Part 22: Compiler-Verified Reference Corpus](#part-22)** or **[Part 19: Complete Standard Library Reference](#part-19)**.
- **Migrating from Rust, C++, Python, TypeScript, or Go?** See **[Part 23: Cross-Language Migration & Anti-Patterns](#part-23)**.

---

## Master Table of Contents

- **[Part 0: Quick-Reference Syntax Cheat Sheet](#part-0)**
  - [0.1 Core Syntax at a Glance](#s0-1)
  - [0.2 Top 12 Syntax Rules That Prevent 95% of Errors](#s0-2)
  - [0.3 V2 Syntax Rules at a Glance (`1.003-beta` → `1.1-stable`)](#s0-3)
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
  - [2.8 Compile-Time Programming Reference (`comptime`, `static_assert`, Introspection)](#s2-8)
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
  - [7.4 Closures, Captures & Environment Lifetimes Reference (V2)](#s7-4)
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
  - [11.4 Pattern Matching & Destructuring Reference (V2)](#s11-4)
- **[Part 12: Generics, Type Aliases, Interfaces, `impl`, and `Drop`](#part-12)**
  - [12.1 Lazy Monomorphization & `where` Bounds](#s12-1)
  - [12.2 Interfaces & Dynamic Dispatch Vtables](#s12-2)
  - [12.3 Deterministic Destructors (`impl Drop for T` & `drop.in_place<T>`)](#s12-3)
  - [12.4 Generic Function Overloads & Impl Method Selection](#s12-4)
  - [12.5 Generic Programming Reference (V2)](#s12-5)
- **[Part 13: Error Handling: `Result`, `Option`, `propagate`, `?`, and `attempt`](#part-13)**
  - [13.1 `Option<T>` and `Result<T, E>`](#s13-1)
  - [13.2 Error Propagation (`propagate` and `?`)](#s13-2)
  - [13.3 Single-Expression `attempt ... fetch_error`](#s13-3)
  - [13.4 Grouped `attempt { ... resolve ... } fetch_error`](#s13-4)
  - [13.5 Explicit Error Propagation Reference (V2)](#s13-5)
- **[Part 14: Memory Model & Compiler-Driven Memory Management (CDMM)](#part-14)**
  - [14.1 Ownership Categories](#s14-1)
  - [14.2 Move Semantics & Use-After-Move Prevention](#s14-2)
  - [14.3 Borrow Checker Rules](#s14-3)
  - [14.4 Escape Analysis, Stack Promotion & `--inspect-cdmm`](#s14-4)
  - [14.5 Source-Aware `readonly T&` & Tracked Working Values (V2)](#s14-5)
- **[Part 15: Explicit Allocators, Arenas, Pools, and Opt-In GC](#part-15)**
  - [15.1 Core `memory.*` Primitives](#s15-1)
  - [15.2 Tracked Arenas and Pools](#s15-2)
  - [15.3 Opt-In Generational Incremental GC (`gc.*`)](#s15-3)
- **[Part 16: Concurrency & Asynchronous Programming](#part-16)**
  - [16.1 `async` Functions, `Task<T>`, `launch`, `launch_io`, and `await`](#s16-1)
  - [16.2 Combinators: `task.join`, `task.select`, and `with_timeout`](#s16-2)
  - [16.3 Typed Channels (`Channel<T>`) & Async Streams (`await for`)](#s16-3)
  - [16.4 Coroutine-Safe Synchronization (`Mutex` & `Semaphore`)](#s16-4)
  - [16.5 Concurrency Runtime & Language Builtins Reference (V2)](#s16-5)
- **[Part 17: Modules, Visibility, and `Nirqoba.toml` Projects](#part-17)**
  - [17.1 `module` and `import` Declarations](#s17-1)
  - [17.2 Project Manifest (`Nirqoba.toml`)](#s17-2)
  - [17.3 Compile-Time Import Resolution Reference (V2)](#s17-3)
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
  - [19.18 `lib/std/io.nrqba` & Process Execution Reference (V2)](#s19-18)
  - [19.19 System Programming Reference: `process`, `env`, `fs`, `path`, `glob` (V2)](#s19-19)
  - [19.20 `lib/std/hash.nrqba` Cryptographic Hashing (`import hash;`)](#s19-20)
  - [19.21 `lib/std/compression.nrqba` Compression (CRC-32, DEFLATE, GZIP)](#s19-21)
  - [19.22 `lib/std/archive.nrqba` Archive Foundations (ZIP/TAR)](#s19-22)
  - [19.23 `lib/std/json.nrqba` & `lib/std/tomlsupport.nrqba` Serialization and Data Interchange](#s19-23)
  - [19.24 `lib/std/net.nrqba`, `tls`, `url`, `http` Networking, TLS, URL & HTTP Guide](#s19-24)
  - [19.25 `lib/std/font`, `lib/std/image`, `lib/std/text_codec` (V2)](#s19-25)
- **[Part 20: Compiler CLI, Optimization Pipelines, and `--debug` LLVM Translation](#part-20)**
  - [20.1 Subcommands & Common Workflows](#s20-1)
  - [20.2 `--debug` vs `--debug-enabled`](#s20-2)
  - [20.3 Optimization, IPO, PGO, Target & Inspection Flags](#s20-3)
  - [20.4 Complete CLI Reference (V2, including Warning Flags)](#s20-4)
- **[Part 21: Complete Diagnostic Code Catalog (`NRQ1005`–`NRQ5014`, incl. `NRQ4001`–`NRQ4003` warnings)](#part-21)**
  - [21.1 Master Diagnostic Table](#s21-1)
  - [21.2 Enabling Rust-Style Debug Diagnostics (`= help:`)](#s21-2)
  - [21.3 Compiler-Verified Anti-Pattern & Rejection Gallery](#s21-3)
  - [21.4 Compiler Warning System Reference (V2)](#s21-4)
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

This cheat sheet gives humans and AI coding agents an instant 60-second overview of Nirqoba `1.1-stable` syntax. Every construct below is valid in the `1.1-stable` compiler; V1 constructs remain valid unless a V2 section says otherwise.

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
| Module & import | `module math_util;`, `import list;`, `import env;` | File name matches module name (`<name>.nrqba`); imports are canonical unqualified (`Part 17.3`) |
| V2 pattern forms | `match s { 0..=9 => ..., x if x > 10 => ..., _ => ... }` | Ranges, OR `\|`, bindings, guards, nested struct/tuple/array/variant patterns (`Part 11.4`) |
| Match statement | `match shape { Shape.Circle(r) => { print(r); } _ => { } }` | Block arms, own scope, no value, exhaustive (`Part 6`, `11.4`) |
| `is` test | `if (value is Shape.Rect(w, h)) { ... }` | Full pattern on ADT subjects; bindings are borrowed |
| Readonly borrow | `readonly Point& view = p;` / `int function f(readonly Point& v)` | Zero-copy, non-owning, cannot mutate, reassign or return (`Part 14.5`) |
| Tracked working value | `Point w = readonly source; w.x = 9; w.commit();` | Lazy COW working copy; `hasChanges()`, `updated()`, `update()`/`refresh()`, `commit()`, `detach()` (`Part 14.5`) |
| Compile-time function | `comptime int function fact(int n) { ... }` | Interpreted at compile time; never lowered; cannot be called at runtime (`Part 2.8`) |
| Compile-time assertion | `static_assert(sizeof(Point) == 8, "layout");` | Module-level or statement-level; emits no runtime code |
| Introspection | `sizeof(T)`, `alignof(T)`, `type_name(T)`, `is_struct_type(T)`, ... | Compile-time-only built-ins (`Part 2.8`) |
| Generic value parameter | `T function first<T, const N: int>(T[N] xs)` | `const N: int` compile-time length; calls supply `<T, N>` (`Part 12.5`) |
| Generic alias | `type Pair<T> = (T, T);` | Transparent alias; arity, private access and cycles diagnosed (`Part 12.5`) |
| Error propagation | `let v = propagate fallible();` | Prefix operator; Result (with `Into` conversion) and Option propagation with full cleanup (`Part 13.5`) |
| Native concurrency builtins | `var t = thread.spawn(worker); thread.join(t);` and `mutex.*`, `rwlock.*`, `condvar.*`, `sem.*`, `barrier.*`, `once.*`, `atomic.*`, `future.*`, `cancel.*`, `group.*` | Opaque `ptr byte` handles with explicit join/destroy/detach (`Part 16.5`) |
| Warning system | `nirqoba check main.nrqba --warnings=high` | `NRQ4001`–`NRQ4003`; `--warnings`, `--warning-level`, `--no-warnings`, `--warning-confirm`; exit code `5` on abort (`Part 20.4`, `Part 21.4`) |
| Unqualified imports | `import list;` then `let xs = list_new<int>(4);` | Canonical; all public whole-module exports bind unqualified; `NRQ3042` on ambiguity (`Part 17.3`) |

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


<a id="s0-3"></a>
### 0.3 V2 Syntax Rules at a Glance (`1.003-beta` → `1.1-stable`)

13. **Imports are canonical unqualified:** write `import fs;` and call `read_text(...)` / `write_text(...)` directly; keep `module.symbol` qualification only to disambiguate a real ambiguity (`NRQ3042`) or reach a non-exported symbol. Redundant qualification is the High-severity warning `NRQ4001`. Selective imports (`import module.item;`) and aliases (`import "dir/util" as util;`) still exist.
14. **`propagate` is a hard keyword and prefix operator:** `let v = propagate call();` propagates Result `Err` (with optional `impl Into<Target> for Source` conversion) or Option `None` from the enclosing function with the full cleanup path. Postfix `?` remains Result-only, exact-error-type-only.
15. **`readonly T&` is a local/parameter type only, never a return type or struct field:** `readonly Point& view = p;`. A tracked working value is declared `Point w = readonly source;` where `source` is a mutable local `var` plain value; use `hasChanges()`, `updated()`, `update()`/`refresh()`, `commit()`, `detach()`. Tracked working values and `register` bindings cannot be captured by closures (`NRQ3043`); non-escaping captures cannot cross return/store/assignment/call boundaries (`NRQ3044`).
16. **`comptime` goes before the return type** (`comptime int function f()`); compile-time code cannot call runtime functions and runtime code cannot call `comptime` functions. Use `static_assert(cond, "msg");` and introspection built-ins (`sizeof`, `alignof`, `type_name`, `is_integer_type`, `is_unsigned_type`, `is_float_type`, `is_bool_type`, `is_pointer_type`, `is_array_type`, `is_struct_type`, `is_enum_type`).
17. **Pattern syntax:** both `match` expressions and `match` statements use `=>` arms, but a `match` statement's arms are `{ ... }` blocks that return no value — never mix block and expression arms. `switch` cases use `case Pattern if guard:`. Ranges are `a..=b` (inclusive) and `a..b` (exclusive/open-ended); OR is `Pattern | Pattern` (alternatives need identical bindings); array rest is `..` (one per array, any position); matching a `readonly T&` yields borrowed, non-owning bindings.
18. **Generics:** type parameters work on functions, structs, enums, classes, interfaces, `impl` blocks, methods, and aliases (`type Name<T> = Target;`); value parameters are `<T, const N: int>`; same-named generic functions are overload sets ranked by `where` bound count (equal top specificity is ambiguous); generic `comptime` templates support type/value arguments but generic `comptime` methods are unsupported.
19. **Native concurrency builtins use namespace functions, not new types:** `thread.spawn(fn() -> void)`, `thread.join/detach/sleep_ms/yield`, `mutex.*`, `rwlock.*`, `condvar.*`, `sem.*`, `barrier.*`, `once.*`, `atomic.*`, `future.*`, `cancel.*`, `group.*`. Handles are explicit opaque tokens that callers join/destroy/detach; async tasks still use `async`/`await`/`task_scope`.
20. **Warnings are separate from errors:** `NRQ4001` (High, redundant module qualification), `NRQ4002` (Medium, redundant module alias `import foo as foo;`), `NRQ4003` (Low, duplicate selective import). Filter with `--warnings=<spec>`, `--warning-level=<low|medium|high>` or `--no-warnings`; High warnings prompt and abort with exit code `5` on `N`/blank/EOF unless `--warning-confirm=never`.
21. **New stdlib modules are imported directly:** `io`, `fs`, `path`, `glob`, `process`, `env`, `hash`, `compression`, `archive`, `json`, `tomlsupport`, `net`, `tls`, `url`, `http`, `font`, `image`. `import toml;` no longer exists — use `import tomlsupport;`. No shell is ever involved in process, filesystem, DNS, socket, TLS, URL or HTTP APIs; pass argv separately.
22. **Numeric and string literal rules:** underscores must sit between digits (`1_000` ok; `_1`, `1_`, `1__0` emit `NRQ1014`); unsuffixed decimal literals above `INT64_MAX` and narrow-suffix literals outside range are rejected; string literals cannot contain `\0` (`NRQ1013`, use `'\0'` for a char); `\e` and `\xNN` are valid escapes.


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
| `propagate` | Hard | Prefix error-propagation operator (`propagate expr`): returns `Err`/`None` from the enclosing function with full cleanup; supports `Into` error conversion and `Option` (`Part 13.5`). | Part 13 |
| `if / else` | Hard | Conditional branch statement. | Part 6 |
| `while` | Hard | Pre-condition loop statement. | Part 6 |
| `for` | Hard | C-style counted loop or `await for` async stream loop. | Part 6 / 16 |
| `do` | Hard | Post-condition `do { ... } while (cond);` loop. | Part 6 |
| `break` | Hard | Exits the innermost loop (running deferred cleanups). | Part 6 |
| `continue` | Hard | Advances to the next iteration of the innermost loop. | Part 6 |
| `switch / case / default` | Hard | Multi-way statement dispatch (no fallthrough). | Part 6 |
| `match` | Hard | Exhaustive pattern-matching expression (value arms) or statement (block arms) with `=>` arms and `if` guards. | Part 6 / 11 / 11.4 |
| `goto` | Hard | Structured jump to a label within the same function (`NRQ3035` checked). | Part 6 |
| `defer` | Hard | Schedules a statement to execute on lexical scope exit (LIFO). | Part 6 |
| `struct` | Hard | Declares a value-type record/aggregate. | Part 9 |
| `class` | Hard | Declares an encapsulated OOP type with methods and visibility. | Part 10 |
| `enum` | Hard | Declares a closed enumeration or tagged algebraic data type (ADT). | Part 11 |
| `interface` | Hard | Declares a dynamic-dispatch behavioral contract (`impl Interface for Type`). | Part 12 |
| `trait` | Reserved | Parsed by grammar; reserved for post-1.0 trait extensions (`NRQ3036`). Use `interface` + `impl`. | Part 12 |
| `type` | Hard | Declares a type alias (`type Name = TargetType;`), including generic aliases (`type Name<T> = Target;`). | Part 12 / 12.5 |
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
| `readonly` | Source-aware read-only borrow: `readonly T&` local/parameter type, or working-value initializer `T working = readonly source;` (`Part 14.5`). |
| `is` | Pattern test operator on ADT subjects (`if (value is Shape.Rect(w, h)) { ... }`); null comparisons stay ordinary binary expressions (`Part 11.4`). |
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
| `comptime` | Marks a function as compile-time-only (`comptime T function name(...) { ... }`), including generic templates (`comptime T function f<T, const N: int>(...)`); it cannot be called at run time. |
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

<a id="s2-8"></a>
### 2.8 Compile-Time Programming Reference (`comptime`, `static_assert`, Introspection)

This section embeds the complete V2 compile-time programming guide (introduced in `1.039-beta` and extended by generics, patterns and propagation in later phases). Windows x64 validated unless stated otherwise; macOS unsupported.

**Status:** implemented and validated on Windows x64 in `1.039-beta` (V2
Micro-Phase 12); generic `comptime` template support was extended and validated
in `1.047-beta` (Micro-Phase 13; see `docs/generics.md`). No Linux-specific
validation was performed for these phases; Linux and concurrency work was left
untouched, and macOS remains unsupported.

Nirqoba evaluates a checked, bounded subset of the language during compilation
through `comptime` functions, module-level `const` declarations, `static_assert`
checks and type-introspection builtins. Evaluation is deterministic, has no
access to host time, randomness, I/O, processes, files or the network, and
produces ordinary runtime values that are materialized by TIR lowering. There
is no unrestricted execution of external programs at compile time.

#### Syntax Summary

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

##### Compile-Time Functions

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

##### Generic Compile-Time Functions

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
  are supported (see `docs/patterns.md`). Methods cannot
  declare compile-time value parameters yet.

##### Constants and Lazy Evaluation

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

##### `static_assert`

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

##### Type Introspection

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

#### Compile-Time vs Runtime Separation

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

##### Ownership and Memory Model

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

#### Limits, Determinism, and Failure Handling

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

#### Compiler Architecture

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

#### Fixtures, Tests and Benchmark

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

#### Limitations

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
- Both Windows x64 and Linux x86_64 are validated for this phase; macOS is
  unsupported and not claimed.

---


<a id="part-3"></a>
## Part 3: Complete Primitive & Quantized Type System

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 2](#part-2) | [Next: Part 4: Variables, Mutability & `register`](#part-4)

Nirqoba `1.1-stable` features a strictly typed numeric hierarchy with **zero implicit numeric conversions**, arbitrary bit-width integers, IEEE floats, quantized ML floats, and 1.58-bit ternary values.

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

<a id="s7-4"></a>
### 7.4 Closures, Captures & Environment Lifetimes Reference (V2)

This section embeds the complete V2 closure capture and ownership reference (Micro-Phase 16, `1.064-beta`). Validated on Windows x64 and Linux x86_64 for the current release; macOS unsupported.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This document records the V2 Micro-Phase 16 closure semantics implemented for
`1.064-beta`: capture modes, environment ownership, escape rules, cleanup
guarantees, lowering details, diagnostics, tests and limitations.

#### Capture Modes

A closure that references a binding from an enclosing scope records a capture
during Sema. The capture mirrors the outer binding inside the closure body.

| Capture | When chosen | Ownership in the environment |
|---|---|---|
| Plain value | Immutable copyable value (for example `let` scalar or plain struct) | Stored by value; no teardown |
| Owned value / `Drop` | Non-mutable binding owning an allocation, owned text/array, or a value with a destructor | Transferred into the environment; the source slot is moved and cleared |
| Shared handle | `shared` allocation/pointer, or an aggregate containing one | Retained for the environment and released once when the environment dies |
| Mutable cell | A captured `var` (or a binding already boxed as a capture) | Shared heap cell created by `closure.alloc_cell`; the cell owns the payload cleanup |
| Nested capture | A closure inside another closure captures a binding held by the outer environment | The inner environment takes or retains the outer environment's field |

A `register` binding or a tracked `readonly` working value cannot be captured
at all. Capturing a `let` binding does not make it assignable inside the
closure; mutating it is still rejected as a mutation of an immutable binding.

#### Ownership and Cleanup

- By-value owned and `Drop` captures are moved out of the enclosing frame when
  the closure value is created. The outer binding is left moved, so later use
  is rejected as use-after-move instead of double-freeing.
- Synthesized `ClosureEnv_N` structs group the captures. For each non-cell
  capture that transfers ownership or retains a shared handle, the environment
  also stores a `__nrq_alive_<i>` liveness word.
- Returning, forwarding, or nesting a captured owned value moves it out of the
  environment and clears its liveness word. The environment destructor skips
  dead slots, so the new owner destroys the value exactly once.
- Mutable captures live in a closure cell allocated with `closure.alloc_cell`.
  The cell carries its payload's drop function, so normal scope exit, early
  return, `defer`, user `Drop`, `propagate`, and `attempt` cleanup destroy the
  payload once and in LIFO order with the surrounding scope.
- Shared captures retain the allocation for the environment and release that
  reference once when the environment is destroyed. Captured objects stay live
  across garbage collections while the closure is reachable.
- Escaping environments and cells are finalized through the existing GC
  finalizer path. CDMM arena/pool allocations register the synthesized
  environment/cell destructor directly instead of also registering per-field
  teardowns, avoiding duplicate destruction.

#### Escape and Lifetime Rules

A closure that captures borrowed references (`borrowed`/`readonly T&`), a
`manual` allocation, or arena-bound storage is non-escaping. It may be bound
locally and invoked while the defining scope is alive, but it cannot:

- be returned from a function;
- be stored in a struct field, array element, tuple, or shared capture cell;
- cross a function-call boundary as a closure argument.

Escape analysis looks through named bindings, conditionals, casts, `readonly`
and `propagate` wrappers, `match` arms, and `attempt` resolve/fallback blocks.
Only owned, shared, or plain value captures may outlive the defining scope.
Existing move and use-after-move checks still reject use of a captured value
whose allocation was already transferred or released.

#### Compiler Architecture

- **Frontend AST (`Ast.h`)**: captures carry non-escaping metadata and reason
  text used by diagnostics.
- **Sema (`TypeChecker.cpp`, `SymbolTable.h`)**:
  - `lookup_symbol_or_capture` classifies capture ownership, records escape
    restrictions, and mirrors outer state for nested closures.
  - `check_closure` isolates function-scoped checker state (loops, labels,
    attempt groups, expected types, borrows) while preserving captures recorded
    for outer closures during nested checking.
  - Closure body rewriting preserves ownership-transfer and shared annotations
    on rewritten capture accesses.
  - Environment structs include `__nrq_alive_<i>` fields only for owned/shared
    by-value captures.
  - `check_return`, assignment, struct initialization and calls enforce the
    escape rules using `closure_escape_reason`.
- **TIR (`Builder.cpp`)**: allocates cells with payload drop callees, writes
  and clears environment liveness words, transfers captures out of outer
  environments during nested closure creation, and clears liveness when a
  capture is moved through member access. Synthesized cell drop functions
  dispatch to the payload's existing teardown.
- **Lowering (`TirToMlir.cpp`)**: registers environment and cell destructors as
  GC finalizers or arena/pool drop callbacks using the existing allocation
  strategies. No public ABI or runtime function signature changed.

There is no per-closure reference count and no new runtime allocation scheme:
environments and cells use the existing CDMM/GC allocation paths, and escape
safety is enforced at compile time.

#### Diagnostics

| Code | Meaning |
|---|---|
| `NRQ3043` | Capture mode is not capturable (`register` binding, tracked working value) |
| `NRQ3044` | Non-escaping capture leaves its defining scope through return, storage, assignment or call boundary |
| `NRQ3033` | Existing use-after-move/deallocated-allocation diagnostic, including uses through captures |

Diagnostics point at the capture declaration or the escaping expression,
depending on the rule.

#### Tests

- **Unit tests** (`tests/unit/sema_test.cpp`): wrapper escape through `match`,
  call-argument escape through a named binding, struct-field storage escape,
  and returning an owned capture by value.
- **Positive fixtures**:
  `closure_capture_return_transfer` (owned capture returned and nested capture
  provenance, exactly-once drops) and `closure_capture_forward_resource`
  (owned resource forwarded to an owning parameter).
- **Negative fixtures**:
  `closure_capture_match_escape`, `closure_capture_call_escape`,
  `closure_capture_struct_storage_escape`, and
  `closure_capture_arena_name_escape`.
- **Memory-model fixtures**:
  `closure_nested_capture_drop`, `closure_cell_capture_drop`, and
  `closure_shared_capture_retain`.
- **Windows x64 validation**: full fixture suite `1,384` total, `1,382` passed,
  `0` failed, `2` skipped (pre-existing PGO profile-runtime fixtures). Unit suite
  `857` total, `856` passed; the one failure is the pre-existing
  `ProcessRuntimeTest.RunsExecutableCapturesOutputAndWorkingDirectory` cwd test,
  which is affected by the host `pwd` executable and does not exercise closures.
  Build succeeds with the runtime parity check (`435` invariant checks present
  in both configurations).

#### Benchmark

`benchmarks/closure/` measures three immutable value captures and one mutable
cell capture invoked four times per iteration over 200,000 iterations
(800,000 invocations), compared with a hand-written baseline that passes the
captured values explicitly. Recorded `1.064-beta` medians over 7 runs on
`Windows-11-10.0.26300-SP0`, `-O2`:

| Metric | Closure workload | Direct baseline |
|---|---:|---:|
| Compile time (median) | 180.578 ms | 155.037 ms |
| Compile delta | +25.541 ms (`1.1647x`) | - |
| Executable size | 207,872 bytes | 122,368 bytes (`1.6987x`) |
| Runtime (median) | 4,600,602 cycles | 2,754,901 cycles |
| Cycles per invocation | 5.7508 | 3.4436 |
| Deterministic checksum | 31,962 | 31,962 |

The checksum matches across all runs and both sources. These numbers reflect
this specific capture/invocation workload and compiler build; no universal
closure cost or speedup is claimed.

#### Limitations

- Escape rules are conservative: a closure with any borrowed, manual, or
  arena-bound capture is rejected at every escaping boundary even if a
  particular later invocation could be proven bounded. Local invocation and
  local binding remain allowed.
- Mutable captures share one cell; thread-safety and cross-thread sharing are
  outside this phase (Linux/concurrency work was intentionally not modified).
- GC-managed environment/cell teardown timing follows the existing collector
  and finalizer behavior; deterministic destruction on scope exit applies to
  the existing CDMM stack/arena/pool paths.
- Validation for the current release covers Windows x64 and Linux x86_64. The
  original `1.064-beta` phase validated Windows x64 only; macOS has no
  implementation.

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

<a id="s11-4"></a>
### 11.4 Pattern Matching & Destructuring Reference (V2)

This section embeds the complete V2 pattern matching and destructuring reference (Micro-Phases 11–14, `1.035-beta` → `1.055-beta`): unified patterns, ranges, OR, rest, guards, match statements, `is` tests, reference-aware patterns, destructuring declarations, exhaustiveness and ownership.

**Status:** implemented in `1.051-beta` (V2 Micro-Phase 14, extending V2
Micro-Phase 11) and validated on Windows x64 and Linux x86_64 for the current
release. macOS remains unsupported.

Nirqoba uses one recursive pattern syntax across `switch`, `match`
expressions, `match` statements, `is` tests, and `let`/`var` destructuring.
Patterns are type-checked, inferred from the subject, and lowered directly
into TIR branch tests and projections with no pattern runtime library.

#### Pattern Forms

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

##### Array rest positioning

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

#### Statements and Expressions

##### `switch`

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

##### `match` expression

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

##### `match` statement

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

##### Type tests with `is`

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

##### Reference-aware patterns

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

##### Destructuring declarations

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

#### Exhaustiveness, Ordering, and Diagnostics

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

#### Ownership and Lifetimes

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

#### Compile-Time Evaluation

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

#### Compiler Architecture and Lowering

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

#### Fixtures and Benchmarks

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

#### Limitations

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
- Both Windows x64 and Linux x86_64 are validated for this phase; macOS
  pattern-matching validation is not claimed.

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
InterfaceDecl   ::= Visibility? 'interface' Identifier GenericParams? (':' SuperInterface (',' SuperInterface)*)? '{' InterfaceMember* '}'
InterfaceMember ::= 'type' Identifier ';' | MethodSig ('{' Block '}')?
ImplBlock       ::= 'impl' GenericParams? InterfaceType 'for' TargetType WhereClause? '{' ImplMember* '}'
ImplMember      ::= 'type' Identifier '=' Type ';' | MethodDecl
```

- Interfaces support generic parameters (`interface Into<T> { T function into(); }`).
- A single type may implement multiple concrete instantiations of a generic interface (`impl Into<int> for Meters`, `impl Into<double> for Meters`).
- Assigning a concrete value to an interface binding (`let Into<int> x = m;`) packages the value with the exact vtable for that `impl`.
- `type Item;` declares an **associated type**. An implementation must bind it (`type Item = int;`), and methods may use `Item`, `Self::Item`, `Interface::Item` or a projection such as `Container::Item`. Projections are resolved from the implementation's binding during checking, generic instantiation and lowering.
- `interface Growable : Container, Named { ... }` **composes** superinterfaces. The flattened contract places inherited methods and associated types before the interface's own; a subinterface value upcasts by vtable prefix. An `impl Growable for T` supplies the flattened contract (missing inherited methods are diagnosed; defaults may fill them) and binds inherited associated types, which must agree with any direct superinterface impl for the same target.
- An interface method may carry a **default body** (`Item function first() { return self.get(0); }`). The default is materialized for an impl that omits the method, with associated types substituted; an impl method of the same name overrides it.
- `where` bounds accept associated-type equality constraints: `where C: Container<Item = int>` and generic-interface combinations such as `where P: Producer<T, Out = T>`. Resolution uses the unique bound that is most derived when nested; unrelated bounds providing the same method remain an ambiguity diagnostic.
- Dynamic interface values erase the concrete type. Calling a method whose parameter or return type is an associated-type projection through a dynamic interface value is rejected; call it through a generic bound (`where T: Container<Item = int>`) or on the concrete type.

```nirqoba
interface Container {
    type Item;
    int function count();
    Item function at(int index);
}

interface Growable : Container {
    void function push(Container::Item value);
    Item function first() { return self.at(0); }
}

struct Range {
    public int start;
    public int length;
}

impl Container for Range {
    type Item = int;
    int function count() { return self.length; }
    int function at(int index) { return self.start + index; }
}

impl Growable for Range {
    type Item = int;
    int function count() { return self.length; }
    int function at(int index) { return self.start + index; }
    void function push(int value) { self.start = value; }
}

int function sum<S>(S sequence) where S: Container<Item = int> {
    var int total = 0;
    var int i = 0;
    while (i < sequence.count()) {
        total = total + sequence.at(i);
        i = i + 1;
    }
    return total;
}
```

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

<a id="s12-5"></a>
### 12.5 Generic Programming Reference (V2)

This section embeds the complete V2 generic programming guide (Micro-Phases 13–14, `1.047-beta` → `1.051-beta`): declarations, aliases, value parameters, inference, overload resolution, impl method selection, generic comptime templates, ownership and cross-module rules.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

**Status:** implemented in `1.047-beta` (V2 Micro-Phase 13) and validated on
Windows x64 and Linux x86_64 for the current release; macOS validation is not
claimed.

This guide covers generic functions, structs, enums, classes, interfaces and
`impl` blocks, generic type aliases, generic methods, compile-time value
parameters, type inference, deterministic overload resolution, generic
compile-time evaluation, cross-module behavior, ownership, diagnostics, tests
and limitations. See `docs/SYNTAX_GUIDELINES.md` part 12 for the surrounding
interface/`impl`/`Drop` syntax and `docs/comptime.md` for compile-time rules.

#### Syntax

```nrqba
// Type parameters, in any order, on functions, structs, enums, classes,
// interfaces, impl blocks, methods and type aliases.
struct Box<T> {
    T value;
}

enum Maybe<T> {
    Some(T),
    None
}

// Compile-time value parameters are non-negative integer constants.
T function first<T, const N: int>(T[N] values) {
    return values[0];
}

// Type and value parameters may be interleaved; calls follow declared order.
T function middle<const N: int, T>(T[N] values) {
    return values[N / 2];
}

// Bounds use `where` and may combine interfaces with `+`.
T function reveal<T>(T value) where T: Describable + Sized {
    print(value.label());
    print(value.size());
    return value;
}

// Aggregate bounds follow the generic parameter list, before `{`.
struct Pair<T> where T: Describable {
    T first;
    T second;
}

// Generic type aliases are transparent.
type Single<T> = Box<T>;
type PairOf<T, U> = Box<T>;
```

Generic `impl` blocks may target generic structs or enums, implement a generic
interface template, and add bounds that are stricter than the target's own
bounds:

```nrqba
interface Into<T> {
    T function into(T fallback);
}

impl<T> Into<T> for Box<T> {
    T function into(T fallback) {
        return self.value;
    }
}

interface Describable { string function label(); }
interface Sized { int function size(); }

impl<T> Describable for Box<T> where T: Describable + Sized {
    string function label() {
        return self.value.label();
    }
}
```

A conditional generic `impl` is instantiated only when its concrete type
arguments satisfy its `where` bounds. A `Box<int>` can therefore remain a
valid value while having no `Describable` implementation.

##### Generic Methods

Methods (instance and static) may declare their own type parameters in
addition to the type arguments of their class or `impl`. The method's
parameters remain variables for call-site deduction.

```nrqba
class Box<T> {
    public T value;

    public function echo<U>(U value) -> U {
        return value;
    }

    public function first_with<U>(U other, T fallback) -> T {
        return fallback;
    }

    public static function pickup<U>(T stored, U other) -> U {
        return other;
    }
}
```

`async` generic functions and methods are rejected with focused diagnostics.

##### Type Aliases

`type Name<T, ...> = TargetType;` declares a transparent generic alias:

- Aliases expand during type resolution and do not create a distinct runtime
  type; an alias-of-an-alias and a concrete instantiation of an alias resolve to
  the same underlying concrete type.
- Module-qualified aliases (`alpha.Pair<int>`) work through imports.
- Alias arity, missing arguments, private alias access and recursive alias
  definitions are diagnosed.
- Value parameters are not accepted on type aliases.

#### Inference and Explicit Arguments

When a generic function or method call omits type arguments, each argument is
checked once and unified against the declaration pattern, including nested
generic structs, references, fixed arrays and value-parameter array lengths.
A type parameter that appears only in the result can be deduced from the
expected result type (`let int sum = zero();`). Explicit arguments pin the
instantiation and are still arity/kind validated.

Generic functions with compile-time value parameters must spell every generic
argument at runtime call sites (`first<int, 3>(numbers)`). Type arguments for
templates without value parameters may be inferred (`identity(7)`) unless an
inference conflict or unresolved parameter is reported.

#### Deterministic Overload Resolution

Same-named runtime generic function templates form an overload set. Resolution
is deterministic and has no declaration-order tie-break:

1. Templates are filtered by generic arity/kind and argument shape. Generic
   argument order and type/value kinds must match the declaration.
2. Templates that are alpha-equivalent after renaming type parameters are
   duplicates, not overloads, and are rejected (`generic function 'name' is
   already defined`).
3. Generic `comptime` templates do not form overload sets
   (`generic comptime function 'name' cannot be overloaded`), and a generic
   function cannot share its name with an ordinary function in the same scope.
4. `where` bounds are verified per candidate. Among viable candidates, the one
   with the most `where` constraints wins. Two viable candidates with the same
   count are ambiguous (`call to generic function 'name' is ambiguous: N
   overloads match these arguments equally well ...`).
5. If every candidate fails, the diagnostic names the overload set (`no
   overload of generic function 'name' matches these arguments: ...`). A single
   failed candidate keeps its focused bound or type diagnostic.

`public` overloads are exported together. Selective import
`import module.name;` copies every public overload under the bare name and
excludes private overloads; conflicting imported/declared names are diagnosed
instead of silently shadowing.

##### Impl Method Selection

When a method call on a value has an expected destination type and more than
one `impl` provides that method name, the impl whose return type matches the
destination is selected before the type's plain method table. Impls are sorted
by interface name, so selection is deterministic. Two impls matching the same
return type produce an ambiguity diagnostic that lists the impls in sorted
order. Applicable conditional generic impl templates are instantiated in sorted
interface-name then source-line order; duplicate concrete impls are diagnosed
once, and later declarations deterministically win during cloning.

#### Generic Compile-Time Functions

`comptime` free functions may declare type parameters and non-negative `int`
value parameters interleaved as `<T, const N: int>`. The evaluator interprets
each template for concrete arguments and caches one concrete clone per argument
set (bounded at 1,024 instances per evaluation). Explicit type arguments,
inferred type arguments from arguments/expected results, bounds checks,
module-qualified calls and value-parameter substitution are supported.

Unsupported forms are diagnosed instead of folded: negative or non-constant
value arguments, wrong generic arity, type/value kind mismatches, omitted value
parameters, unsatisfied bounds, unresolved inference, calling a runtime generic
template at compile time and calling a generic comptime template at runtime.
Generic `comptime` methods are not supported, and generic `comptime` templates
cannot be overloaded.

#### Ownership, Lifetimes and Monomorphization

Generic declarations are specialized into concrete declarations per argument
set; no runtime type-erasure dispatch or hidden allocation is added for
ordinary generic calls. Interface coercion still uses the existing vtable path
when a value is converted to an interface type.

Specialization substitutes both type and value arguments, including symbolic
array lengths and qualifiers on references/resource types. Ownership and
borrow rules run against concrete parameter types, so moves, borrows, `Drop`,
HMMM/CDMM field walks, `drop.in_place<T>`, `managed<T>` allocations, owned
strings and destructor order behave the same as for hand-written concrete code:

- `impl<T> Drop for Holder<T>` runs before the CDMM field walk, and generic
  locals are dropped in reverse declaration order.
- Generic functions taking or returning owned generic aggregates preserve
  single-owner cleanup; owned text fields are released once.
- Generic structs with managed references allocate and release through the GC
  runtime without special-casing the generic instance.

Monomorphization and recursive instantiation are bounded. Polymorphic
recursion that keeps growing a type argument or exceeds the instantiation
guard produces a diagnostic instead of exhausting the compiler. Identical
argument sets reuse the same cached instance/symbol, avoiding duplicate
specializations.

#### Cross-Module Behavior

- Imported generic structs, enums, classes, aliases, interfaces and functions
  resolve through module qualification and same-name modules; module aliasing
  works.
- Private generic functions, structs, enums and aliases are rejected with
  focused visibility diagnostics. Public generic declarations and all public
  overloads are visible to importers.
- Generic enum/struct patterns match both bare and qualified names across
  modules, including nested generic payloads.
- A parameter named like an imported module still allows a module-qualified
  generic call with explicit type arguments (`list.list_grow<T>(list)` inside
  `list_push<T>`); explicit arguments are not reclassified as method arguments
  when the dotted callee resolves to a generic function.

#### Diagnostics

Focused errors cover unsatisfied/unknown/duplicate bounds, invalid bound names,
type/value argument arity and kind mismatches, negative/non-constant value
arguments, omitted value arguments, duplicate/shadowed value parameters,
symbolic array length mismatches or unresolved lengths, inference conflicts and
unresolved inference, type-alias arity/cycles/visibility, generic method
ownership/arity/shadowing, `async` generic rejection, polymorphic recursion,
duplicate/non-overloadable generic declarations, no matching overload,
ambiguous overloads, impl ambiguity, private imports and selective-import
conflicts. The full list is exercised by the negative fixtures below.

#### Tests and Validation

- **Unit tests:** 10 new Sema/evaluator tests covering qualifier-preserving
  substitution, type aliases, compound/aggregate bounds, generic impl interface
  templates and enum targets, call-site inference, generic methods, value
  parameters/symbolic array lengths, overloads and generic comptime templates.
  Unit suite: `846/846` passed.
- **Positive fixtures (26):** `comptime_generic_function`,
  `comptime_generic_multi_module`, `generic_compound_bounds`,
  `generic_conditional_impl`, `generic_cross_module_ownership`,
  `generic_function_inference`, `generic_function_inference_ownership`,
  `generic_impl_concrete_enum`, `generic_impl_enum_target`,
  `generic_impl_interface_template`, `generic_interface_qualified_shapes`,
  `generic_method_bounds`, `generic_method_level`,
  `generic_method_ownership`, `generic_module_name_shadowing`,
  `generic_nested_cross_module_types`, `generic_overload_multi_module`,
  `generic_overload_selective_import`, `generic_overload_specialization`,
  `generic_overload_value_parameters`, `generic_readonly_operations`,
  `generic_same_name_modules`, `generic_type_alias`,
  `generic_type_alias_modules`, `generic_value_parameters`,
  `generic_value_parameters_multi_module`.
- **Negative fixtures (56):** cover compile-time generic arguments/bounds/
  inference/value parameters/runtime-call boundaries; aggregate duplicate and
  unknown bounds; async generic classes/methods; compound/enum/struct/function/
  method bound violations; cross-module private generic structs/enums; inference
  conflicts, shapes and unresolved parameters; conditional impl bounds;
  interface template argument/arity/duplicate/missing-method/signature checks;
  method duplicate parameters, owner shadowing and polymorphic recursion; overload
  ambiguity, bound failure, comptime rejection, conflicts with functions,
  duplicates, no match, private imports and selective conflicts; symbolic array
  local/value length errors; type alias arity/missing arguments/private/recursive
  errors; value argument kind/negative/non-constant/omitted/arity/duplicate/
  shadow errors.
- **Memory-model fixtures (3):** `generic_drop_order` (reverse generic struct
  drop order), `generic_owned_text_cleanup` (owned text fields dropped once) and
  `generic_managed_allocation` (managed generic array allocation and GC cleanup).
- **Full validation:** the integration and memory-model suites cover this
  phase on Windows x64 and Linux x86_64 for the current release; macOS was not
  validated.

#### Benchmark

`benchmarks/generics/` compares a generic-heavy workload (16 record types implementing
`Score`, one `Box<T>`, and four generic function templates including an
overloaded `pick` pair) against a hand-written concrete baseline performing the
same 200,000-iteration runtime loop modulo `1,000,003`.

Recorded `1.047-beta` medians (`benchmarks/generics/results.json`):

| Metric | Generic | Baseline | Notes |
|---|---:|---:|---|
| Compile time | 247.037 ms | 213.338 ms | `+33.699 ms`, `1.1580x` median |
| Executable size | 122,880 bytes | 122,880 bytes | `1.0x` |
| Runtime cycles | 7,789,403 | 7,816,782 | Same deterministic checksum `93822` |

All compile/runtime samples and min/max values are kept in
`benchmarks/generics/results.json`. The workload demonstrates deterministic
monomorphization for this case; no universal compile-time or runtime speedup is
claimed. Runtime medians are within scheduling noise.

#### Limitations

- Overload ranking uses the count of `where` constraints, not a partial order
  over bound specificity; equal counts are ambiguous.
- Generic `comptime` functions and ordinary/generic functions do not mix in
  overload sets; duplicate/conflicting names are rejected.
- Impl selection uses expected return type plus sorted interface-name order;
  there is no explicit user disambiguation syntax for two matching impls.
- Compile-time value parameters (`const N: int`) are accepted on generic free
  functions only, not on methods, structs, classes, enums, interfaces or type
  aliases. Runtime value-generic calls must spell every generic argument, and
  runtime value-generic recursion is monomorphized eagerly.
- Generic methods cannot be `async`, cannot declare value parameters and cannot
  shadow their owner's type parameters.
- Type aliases are transparent only; specialization attributes beyond
  deterministic overload sets and conditional `impl` bounds are not available.
  Associated types and interface composition are supported as described in 12.2.
- Dynamic interface values cannot call methods whose parameters or return type
  are associated-type projections; use a generic bound or the concrete type.
- A subinterface `impl` supplies the flattened contract: inherited methods must
  be implemented unless a default fills them, inherited associated types must be
  re-bound, and a binding must agree with a direct superinterface `impl` for the
  same target.
- Generic `comptime` methods are not supported, and generic `comptime`
  templates cannot be overloaded.
- Both Windows x64 and Linux x86_64 are validated for this phase; macOS remains
  unsupported.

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

<a id="s13-5"></a>
### 13.5 Explicit Error Propagation Reference (V2)

This section embeds the full reference for the `propagate` operator (Micro-Phase 14, `1.055-beta`), including Result and Option propagation, `Into` error conversion, scope rules, diagnostics and migration from `?`.

This document is the design record for Project Nirqoba V2 Micro-Phase 14,
released in `1.055-beta`. It specifies the `propagate` construct before its
implementation and defines the compatibility boundary with postfix `?`.

#### 1. Audit of the Existing Error Channel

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

#### 2. Keyword Evaluation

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

#### 3. Syntax and Grammar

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

#### 4. Semantics

##### 4.1 Result propagation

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

##### 4.2 Error conversion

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

##### 4.3 Option propagation

For `propagate expr` where `expr : Option<T>`:

- The enclosing function must return an `Option<U>`.
- `Some(payload)` yields `payload : T`.
- `None` leaves every enclosing scope with full cleanup, then returns
  `Option.None`.
- There is no error value to convert, so `Into` is not consulted. Propagating a
  `Result` inside an `Option`-returning function, or an `Option` inside a
  `Result`-returning function, is rejected with a focused diagnostic.

##### 4.4 Function boundaries and nested scopes

Propagation always targets the **enclosing function**, never a nested block,
loop, `attempt` handler, closure body or `fetch_error` arm. Inside a nested
block, loop iteration, `if` branch, or `match` arm, the same cleanup path runs
for all scopes from the innermost one out to the function's top-level scope. A
`propagate` inside an `attempt` block returns from the function rather than
resolving the attempt; local recovery should use `fallback`/`resolve`/arm
routing instead. `defer` runs on both the success and failure paths exactly as
for `return`.

##### 4.5 Generic and compile-time behavior

- Generic functions may use `propagate`; monomorphization clones the
  `PropagateExpr` with its operand and preserves any resolved conversion symbol.
- The construct is checked during ordinary semantic analysis for every generic
  instance, so invalid operand types, mismatched return channels and missing
  conversions are reported on the concrete instance.
- `propagate` is a run-time early return. It is not evaluated at compile time:
  using it inside a `comptime` function or a constant initializer produces a
  clear compile-time diagnostic instead of a silent fallback.

#### 5. Invalid Propagation Diagnostics

The checker reports:

- non-`Result`/non-`Option` operand;
- a `Result` propagated from an `Option`-returning or non-generic-returning
  function (and the symmetric `Option`/`Result` cases);
- incompatible error types with the required `Into<T>` implementation;
- ambiguous `Into` conversions;
- non-call/non-binding operands whose ownership cannot be tracked safely;
- use in a `comptime` function.

#### 6. Compatibility and Migration from `?`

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

#### 7. Ownership and Cleanup Guarantees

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

<a id="s14-5"></a>
### 14.5 Source-Aware `readonly T&` & Tracked Working Values (V2)

This section embeds the complete reference for source-aware `readonly T&` borrows and tracked working values (Micro-Phase 10, `1.029-beta`), including syntax, copy-on-write/conflict semantics, compile-time rules, diagnostics, tests, benchmarks and limitations.

**Status:** implemented in `1.029-beta` and validated on Windows x64 and Linux
x86_64 for the current release. The runtime source is portable C++ and is
listed for both Windows and Linux builds; macOS is unsupported.

Source-aware readonly adds two related tools:

1. `readonly T&` is a zero-copy, non-owning, read-only borrow of a local value.
2. `T working = readonly source` is an independently mutable, tracked working
   value. It shares the source's bytes until the first local write, then uses
   copy-on-write (COW) and reports source conflicts.

It works independently of the concurrency runtime and does not change
existing ownership, HMMM/CDMM cleanup or concurrency behavior.

#### Syntax

##### Read-only borrow

```nrqba
var Point p = Point { x: 1, y: 2 };
readonly Point& view = p;       // view is bound to p for this scope
print(view.x);                  // reads go straight to p
p.x = 5;
print(view.x);                  // 5: no copy was made

int function read_point(readonly Point& value) {
    return value.x;
}
print(read_point(view));        // pass an existing readonly reference
print(read_point(&p));          // or pass &source when no working shares p
```

`readonly T&` takes no ownership. It cannot mutate the source, cannot be
reassigned to another source, and cannot be returned from a function. It is
allowed as a local declaration type and as a function parameter type. Element
indexing works for `readonly T[N]&` with the existing bounds check.

##### Tracked working value

```nrqba
var Point source = Point { x: 1, y: 2 };
Point working = readonly source;        // type-first form
// var Point working = readonly source; // explicit var form
print(working.x);                       // reads source bytes directly
print(working.hasChanges());             // false
working.x = 9;                          // first write copies lazily
print(working.hasChanges());             // true
print(source.x);                        // still 1
print(working.commit());                // true: copies back to source
print(source.x);                        // 9
```

The initializer `readonly source` is valid only in a declaration. The source
must be a mutable local `var` binding and cannot itself be a tracked working
value.

##### Supported and unsupported types

Supported tracked types are plain value types:

- scalar values (integers, unsigned integers, floats, `bool`, `char`)
- enums
- fixed arrays (including nested fixed arrays)
- tuples
- structs whose fields are recursively supported plain values
- non-owned `string` values

Unsupported tracked types are rejected at compile time with a clear
diagnostic: dynamic arrays and owned arrays, ADTs/enums with owning payloads,
owned/shared/borrowed pointers, tasks, channels and function values. Owned
resources with `Drop` behavior are not trackable.

Nested structs, fixed arrays, tuples and strings can all be read and mutated
through a working value. Mutating a nested field, array element or tuple
element copies the whole working value on the first write.

#### Tracked Working Semantics

Every tracked working value has a hidden compiler-managed handle:

```text
{ source_ptr, source_version*, baseline_version, owned_ptr, size, dirty }
```

The source has a hidden per-source `uint64` version slot. Direct writes to a
source local (assignment, compound assignment, increment/decrement, nested
element/field assignment) increment that version.

| Operation | Clean working value | Locally modified working value | Result |
|---|---|---|---|
| Read | Reads source bytes live | Reads private COW bytes | No copy |
| `hasChanges()` | `false` | `true` | Returns dirty state |
| `updated()` | `true` only while the source version equals the baseline | `false` | True when clean and in sync |
| `update()` / `refresh()` | Pulls source state and resets the baseline; returns `true` | If the source changed, returns `false` and changes nothing; otherwise discards local changes and returns `true` | Conflict-safe refresh |
| `commit()` | Adopts the current source version; returns `true`; no copy | If the source changed since the copy-on-write baseline, returns `false` and changes nothing; otherwise copies working bytes to the source, increments the source version, frees the private copy and returns `true` | Conflict-safe write-back |
| `detach()` | Copies current bytes into a new plain `T` value, releases the handle and frees any private copy | Same | Consumes the working binding |

Other rules:

- A clean working value shares the source's live bytes. If the source changes
  while the working value is clean, reads immediately see the new value and
  `updated()` returns `false` until `refresh()`, `update()`, or `commit()`
  adopts the current source version.
- The first local write copies the current source bytes into private storage
  and adopts the current source version as its baseline. A source change made
  before the first write is therefore not a conflict; only changes after the
  copy-on-write baseline cause conflict.
- A successful `commit()` increments the source version. Other working values
  on the same source now report a conflict if they are dirty, and readonly
  views see the committed bytes immediately.
- `detach()` returns a plain value independent of the source. The working
  binding is consumed: any later use is a compile-time error. A detached value
  can be modified without tracking overhead.
- Handles are released deterministically on every scope exit, loop iteration,
  early return and `detach()`. `nrq_ro_live_handles()` and
  `nrq_ro_live_owned_bytes()` are runtime diagnostics used by tests and
  benchmarks; a clean working value contributes zero owned bytes.

#### Compile-Time Rules and Diagnostics

- Writing through a readonly reference is rejected: `cannot write through
  immutable borrowed pointer 'view'` (`NRQ3015`).
- Reassigning a readonly reference is rejected: `cannot reassign readonly
  reference 'view'; it is bound to its source for its whole scope` (`NRQ3014`).
- An immutable `let` source is rejected: `readonly source 'source' must be a
  mutable 'var' binding` (`NRQ3015`).
- A working value cannot be a source: `source 'first' is itself a tracked
  working value; detach it before using it as a readonly source` (`NRQ3015`).
- Unsupported tracked types report: `type '...' cannot be tracked as a
  readonly working value; plain value types ... are supported` (`NRQ3015`).
- Using `readonly source` outside a declaration reports: `'readonly source' is
  only valid as the initializer of a readonly reference or tracked working
  declaration` (`NRQ3015`).
- Using a working value after `detach()` reports: `working value 'work' was
  detached; assign the value returned by detach() before using it` (`NRQ3033`).
- Taking the address of a source while a working value shares it reports:
  `cannot take the address of 'source' while a tracked working value shares its
  storage` (`NRQ3015`). Address-taking is allowed again once the working
  binding's scope has exited.
- Tracking a source whose address was already taken reports: `cannot track
  'source' as a readonly working value because its address was taken earlier;
  create the working value before borrowing the source` (`NRQ3015`). Such a
  pointer alias could write to the source without bumping its hidden version.
- Calling `detach()` on a working binding declared outside a loop is rejected
  when the call is inside a loop: `cannot detach tracked working value '...'
  inside a loop; the loop could detach it more than once`. A working value
  declared and detached inside the same loop is allowed.
- A second `detach()` reports: `working value '...' was already detached; it
  cannot be used again` (`NRQ3033`). Branch merges conservatively OR-merge
  may-be-detached and address-taken state, so using a value after detaching it
  in one arm of an `if` is rejected.
- Capturing a tracked working value in a closure reports: `cannot capture
  tracked working value '...'; detach it to a plain value or pass a readonly
  reference to the closure instead` (`NRQ3015`). Capturing a readonly
  reference and dereferencing it in the closure remains supported.
- A readonly reference return type is rejected: `readonly reference return type
  'readonly T&' is not supported; ... cannot escape through a return`.
- Storing a readonly reference in a struct field is rejected: `'readonly T&' is
  only supported for local declarations and function parameters, not struct
  fields`.
- A working struct value does not expose user methods through the working
  binding in this phase; call plain value operations after `detach()` or use
  fields directly.

#### Compiler and Runtime Changes

- `compiler/lib/Frontend/Parser.cpp` parses `readonly T&` types and
  `readonly source` initializers.
- `compiler/lib/Sema/TypeChecker.cpp` checks trackability, source mutability,
  nested lvalue writes, readonly-reference mutation/reassignment, lifecycle
  use-after-detach and readonly parameters.
- `compiler/lib/TIR/Builder.cpp` emits hidden source-version and working-handle
  slots, source version bumps, handle cleanup, `readonly.*` operations, and
  protected address-of rules.
- `compiler/lib/Lowering/TirToMlir.cpp` maps `readonly.*` calls to the runtime
  `nrq_ro_*` ABI.
- `runtime/src/readonly.cpp` and
  `runtime/include/nirqoba/runtime/readonly.h` implement handle creation,
  shared reads, lazy copy-on-write, dirty/updated/conflict checks, refresh,
  commit, detach, destruction and diagnostic live counters.

Readonly references are tracked as borrowed, non-owning TIR values and are not
destroyed. Working values are plain values with a compiler-managed hidden
handle; no existing owned/shared resource is embedded in a working value.
HMMM/CDMM ownership is preserved.

#### Tests and Benchmarks

- Positive integration fixtures: `readonly_borrow`, `readonly_working_basic`,
  `readonly_working_nested`, `readonly_working_conflicts`,
  `readonly_working_lifecycle`, `readonly_working_details`.
- Negative fixtures: `readonly_borrow_field_mutation`,
  `readonly_borrow_index_mutation`, `readonly_borrow_reassign`,
  `readonly_expression_outside_declaration`, `readonly_return_type`,
  `readonly_working_address_of_source`,
  `readonly_working_alias_before_tracking`, `readonly_working_chained_source`,
  `readonly_working_closure_capture`, `readonly_working_detach_in_loop`,
  `readonly_working_detach_twice`, `readonly_working_source_immutable`,
  `readonly_working_struct_field`, `readonly_working_unsupported_type`,
  `readonly_working_use_after_detach`,
  `readonly_working_use_after_detach_branch`. On Windows all 6 positive, 16
  negative and 1 memory-model readonly fixtures passed (25/25 including two
  readonly-related MLIR cases).
- Memory-model fixture: `tests/memory_model/readonly_working_lifecycle`.
- Runtime unit tests: `tests/unit/readonly_runtime_test.cpp` (pointer sharing,
  lazy COW allocation, conflict behavior, detach, 1 MiB sharing/cleanup).
- Benchmark: `benchmarks/readonly/` (`main.nrqba`, `run_benchmark.py`,
  `results.json`, `README.md`). On the recorded Windows host, readonly borrow
  reads were `1.0162x` direct (same generated access; difference is run-to-run
  scheduling noise), clean working reads were `2.3340x` direct because each
  access resolves through the runtime handle, and 2,048-byte COW plus commit
  took `452.09` cycles per round. Clean owned bytes stayed `0`, peak COW owned
  bytes was exactly `2048`, and both live counters ended at `0`.

#### Limitations

- Tracking is limited to local mutable plain values. It does not cover globals,
  dynamic arrays, owned resources, pointers, ADTs, channels, tasks or function
  values.
- Working struct user methods are not dispatched through the working binding;
  fields, fixed arrays and tuples are supported directly.
- Tracking handles and source version slots are not synchronized for data races
  with concurrent threads. Do not share a working value or its source across
  threads without external synchronization; this phase is independent of the
  concurrency runtime.
- Readonly references cannot escape a function, and the source address cannot
  be taken while a working value shares its storage.
- Clean working reads pay a runtime read-pointer call per access; the compiler
  does not currently cache the resolved pointer in a local register across a
  loop.
- Tracking does not add structural sharing of nested subobjects or reference
  counting. Each working value has at most one private full-value copy, made
  lazily on first write.
- Both Windows x64 and Linux x86_64 are validated for this phase, with no
  cross-platform performance claim.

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

<a id="s16-5"></a>
### 16.5 Concurrency Runtime & Language Builtins Reference (V2)

This section embeds the complete V2 concurrency runtime and builtins reference (Micro-Phase 9, `1.025-beta`, hardened through `1.1-stable` and validated natively on Linux x86_64). It covers `thread.*`, `mutex.*`, `rwlock.*`, `condvar.*`, `sem.*`, `barrier.*`, `once.*`, `atomic.*`, `future.*`, `cancel.*`, `group.*`, the work-stealing scheduler, memory-management integration, deterministic shutdown, platform status and tests.

**Status:** implemented in `1.025-beta` and validated on Windows x64 and Linux
x86_64 for the current release. This phase adds runtime edge-case fixes plus
Linux filtered/timeout and stress test tooling, deadline-aware DNS resolution,
eager async-sync waiter pruning with complex-resource rollback capture, and
generation-safe tagged sync tokens. macOS has no native backend and is not
claimed. This document describes the runtime APIs, the language-level builtins,
the guarantees the implementations actually provide, and the remaining limits.

#### Overview

Nirqoba has two cooperating layers of concurrency:

1. **The existing coroutine task runtime** (`async`/`await`, `launch`,
   `task_scope`, `task.configure`, channels, async sync primitives), extended
   with a work-stealing worker pool, three scheduling priority lanes and task
   groups.
2. **Native concurrency primitives** exposed as `thread.*`, `mutex.*`,
   `rwlock.*`, `condvar.*`, `sem.*`, `barrier.*`, `once.*`, `atomic.*`,
   `future.*`, `cancel.*` and `group.*` builtins. These are ordinary runtime
   calls over C++20 `std::thread`, `std::mutex`, `std::condition_variable` and
   C++20 atomics; they do not depend on language-only wrappers.

All handles are opaque values (`ptr byte` in the type checker, or inferred
with `let h = ...;`). Native sync, future, cancel and thread handles are
generation tokens into runtime registries, not raw pointers to OS resources.
A stale, already-retired token is diagnosed with a runtime fatal error instead
of being dereferenced. Program code normally calls the matching destroy/join
function, but runtime shutdown also retires every live handle deterministically.

#### Native Threads (`thread.*`)

A thread runs an ordinary C-ABI entry function on its own OS thread. The
runtime wrapper calls `nrq_gc_mutator_enter()` before the body and
`nrq_gc_mutator_leave()` after it, so a Nirqoba thread body can allocate and
publish managed values through the existing collector mutator registry with no
per-object registration or extra header.

- `thread.spawn(fn ...)` returns a thread handle (or a null handle when the OS
  refuses to create the thread). A capture-free `fn() -> void` lowers to the
  no-argument entry form; a `fn(value: int) -> void` body receives its integer
  argument.
- `thread.join(handle)` waits for the thread to finish, then retires the handle.
  Joining the current thread, joining twice, or joining a detached handle is a
  runtime fatal error.
- `thread.detach(handle)` releases the handle without waiting; the detached OS
  thread owns itself and is reclaimed when its body returns. Detaching twice or
  detaching a joined handle is a runtime fatal error.
- `thread.is_finished(handle)` is non-blocking.
- `thread.id(handle)` and `thread.current_id()` return process-unique positive
  identities that are never reused. `thread.id` on a retired handle is fatal.
- `thread.hardware_concurrency()` reports the OS-reported CPU count.
- `thread.sleep_ms(ms)` blocks without polling (negative values act as zero);
  `thread.yield()` offers the remainder of the time slice.
- `thread.live_count()` counts registered threads (running or
  finished-but-unjoined) for diagnostics.

#### Synchronization Primitives

Every blocking primitive parks on a condition variable; none spins, polls or
busy-waits. Every token is validated on every operation, and destroying a
resource that is still in use is a fatal error rather than a use-after-free.
An operation that looked up a resource just before a concurrent destroy still
observes the destroyed state under the resource lock and reports the same fatal
error, including notifiers and read-only queries.

##### Mutex (`mutex.*`)

Exclusive, non-recursive, owner-checked. `mutex.create`, `mutex.lock`,
`mutex.try_lock` (bool), `mutex.lock_for(handle, ms)` (bool; negative waits
without a deadline), `mutex.unlock`, `mutex.is_locked` (bool), `mutex.destroy`.
Re-locking from the thread that already holds the mutex is a fatal error.
Destroy rejects a mutex that is still locked or has an acquirer blocked in
`lock`/`lock_for`, including an acquirer woken by an unlock but not yet resumed.

##### Read-write lock (`rwlock.*`)

Shared readers, exclusive writer, writer-preferring so waiting writers are not
starved by new readers. Non-recursive and not upgradable. `rwlock.create`,
`rwlock.read_lock`, `rwlock.try_read_lock`, `rwlock.read_lock_for`,
`rwlock.write_lock`, `rwlock.try_write_lock`, `rwlock.write_lock_for`,
`rwlock.read_unlock`, `rwlock.write_unlock`, `rwlock.destroy`. Destroy rejects
a lock that is held or has a waiting reader or writer, including waiters woken
by an unlock but not yet resumed.

##### Condition variable (`condvar.*`)

`condvar.create`, `condvar.wait(cond, mutex)`,
`condvar.wait_for(cond, mutex, ms)` (returns `true` when notified before the
deadline, `false` on timeout; negative waits without a deadline),
`condvar.notify_one` (wakes exactly one waiter), `condvar.notify_all`,
`condvar.destroy`. The mutex must be held by the waiting caller; `wait`
atomically releases it and reacquires it before returning. Notifiers do not
need to hold the associated mutex, and a notification that races with a
waiter's deadline is forwarded rather than lost while the deadline still wins
for the timed-out waiter. Spurious wakeups are permitted, so callers re-check
their predicate in a loop.

##### Semaphore (`sem.*`)

Counting semaphore. `sem.create(permits)` (non-negative), `sem.acquire`,
`sem.try_acquire` (bool), `sem.acquire_for(handle, ms)` (bool; negative waits
without a deadline), `sem.release`, `sem.count`, `sem.destroy`. Acquiring
blocks only while the count is zero. Destroying a semaphore while an acquirer
is parked is a fatal error, like destroying any other synchronization object
that is still in use.

##### Barrier (`barrier.*`)

`barrier.create(parties)` (`parties >= 1`), `barrier.wait` (returns `true` for
the one thread whose arrival tripped the barrier, `false` for the rest),
`barrier.parties`, `barrier.destroy`. The barrier is reusable across
generations: every generation releases all parties together.

##### One-time initialization (`once.*`)

`once.create`, `once.enter` (returns `true` for exactly one caller, which must
then call `once.finish`; other callers block until that happens),
`once.is_done`, `once.finish`, `once.destroy`.

#### Atomics (`atomic.*`)

Operations work on aligned 1-, 2-, 4- or 8-byte integer/char storage through a
pointer. Memory orderings use the same numeric values as the runtime enum:
`relaxed=0, consume=1, acquire=2, release=3, acq_rel=4, seq_cst=5`; `consume`
is accepted and treated as `acquire`. Invalid widths, misalignment, null
addresses and invalid orderings are runtime fatal errors.

- `atomic.load(address, order)` and `atomic.store(address, value, order)`.
- `atomic.exchange(address, value, order)`.
- `atomic.compare_exchange(address, expected, desired, success_order,
  failure_order)` returns the value observed; the exchange happened exactly
  when the returned raw bits equal `expected`. The failure ordering may not be
  release/acq_rel or stronger than the success ordering.
- `atomic.fetch_add`, `fetch_sub`, `fetch_and`, `fetch_or`, `fetch_xor` each
  return the previous value.
- `atomic.is_lock_free(width)` reports the truth for the running machine;
  on x86-64 Windows and Linux 1/2/4/8-byte operations are lock-free.
- `atomic.fence(order)` orders memory without touching a location.

Modifying operations return raw zero-extended bits in the runtime C ABI; the
language-level result keeps the width of the addressed location. Lock-freedom
is a property of the target, not a promise of this layer, and the runtime does
not claim lock-freedom for anything it cannot verify with `is_lock_free`.

#### Futures and Cancellation Tokens

##### One-shot futures (`future.*`)

A future starts pending and is settled exactly once: `future.complete(f, value)`,
`future.fail(f, code)` or `future.cancel(f)`. The first settle wins and returns
`true`; later attempts return `false` and change nothing. Status values match
the runtime constants: `0` pending, `1` completed, `2` failed, `3` cancelled.
`future.wait(f, timeout_ms)` returns the observed status (`0` on timeout);
`future.get(f)` blocks and returns the result (`0` for failed or cancelled).
`future.is_ready`, `future.status`, `future.error` and `future.live_count`
complete the surface.

`future.then(f, fn(value: int) -> void { ... })` registers a continuation that
runs exactly once when the future settles: on the settling thread, or
immediately on the registering thread when the future is already settled. A
failed or cancelled future passes `0`. Only the most recently registered
pending callback is kept; registering replaces the previous one. A continuation
must not destroy the future from inside the callback. Destroying a pending
future or one with blocked waiters is a fatal error; settle or cancel it first.
Destroy waits for a continuation already running on another thread to finish
before returning.

##### Cooperative cancellation tokens (`cancel.*`)

A token carries one monotonic bit. `cancel.create`, `cancel.cancel` (idempotent;
returns `true` only for the call that performed the cancellation),
`cancel.is_cancelled`, `cancel.wait(token, timeout_ms)` (`true` when cancelled,
`false` on timeout; negative waits without a deadline),
`cancel.on_cancel(token, fn() -> void { ... })`, `cancel.destroy` and
`cancel.live_count`.

`cancel.on_cancel` registers a callback that runs once on the cancelling thread,
or immediately on the calling thread when the token is already cancelled; it
replaces a previous callback that has not run yet. Destroying the token while
a waiter is blocked is a fatal error. Otherwise destroy drops any callback that
has not fired and waits for callbacks already running on other threads to
finish; a callback may still destroy its own token without deadlocking. Token
waiters are woken on a condition variable, never by polling, and runtime
shutdown wakes them to report the destroyed token.

Cancellation tokens are independent of coroutine task cancellation
(`task.cancel`, task scopes, `task.is_cancelled`); a program can use either or
both.

#### Worker Pools, Priorities and Task Groups

`async` tasks are scheduled on two lazily created worker pools configured with
`task.configure(cpu_workers, io_workers)`:

- **Work-stealing deques.** Each worker has a deque with one lane per priority
  level (`0` low, `1` normal, `2` high, exposed as `task.set_priority`,
  `task.priority`, `task.set_current_priority`, with constants low/normal/high).
  A worker pops its own lane from the back (LIFO so recently yielded work stays
  hot); thieves pop from the front (FIFO, oldest task first); tasks injected
  from outside the pool enter a separate FIFO injector queue. A worker always
  takes the highest non-empty priority lane first.
- **No busy-waiting.** Idle workers sleep on a condition variable guarded by a
  work-sequence counter; a pusher enqueues, bumps the sequence and signals under
  the wait mutex, and a worker re-checks the queues before sleeping so a push
  racing the sleep cannot be lost. The timer reactor uses the same condition
  variable pattern with an ordered set of deadlines. Cancelling a timer removes
  its entry immediately and releases the wheel's task (and timed-region state)
  reference, so far-future cancelled timers do not accumulate until their
  deadline; if the reactor already popped the entry it owns that cleanup.
- **Priorities.** Spawning uses normal priority by default; setting priority on
  a queued task moves it between lanes under the deque lock, while on a running
  or suspended task it takes effect on the next enqueue. An out-of-range value
  is a fatal error. `task.set_current_priority` sets the executing coroutine's
  priority and returns the previous one (`1` outside a coroutine).
- **Releasing a handle before it resolves.** `task.join`/`task.select` and the
  raw `nrq_task_suspend_all`/`nrq_task_suspend_any` waiters drop a handle from
  the wait as soon as the handle is released, even if an internal owner (such
  as a pending-token resolver or the timer wheel) keeps the task alive for a
  later resolution. A wait-all resumes after the remaining live handles resolve
  or are released; a wait-any resumes only on a live handle's terminal state.
  If every handle of a wait-any is released, the waiter resumes with
  `task.wait_index()` `-1` instead of parking forever. A destroyed unresolved
  task also wakes any single-handle waiters as cancelled before dropping their
  registration references.
- **Pending tokens during shutdown.** `shutdown_scheduler(true)` cancels every
  unresolved pending completion token before joining workers, waking a worker
  blocked in `nrq_task_await_sync`/`nrq_task_group_wait` instead of hanging the
  join. A token created by a step while shutdown is draining is cancelled on
  creation; its resolver reference stays with the subsystem that queued it so
  the later resolve/abort consumes it safely.
- **Priority changes and queue teardown.** Changing a task's priority takes
  its pool's queue lock before reading the task's queue membership and holds it
  across the lane move. Shutdown clears a pool's deques under the same lock
  after joining its workers, so a priority change cannot capture a deque that
  teardown then frees.
- **Spawns during shutdown.** Once shutdown starts, a concurrent spawn of a
  task, timer, timed region or pending token is rejected with an already
  terminal cancelled handle (the normal resolver reference is still retained
  for a rejected pending token, and an owning task frame is dropped through its
  teardown hook). Timer arming re-checks the scheduler generation and teardown
  flags under the timer lock before publishing a wheel entry, so a timer that
  passed the pre-check before shutdown cannot land in a retired (or restarted)
  wheel; a rejected timer or timed region releases its task, scope and
  `TimeoutState` accounting immediately. No queue entry, timer-wheel entry or
  active task is left behind. Tasks, timers and resumptions created in the
  retiring run carry a scheduler generation and cannot enter a later restart;
  a spawn after shutdown completes starts a fresh scheduler generation
  normally.
- **Channel delivery and rendezvous.** A direct hand-off writes the receiver's
  slot and marks both the sender and receiver terminal in one atomic commit:
  cancellation of either side cannot slip between the slot write and terminal
  publication, so a send never completes without a live receiver and a
  cancelled receiver never sees a partially delivered value. A failed commit
  consumes neither resolver reference; the still-pending side stays queued and
  a terminal side is pruned. Queue operations also prune cancelled waiters
  anywhere in the queue (not only at the head), consuming their resolver
  reference, so cancelled senders/receivers and stream-ready waiters do not
  accumulate behind a live head of line.
- **Async mutex and semaphore hand-off.** An immediate acquisition (`lock` or
  `acquire` when the resource is free) resolves its token non-blockingly; if
  the token was cancelled before that resolution, the lock is released or the
  permit returned to the count/next live waiter, so a cancellation racing an
  immediate acquisition cannot strand the resource. Both primitives prune
  cancelled waiters anywhere in their queue on public operations, consuming the
  queue's resolver reference.
- **Task groups (`group.*`).** `group.create`, `group.add(group, task)`,
  `group.wait`, `group.cancel`, `group.count`, `group.destroy`. A group is a
  join point over a dynamic set of tasks: it keeps each added active task
  pending until that task reaches a terminal state. Adding an already-finished
  task is allowed and returns `false` without making it pending again;
  duplicate adds of a still-pending task are ignored without double counting.
  `group.wait` blocks on a condition variable while worker threads help run
  queued CPU work instead of stalling the pool; `group.cancel` cancels every
  still-pending member; `group.destroy` cancels and waits for pending members,
  then waits for concurrent `group.wait` callers to leave before releasing the
  group.

Task frames generated for owning state still use the compiler's frame-drop
hook (`nrq_task_spawn_owning`), so CDMM field teardown runs before a task's
bytes are freed, including tasks cancelled before their body runs.

#### Memory Management Integration

- New native concurrency handles are **not** registered for automatic
  type-checker insertion of destroy calls. Callers explicitly destroy/join/detach
  them; handles left live at exit are retired by runtime shutdown.
- Thread bodies participate in the GC mutator protocol, so managed allocations
  from native threads require no per-object overhead or special object headers.
- Coroutine task frames keep the existing CDMM teardown path; the scheduler
  only owns the raw frame bytes and invokes the generated drop hook.
- The portable sync/future/cancel registries are independent of the GC.

#### Deterministic Shutdown

Thread spawn publishes the handle and live count before the OS thread starts,
so an entry body observes itself in `nrq_thread_live_count()` while its handle
is still live (join or detach retires the handle and drops the count, and
detached threads keep running unregistered). Registration and OS thread
construction happen under the same registry lock the shutdown drain takes, so a
drain either rejects the spawn or joins the constructed thread; it cannot collect
a slot whose `std::thread` object is still empty and let the OS thread start
after shutdown returned. Spawns that race a shutdown drain fail with a null
handle instead of registering a thread the drain already passed.

At normal program return, `nrq_runtime_shutdown` runs these steps in order:

1. `release_cancel_resources(true)` - drops unreleased cancellation tokens,
   pending callbacks, waits for callbacks already running on other threads,
   and wakes threads blocked in `cancel.wait`.
2. `release_future_resources(true)` - wakes threads blocked in
   `future.wait`/`future.get`, waits for continuations already running on
   other threads, and leaves a woken waiter on a destroyed future fatal.
3. `release_mutex_resources(true)` - retires sync handles and wakes threads
   parked in sync waits.
4. `shutdown_scheduler(true)` - rejects new spawns, cancels unresolved pending
   tokens, tells the timer reactor to cancel existing timers promptly while
   keeping the reactor alive, stops and joins both worker pools (so a draining
   step that synchronously awaits an already-armed deadline has it cancelled
   instead of waiting it out), then retires the timer reactor, cancels/drains
   any unexecuted queued tasks so frames leak nothing, retires the scheduler
   generation, and resets scheduler state.
5. `release_thread_resources(true)` - retires remaining thread handles and
   joins still-joinable threads so no user thread outlives the runtime it may
   allocate from. A thread that is itself shutting the runtime down is detached
   instead of joined, and handles already detached earlier are no longer in the
   registry. Spawns that race the drain fail with a null handle instead of
   registering a thread the drain already passed.
6. `drain_gc_finalizers(true)`.
7. `release_file_resources(true)` and `release_mapping_resources(true)`.

Waking parked cancel/future/sync waiters happens before thread join so a live
waiter produces a deterministic destroyed-resource fatal error instead of
hanging the join forever. Only one thread performs shutdown at a time; a second
caller returns without walking the registries (a worker that calls shutdown
while the shutdown thread is joining it must not deadlock).

The `system.exit` path uses the same order with `wait = false`: each registry
uses `try_lock` and is skipped if another thread holds it, because process
termination must not block on a thread parked in a blocking operation. The OS
reclaims skipped handles.

#### Platform Status and Limitations

- **Windows x64 and Linux x86_64 validated:** the portable C++20
  implementations compile and link on both platforms and are validated for the
  current release. Windows x64 passes the full unit suite (`992/992`) and
  integration and memory-model suites (`1,520/1,520`, `0` skipped). Linux
  x86_64 was validated natively on Zorin OS 18.2 (Ubuntu 24.04 noble base),
  Linux `7.0.0-44-generic`, GCC 13.3.0, 4 logical CPUs, in a `RelWithDebInfo`
  Ninja build (`build/linux-1098`, assertions ON, WERROR OFF): unit
  `1,010/1,010`, integration and memory-model `1,504/1,520` (`0` failed,
  `16` skipped: `15` `win32`-target fixtures and `1` Vulkan ICD fixture, skips
  not counted as passes), plus repeated stress runs and benchmarks. An earlier
  Linux concurrency stall observed under an external Ubuntu 24.04 QEMU TCG VM
  was not reproduced natively, and no reproducible QEMU harness is stored in
  the repository; no claim is made about QEMU TCG behavior. The native stress
  and filtered-timeout harness found and fixed real scheduler/cancellation
  defects. Runtime hardening fixes cover negative timed waits, a cancelled
  channel sender commit race, rendezvous capacity-0 behavior, atomic ordering
  validation, cancel/future/thread teardown edges, scheduler cancellation
  frame-drop and wait-any races, task timeout scope handling, eager waiter
  pruning, complex-resource rollback capture, condvar publication-time timeout
  classification and generation-safe sync tokens.
- **macOS:** no native backend or validation; not supported and not claimed.
  The portable C++20 implementations should be a starting point, but Darwin
  integration is untested.
- **No async I/O completion ports/reactor:** `task.io_work`/`task.sleep` remain
  timer-backed; native sockets and files stay blocking. Cancellation tokens can
  wake a parked waiter, but they do not interrupt an in-progress blocking
  syscall by themselves.
- **Native concurrency handles and ownership:** there is no automatic destroy
  insertion for the new handle types yet; explicit destroy/join/detach is
  required for deterministic resource release before exit, though shutdown
  retires leftovers. Owned strings captured by native thread bodies are not
  automatically retained; keep thread entry closures capture-free as supported
  by `thread.spawn`.
- **Future continuations:** only one pending continuation is retained per
  future, callbacks run on the settling thread or immediately if already
  settled, and destroying a future from inside its own continuation is
  forbidden. Results are 64-bit values with a separate error code; there are no
  typed payloads.
- **Task priorities are best-effort scheduling hints** between lanes of a
  deque; they are not OS thread priorities and do not preempt a running task.
- **Scheduler counters:** `nrq_scheduler_active_task_count()` includes
  suspended pending tokens from async primitives. A worker may release its task
  reference shortly after completion is published, so active counts settle
  asynchronously. Tests should compare against a captured baseline rather than
  assuming absolute zero.
- **Atomics:** only 1/2/4/8-byte aligned integer/char storage. There is no
  atomic pointer type, no 16-byte operation, and `consume` is strengthened to
  `acquire`. Lock-freedom is reported per width by the platform, never assumed
  for wider or unaligned storage.
- **Runtime C ABI benchmark:** `benchmarks/runtime_concurrency/` provides a
  paired A/B benchmark of the synchronization, atomic, future, cancellation
  and thread primitives through the public C ABI, with a runner
  (`run_benchmark.py`) that alternates two prebuilt binaries and verifies
  checksums. `results.json` holds the historical 18-metric Windows `1.093-psi`
  baseline. `benchmarks/runtime_concurrency/results-1.098-linux-vs-1.095.json`
  records a paired native Linux run with 21 metrics, 6 timed sessions plus 1
  discarded warmup, pinned cores `[0, 1]`, matching checksum
  `8304861834426496932`, and a non-idle start load average `1.13`: mixed wins,
  with two future create/complete metrics recorded as observed deltas to
  recheck on an idle host. The per-waiter condvar wake cost is noted in the
  benchmark README.
- **Benchmark observations:** `benchmarks/concurrency/` provides a local-only
  loopback TCP and task benchmark runner (`run_benchmark.py`). Three native
  Linux runs were measured on the 4-CPU host (medians with observed ranges):
  `tcp_small_avg_us` `65.08` (`51.188` to `74.662`), `tcp_bulk_mib_s` `291.822`
  (`245.068` to `325.945`), `tasks_per_s` `263643.554` (`161995.788` to
  `288766.965`), and `task_iterations_per_s` `263643553.915`
  (`161995788.11` to `288766965.059`). Results vary widely between runs; these
  are local single-machine observations and no universal performance claim is
  made. Existing networking benchmark numbers remain unrelated to this runtime.
  Existing networking benchmark numbers remain unrelated to this runtime.
- **Async sync rollback coverage:** the direct one-argument
  `mutex.lock(resource)` / `semaphore.acquire(resource)` resource expression is
  captured once before prepare into a state-machine field, so aliases, call
  results and complex resource expressions roll back on cancellation
  (`async_sync_cancel_rollback_complex_resource`). Rollback still covers only
  direct awaited calls, not indirect wrappers or arbitrary user code.
- **Suspended-coroutine waiter pruning:** cancelled async waiters are pruned
  eagerly when a task becomes terminal through a scheduler terminal observer
  and a shared token map/ownership scheme (`AsyncSyncTest` asserts raw
  waiter/token counts drop without waiting for a public operation); queue
  paths also prune cancelled waiters when they pop or release them. Per-thread
  condvar waiter records are retained so `notify_one` wakes exactly one waiter,
  `notify_all` wakes all waiters, no notification is lost, and a timed wait is
  classified by notification publication time under the state lock, with late
  notifications still forwarded.

#### Tests

- Unit suites: `ThreadTest`, `AtomicTest`, `FutureTest`, `CancelTest`,
  `SyncTest` (including `AsyncSyncTest`) and `SchedulerTest` in
  `tests/unit/`. They cover handle lifecycle, stale/double-retire fatal paths,
  widths and memory orderings, concurrent fetch/CAS contention, first-settle
  semantics, continuation replacement, cancellation callback once-only and
  replacement, cross-thread timeouts and wakeups, barrier generations, work
  stealing across 600 yielding tasks, priority queries/moves/per-task
  priorities, dynamic group membership, group cancellation/destroy, worker
  helping while a group wait blocks, and scheduler shutdown/reinitialization.
- Integration fixtures: `tests/integration/positive/std_thread_api`,
  `std_sync_api`, `std_atomic_api`, `std_future_api`, `std_cancel_api` and
  `task_group_api`.
- Memory model: `tests/memory_model/concurrency_cleanup` leaves live thread,
  future, cancellation, sync and group handles for runtime shutdown.

##### Linux validation tooling

- Filtered integration and memory-model run:
  `python3 tests/run_tests.py --compiler PATH --filter REGEX --timeout SECONDS`
  selects integration and memory-model cases by relative-path regex and
  enforces a per-case wall-clock timeout (default 120 seconds; `0` disables).
  Timed-out cases kill their child process group and fail rather than hang.
- Repeated unit stress run:
  `python3 tests/stress/run_linux_stress.py --binary PATH --filter SUBSTRING
  --repeat N --timeout SECONDS --fail-fast` runs the unit binary in fresh
  processes with per-run timeouts, reports timeouts as failures, and rejects a
  filter that executes zero tests.
- Focused concurrency selection: pass the relevant `ThreadTest`, `AtomicTest`,
  `FutureTest`, `CancelTest`, `SyncTest`, `SchedulerTest`, `ChannelTest` or
  `TaskTest` name as the `--filter` substring; run unit selection and
  integration selection separately.
- Benchmark: `python3 benchmarks/concurrency/run_benchmark.py --compiler PATH
  --out PATH --timeout SECONDS` builds and runs `benchmarks/concurrency/main.nrqba`
  over a local ephemeral-port TCP echo server and task workload, validates the
  program metrics, and writes JSON results. The recorded native Linux medians
  and ranges appear above; raw result files are not committed.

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

<a id="s17-3"></a>
### 17.3 Compile-Time Import Resolution Reference (V2)

This section embeds the complete reference for compile-time import resolution (Micro-Phases 4, 20 and 21): basic import behavior, name-resolution priority, selective imports, aliases, ambiguity diagnostics, supported declaration kinds, canonical unqualified usage, multiple imports and migration, scope/visibility, compiler architecture, tests and module dependency resolution.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

V2 Micro-Phase 4 adds unqualified name resolution for public exports of
imported modules, and V2 Micro-Phase 21 makes unqualified usage canonical:
redundant `module.symbol` qualification is deprecated with a High-severity
warning (`NRQ4001`). Import resolution is a compiler feature: resolved
references bind directly to the target declaration during semantic analysis.
Generated code does not search modules at runtime and does not use string-based
symbol lookup.

#### Basic Behavior

```nrqoba
// mathlib.nrqba
module mathlib;

public const int BASE = 10;

public int function add(int a, int b) {
    return a + b;
}

public struct Point {
    public int x;
    public int y;
}
```

```nrqoba
// main.nrqba
import mathlib;

int function main() {
    let int total = add(BASE, 7);
    let Point p = Point { x: 1, y: 2 };
    print(total + p.x + p.y);
    return 0;
}
```

`import module;` exposes the module's public types, functions, constants,
classes, enums, generic functions/types and other public declarations to
compile-time name resolution in the importing module. Private declarations
still require their own module and are not exposed. Multiple whole-module
imports, nested/transitive dependencies and generic instantiations all resolve
through the same declaration-binding path.

Qualified access (`module.name`, `alias.name`) remains supported and is the
explicit way to resolve an ambiguity or reach a symbol that is not exported.
When the public symbol is already available unqualified, writing the module
prefix triggers the `NRQ4001` deprecation warning described below; the
qualified form still compiles and runs unchanged.

#### Name-Resolution Priority

Resolution for an unqualified name is deterministic and uses these levels in
order:

1. Local variables, parameters and local declarations in the current scope.
2. The importing module's own declarations.
3. Explicit selective imports (`import module.item;`).
4. Public exports of modules imported without selection, in stable import order.
5. Existing root/qualified fallback behavior.

A name found at an earlier level shadows names at later levels. Local variables
and parameters keep their existing shadowing rules, so a local `add` continues
to win over an imported `add`.

#### Selective Imports

```nrqoba
import left;
import right;
import right.value;

int function main() {
    print(value());      // right.value from the selective import
    print(left.value()); // qualified access chooses left explicitly
    return 0;
}
```

A selective import (`import module.item;`) names one public item explicitly. It
takes priority over whole-module imports. Non-selective imports, including
aliased imports, participate in unqualified resolution when no selective import
matches.

#### Aliases

```nrqoba
import android as mobile;

int function main() {
    let view = RecyclerView.create();        // unqualified public export
    let other = mobile.RecyclerView.create(); // alias-qualified access
    return 0;
}
```

Aliases keep their existing per-module scope behavior. An aliased import still
participates in unqualified resolution for public exports; the alias provides an
explicit qualified route. Aliases do not create global declarations.

#### Ambiguity Diagnostics

If two or more imported modules export the same unqualified public name and no
higher-priority name exists, the compiler must not choose one arbitrarily. It
emits `NRQ3042` and reports the competing modules in sorted order:

```nrqoba
import android;
import desktop;

int function main() {
    let int view = RecyclerView.create();
    return view;
}
```

Example diagnostic:

```text
error[NRQ3042]: ambiguous class 'RecyclerView' is exported by multiple imported modules ('android', 'desktop'); qualify it as 'android.RecyclerView'
```

The programmer resolves the ambiguity with qualified or aliased access.

#### Supported Declaration Kinds

Unqualified resolution covers public:

- functions and methods, including generic functions;
- types, structs, classes, enums, generic structs/types and type aliases;
- constants;
- enum variants and associated/static members through the unqualified type
  name (`Mode.Slow`, `Counter.create`, `Maybe<int>.Some`);
- namespaces/modules imported through qualified paths.

Cross-module struct field types are resolved in their declaring module context,
so imported types and nested cross-module references remain stable. References
are bound during semantic analysis to the canonical module declaration. No
runtime module lookup or dynamic symbol search is added, so an imported function
or type has no extra runtime module-lookup overhead compared with a directly
referenced declaration.

#### Canonical Unqualified Usage (Micro-Phase 21)

Unqualified names are the canonical spelling for public imports:

```nrqoba
import mathlib;

int function main() {
    let int total = add(BASE, 7);
    print(add(total, 1));       // canonical unqualified public export
    print(mathlib.add(1, 2));   // deprecated: NRQ4001, use add(1, 2)
    return total;
}
```

Redundant qualification is reported as `NRQ4001` (High) with the source
location of the qualified root, a replacement suggestion and help text:

```text
main.nrqba:7:11: warning[NRQ4001]: module qualification 'mathlib.add' is unnecessary; 'add' is already available unqualified
    print(mathlib.add(1, 2));
          ^~~~~~~~~~~~
  = help: remove the module prefix; qualification is only needed to disambiguate an unqualified name or reach a symbol that is not exported
  = suggestion: add
```

Exact `NRQ4001` rules:

- It requires a written qualified root bound to a module import (including an
  `as` alias) in the current module.
- The unqualified name must resolve to the same public declaration through the
  normal unqualified priority order: current-module declaration, selective
  import, then a unique whole-module export. Selective-only imports are not
  flagged because the symbol is not available through a whole-module import.
- It is not emitted when unqualified lookup would be ambiguous (`NRQ3042`),
  shadowed by a local or current-module declaration, private, intercepted by a
  builtin, or bound to a different module's declaration.
- It covers calls (ordinary and generic), constants, struct literals, enum
  variants, static calls and alias/struct constructors. Type annotations are not
  flagged.
- The warning is non-fatal and does not change program semantics. The
  qualification remains valid and the program compiles and runs identically if
  the warning is ignored or confirmed.

#### Multiple Imports and Canonical Migration

```nrqoba
import left;
import right;
import right.value;

int function main() {
    print(value());      // right.value: selective import wins
    print(left.value()); // qualification required to disambiguate (no NRQ4001)
    return 0;
}
```

When two imported modules export the same public name, unqualified use reports
`NRQ3042` and the programmer chooses with qualified or aliased access. That
qualified access is legitimate and does not emit `NRQ4001`. Nested imports are
resolved transitively for module discovery, but an import declaration remains
scoped to the importing module: each module must import the module whose public
export it references. Generic nested cross-module references are resolved in
their declaring module context.

The repository's standard library and examples were migrated to canonical
unqualified usage in Micro-Phase 21 (619 redundant qualifications across
`lib/std`, `lib/win32`, `lib/vulkan` and `examples`), and a compiler check of
those roots reports zero `NRQ4001` warnings. `path.join` remains qualified in
the Altair loader examples because `string.join` is also imported and the bare
`join` would be genuinely ambiguous.

See [warnings.md](warnings.md) for warning levels, filtering flags and the
interactive High-warning confirmation policy.

#### Scope and Visibility

- Imports are scoped to the importing source module, not to the whole program.
- `private` declarations stay private; unqualified access does not weaken
  visibility checks. Existing `NRQ3030` diagnostics still apply.
- Existing import diagnostics remain: missing module `NRQ3028`, cyclic import
  `NRQ3029`, private access `NRQ3030`, duplicate module `NRQ3031`, and duplicate
  or conflicting import binding/alias `NRQ3032`.
- Ambiguous unqualified imports emit `NRQ3042`.

#### Compiler Architecture

The implementation is in `compiler/lib/Sema/TypeChecker.cpp` and
`compiler/include/nirqoba/Sema/TypeChecker.h`:

- `module_unqualified_imports_` records, for each importing canonical module,
  the canonical modules whose public exports are unqualified candidates. Every
  non-selective import participates, including aliased imports.
- `module_selective_names_` records explicit `import module.item;` names per
  importing module; these names take priority over whole-module exports.
- `find_imported_export` searches the relevant symbol catalog for public
  matches. One match is returned directly; multiple matches are sorted,
  deduplicated and reported as `NRQ3042` without selecting a winner.
- `reported_import_ambiguities_` deduplicates one diagnostic per importing
  module, kind and name.
- `kAmbiguousImport = "NRQ3042"` is defined in
  `compiler/include/nirqoba/Diagnostics/Diagnostic.h`.

No runtime code, runtime searching or external dependency is involved.

#### Tests

Positive fixtures:

- `import_unqualified_basic`: public functions, constants, types, structs,
  enums, classes and qualified access.
- `import_unqualified_alias`: alias-qualified and unqualified resolves.
- `import_unqualified_selective_priority`: selective import priority over
  multiple whole-module imports.
- `import_unqualified_ambiguous_qualified_ok`: ambiguity avoided by qualified
  access.
- `import_unqualified_multiple`: multiple whole-module imports resolve in
  deterministic order.
- `import_unqualified_nested`: nested/transitive module dependencies resolve
  unqualified public exports through the declaring module.
- `import_unqualified_generic_nested`: generic functions/types with nested
  cross-module references resolve unqualified.
- `warning_qualification_legitimate`: shadowing, selective priority and
  ambiguity disambiguation keep legitimate qualification warning-free.

Negative fixtures:

- `import_unqualified_ambiguous`: deterministic `NRQ3042` for classes.
- `import_unqualified_ambiguous_function`: deterministic `NRQ3042` for
  functions.
- `import_unqualified_missing_symbol`: unresolved imported symbol still reports
  existing diagnostic behavior.
- `import_unqualified_private`: private exports stay inaccessible.

Compile-time behavior is measured in `benchmarks/archive_compression/` with a
generated 24-module, 72-function project comparing unqualified imports against
qualified alias imports.

#### Module Dependency Resolution (Micro-Phase 20)

Module discovery and dependency ordering live in
`compiler/include/nirqoba/Driver/ModuleResolver.h` and
`compiler/lib/Driver/ModuleResolver.cpp`. The resolver does not add new import
syntax; it makes existing module imports deterministic and diagnosable:

- **Canonical identity:** each module file has one canonical path key (resolved
  weakly-canonical path with an absolute lexical fallback, ASCII-lowercased on
  Windows), so `a/../b`, absolute and relative spellings, and a root file passed
  twice resolve to a single module. Root input deduplicates by canonical key.
- **Deterministic load order:** `load_order_` records first-discovery order;
  dependency edges are deduplicated and the remaining unresolved modules are
  visited in deterministic sorted order. Every module is parsed, checked and
  compiled once; symbols are registered once.
- **Transitive imports:** imports pulled in by imported modules are resolved
  recursively before use. Dependency edges carry the importing module, and
  mapping conflicts on a target file that is already loaded are still
  validated.
- **Per-module visibility:** an import declaration is scoped to its importing
  module. A module does not inherit another module's imports; it must import
  the module whose public export it references. Qualified access and public
  visibility rules are unchanged.
- **Cycle diagnostics:** cyclic dependencies retain the
  `cyclic module dependency detected: ...` prefix and report the dependency
  chain (`a -> b -> c -> a`).
- **Missing-module diagnostics:** a missing module reports
  `module '<name>' not found in the project's 'src' tree or its path dependencies (imported by '<importer>'; import chain: <root> -> ... -> <name>)`,
  giving both the importer and the full discovery chain.
- **Failure recovery:** a failed resolution produces diagnostics without
  partially registering duplicate modules, so repeated checks and commands see
  the same deterministic result.

Fixtures covering these rules are listed in
`docs/serialization.md` section 6 and `tests/integration/projects/`; the
generated 34-file, 97-edge module-graph check and run are measured in
`benchmarks/phase20_tooling/`.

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

#### Conditional fields and target-specific layout (`1.138-beta`)

`@cfg(...)` may precede struct fields, class fields and methods, enum variants, and interface/impl/trait members (see `docs/compiler/conditional-compilation.md`). Excluded fields are removed before layout, so a `@repr(C)` struct size, alignment, padding and field offsets contain only the fields active for the selected target; excluded enum variants do not affect discriminants or representation, and excluded methods do not affect overload resolution or interface conformance. `@repr(C)` remains a top-level declaration annotation and combines with `@cfg` on the declaration in either order; there is no per-field conditional `@repr(C)`. Layout and ABI lowering use the resolved target pointer width and ABI, not the host. `@cfg` is valid on imports, top-level declarations and the member kinds above, but not on statements or expressions.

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
- **`process`** (`lib/std/process.nrqba`): `Command` (`new`, `arg`, `args`, `working_directory`, `inherit_environment`, `set_env`, `remove_env`, `set_stdio`, `set_output_file`, `redirect_stdout`, `redirect_stderr`, `spawn`, `run`, `Drop`), `Process` (`wait`, `is_running`, `exit_status`, `terminate`, `write_stdin`, `write_stdin_text`, `close_stdin`, `stdout_text`, `stderr_text`, `stdout_bytes`, `stderr_bytes`, `read_stream_bytes`, `read_stdout_bytes`, `read_stderr_bytes`, `close`, `Drop`), `Output` (`exit_code`, `stdout`, `stderr`), `SpawnError` (`ProgramNotFound`, `PermissionDenied`, `InvalidWorkingDirectory`, `IoError(int)`), free `process.run(borrow ptr Command)`, `ExitStatus`, `current_executable`, `error_message`, and stdio/stream constants (`stdio_inherit()`, `stdio_pipe()`, `stdio_null()`, `stdio_stream()` spooled mode 3, and output-file mode 4 via `set_output_file`/`redirect_stdout`/`redirect_stderr`). Launches directly through `CreateProcessW` without a shell; stdout/stderr pipes are drained by reader threads so concurrent large output does not deadlock. `run()`/`process.run()` set stdin to the null device and capture separate stdout/stderr text with structured startup errors; non-zero exit codes are successful `Ok(Output)` results.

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

<a id="s19-18"></a>
### 19.18 `lib/std/io.nrqba` & Process Execution Reference (V2)

This section embeds the complete V2 reference for explicit standard-stream output (`import io;`) and the process execution API (`import process;`), including stdio modes 0–4 (`inherit`, `pipe`, `null`, `stdio_stream()` spooled mode 3, output-file mode 4), `Command.run()` / `process.run()` structured errors, lifecycle/cleanup, platform status, benchmarks and limitations.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This document covers explicit standard-stream output (`import io;`), the process
execution API (`import process;`), the portable process I/O and child-process
control additions from V2 Micro-Phase 18 (`1.075-beta`), backend status, and the
Altair integration contract. The process surface was introduced in Micro-Phase 1
and extended with one-shot execution in Micro-Phase 6 (`1.014-beta`).

#### 1. Explicit standard-stream output (`import io;`)

```nirqoba
module io;

public bool function write_stdout(string text);
public bool function write_stderr(string text);
```

`lib/std/io.nrqba` calls runtime declarations `nrq_io_write_stdout` and
`nrq_io_write_stderr` from `runtime/include/nirqoba/runtime/io.h`. The Windows
implementation is `runtime/src/io_windows.cpp`; the POSIX implementation is
`runtime/src/io_linux.cpp`.

##### 1.1 Exact semantics

- `write_stdout(text)` and `write_stderr(text)` write the exact bytes of
  `text` (its byte length) to the process's current standard output/standard
  error handle. They add no prefix, suffix, newline, or encoding conversion.
- An empty string returns `true` as a successful no-op, even if the stream
  handle is closed or invalid.
- A non-empty write returns `true` only after every requested byte has been
  written. If any write fails, including after a partial write, the function
  returns `false`; the failure is never silently discarded and the function
  never panics or terminates the process.
- The text is never interpreted as a shell command, path, or environment
  expression. No shell is invoked and no intermediate command string exists.
- Interactive terminals, redirected files, shell pipes, and captured test
  pipes all use the same direct-handle path.
- The runtime keeps no user-space buffer for standard-stream writes, so there
  is no explicit flush API; a successful return means all bytes have been
  handed to the operating system (the OS, console, or filesystem may retain its
  own buffering, as with any write).
- Partial writes are completed by a loop. On Windows, a successful call with
  zero bytes of progress is treated as `ERROR_WRITE_FAULT` instead of looping
  forever; lengths larger than `0x7fffffff` bytes are split into chunks.
- A negative byte count or non-null pointer check failure (`data == nullptr`
  with positive length) is an invalid-parameter failure. A closed or invalid
  standard handle returns failure for a non-empty write.
- Closed or redirected streams: if the process starts with a valid redirected
  file or pipe handle, output reaches that destination. If a standard handle
  is `NULL`/`INVALID_HANDLE_VALUE`, non-empty writes return `false` and empty
  writes still return `true`. If a downstream pipe reader closes, the write
  failure propagates as `false`; the process is not terminated by the `io`
  API.

##### 1.2 Buffering, flushing, and concurrency

- Standard-stream writes issue direct OS writes. The benchmark records
  `io_stdout_unbuffered_direct_writes=1` and
  `io_stderr_unbuffered_direct_writes=1`.
- Each stream has its own runtime lock. Calls to `write_stdout` are serialized
  with other `write_stdout` calls, and calls to `write_stderr` with other
  `write_stderr` calls, so the bytes of one call are contiguous rather than
  interleaved with another call's bytes.
- Stdout and stderr have separate locks and do not block each other.
- The built-in `print`/`nrq_print_*` helpers, the input prompt, and the raw
  stdout writer share the stdout lock: a print's payload and trailing newline
  are written as one unit and cannot interleave with another print or
  `io.write_stdout`. The Windows stdout handle is resolved on every call, so
  redirecting stdout with `SetStdHandle` takes effect immediately; all print
  paths use the same chunked complete-write loop as `write_stdout`.
- The order between calls racing from different threads is unspecified.

##### 1.3 Platform notes and limitations

- **Windows**: implemented in `runtime/src/io_windows.cpp` using Win32
  `GetStdHandle` + `WriteFile` complete-write loops and per-stream mutexes.
  Unit tests `IoTest.*` verify exact bytes (including embedded NUL and
  Unicode), empty strings, invalid handles, 1 MiB slow-reader pipe writes, and
  serialized concurrent writes to a file.
- **Linux**: `runtime/src/io_linux.cpp` implements the same public module
  contract with `write(2)`, `EINTR`/partial-write handling, and per-stream
  mutexes, and is validated natively on Linux x86_64 for the current release.
- **macOS**: no Darwin backend exists in this repository.

#### 2. Process execution (`import process;`)

`Command`, `Process`, `ExitStatus`, `StreamChunk`, `current_executable`,
`error_message`, and the stdio/stream constants are all backed by one runtime
process implementation; no second process abstraction was added. The public
API is:

```nirqoba
public enum SpawnError {
    ProgramNotFound,
    PermissionDenied,
    InvalidWorkingDirectory,
    IoError(int)
}

public struct Output {
    public int exit_code;
    public string_owned stdout;
    public string_owned stderr;
}

public class StreamChunk {
    public list.List<uint8> bytes;
    public bool eof;
    public int function length();
    public uint8 function byte_at(int index);
}

// methods on Command:
public result.Result<Output, SpawnError> function run();
public result.Result<bool, int> function set_output_file(int stream, string path);
public result.Result<bool, int> function redirect_stdout(string path);
public result.Result<bool, int> function redirect_stderr(string path);

// methods on Process:
public result.Result<StreamChunk, int> function read_stream_bytes(
    int stream, int max_bytes, bool nonblocking);
public result.Result<StreamChunk, int> function read_stdout_bytes(
    int max_bytes, bool nonblocking);
public result.Result<StreamChunk, int> function read_stderr_bytes(
    int max_bytes, bool nonblocking);

// free convenience functions:
public result.Result<Output, SpawnError> function run(borrow ptr Command command);
public int function stdio_stream(); // value 3
```

##### 2.1 Standard-stream modes

`Command.set_stdio(stream, mode)` configures each of the three streams
independently. `stream` is `stream_stdin()` (0), `stream_stdout()` (1), or
`stream_stderr()` (2).

| Mode function | Value | Valid streams | Runtime behavior |
|---|---:|---|---|
| `stdio_inherit()` | 0 | stdin, stdout, stderr | Inherit the parent's stream (default). If the parent has no usable stream, the null device is used. |
| `stdio_pipe()` | 1 | stdin, stdout, stderr | Create a pipe controlled by `Process`. On output streams, a reader thread drains the pipe into an in-memory buffer capped at 16 MiB per stream; excess bytes are drained and discarded so the child cannot block on a full pipe, and truncation is reported through the runtime C ABI `nrq_process_stream_truncated`. Exposed by `stdout_text`/`stdout_bytes` (and the stderr equivalents). On stdin, feed with `write_stdin` and end with `close_stdin`. |
| `stdio_null()` | 2 | stdin, stdout, stderr | Redirect to the null device (`NUL` on Windows). |
| `stdio_stream()` | 3 | stdout, stderr only | Spooled pipe: a reader thread drains the pipe into bounded-memory storage (at most 16 MiB of unread spool data per stream; excess bytes are drained and discarded with truncation reported through `nrq_process_stream_truncated`), spilling unread bytes to a temporary file. Read incrementally with `read_stream_bytes`. Rejected on stdin with `Err(87)`. |
| output file | 4 | stdout, stderr only | Set only through `set_output_file`/`redirect_stdout`/`redirect_stderr`. The child writes directly to the file; no bytes pass through the parent. `set_stdio` rejects mode 4 directly. |

`Command.set_output_file(stream, path)`:

- `stream` must be stdout or stderr and `path` must be non-empty; otherwise it
  returns `Err(87)` (`ERROR_INVALID_PARAMETER` on Windows). Calling it for
  stdin is rejected.
- The output file is created or truncated when `spawn()` opens it, before the
  child is created.
- A relative path resolves against the parent process's current directory,
  not against the configured child working directory.
- If the file cannot be opened, `spawn()` fails and returns the native error
  code; no process is launched.
- Calling `set_stdio` for a stream clears any output-file redirection previously
  set for that stream. Calling `set_output_file` again for the same stream
  replaces the path. The builder retains the configuration across multiple
  `spawn()` calls; each spawn reopens/truncates the file.
- `redirect_stdout(path)` and `redirect_stderr(path)` are equivalents for
  `set_output_file(stream_stdout(), path)` and
  `set_output_file(stream_stderr(), path)`.
- `run()` overrides stdin to null and both output streams to mode-1 pipes,
  which also clears any configured file redirects before spawning.

##### 2.2 Streaming output and bounded memory

Mode 3 exists so a parent can consume large or long-running child output with
bounded memory instead of accumulating the whole stream in RAM.

- The runtime reader thread drains stdout/stderr concurrently, so a child that
  fills stdout and stderr at the same time cannot deadlock the parent.
- Unread bytes that do not fit the bounded in-memory window spill to a
  temporary file owned by the process handle. Bytes are reclaimed from the
  spool as they are consumed; the spool and temporary file are released on
  `close()`/`Drop`.
- At most 16 MiB of unread spool data is kept per stream. Output beyond the cap
  is still drained from the pipe and discarded so the child cannot block on a
  full pipe; the reader thread keeps draining after the cap is reached.
- Truncation is queried through the runtime C ABI
  `int32_t nrq_process_stream_truncated(void* process, int32_t stream, int32_t* out_truncated)`
  in `runtime/include/nirqoba/runtime/process.h`: `stream` is `1` (stdout) or
  `2` (stderr), `*out_truncated` is set to `1` or `0`, and the call returns `0`
  or `ERROR_INVALID_PARAMETER` for a null handle, null output pointer or
  invalid stream. There is no `process.nrqba` wrapper for this query.
- `Process.read_stream_bytes(stream, max_bytes, nonblocking)` reads from a
  stdout/stderr stream opened in mode 3:
  - `max_bytes` must be greater than zero.
  - `nonblocking == false` waits until at least one byte is available or the
    stream reaches end of file. `nonblocking == true` returns immediately with
    an empty chunk when nothing is pending.
  - Returns `Ok(StreamChunk)` where `chunk.bytes` contains up to `max_bytes`
    bytes verbatim (binary-safe, including embedded NUL). `chunk.eof` is true
    once the reader reached end of file and every buffered byte has been
    returned. At end of file with no remaining bytes, `bytes` is empty and
    `eof` is true.
  - `chunk.length()` returns the byte count; `chunk.byte_at(index)` returns the
    byte, or `0` when out of bounds.
  - Returns `Err(6)` (`ERROR_INVALID_HANDLE`) if the stream was not opened in
    mode 3, and `Err(87)` for an invalid stream selector, size, or output
    pointer.
- `read_stdout_bytes` and `read_stderr_bytes` are conveniences for
  `read_stream_bytes` on the corresponding stream.
- Mode 1 output capture remains available and unchanged apart from the 16 MiB
  per-stream cap; it keeps captured bytes in memory until the process releases
  them, drains and discards excess, and reports truncation through
  `nrq_process_stream_truncated`. Mode 4 avoids passing bytes through the
  parent at all and is the lowest-memory, exact option when a consumer can
  read a file after the child exits; use mode 4 when exact output beyond the
  cap is required.
- `Process.stdout_text`/`stderr_text` and `stdout_bytes`/`stderr_bytes` remain
  mode-1 snapshot APIs; they are not used to drain a mode-3 stream.

##### 2.3 stdin, EOF, broken pipes, and cancellation

- Piped stdin is written with `write_stdin(data)` / `write_stdin_text(text)` and
  ended with `close_stdin()` so a child reading to EOF can finish. Calls on a
  non-piped stdin return `Err(6)`; `close_stdin()` is an idempotent no-op when
  stdin is not piped or already closed.
- A write to a pipe whose child has already closed its read end fails with
  `Err(109)` (broken pipe). On Windows, native `ERROR_NO_DATA` and
  `ERROR_PIPE_NOT_CONNECTED` are normalized to `ERROR_BROKEN_PIPE` (109) so the
  result matches the Linux/POSIX error value.
- `write_stdin` blocks if the child does not read and the pipe buffer fills.
  Stdio locks are separated from the status/close path, so from another thread
  `terminate()`, `wait()`, or `exit_status()` can reap the child and close its
  stdin pipe to unblock the writer.
- Process execution is synchronous OS work and is not integrated with the
  async task scheduler or cancellation tokens. There is no process-level
  cancel token: a blocking `wait()` or `read_stream_bytes()` is not interrupted
  by task cancellation. Use `spawn()` plus `is_running()`/`exit_status()` for
  polling, and `terminate()`/`wait()` from another execution context when a
  running child must be stopped. Cancellation remains an explicit future
  integration decision.

##### 2.4 Arguments, environment, working directory, and launch model

- Executables launch directly with an explicit argv and no shell. On Windows,
  `CreateProcessW` uses Windows argv quoting rules. On Linux the launcher opens
  each candidate with `open(O_PATH|O_CLOEXEC)`, validates it with
  `fstat`/`faccessat(AT_EMPTY_PATH, X_OK)`, and executes the same opened
  descriptor with `execveat(AT_EMPTY_PATH)`; bare names resolve only through
  the child `PATH` (never an implicit parent CWD or parent `PATH`), relative
  `PATH` entries resolve against the child working directory, explicit
  relative program paths retain parent-CWD meaning, and an explicit `.` or
  empty `PATH` entry means the child working directory. Shebang scripts retry
  with `FD_CLOEXEC` cleared via `/dev/fd/N` (or `/proc/self/fd/N`) because the
  kernel reopens the script by path, so the interpreter follows normal kernel
  shebang rules; ELF executables keep `FD_CLOEXEC`. Arguments with spaces,
  tabs, quotes, trailing backslashes, empty strings, Unicode, and shell
  metacharacters are preserved literally. `Command.new("cmd.exe")` or another
  shell is an explicit caller choice, and arguments are still passed as
  separate argv entries, never as a pre-joined shell command string.
- On Windows only the three configured stdio handles are inherited, through an
  explicit handle list (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`), so unrelated
  inheritable handles do not leak into the child.
- `working_directory` configures the child's current directory. An empty string
  clears it so the child inherits the parent's directory. Missing or invalid
  directories fail at spawn; on Windows `run()` classifies the failure as
  `SpawnError.InvalidWorkingDirectory`.
- `inherit_environment(true)` is the default and copies the parent environment;
  `false` starts from an empty environment. `set_env`/`remove_env` modify only
  the child copy in call order and never mutate the parent process environment.

##### 2.5 Lifecycle, ownership, and cleanup

- `Command` owns one runtime builder handle; `Drop` frees it. A builder can be
  spawned repeatedly.
- `Process` owns the OS process handle, pipe handles, reader threads, spool
  files, and captured-output buffers. `Drop` calls `nrq_process_close`
  (terminating and reaping a still-running child) and then frees the handle.
  After `close()`, status and captured output remain readable until the value
  is dropped.
- `wait()` blocks until exit, reaps the child, closes pipes, and joins reader
  threads; repeated calls are safe and return the stored result. `is_running()`
  is a non-blocking liveness probe. `exit_status()` is non-blocking and returns
  `Err(259)` while running, `Ok(ExitStatus)` after exit, including the success
  and abnormal flags. A child that legitimately exits with code 259 is reported
  as `Ok` because the runtime waits on the process object rather than probing
  `GetExitCodeProcess` for `STILL_ACTIVE`.
- `terminate()` requests forceful termination with exit code 1, returning
  `Ok(true)` when sent and `Ok(false)` when the child had already ended; it does
  not reap. A terminated child reports code 1 with `success=false` and
  `abnormal=false`.
- Partial-initialization and launch-failure paths release any already-created
  handles, pipes, threads, spool files, and output files before returning an
  error. If opening an output file fails during spawn, nothing is launched.
- Repeated spawn/stream/file/lifecycle rounds are covered by the memory-model
  fixtures and unit cleanup tests; owned strings and arrays return to zero live
  counts.

##### 2.6 `Command.run()` and structured errors

- `run()` configures stdin as the null device and stdout/stderr as separate
  mode-1 captured pipes, overriding any previous `set_stdio` choices or
  output-file redirects on the builder. It keeps arguments, working directory,
  environment inheritance/overrides, and environment removals.
- It starts the program directly, waits for completion, and returns
  `Ok(Output)` with the actual exit code and owned captured text. A process
  that starts and exits with a non-zero code is a successful execution result
  containing that code. Non-zero exit is not a spawn failure.
- Startup failures are returned as `Err(SpawnError)`:
  - `ProgramNotFound` for Win32 codes 2 (`ERROR_FILE_NOT_FOUND`) and 3
    (`ERROR_PATH_NOT_FOUND`).
  - `PermissionDenied` for code 5 (`ERROR_ACCESS_DENIED`), including trying to
    execute a directory as a program.
  - `InvalidWorkingDirectory` for code 267 (`ERROR_DIRECTORY`).
  - `IoError(code)` for all other startup/pipe/wait failures, preserving the
    native error code.
- `Output.stdout` and `Output.stderr` are owned CDMM strings and are released
  when the returned value leaves scope. Captured bytes are not transcoded;
  invalid UTF-8 is preserved, but text consumers stop at the first embedded NUL.
  Use mode-3 `read_stream_bytes` or mode-1 `stdout_bytes()`/`stderr_bytes()`
  when exact binary output including NUL is required.
- `run()` uses the concurrent pipe-draining `Process` implementation, so large
  simultaneous stdout/stderr output does not deadlock. Captured output is
  capped at 16 MiB per stream; excess bytes are drained and discarded and
  truncation is queried through `nrq_process_stream_truncated`. Use mode 3 or
  mode 4 for large output, and mode 4 when exact output beyond the cap is
  required.
- `process.run(&command)` is equivalent to `command.run()`.
- `Command.spawn()` returns raw native error codes in `Result<Process, int>`
  (for example Windows 2, 3, 5, 87, 109, 193, 267); output-file open failures
  from `spawn()` are returned as those native codes rather than a new
  `SpawnError` variant, preserving exhaustive matches on `SpawnError`.

##### 2.7 Platform status and backend architecture

The public module and runtime ABI are shared; platform behavior lives behind
`runtime/src/process_windows.cpp` and `runtime/src/process_linux.cpp`:

- **Shared ABI:** `runtime/include/nirqoba/runtime/process.h` declares the
  command builder, stdio modes 0-4, `set_output_file`, `read_stream`, stdin
  writes, status/wait/terminate, output snapshots,
  `nrq_process_stream_truncated`, and cleanup. Mode 3/4 semantics, the 16 MiB
  per-stream cap and error codes are defined by this header for every backend.
- **Windows:** complete and validated on Windows x64 for the current release.
  The backend implements mode-3 spooling with a temporary file, explicit
  overlapped pipe I/O for incremental reads, output-file redirection
  (create/truncate at spawn, inherited handle list), separate stdin/status
  locking, continuation-safe cleanup, and broken-pipe normalization to 109.
- **Linux:** `runtime/src/process_linux.cpp` is validated natively on Linux
  x86_64 for the current release. It launches through the opened-file
  strategy (`open`/`fstat`/`faccessat`/`execveat`), suppresses `SIGPIPE` on
  stdin writes (`write_all_no_sigpipe`, which preserves a pre-existing pending
  `SIGPIPE`), serializes environment operations and `environ` snapshots under
  one mutex (`env_sync.h`), and mirrors the mode-3 spool (`mkstemp` + immediate
  unlink + `FD_CLOEXEC`, `pread`/`pwrite`/`ftruncate`), output-file redirection
  (`open(O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC, 0666)`), separate stdin locking,
  and pipe/reader-thread behavior.
- **macOS:** no backend exists and no macOS support is claimed.

#### 3. Process-module availability discrepancy (historical root cause)

Altair previously reported `error[NRQ3028]: module 'process' not found` while
the repository contained `lib/std/process.nrqba`. The development checkout and
staged package script (`windows_installer/build_scripts/stage_package.ps1`,
which copies all of `lib/std/` recursively) were correct; the packaged
distribution directory and `windows_installer/assets/nirqoba.exe` were stale
from before the process module existed. Regenerating the staged package,
payload, and custom UI installer fixed the packaged compiler. No duplicate
process module was needed. The Inno Setup executable was not rebuilt because
`ISCC.exe` was unavailable; `TODO.md` tracks that packaging gap.

#### 4. Altair integration contract and orchestration fixture

Altair itself was not modified in this phase. The Nirqoba process API is the
only process surface Altair modules should depend on; OS policy stays behind
`src/platform/process.nrqba`.

##### 4.1 `src/platform/console.nrqba`

- Keep public `write_stdout` and `write_stderr` signatures.
- Implement them with `import io;` and call `io.write_stdout(text)` /
  `io.write_stderr(text)`, mapping the boolean result to the existing return
  type. No other Altair module needs to change for standard-stream migration.

##### 4.2 `src/platform/process.nrqba`

- For one-shot compiler/linker/test invocations use
  `process.Command.new(program)`, `arg`/`args`, `working_directory`,
  `set_env`/`remove_env`, and `command.run()`. Read `Output.exit_code`,
  `Output.stdout`, and `Output.stderr`; map `SpawnError.ProgramNotFound`,
  `PermissionDenied`, and `InvalidWorkingDirectory` to Altair diagnostics, and
  include `IoError(code)` as a structured platform error.
- For long-running tools, streaming diagnostics, incremental output, large
  output with bounded memory, explicit stdout/stderr files, stdin protocols, or
  explicit termination, use `Command.spawn()` with `Process`,
  `set_output_file`/`redirect_stdout`/`redirect_stderr`, `stdio_stream()` +
  `read_stream_bytes`, `write_stdin`/`close_stdin`, `wait`, and `terminate`.
- Do not construct shell command strings or invoke `cmd.exe`/`sh` for ordinary
  tool execution; pass arguments separately. Do not add temporary mock process
  execution to production paths.
- Preserve Altair-facing signatures where practical.

##### 4.3 Nirqoba-only orchestration fixture

`tests/integration/positive/std_process_altair_orchestration/` is a
Nirqoba-only process orchestration fixture modelled on external compiler and
build-tool use, without modifying the Altair repository:

- Self-dispatches a child executable in `compiler`, `compiler-warn`,
  `compiler-fail`, and `stalled` modes.
- Invokes an external compiler-style child with explicit argv
  (`compiler`, `main.nrqba`, `artifact.txt`), a `working_directory(build)`,
  environment override `NIRQOBA_PROCESS_PROFILE=release`, and separate
  stdout/stderr compiler pipes.
- Verifies the artifact file is created with expected content in the build
  directory, warning-only compile returns exit code 0, and a failed compile
  returns exit code 2 with stderr diagnostics through `run()`.
- Verifies a missing compiler executable maps to
  `SpawnError.ProgramNotFound`, streams stderr diagnostics incrementally with
  `stdio_stream()` + `read_stream_bytes`, terminates a stalled compiler child,
  and removes the temporary build directory with `fs.exists(root) == false`.

#### 5. Tests, benchmarks, and validation summary

##### 5.1 Unit, integration, and memory-model coverage

- Unit tests: `tests/unit/process_test.cpp` covers mode 3/4 stream behavior,
  already-exited status, partial-init cleanup, terminate, non-blocking reads,
  EOF, broken-pipe normalization, output-file redirection and validation,
  `set_stdio` clearing redirects, and blocked stdin writers terminated from
  another thread. `tests/unit/io_test.cpp` covers the `io` standard-stream
  contract.
- Integration fixtures:
  - `tests/integration/positive/std_process_run` – one-shot `run()` behavior,
    missing program, permission denied, invalid working directory, nonzero exit,
    argument/environment/working-directory boundaries, large simultaneous
    output, stdin EOF, binary capture, repeated runs, cleanup.
  - `tests/integration/positive/std_process_api` – original `Command`/`Process`
    contract unchanged.
  - `tests/integration/positive/std_process_io` – mode 3 incremental reads with
    simultaneous large stdout/stderr (100 lines × 1024 bytes per stream),
    binary bytes `FF FE` including NUL-free payloads, mixed stream modes
    (inherit/pipe/null/stream/file), non-blocking empty read, delayed output,
    stdout/stderr file redirects, missing-directory spawn failure, validation
    errors (`87`), `set_stdio` clearing a file redirect, `run()` overriding
    redirects, and temp cleanup.
  - `tests/integration/positive/std_process_altair_orchestration` – Altair-style
    compiler orchestration described in section 4.3.
  - `tests/integration/negative/std_process_errors` – negative contract checks:
    empty executable name (`87`), invalid output-file/mode arguments (`87`),
    missing executable (`ProgramNotFound`), invalid working directory
    (`InvalidWorkingDirectory`), output-file launch failure without launching,
    non-piped stdin write (`6`), reading a non-mode-3 stream (`6`), and invalid
    mode-3 read arguments (`87`).
- Memory-model fixture:
  `tests/memory_model/std_process_stream_cleanup` runs 4 mode-3 stream rounds,
  4 output-file redirect rounds with size checks, 3 terminate rounds, and 3
  drop rounds; it checks owned-string and byte-array live counts return to
  `0`, `0`.
- Existing `tests/memory_model/std_io_process_cleanup` continues to check
  repeated `io` writes and `process.run()` cleanup.

##### 5.2 Benchmark

`benchmarks/io_process/` measures standard-stream writes, process startup,
one-shot capture, and the new memory modes. Each memory mode runs 6 repeats of
a child producing 2 MiB per stream (12,582,912 bytes per stream total), and the
Python runner records the benchmark process's peak working set on Windows:

- `capture-memory`: repeated `Command.run()` captures (all output held in
  memory per run).
- `stream-memory`: repeated mode-3 `stdio_stream()` reads drained with
  `read_stream_bytes`.
- `file-memory`: repeated `redirect_stdout`/`redirect_stderr` to files with no
  parent-side output buffering.

Recorded `1.075-beta` snapshot in `benchmarks/io_process/results.json`
(Windows, single machine run):

| Metric | Value |
|---|---:|
| `process_startup_ms` (40 runs) | 1515 |
| `process_capture_small_ms` (40 runs) | 1476 |
| `process_capture_large_ms` (10 runs) | 429 |
| `process_capture_memory_ms` (6 runs) | 322 |
| `process_capture_memory_peak_working_set_bytes` | 22,618,112 |
| `process_stream_memory_ms` (6 runs) | 382 |
| `process_stream_memory_peak_working_set_bytes` | 11,997,184 |
| `process_file_memory_ms` (6 runs) | 275 |
| `process_file_memory_peak_working_set_bytes` | 11,866,112 |

All correctness flags and byte-count checks passed. The peak working-set
difference (~22.6 MiB for in-memory capture versus ~12.0 MiB for streamed and
~11.9 MiB for file redirect) demonstrates the bounded-memory claim for mode 3
and the no-parent-buffer path for mode 4. Numbers are machine-dependent;
re-run `python benchmarks/io_process/run_benchmark.py` and see its README for
workload details. Linux/macOS peak working-set metrics are not recorded by the
current runner.

##### 5.3 Limitations

- Process execution is synchronous and not integrated with async task
  cancellation; see section 2.3.
- Mode 3 spools unread bytes to a temporary file in the system temporary
  directory and keeps at most 16 MiB of unread spool data per stream; output
  beyond the cap is drained and discarded, and truncation is queried through
  `nrq_process_stream_truncated`. Disk space (not RAM) bounds outstanding
  unread output below the cap, and a failure to create/write the spool is
  surfaced as an I/O error. A reader must drain or close the stream for the
  temporary file to be released.
- Mode 1 (`stdio_pipe`) and `run()` captures are capped at 16 MiB per stream;
  excess bytes are drained and discarded so a child cannot block on a full
  pipe, and truncation is queried through `nrq_process_stream_truncated`. Use
  mode 4 when exact output beyond the cap is required.
- `write_stdin` can block on a full pipe; terminate/close from another thread
  is required to unblock a child that never reads.
- On Windows, `terminate()` is forceful (`TerminateProcess`) and does not run
  child destructors or flush child buffers. Exit code 1 from termination is
  indistinguishable from a voluntary exit with code 1.
- If a grandchild inherits a captured pipe handle and keeps it open after the
  direct child exits, `wait()` cannot finish joining the reader thread until
  that handle closes. Children that break away should not inherit capture pipes.
- Stdio pipes are anonymous pipes, not consoles; a child that requires console
  APIs needs inherited stdio or a console allocation.
- `OutputStream`/`run()` text fields still truncate at embedded NUL; exact
  binary output is available through mode 3 chunks or mode 1 byte snapshots.
- Both Windows x64 and Linux x86_64 are validated for this phase; macOS is
  unimplemented.

---


<a id="s19-19"></a>
### 19.19 System Programming Reference: `process`, `env`, `fs`, `path`, `glob` (V2)

This section embeds the complete V2 system programming guide (`import process;`, `env;`, `fs;`, `path;`, `glob;`): guarantees, public APIs, streaming handles, examples, platform limitations, runtime ABI architecture, cross-platform contracts, remaining Altair dependencies and benchmark baseline.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This guide documents the system-programming foundation added in Nirqoba V2
Micro-Phase 1 (`1.003-beta`) and extended in Micro-Phase 6 (`1.014-beta`):
process execution, environment variables, filesystem operations, lexical path
manipulation, wildcard globbing, and explicit standard-stream output.

The layers are:

| Standard streams | `lib/std/io.nrqba` | `runtime/src/io_windows.cpp`, `runtime/src/io_linux.cpp` |
| Process execution | `lib/std/process.nrqba` | `runtime/src/process_windows.cpp`, `runtime/src/process_linux.cpp` |
| Environment variables | `lib/std/env.nrqba` | `runtime/src/env_windows.cpp`, `runtime/src/env_linux.cpp` |
| Filesystem and streaming handles | `lib/std/fs.nrqba` | `runtime/src/fs.cpp`, `runtime/src/fs_linux.cpp`, legacy `runtime/src/file_windows.cpp` |
| Paths and globbing | `lib/std/path.nrqba`, `lib/std/glob.nrqba` | pure Nirqoba path code, `runtime/src/glob_windows.cpp`, `runtime/src/glob_linux.cpp` |

Paths, environment names/values, captured output, and process arguments cross
the public boundary as UTF-8. The Windows runtime converts them to UTF-16 for
Win32 APIs. All Win32 error codes are returned unchanged as `int` values; use
the module's `error_message` helper for readable text. The process entry wrapper
parses the native UTF-16 command line, so `env.args()` preserves non-ASCII
arguments instead of losing them through the CRT narrow `argv` conversion.

The guide documents the Windows and POSIX backend contracts, validated on
Windows x64 and natively on Linux x86_64 for the current release. Paths,
environment names/values, captured output, and process arguments cross the
public boundary as UTF-8; the Windows runtime converts them to UTF-16, and
Linux maps POSIX errors into the same `Result<_, int>` surface. macOS has no
backend and is unsupported.

#### 1. Process execution (`import process;`)

##### 1.1 Model and guarantees

- `process.Command` is a builder. It stores the executable, arguments, working
  directory, environment operations, and stdio modes. It does not launch
  anything until `spawn()` is called, and one builder can spawn more than once.
- Executables launch directly with no shell. On Windows, `CreateProcessW` uses
  Windows argv quoting rules; **no shell runs by default.** Passing `cmd.exe`
  or another shell as `program` is an explicit choice by the caller. Arguments
  are joined with Windows argv quoting rules (spaces, tabs, quotes, trailing
  backslashes, empty arguments, Unicode), so shell metacharacters such as `&`,
  `|`, `<`, `>`, `%`, and `;` reach the child literally when the child is not a
  shell. On Linux the launcher uses `open`/`fstat`/`faccessat`/`execveat`:
  bare names resolve only through the child `PATH`, relative `PATH` entries
  resolve against the child working directory, explicit relative program paths
  retain parent-CWD meaning, and shebang scripts retry with `FD_CLOEXEC`
  cleared via `/dev/fd/N` or `/proc/self/fd/N`.
- On Windows only the three configured stdio handles are inherited. The
  runtime uses an explicit handle list (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`),
  so unrelated inheritable handles in the parent do not leak into the child.
- `stdio_pipe()` on stdout and stderr starts dedicated runtime reader threads.
  Each stream has its own buffer, so reading both streams concurrently or
  writing more than a pipe buffer's worth of output does not deadlock the
  parent. Captured output is capped at 16 MiB per stream; excess bytes are
  drained and discarded so the child cannot block on a full pipe, and
  truncation is reported through the runtime C ABI
  `nrq_process_stream_truncated(process, stream, out)` (no `process.nrqba`
  wrapper). `stdout_text()` / `stderr_text()` may be called while the child
  runs to snapshot the bytes read so far; `wait()` joins the readers and makes
  the full captured output final.
- `stdio_stream()` on stdout and stderr is the bounded-memory pipe mode: the
  reader thread continues draining the pipe concurrently, and at most 16 MiB
  of unread spool data is kept per stream, spilling unread bytes to a
  runtime-owned temporary file instead of growing memory without bound; excess
  bytes beyond the cap are drained and discarded and truncation is reported
  through `nrq_process_stream_truncated`. Consume them incrementally with
  `read_stream_bytes` (or the stdout / stderr convenience methods); bytes are
  binary-safe and reclaimed from the spool as they are read. `stdio_stream()`
  is rejected on stdin.
- `set_output_file(stream, path)` (or `redirect_stdout` / `redirect_stderr`)
  sends a child output stream directly to a file created or truncated at
  `spawn()`. No bytes pass through the parent. A relative path resolves against
  the parent's current directory; a failed open is returned by `spawn()` as a
  native error code. `set_stdio` on a stream clears any file redirect for that
  stream; `run()`'s stdio override also clears redirects.
- `stdio_pipe()` on stdin opens a writable parent pipe. Feed it with
  `write_stdin` / `write_stdin_text` and call `close_stdin()` so a child reading
  to EOF can exit. Writing more than the child consumes can block until the
  child reads or the pipe is closed/terminated. Writing after the child closed
  its read end fails with `Err(109)` (broken pipe; Windows normalizes
  `ERROR_NO_DATA` and `ERROR_PIPE_NOT_CONNECTED` to `ERROR_BROKEN_PIPE`).
- Process calls are synchronous OS operations and are not connected to the
  async task scheduler or cancellation tokens; there is no process-level
  cancel token. From another thread, `terminate()`, `wait()`, or
  `exit_status()` can reap a child and close its stdin pipe to unblock a stuck
  `write_stdin`.
- There is no unsafe pseudo-asynchronous API in this phase. Execution is
  synchronous at the Nirqoba level: `spawn()` returns immediately, and callers
  use non-blocking `is_running()` / `exit_status()` plus `wait()` when ready.
  True concurrency would require a language-level task/process integration and
  is future work.
- A child that exits normally has a code with the high bit clear. `abnormal` is
  true when the 32-bit exit code has bit 31 set (for example `0xC0000005` for an
  access violation). `success` is true only for code `0`.

##### 1.2 `process.ExitStatus`

```nirqoba
public struct ExitStatus {
    public int64 code;      // OS exit code widened to 64 bits (low 32 bits carry the Win32 code)
    public bool success;    // code == 0
    public bool abnormal;   // (code & 0x80000000) != 0
}
```

##### 1.3 Stdio and stream constants

Signatures: `int function stdio_inherit()`, `stdio_pipe()`, `stdio_null()`,
`stdio_stream()`; `int function stream_stdin()`, `stream_stdout()`,
`stream_stderr()`.

| Function | Value | Meaning |
|---|---:|---|
| `stdio_inherit()` | 0 | Inherit the parent's stream (default for all three streams). If the parent has no usable stream, NUL is used. |
| `stdio_pipe()` | 1 | Create a pipe captured/controlled by `Process` (in-memory capture for output streams, capped at 16 MiB per stream with excess drained/discarded and truncation reported by `nrq_process_stream_truncated`; writable stdin pipe for stdin). |
| `stdio_null()` | 2 | Redirect to the Windows `NUL` device. |
| `stdio_stream()` | 3 | Output streams only: spooled pipe read incrementally with `read_stream_bytes`; unread spool bytes spill to a temporary file and are capped at 16 MiB per stream, with excess drained/discarded and truncation reported by `nrq_process_stream_truncated`. Rejected on stdin. |
| output file | 4 | Output streams only: created via `set_output_file` / `redirect_stdout` / `redirect_stderr`; not accepted directly by `set_stdio`. |
| `stream_stdin()` | 0 | Selector for stdin. |
| `stream_stdout()` | 1 | Selector for stdout. |
| `stream_stderr()` | 2 | Selector for stderr. |

##### 1.4 `process.Command`

Ownership: `Command` owns one runtime builder handle. `Drop` frees it. You can
spawn multiple processes from one builder.

```nirqoba
public class Command {
    public static function new(string program) -> result.Result<Command, int>;
    public result.Result<bool, int> function arg(string argument);
    public result.Result<bool, int> function args(borrow ptr list.List<string_owned> values);
    public result.Result<bool, int> function working_directory(string directory);
    public void function inherit_environment(bool inherit);
    public result.Result<bool, int> function set_env(string name, string value);
    public result.Result<bool, int> function remove_env(string name);
    public result.Result<bool, int> function set_stdio(int stream, int mode);
    public result.Result<bool, int> function set_output_file(int stream, string path);
    public result.Result<bool, int> function redirect_stdout(string path);
    public result.Result<bool, int> function redirect_stderr(string path);
    public result.Result<Process, int> function spawn();
    public result.Result<Output, SpawnError> function run();
}

public enum SpawnError {
    ProgramNotFound,
    PermissionDenied,
    InvalidWorkingDirectory,
    IoError(int)
}

public struct Output {
    public int exit_code;
    public string_owned stdout;
    public string_owned stderr;
}
```

- **`new(program)`**: `program` may be an absolute path, a relative path with a
  separator, or a bare executable name resolved by Windows' standard search
  order (application directory, current directory, System32, Windows, `PATH`).
  Empty or invalid input returns `Err(87)`. Allocation failure returns `Err(8)`.
- **`arg(argument)`**: Appends one argument. Empty strings, spaces, tabs,
  embedded quotes, trailing spaces, and Unicode are preserved. Returns `Err(87)`
  for a null internal argument and `Err(8)` on allocation failure.
- **`args(values)`**: Appends every owned string in list order; borrowed, so the
  caller keeps ownership. Stops at the first failure and returns its error.
- **`working_directory(directory)`**: Sets the child's current directory. An
  empty string clears the setting so the child inherits the parent's current
  directory. Accepts `/` and `\` and Unicode; runtime error occurs at `spawn()`
  if the directory is missing or invalid.
- **`inherit_environment(inherit)`**: `true` (default) copies the parent
  environment as the base; `false` starts from an empty environment. Set/remove
  operations are applied in call order on top of that base. Case-insensitive
  matching follows Windows environment rules; later operations replace earlier
  operations with the same name.
- **`set_env(name, value)`**: Adds/overrides one child-only variable. The parent
  process environment is never changed. Names must be non-empty and must not
  contain `=`; invalid names return `Err(87)`. Values may be empty or Unicode.
- **`remove_env(name)`**: Removes a variable from the child copy. Removing a
  name that is not present succeeds. Invalid names return `Err(87)`.
- **`set_stdio(stream, mode)`**: Sets stdin/stdout/stderr independently. Modes
  are `stdio_inherit()` (0), `stdio_pipe()` (1), `stdio_null()` (2), and, for
  stdout/stderr only, `stdio_stream()` (3). Returns `Err(87)` for an invalid
  selector or mode, for mode 3 on stdin, or for an attempt to set mode 4
  directly. Calling it for a stream clears any output-file redirection set for
  that stream.
- **`set_output_file(stream, path)` / `redirect_stdout(path)` /
  `redirect_stderr(path)`**: Redirect stdout or stderr directly to `path`.
  Returns `Err(87)` for an empty path, stdin, or an invalid stream selector.
  The file is created or truncated at `spawn()` before the child starts; a
  relative path resolves against the parent's current directory. If opening the
  file fails, `spawn()` fails with that native error code and launches nothing.
- **`spawn()`**: Creates the process and returns `Ok(Process)` without waiting.
  Failure returns the Win32 error from `CreateProcessW` or output-file setup,
  for example `2` (`ERROR_FILE_NOT_FOUND`), `3` (`ERROR_PATH_NOT_FOUND`), `267`
  (`ERROR_DIRECTORY`), `193` (`ERROR_BAD_EXE_FORMAT`), or `5`
  (`ERROR_ACCESS_DENIED`).
- **`run()`**: One-shot execution with stdin set to the null device and stdout/stderr captured on separate in-memory pipes, overriding previous stdio choices and clearing output-file redirects on this builder. Waits for exit and returns `Ok(Output)` for any started process (including non-zero exit codes) or `Err(SpawnError)` for startup/pipe/wait failures. Arguments, working directory, and environment configuration are preserved. See `docs/io.md` for error classification, ownership, and NUL/UTF-8 output details.

`process.run(&command)` is a free convenience function equivalent to
`command.run()`. `SpawnError` classifies Win32 startup failures as
`ProgramNotFound` (2/3), `PermissionDenied` (5), `InvalidWorkingDirectory`
(267), or `IoError(code)` for other failures. `Output` owns its captured text
fields; drop releases them. `run()` uses the existing concurrent pipe-draining
`Process` implementation, so large simultaneous output cannot deadlock.

##### 1.5 `process.Process`

Ownership: `Process` owns the OS process handle, pipe handles, reader threads,
and captured-output buffers. `Drop` calls `nrq_process_close` (terminating and
reaping a still-running child) and then frees the handle. After `close()`,
status and captured output remain readable until the value is dropped.

```nirqoba
public class Process {
    public result.Result<bool, int> function wait();
    public bool function is_running();
    public result.Result<ExitStatus, int> function exit_status();
    public result.Result<bool, int> function terminate();
    public result.Result<int, int> function write_stdin(borrow ptr list.List<uint8> data);
    public result.Result<int, int> function write_stdin_text(string text);
    public result.Result<bool, int> function close_stdin();
    public string_owned function stdout_text();
    public string_owned function stderr_text();
    public result.Result<StreamChunk, int> function read_stream_bytes(int stream, int max_bytes, bool nonblocking);
    public result.Result<StreamChunk, int> function read_stdout_bytes(int max_bytes, bool nonblocking);
    public result.Result<StreamChunk, int> function read_stderr_bytes(int max_bytes, bool nonblocking);
    public result.Result<list.List<uint8>, int> function stdout_bytes();
    public result.Result<list.List<uint8>, int> function stderr_bytes();
    public result.Result<bool, int> function close();
}

public class StreamChunk {
    public list.List<uint8> bytes;
    public bool eof;
    public int function length();
    public uint8 function byte_at(int index);
}
```

- **`wait()`**: Blocks until exit, reaps the process, closes pipes and joins
  reader threads. Returns `Ok(true)` or `Err(code)`. Safe to call repeatedly;
  repeated calls return the same stored result.
- **`is_running()`**: Non-blocking. Returns true while running, false after exit
  or close.
- **`exit_status()`**: Non-blocking. Returns `Err(259)` while the child is still
  running, or `Ok(ExitStatus)` after exit. A process that legitimately exits
  with code 259 is reported as `Ok` because the runtime waits on the process
  object rather than probing `GetExitCodeProcess` for `STILL_ACTIVE`.
- **`terminate()`**: Requests termination with `TerminateProcess(..., 1)`.
  Returns `Ok(true)` when the request was sent and `Ok(false)` if the child
  already ended. It does not wait; call `wait()` to reap. Terminated children
  report code 1 with `success=false` and `abnormal=false`.
- **`write_stdin(data)` / `write_stdin_text(text)`**: Writes all bytes to a
  piped stdin and returns the number of bytes written. Returns `Err(6)`
  (`ERROR_INVALID_HANDLE`) when stdin is not a pipe. An empty write to a valid
  pipe succeeds. A child that closed its read end yields `Err(109)`
  (`ERROR_BROKEN_PIPE`). A write can block on a full pipe; another thread can
  reap/close the child through `terminate()`/`wait()`/`exit_status()` to unblock
  it because stdin locking is separate from status cleanup.
- **`close_stdin()`**: Closes the stdin pipe so the child sees EOF. Idempotent;
  succeeds as a no-op when stdin is not piped or already closed.
- **`stdout_text()` / `stderr_text()`**: Return owned UTF-8 copies of captured
  mode-1 bytes (up to the current snapshot point). Empty when there is no
  output or when allocation fails. Embedded NUL truncates the text view.
- **`read_stream_bytes(stream, max_bytes, nonblocking)`**: Reads up to
  `max_bytes` (> 0) from a stdout/stderr stream opened with `stdio_stream()`.
  Returns `Ok(StreamChunk)`. `chunk.bytes` is binary-safe; `chunk.length()` and
  `chunk.byte_at(index)` (0 when out of range) access it. Blocking mode waits
  for at least one byte or EOF; non-blocking mode returns an empty chunk when
  nothing is pending. `chunk.eof` is true once the reader reached EOF and all
  buffered bytes were returned; at EOF with no bytes the chunk is empty with
  `eof == true`. Returns `Err(6)` when the stream was not opened with mode 3
  and `Err(87)` for a bad stream/size/pointer. Unread bytes are spooled to a
  temporary file and reclaimed as consumed; the spool is freed on close/drop.
  `read_stdout_bytes` / `read_stderr_bytes` select the stream automatically.
- **`stdout_bytes()` / `stderr_bytes()`**: Return owned `List<uint8>` copies of
  mode-1 captured output, or `Err(code)` when allocation/copying fails. Empty
  capture returns an empty list.
- **`close()`**: Terminates and reaps a running child, closes OS resources
  (including mode-3 spool files), and keeps status/output readable. Idempotent.

##### 1.6 Module helpers

```nirqoba
public result.Result<string_owned, int> function current_executable();
public string_owned function error_message(int code);
```

- **`current_executable()`**: Returns the absolute path of the running image
  (UTF-8 owned) or `Err(code)` if Windows cannot report it.
- **`error_message(code)`**: Returns a readable message for a Win32 error code,
  or `"Unknown process error"` if allocation fails.

##### 1.7 Process example

```nirqoba
import list;
import process;
import result;
import string;

int function main() {
    let result.Result<process.Command, int> made = process.Command.new("findstr.exe");
    switch (made) {
        case Result.Ok(process.Command command): {
            let list.List<string_owned> find_args = string.split("/n|alpha", "|");
            command.args(&find_args);
            command.set_stdio(process.stream_stdin(), process.stdio_pipe());
            command.set_stdio(process.stream_stdout(), process.stdio_pipe());
            command.set_stdio(process.stream_stderr(), process.stdio_pipe());
            let result.Result<process.Process, int> spawned = command.spawn();
            switch (spawned) {
                case Result.Ok(process.Process child): {
                    child.write_stdin_text("alpha\nbeta\n");
                    child.close_stdin();
                    child.wait();
                    print(child.stdout_text());          // "1:alpha\n"
                    print(child.is_running());           // false
                    let result.Result<process.ExitStatus, int> status = child.exit_status();
                    switch (status) {
                        case Result.Ok(process.ExitStatus done): {
                            print(done.success);         // true
                        }
                        case Result.Err(int code): { print(code); }
                    }
                }
                case Result.Err(int code): { print(code); }
            }
        }
        case Result.Err(int code): { print(code); }
    }
    return 0;
}
```

##### 1.8 Windows limitations and notes

- `CreateProcessW` receives an argv-style command line; the child's own runtime
  or CRT decides how it parses that line. Non-Windows command-line conventions
  (single quotes, glob expansion by a shell) are not applied because no shell is
  involved.
- Standard handles use `STARTF_USESTDHANDLES`. A child that expects a console
  (for interactive input or console APIs) needs inherited stdio or a console
  allocation; piped streams are anonymous pipes, not consoles.
- `terminate()` is forceful (`TerminateProcess`) and does not run child
  destructors or flush the child's buffers. Graceful shutdown requires an
  application protocol through stdin/signals as supported by the child.
- If a grandchild inherits a captured pipe handle and keeps it open after the
  direct child exits, `wait()` cannot finish joining the reader thread until
  the handle closes. Children that break away should not inherit capture pipes.
- `write_stdin` blocks if the child does not read and the pipe buffer fills.
  Keep readers active or close/terminate from another thread.
- Mode 3 keeps at most 16 MiB of unread spool data per stream and spools
  unread output to a temporary file in the system temp directory: RAM stays
  bounded, outstanding unread bytes below the cap consume disk space until
  they are drained or the process closes, excess bytes are drained and
  discarded, truncation is reported by `nrq_process_stream_truncated`, and
  spool I/O failures surface as native I/O errors.
- Mode 1 (`stdio_pipe`) and `run()` captures are capped at 16 MiB per stream;
  excess bytes are drained and discarded and truncation is reported by
  `nrq_process_stream_truncated`. Use mode 4 for exact output beyond the cap.
- Process calls are synchronous and independent of the async scheduler and
  cancellation tokens; there is no process cancel token. Poll with
  `is_running()`/`exit_status()` or terminate from another thread.
- Exit code 1 from `TerminateProcess` is indistinguishable from a child that
  voluntarily exited with code 1.
- Environment variable ordering uses Windows's case-insensitive environment
  block rules; the block is UTF-16 and supports Unicode names and values.
- Runtime errors are native codes (Win32 codes on Windows, POSIX errors mapped
  on Linux into the same `Result<_, int>` surface); both backends are validated
  on their respective platforms for the current release.

#### 2. Environment variables (`import env;`)

##### 2.1 Scope and semantics

- The environment surface operates on the **current process's** environment
  block. `env.set` and `env.remove` mutate process-wide state and are visible to
  later `env.exists`, `env.var`, `env.entries`, and child processes that inherit
  the environment. There is no thread synchronization guarantee in this phase.
- Child processes receive an isolated copy configured through `process.Command`;
  a child cannot mutate its parent's environment, and changing a child's
  environment does not mutate the parent.
- Names are case-insensitive on Windows. Values are arbitrary UTF-8 strings
  including the empty string. A defined empty value is distinct from a missing
  variable.
- Missing variables report `Err(203)` (`ERROR_ENVVAR_NOT_FOUND`).
- Enumeration hides Windows drive pseudo-variables (`=C:=...`), sorts entries by
  name (Windows case-insensitive name order), and returns owned copies that do
  not alias live environment storage.

##### 2.2 Public API

```nirqoba
public struct Entry {
    public string_owned name;
    public string_owned value;
}

public void function exit(int code);
public list.List<string_owned> function args();
public bool function exists(string name);
public result.Result<string_owned, int> function var(string name);
public result.Result<bool, int> function set(string name, string value);
public result.Result<bool, int> function remove(string name);
public result.Result<list.List<Entry>, int> function entries();
```

- **`exit(code)`**: Terminates the process immediately with the OS exit code
  after flushing standard streams. Destructors do not run.
- **`args()`**: Returns every command-line argument after the executable path,
  in order, as owned strings. Parsed from the UTF-16 process command line so
  Unicode is preserved. The list and every string are owned by the caller.
- **`exists(name)`**: True if `name` is defined, including when its value is
  empty. Returns false for missing names (and treats an invalid null name as
  absent).
- **`var(name)`**: `Ok(value)` with an owned copy, `Err(203)` when unset, or
  `Err(87)` for an invalid name (for example containing `=`).
- **`set(name, value)`**: Sets or creates a variable in the current process.
  Returns `Ok(true)` or `Err(code)`. Invalid names (empty or containing `=`)
  return `Err(87)`. An empty value is allowed and defines the variable.
- **`remove(name)`**: Removes a defined variable and returns `Ok(true)`. A
  missing variable returns `Err(203)`, not silent success. Invalid names return
  `Err(87)`.
- **`entries()`**: Returns a sorted snapshot of `Entry` values, or `Err(8)` when
  the snapshot cannot be allocated. The list owns all names and values.

##### 2.3 Environment example

```nirqoba
import env;
import result;

int function main() {
    let result.Result<bool, int> set_result = env.set("NRQ_BUILD_MODE", "release");
    print(set_result.is_ok());             // true
    print(env.exists("NRQ_BUILD_MODE"));   // true

    let result.Result<string_owned, int> mode = env.var("NRQ_BUILD_MODE");
    switch (mode) {
        case Result.Ok(string_owned value): { print(value); }  // release
        case Result.Err(int code): { print(code); }
    }

    let result.Result<string_owned, int> missing = env.var("NRQ_NOT_SET");
    switch (missing) {
        case Result.Ok(string_owned value): { print("unexpected"); }
        case Result.Err(int code): { print(code); }            // 203
    }
    print(env.remove("NRQ_BUILD_MODE").is_ok());               // true
    return 0;
}
```

#### 3. Filesystem (`import fs;`)

##### 3.1 Common rules

- Paths are UTF-8 and converted to UTF-16, so Unicode filenames and directories
  work losslessly. `/` is accepted as a separator by runtime path APIs.
- Every fallible function returns `Result<T, int>` with a Win32 error code on
  failure (`0` is never an error value). `fs.error_message(code)` converts a
  code to readable text.
- Directory listings (`list_dir`) and recursive walks (`walk`) are sorted by
  UTF-8 byte order for deterministic results. `walk` excludes the root itself,
  reports directory reparse points, and **does not descend** into them, avoiding
  symlink/junction cycles.
- Overwrite policies are explicit on `copy_file` and `move_file`; `rename`
  replaces an existing target file where Windows allows it.
- Ownership: returned strings and lists are owned by the caller and released at
  scope end. `fs.File` owns one OS handle; `Drop` closes it if `close()` was not
  called. Runtime allocations copied out of C buffers are always freed by the
  wrapper after copying.
- Read-only files are not deleted by `remove_file`; clear the attribute with
  `set_readonly(path, false)` first. `remove_dir_all` clears read-only
  attributes for entries it removes and does not traverse directory reparse
  points.

##### 3.2 Types and constants

```nirqoba
public struct FileMetadata {
    public int64 size;
    public int64 modified_time_ms;   // Unix milliseconds (UTC)
    public int64 created_time_ms;    // Unix milliseconds (UTC)
    public int attributes;           // portable bit mask
}

public struct WalkEntry {
    public string_owned path;
    public int kind;                 // type_file() or type_directory()
}
```

Constant functions:

- File kinds: `type_file() = 1`, `type_directory() = 2`.
- Metadata attribute bits: `attribute_readonly() = 1`, `attribute_hidden() = 2`,
  `attribute_system() = 4`, `attribute_directory() = 8`,
  `attribute_archive() = 16`, `attribute_reparse_point() = 32`.
- Open-mode flags for `File.open` (bitwise OR): `open_read() = 1`,
  `open_write() = 2`, `open_append() = 4`, `open_create() = 8`,
  `open_truncate() = 16`, `open_exclusive() = 32`, `open_secure() = 64`. At
  least one access flag (read/write/append) is required; `open_create()` opens
  an existing file without truncating it or makes a new file;
  `open_exclusive()` with create fails if the path exists; `open_secure()` is
  the handle-anchored secure-open flag on Windows and is ignored as a hint on
  platforms without handle-anchored opens (see 3.6).
- Seek origins: `seek_begin() = 0`, `seek_current() = 1`, `seek_end() = 2`.

##### 3.3 Whole-file and directory API

```nirqoba
public result.Result<list.List<uint8>, int> function read_bytes(string path);
public result.Result<int, int> function write_bytes(string path, borrow ptr list.List<uint8> data);
public bool function exists(string path);
public result.Result<bool, int> function same_file(string first, string second);
public result.Result<int64, int> function file_size(string path);
public result.Result<string_owned, int> function read_text(string path);
public result.Result<bool, int> function write_text(string path, string content);
public result.Result<bool, int> function append_text(string path, string content);
public result.Result<int, int> function append_bytes(string path, borrow ptr list.List<uint8> data);
public bool function is_file(string path);
public bool function is_dir(string path);
public result.Result<bool, int> function create_dir(string path);
public result.Result<bool, int> function create_dir_all(string path);
public result.Result<bool, int> function remove_file(string path);
public result.Result<bool, int> function remove_dir(string path);
public result.Result<bool, int> function remove_dir_all(string path);
public result.Result<bool, int> function rename(string src, string dst);
public result.Result<bool, int> function copy_file(string src, string dst, bool overwrite);
public result.Result<bool, int> function move_file(string src, string dst, bool overwrite);
public result.Result<FileMetadata, int> function metadata(string path);
public result.Result<int64, int> function modified_time_ms(string path);
public result.Result<bool, int> function set_readonly(string path, bool readonly);
public result.Result<int, int> function file_type(string path);
public string_owned function error_message(int code);
public result.Result<list.List<string_owned>, int> function list_dir(string path);
public result.Result<string_owned, int> function current_dir();
public result.Result<string_owned, int> function temp_dir();
public result.Result<string_owned, int> function create_temp_file(string prefix, string suffix);
public result.Result<string_owned, int> function create_temp_dir(string prefix);
public result.Result<list.List<WalkEntry>, int> function walk(string root);
```

- **`read_bytes(path)`**: Loads the whole file into an owned `List<uint8>`. Use
  `fs.File.read_chunk` for large files to avoid loading them into memory.
- **`write_bytes(path, data)`**: Creates or truncates `path` and writes all
  bytes; returns the count written. An empty list writes an empty file.
- **`exists` / `is_file` / `is_dir`**: Existence and type checks; do not follow
  reparse points differently than Win32 metadata does.
- **`same_file(first, second)`**: Compares physical file identity through
  `nrq_fs_same_file` (volume serial plus file index on Windows, `st_dev` plus
  `st_ino` on POSIX). It catches hard links, junctions, symlinks, 8.3 short
  names, `\\?\` prefixes, trailing dot/space aliases and case variants, and
  returns `Err` when a path is missing. The comparison is not atomic with a
  later open. Unit test `FsStreamRuntimeTest.SameFileComparesPhysicalIdentity`
  includes a hard-link case.
- **`file_size(path)`**: Exact byte size as `int64`.
- **`read_text` / `write_text` / `append_text`**: UTF-8 text helpers. `write_text`
  creates or truncates; `append_text` creates if absent and appends otherwise.
- **`append_bytes`**: Appends raw bytes, creating the file when absent.
- **`create_dir`**: Creates one directory; fails if parent is missing or path
  exists. **`create_dir_all`** creates missing parents and accepts existing
  directories; a file in the path is an error. Both use the pinned,
  non-reparse traversal on Windows.
- **`remove_file`**: Deletes a file; read-only files fail. On Windows the
  target is opened/removed without following a final reparse point.
- **`remove_dir`**: Deletes an empty directory only. On Windows the directory
  is validated through pinned ancestor handles.
- **`remove_dir_all`**: Recursively deletes a directory tree, clearing
  read-only attributes and removing reparse points as links without descending.
  On Windows traversal uses the same secure path checks; removing a
  reparse-point leaf removes the link without descending.
- **`rename(src, dst)`**: Renames or moves, replacing an existing destination
  file.
- **`copy_file` / `move_file`**: Explicit `overwrite` policy. With `false`, an
  existing destination is an error; with `true`, it is replaced. Missing source,
  locked destination, or read-only target failures return the Win32 code.
- **`metadata(path)`**: Size (0 for directories), modification/creation times as
  Unix milliseconds, and portable attribute bits.
- **`modified_time_ms(path)`**: Convenience for only the last-write time.
  Named `_ms` because older code may use the compiler intrinsic
  `fs.modified_time`, which is a raw `int64` and not this `Result` wrapper.
- **`set_readonly(path, readonly)`**: Sets or clears the read-only attribute.
- **`file_type(path)`**: `Ok(type_file())` or `Ok(type_directory())`, or
  `Err(code)` for a missing/inaccessible path.
- **`error_message(code)`**: Readable message; falls back to a generic string if
  the runtime cannot allocate it.
- **`list_dir(path)`**: Entry names only (no `.`/`..`), sorted by UTF-8 bytes.
  Each name is owned by the list.
- **`current_dir()` / `temp_dir()`**: Owned absolute process current directory
  and system temporary directory without a trailing separator.
- **`create_temp_file(prefix, suffix)` / `create_temp_dir(prefix)`**: Create a
  uniquely named file/directory in the system temporary directory using safe
  exclusive creation. The caller owns the path and must remove it. Prefix and
  suffix must not contain path separators or characters reserved in Windows
  filenames.
- **`walk(root)`**: Recursive depth-first sorted walk returning `WalkEntry`
  values; reparse-point directories are reported but not descended. Returns the
  first listing/metadata error.

##### 3.4 Streaming handles (`fs.File`)

```nirqoba
public class File {
    public static function open(string path, int mode) -> result.Result<File, int>;
    public static function open_existing(string path) -> result.Result<File, int>;
    public bool function is_open();
    public result.Result<list.List<uint8>, int> function read_chunk(int max_bytes);
    public result.Result<int, int> function write_bytes(borrow ptr list.List<uint8> data);
    public result.Result<int, int> function write_text(string text);
    public result.Result<bool, int> function flush();
    public result.Result<int64, int> function seek(int64 offset, int origin);
    public result.Result<int64, int> function tell();
    public result.Result<int64, int> function size();
    public result.Result<bool, int> function close();
}
```

- **`open(path, mode)`**: Opens with the OR of `open_*` flags. **`open_existing`**
  is `open(path, open_read())`. With `open_secure()` on Windows, the runtime
  rejects `\\?\` and `\\.\` prefixes, pins the root and every strict ancestor
  directory with `FILE_FLAG_OPEN_REPARSE_POINT` handles without delete sharing,
  rejects any ancestor or target reparse point with Win32 error `1921`
  (`ERROR_CANT_RESOLVE_FILENAME`) mapped to `ERR_UNSAFE_PATH`, and opens the
  target with `FILE_FLAG_OPEN_REPARSE_POINT` plus a post-open attribute check.
  Secure opens use `CREATE_NEW` for `open_create()` plus `open_exclusive()`,
  `OPEN_ALWAYS` for `open_create()`, and `OPEN_EXISTING` otherwise; truncation
  is applied only after the handle is validated, never via
  `CREATE_ALWAYS`/`TRUNCATE_EXISTING`. POSIX ignores `open_secure()` as a hint.
- **`is_open()`**: True until `close()` or `Drop`.
- **`read_chunk(max_bytes)`**: Reads up to `max_bytes` bytes from the current
  position into an owned `List<uint8>`. An empty list means EOF. Chunked reads
  keep memory bounded for large files.
- **`write_bytes` / `write_text`**: Write all bytes/text at the current position
  (append handles write at the end) and return the count written.
- **`flush()`**: Flushes OS buffers for the handle.
- **`seek(offset, origin)`**: Moves the pointer using `seek_begin()`,
  `seek_current()` or `seek_end()` and returns the new absolute offset.
- **`tell()` / `size()`**: Current absolute position and current byte size.
- **`close()`**: Closes the handle. Calling it again returns `Ok(true)`; after
  close, other operations return `Err(6)` (invalid handle). `Drop` closes an
  unclosed handle. File failures such as sharing violations, read-only targets,
  and missing paths return their Win32 error codes.

##### 3.5 Filesystem example

```nirqoba
import fs;
import result;

int function main() {
    let result.Result<string_owned, int> temp = fs.create_temp_dir("demo-");
    switch (temp) {
        case Result.Ok(string_owned dir): {
            let string_owned file = dir + "/notes.txt";
            print(fs.write_text(file, "hello").is_ok());   // true
            print(fs.append_text(file, " world").is_ok()); // true
            let result.Result<string_owned, int> text = fs.read_text(file);
            switch (text) {
                case Result.Ok(string_owned value): { print(value); }
                case Result.Err(int code): { print(fs.error_message(code)); }
            }
            fs.remove_dir_all(dir);
        }
        case Result.Err(int code): { print(code); }
    }
    return 0;
}
```

##### 3.6 Windows limitations and notes

- Win32 error codes differ from POSIX `errno`; code such as `2`, `3`, `5`, `32`
  (sharing violation), `80` (file exists), `87`, `123`, and `267` keep their
  Windows meanings.
- File names that Win32 cannot represent (reserved device names, trailing dots
  or spaces, invalid characters) fail through the underlying Win32 call.
- No path length extension beyond Windows' handling is added in this phase;
  very long paths may need the `\\?\` prefix where supported, but secure opens
  reject `\\?\`/`\\.\` prefixes.
- Reparse points are reported with `attribute_reparse_point()`; `walk` and
  `remove_dir_all` intentionally do not traverse directory links to prevent
  cycles or deleting another tree.
- Secure opens (`open_secure()`) and the pinned traversal used by
  `create_dir*`/`remove_file`/`remove_dir*` reject reparse points in an
  ancestor or target with Win32 error `1921`. Ordinary `rename`, `copy_file`,
  `move_file` and non-secure metadata/read helpers were not converted to the
  pinned traversal. Windows validates this behavior for the current release;
  POSIX treats `open_secure()` as a hint. Windows-only secure-open, archive
  rollback/adversarial and same-path GZIP alias fixtures are skipped on Linux.
- There are no ACL/security APIs, file locking APIs, atomic multi-file
  transactions, or change notifications in this phase. Share modes follow the
  Win32 calls used by the runtime, so another process can lock or deny access,
  and those failures surface as error codes.
- `create_temp_file` creates an empty file; the caller owns cleanup.
- Timestamps are converted from FILETIME to Unix milliseconds (UTC); values
  before 1970 clamp to 0.

#### 4. Path manipulation (`import path;`)

##### 4.1 Lexical normalization versus canonicalization

`path.normalize` is **lexical only**. It maps separators to `/`, collapses
repeated separators, resolves `.` and `..` textually, preserves drive and UNC
roots, and keeps leading `..` on relative paths. It never touches the
filesystem, resolves symlinks/junctions, expands 8.3 short names, fixes case, or
checks existence. `path.absolute` additionally queries the process current
directory and normalizes the combination, but it is still not filesystem
canonicalization: obtaining a canonical path (links resolved, actual on-disk
casing and existence validated) requires dedicated filesystem APIs and is not
provided by this phase.

Both `/` and `\` are accepted on input. `normalize` emits `/`. Slice-returning
functions preserve the input's separator style where applicable. Text is UTF-8,
so spaces and Unicode pass through unchanged.

##### 4.2 Public API

```nirqoba
public bool function is_unc(string p);
public bool function is_absolute(string p);
public string_owned function drive(string p);
public string_owned function join(string a, string b);
public string_owned function join_all(borrow ptr list.List<string_owned> parts);
public string_owned function normalize(string p);
public result.Result<string_owned, int> function absolute(string p);
public string_owned function dirname(string p);
public string_owned function basename(string p);
public string_owned function stem(string p);
public string_owned function extension(string p);
public string_owned function with_extension(string p, string ext);
public result.Result<string_owned, int> function relative(string path_value, string base);
```

- **`is_unc(p)`**: True for paths starting with `//server/share` (or `\\server\share`
  input), including `//server`; false otherwise.
- **`is_absolute(p)`**: True for UNC paths, drive-absolute paths (`C:\`/`C:/`),
  and paths starting with a separator (`\foo`, `/foo`). Drive-relative paths
  such as `C:foo` return false.
- **`drive(p)`**: Returns the two-character drive prefix (`C:`) preserving case,
  or `""` for UNC/root-relative/relative paths.
- **`join(a, b)`**: Joins with `/`; if `b` is rooted, returns a copy of `b`. An
  empty `a` or `b` does not add a separator.
- **`join_all(parts)`**: Left-to-right `join` over owned components; each rooted
  component resets the accumulated path, matching Windows path-combine rules.
- **`normalize(p)`**: Lexical normalization as described above. Empty input
  becomes `.`; drive roots become `C:/`; UNC roots keep `//server/share`.
- **`absolute(p)`**: Resolves `p` against the current directory and normalizes
  it. Rooted input is normalized without filesystem access; root-relative input
  attaches the current drive/UNC root; drive-relative `C:foo` attaches the
  current directory when the drive matches and otherwise returns `Err(87)`.
  Returns `Err(code)` only when the current directory cannot be queried or a
  drive-relative path names another drive.
- **`dirname(p)`**: Parent directory, or `.` when no directory prefix exists.
  Drive roots and UNC share roots return themselves; trailing separators are
  removed from ordinary results.
- **`basename(p)`**: Final component excluding trailing separators; roots return
  `""`.
- **`stem(p)`**: Basename without its final extension.
- **`extension(p)`**: Extension without the leading `.`; returns `""` when
  absent or a dotfile has no further dot. `with_extension(p, ext)` replaces the
  extension, strips a leading `.` from `ext`, and removes the extension when
  `ext` is empty.
- **`relative(path_value, base)`**: Lexical relative path from directory `base`
  to `path_value`. Both must be rooted and share the same drive or UNC root;
  otherwise returns `Err(87)`. Components compare ASCII case-insensitively
  without Unicode case folding. Result uses `/`; equal paths yield `.`. `base`
  is always treated as a directory.

##### 4.3 Path example

```nirqoba
import path;

int function main() {
    print(path.is_absolute("C:/work/main.nrqba"));      // true
    print(path.is_absolute("src/main.nrqba"));          // false
    print(path.normalize("C:\\work\\src\\..\\main.nrqba")); // C:/work/main.nrqba
    let string_owned joined = path.join("C:/work", "src/app.nrqba");
    print(path.dirname(joined));                        // C:/work/src
    print(path.basename(joined));                       // app.nrqba
    print(path.stem(joined));                           // app
    print(path.extension(joined));                      // nrqba
    print(path.with_extension(joined, ".txt"));         // C:/work/src/app.txt
    return 0;
}
```

##### 4.4 Windows limitations

- Lexical `..` handling cannot know whether a component is a link; it resolves
  textually only. Use `fs` to observe the filesystem.
- UNC normalization validates only the textual `//server/share` shape; it does
  not verify reachability.
- Case comparison in `relative` is ASCII-only; Unicode case folding is not
  applied.
- Extended-length `\\?\` paths are treated as text and not specially
  canonicalized.

#### 5. Wildcard matching and globbing (`import glob;`)

##### 5.1 Pattern grammar and rules

- Patterns accept `/` and `\` as equivalent separators. Patterns are relative
  unless they name a drive, UNC share, or explicit root.
- Inside one path component, `*` matches zero or more characters and `?` matches
  exactly one Unicode code point (not one UTF-8 byte).
- A component that is exactly `**` matches zero or more complete directory
  components. `src/**/*.nrqba` matches `src/app.nrqba`,
  `src/sub/nested.nrqba`, and `src/sub/deep/leaf.nrqba`. `**/*.txt` matches a
  root-level `a.txt` as well as nested files. `**` never crosses a drive/UNC
  root, and `src/**` matches everything below `src` at any depth.
- Literals match ASCII case-insensitively; non-ASCII text compares exactly.
  Character classes (`[a-z]`) are literal characters, not wildcards.
- Hidden entries are names beginning with `.` or carrying the Windows hidden
  attribute. Wildcard components (`*`, `?`) and `**` skip hidden entries unless
  `include_hidden` is true or the wildcard component itself begins with `.`
  (for example `.*` or `.hidden*`). A **literal** component that names an entry
  explicitly still matches a hidden entry, so absolute paths through directories
  such as `AppData` work.
- Results use `/` separators, are sorted by UTF-8 byte order, and are
  duplicate-free across overlapping patterns. Results keep the relative or
  absolute form of the pattern. Missing roots and unreadable directories produce
  no entries rather than an error. Relative exclusions match relative results
  directly and match a suffix of absolute results.
- Traversal is pattern-driven and shares one directory-listing cache across all
  patterns in a request, avoiding repeated walks of the same directories.
  Reparse-point directories are not descended into, preventing cycles.
- Errors: `Err(87)` for an empty or invalid pattern (including `..` components,
  drive-relative patterns such as `C:relative/*.txt`, and wildcards in a UNC
  server/share root) and `Err(8)` when a request cannot be allocated.
  `nrq_glob_match` (backing `matches`) is a pure lexical match and returns false
  for an empty pattern or null path.

Required patterns covered by tests and integration fixtures: `*.nrqba`, `*.cpp`,
`src/*.nrqba`, `src/**/*.nrqba`, `assets/*`, `**/*.txt`.

##### 5.2 Public API

```nirqoba
public bool function matches(string pattern, string path);
public result.Result<list.List<string_owned>, int> function glob(string pattern);
public result.Result<list.List<string_owned>, int> function glob_excluding(
    string pattern,
    borrow ptr list.List<string_owned> excludes
);
public result.Result<list.List<string_owned>, int> function glob_many(
    borrow ptr list.List<string_owned> patterns,
    borrow ptr list.List<string_owned> excludes,
    bool include_hidden
);
```

- **`matches(pattern, path)`**: Pure lexical match without touching the
  filesystem; follows the wildcard, `**`, separator, and dot-prefix hidden rules
  above. The Windows hidden attribute is not visible to a pure path match.
- **`glob(pattern)`**: Traverses the filesystem for one pattern. Returns owned
  result paths or `Err(code)`.
- **`glob_excluding(pattern, excludes)`**: Same as `glob` with exclusion
  patterns applied; excluded matches are removed from the result.
- **`glob_many(patterns, excludes, include_hidden)`**: Traverses once for all
  patterns with a shared listing cache, applies exclusions, optionally includes
  hidden entries, and returns a sorted duplicate-free owned list.
- **`glob.matches` naming**: the public function is named `matches` because
  `match` is a language keyword and cannot be used as a member name.
- Ownership: every returned path string is owned by the caller's list; `excludes`
  and `patterns` are borrowed. No runtime request handle survives the call.

##### 5.3 Glob example

```nirqoba
import glob;
import list;
import result;
import string;

int function main() {
    let result.Result<list.List<string_owned>, int> files = glob.glob("src/**/*.nrqba");
    switch (files) {
        case Result.Ok(list.List<string_owned> entries): {
            var int i = 0;
            while (i < list.list_len<string_owned>(&entries)) {
                print(string.at(&entries, i));
                i = i + 1;
            }
        }
        case Result.Err(int code): { print(code); }
    }

    var list.List<string_owned> patterns = list.list_new<string_owned>(2);
    list.list_push<string_owned>(&patterns, "" + "**/*.nrqba");
    list.list_push<string_owned>(&patterns, "" + "**/*.cpp");
    var list.List<string_owned> excludes = list.list_new<string_owned>(1);
    list.list_push<string_owned>(&excludes, "" + "**/generated/**");
    let result.Result<list.List<string_owned>, int> all = glob.glob_many(
        &patterns, &excludes, false
    );
    switch (all) {
        case Result.Ok(list.List<string_owned> entries): { print(list.list_len<string_owned>(&entries)); }
        case Result.Err(int code): { print(code); }
    }
    return 0;
}
```

##### 5.4 Windows limitations

- Matching is ASCII case-insensitive for literals; non-ASCII case-insensitive
  matching is not applied.
- Only `*`, `?`, and whole-component `**` are special. Brace expansion,
  character classes, negation syntax, and `..` pattern components are not
  supported.
- Hidden-attribute detection reads the entry's metadata during traversal; a
  pure `matches` call can only see dot-prefixed names.
- Unreadable directories are skipped silently by globbing (matching the
  "missing/unreadable roots produce no entries" contract), whereas `fs.walk`
  reports the first error.
- Reparse-point directories are listed only when a pattern names them as an
  entry; they are not traversed, so links are not followed.

#### 6. Runtime ABI and architecture

- Public Nirqoba code imports only `lib/std/*.nrqba`. The public modules never
  expose Win32 handle values, `HANDLE` types, UTF-16 buffers, or Windows path
  prefixes.
- Runtime C ABI backends live in `runtime/src/*_windows.cpp` and are declared in
  `runtime/include/nirqoba/runtime/*.h`:
  - `env.h` / `env_windows.cpp`: UTF-16 environment reads, writes, removal,
    sorted enumeration, and exit.
  - `fs_ops.h` / `fs.cpp`: filesystem operations, metadata, `nrq_fs_same_file`
    physical identity, secure pinned traversal for `fs.open_secure()` and
    directory creation/removal, streaming file handles, temp entries, and error
    text.
  - `glob.h` / `glob_windows.cpp`, `glob_linux.cpp`: pattern compiler, request
    handle, shared directory cache, and matching/traversal engine.
  - `io.h` / `io_windows.cpp`, `io_linux.cpp`: `nrq_io_write_stdout` and
    `nrq_io_write_stderr` exact-byte complete-write loops with per-stream
    serialization, plus existing print/input runtime helpers. Both backends are
    validated for the current release.
  - `process.h` / `process_windows.cpp` and `process_linux.cpp`: command
    builder, direct executable launch (`CreateProcessW` / Linux
    `open`/`fstat`/`faccessat`/`execveat`), environment block construction,
    handle inheritance/close-on-exec setup, stdio pipes, the 16 MiB per-stream
    capture/spool cap with `nrq_process_stream_truncated`, mode-3 spooled
    streaming, mode-4 output-file redirection, reader threads,
    wait/status/terminate, and cleanup. Both backends are validated on their
    platforms for the current release; Linux serializes environment access
    under `env_sync.h`. Micro-Phase 6 added the Nirqoba-level
    `SpawnError`/`Output`/`run()` wrapper; Micro-Phase 18 added
    stream/output-file stdio modes and incremental reads to this same runtime.
    No duplicate process subsystem was added.
  - `args.h` / `args_windows.cpp`: entry-wrapper argument bridge; the wrapper
    calls `nrq_args_build_unicode`, which parses `GetCommandLineW()` into
    persistent UTF-8 storage. `nrq_args_build` remains for ABI compatibility and
    tests.
- Internal shared OS helpers live in `runtime/src/win32_utf.h`: UTF-8/UTF-16
  conversion, `/` to `\` path mapping, UTF-8 duplication, Win32 error text, and
  FILETIME to Unix millisecond conversion.
- Compiler/runtime changes in this phase are limited to the entry-wrapper
  argument call (`nrq_args_build_unicode`) and the runtime's UTF-16 command-line
  parser; HMMM/CDMM ownership and collection machinery are unchanged. Filesystem
  wrappers continue to release borrowed runtime buffers after copying into
  CDMM-owned values.
- The legacy file runtime (`runtime/src/file_windows.cpp`) was migrated to
  UTF-16 wide paths so older `file.*` builtins and `fs.write_text` preserve
  Unicode while keeping their existing ABI.

##### 6.1 Cross-platform contracts for future backends

A non-Windows backend must preserve the public module contracts above; Linux
and Windows backends are both validated for the current release, and macOS has
no backend.

1. **Standard streams**: exact-byte writes with no newline/prefix/suffix; empty
   string success no-op even on invalid/closed handles; non-empty write returns
   false on failure without terminating the process; complete-write loop with
   partial-write and zero-progress handling; direct OS writes with documented
   buffering/flush; per-stream serialization with contiguous call bytes and
   independent stdout/stderr locks; no shell or environment interpretation.
2. **Process**: direct execution without a shell by default; argv-safe argument
   passing with spaces, quotes, Unicode, and metacharacters; explicit working
   directory; child environment inherit/replace/modify; independent stdout/stderr
   capture without deadlocks; stdin pipe feed/close with broken pipe reported as
   109; wait, non-blocking running check, exit status with normal/abnormal
   classification, explicit terminate, configurable stdio modes
   inherit(0)/pipe(1)/null(2)/spooled stream(3)/output file(4), incremental
   binary-safe stream reads with bounded memory and EOF reporting, validation
   errors 6 (not a stream-mode handle) and 87 (invalid argument), cleanup on
   drop, and no process/scheduler cancellation coupling. Error values are
   platform error codes, documented per backend; error code 259 for "still
   running" in `exit_status` is a public contract shared across platforms.
3. **Environment**: process-scoped read/exists/set/remove/enumerate; Unicode
   lossless; missing variable reports `Err(203)` or the documented portable
   mapping on other platforms; enumeration sorted and excluding platform-internal
   pseudo-variables; child isolation via `process.Command`; no silent global
   mutation in child setup.
4. **Filesystem**: existence/type checks; whole-file read/write/append; copy/move
   with explicit overwrite; rename/delete; single and recursive directory
   creation/removal; sorted listing and recursive walk without reparse/cycle
   descent; metadata with portable attribute bits; read-only control; temp file
   and directory creation; chunked streaming handles with explicit close/drop;
   deterministic error reporting and UTF-8 paths. Large-file paths must avoid
   unnecessary full-file copies when streaming.
5. **Path**: lexical normalization distinct from canonicalization; drive/root
   and UNC-equivalent roots handled; `/` output from normalize; parent/basename/
   stem/extension/with_extension; absolute/relative resolution; spaces and
   Unicode preserved; component comparison and case rules documented per
   platform.
6. **Glob**: `*`, `?`, whole-component `**`; exclusions; deterministic sorted
   duplicate-free results; hidden policy documented; UTF-8/code-point `?`;
   pattern-driven traversal with a shared directory listing cache; no following
   of link directories; errors for invalid patterns; missing roots yield empty
   results.
7. **Ownership**: all returned owned strings/lists/handles are released by the
   caller's scope or `Drop`; no runtime allocation outlives a call without an
   explicit free path; outputs stay valid until the owning value is dropped.

#### 7. Known limitations and remaining Altair dependencies

Implemented and verified on Windows:

- Process execution, argument quoting, working directories, environment
  isolation, independent stdout/stderr pipes, stdin pipes, large concurrent
  output without deadlock, exit codes, abnormal exit detection, running checks,
  termination, and Drop cleanup.
- Environment read/exists/set/remove/enumerate with Unicode, empty values, and
  isolation in child process configuration.
- Filesystem whole-file, directory, metadata, attribute, temp, recursive walk,
  and streaming handle APIs with Unicode and read-only handling.
- Lexical path manipulation including UNC, drive roots, `.`/`..`, relative paths,
  extension handling, and Unicode.
- Glob matching and traversal for single, excluded, and multi-pattern requests
  with deterministic ordering, deduplication, hidden policy, and shared cache.

Micro-Phase 6 (`1.014-beta`) additions verified on Windows:

- `io.write_stdout` / `io.write_stderr` exact bytes, empty-string no-op,
  invalid/closed handle failure, redirected files, large partial pipe writes,
  and serialized concurrent calls (unit, integration, and Python verification).
- `process.Command.run()` / `process.run()` structured `Output` and
  `SpawnError` results, explicit argv boundaries, environment/working-directory
  behavior, separate stdout/stderr capture, deadlock-safe large output, exit
  codes, stdin-null behavior, invalid UTF-8 byte preservation, repeated runs,
  and deterministic cleanup.
- Process-module distribution discrepancy fixed by regenerating the staged
  package; see `docs/io.md` section 3 for root cause and verification.

Micro-Phase 18 (`1.075-beta`) additions verified on Windows:

- `stdio_stream()` mode-3 spooled stdout/stderr with concurrent large dual
  output, binary-safe incremental reads (`StreamChunk`, `read_stream_bytes` /
  `read_stdout_bytes` / `read_stderr_bytes`), non-blocking empty reads, EOF
  reporting, argument validation (`6` / `87`), and bounded spool storage.
- `set_output_file` / `redirect_stdout` / `redirect_stderr` mode-4 direct file
  redirection, create/truncate at spawn, relative-path parent-cwd resolution,
  spawn open-failure propagation, and `set_stdio`/`run()` clearing redirects.
- Separate stdin locking so terminating/reaping a child with a blocked stdin
  writer unblocks the writer; broken-pipe normalization to `109`; partial-init
  and repeated stream/file/terminate/drop cleanup verified by unit and
  memory-model fixtures.
- Nirqoba-only Altair-style orchestration fixture
  (`std_process_altair_orchestration`) covering external compiler-style argv,
  working-directory and environment overrides, separate stdout/stderr, artifact
  creation, warning and failure diagnostics, missing executable classification,
  streamed stderr, termination, and temp cleanup.
- Negative process-contract fixture (`tests/integration/negative/std_process_errors`)
  covering empty executable names, invalid output-file/mode arguments, missing
  executable and invalid working-directory classification, output-file launch
  failure, non-piped stdin error `6`, non-mode-3 stream read error `6`, and
  invalid mode-3 read arguments error `87`.

Not in this phase / future work:

- Both Windows x64 and Linux x86_64 are validated for Micro-Phase 18. macOS has
  no backend. The contracts in section 6.1 remain the design target.
- True asynchronous process I/O, process-task combinators, and process
  cancellation-token integration need a language/runtime integration decision
  beyond blocking `write_stdin`, reader threads, and polling.
- No ACL/permission APIs, file locking API, filesystem watcher, or canonical
  real-path API in this phase.
- Altair itself is not implemented. Remaining foundations Altair will build on:
  dependency/toolchain discovery via `env` and `path`, invoking compilers/tools
  via `process` with isolated environments, reading/writing build artifacts and
  incremental metadata via `fs` streaming handles, scanning source trees via
  globbing, and turning failures into readable diagnostics via the modules'
  `error_message` helpers. External compiler execution can begin now; a future
  build graph/scheduler can layer on top of the synchronous process API.

#### 8. Benchmark baseline

`benchmarks/system_foundations/` contains a repeatable benchmark and
`results.json`. It measures 8 MiB streaming versus whole-file reads, recursive
walk over 300 files, single and multi-pattern globbing (shared cache versus
separate calls), and 20,000 path normalization calls. See its `README.md` for
method and interpretation. Measured values are machine-dependent; the important
trade-off is that streaming reads keep memory bounded while whole-file reads are
faster for small files, and `glob_many` avoids repeating directory traversal for
overlapping patterns.

`benchmarks/io_process/` measures the standard-stream and process facilities:
redirected stdout/stderr small, large and repeated write throughput, process
startup and exit-code propagation, small capture overhead, large simultaneous
stdout/stderr capture, and Micro-Phase 18 memory modes (`capture-memory`,
`stream-memory`, `file-memory`) with Windows peak working-set measurements. It
records correctness flags, byte counts, and timings in
`benchmarks/io_process/results.json`; see its `README.md` for workload and
interpretation details. The measured results are machine-dependent.

---


<a id="s19-20"></a>
### 19.20 `lib/std/hash.nrqba` Cryptographic Hashing (`import hash;`)

This section embeds the complete V2 cryptographic hashing guide: SHA-256 and SHA-512 one-shot, incremental and streaming-file APIs, `HashDigest` and hex utilities, lifecycle/reset rules, ownership and memory rules, errors/limits, security notes and limitations, platform contract, hardware-acceleration investigation, benchmark baseline and tests.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This guide documents the hashing foundation added in Nirqoba V2 Micro-Phase 3
(`1.008-beta`): SHA-256, SHA-512, incremental contexts, streaming file hashing,
digest utilities and their ownership, limit and security contracts.

The public module is `lib/std/hash.nrqba` (`import hash;`). It is written in
portable Nirqoba, uses only the existing standard library, and adds no external
dependency, compiler change or runtime change. It does not implement Altair.

---

#### 1. Algorithms and Standards

| Algorithm | Standard | Digest size | Hex characters | Status |
|---|---|---:|---:|---|
| SHA-256 | FIPS 180-4 | 32 bytes | 64 | Primary |
| SHA-512 | FIPS 180-4 | 64 bytes | 128 | Secondary |

Both implementations are pure Nirqoba and portable:

- SHA-256 works on native `uint32` words for state, message schedule and
  rounds; the public digest remains `uint64[8]` with each 32-bit word in the
  low bits.
- SHA-512 works on native `uint64` wrapping arithmetic and tracks the input
  length as two 64-bit words (`total_lo`, `total_hi`), producing the full 128-bit
  bit-length field required by FIPS 180-4.
- Byte input has no text interpretation: every `uint8` from `0` through `255`
  is hashed exactly. String input hashes the raw UTF-8 bytes of the string. No
  Unicode normalization, case folding or newline conversion is performed.
- Block assembly is explicit big-endian. Results do not depend on host
  endianness, word alignment or pointer width.

MD5, SHA-1, SHA-3, BLAKE2/BLAKE3, HMAC, signatures, encryption and
password-hashing functions are not implemented and are not recommended here.
This module is a digest foundation, not a general security protocol library.

---

#### 2. Quick Start

##### 2.1 One-shot hashing

```nirqoba
import hash;

int function main() {
    let hash.HashDigest digest = hash.sha256_string("abc");
    let string_owned hex = hash.digest_hex(&digest);
    print(hex);
    return 0;
}
```

Output:

```text
ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
```

`sha512_string` has the same shape and produces the 128-character SHA-512
digest.

##### 2.2 Incremental hashing

```nirqoba
import hash;
import list;

int function main() {
    var hash.Sha256Context ctx = hash.Sha256Context.create();
    ctx.update_string("ab");
    var list.List<uint8> bytes = list.list_new<uint8>(1);
    list.list_push<uint8>(&bytes, 99 as uint8); // 'c'
    ctx.update(&bytes);
    ctx.update_byte(120 as uint8); // 'x'
    let hash.HashDigest digest = ctx.finalize();
    let string_owned hex = hash.digest_hex(&digest);
    print(hex);
    return 0;
}
```

##### 2.3 Streaming file hashing

```nirqoba
import hash;
import result;

int function main() {
    let result.Result<hash.HashDigest, int> hashed =
        hash.sha256_file("assets/data.bin");
    switch (hashed) {
        case Result.Ok(hash.HashDigest digest): {
            let string_owned hex = hash.digest_hex(&digest);
            print(hex);
        }
        case Result.Err(int code): {
            print(code);
        }
    }
    return 0;
}
```

`sha256_file` uses a 64 KiB read buffer. `sha256_file_with_buffer(path, size)`
selects a different chunk size; `sha512_file` and `sha512_file_with_buffer`
provide the same functions for SHA-512.

##### 2.4 Checking a digest

```nirqoba
import hash;

bool function check_abc() {
    let hash.HashDigest digest = hash.sha256_string("abc");
    return hash.digest_matches_hex(
        &digest,
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"
    );
}
```

`digest_matches_hex` accepts upper-case or lower-case expected hexadecimal text.
`digest_compare` compares two finished digests. Neither is a constant-time
comparison.

---

#### 3. Public API Inventory

All public declarations live in `module hash` in `lib/std/hash.nrqba`.

##### 3.1 `HashDigest`

```nirqoba
public struct HashDigest {
    public uint64[8] words;
    public int byte_length;
}
```

- `words` stores the eight digest state words in big-endian byte order. SHA-256
  stores each 32-bit word in the low bits of one element; SHA-512 uses all 64
  bits of each element.
- `byte_length` is `32` for SHA-256 and `64` for SHA-512.
- `HashDigest` has only value fields. It owns no heap buffer, so copies are
  independent and no scope cleanup is needed for the digest value itself.
- The fields are public for interoperability. Treat them as read-only. Values
  produced by the hash functions always use the field layout above; do not
  construct arbitrary values and pass them to the utilities.

##### 3.2 Digest and hexadecimal utilities

| Signature | Returns | Notes |
|---|---|---|
| `digest_hex(borrow ptr HashDigest digest) -> string_owned` | Owned lower-case hex text | 64 characters for SHA-256, 128 for SHA-512. Caller scope releases the string. |
| `digest_length(borrow ptr HashDigest digest) -> int` | Digest length in bytes | `32` or `64`. |
| `digest_hex_length(borrow ptr HashDigest digest) -> int` | Hex length in characters | `64` or `128`. |
| `digest_bytes(borrow ptr HashDigest digest) -> list.List<uint8>` | Owned raw byte list | Caller scope releases the list. |
| `digest_compare(borrow ptr HashDigest left, borrow ptr HashDigest right) -> bool` | Equality | Ordinary early-exit comparison; not constant-time. |
| `digest_matches_hex(borrow ptr HashDigest digest, string expected_hex) -> bool` | Match result | Upper/lower case accepted in `expected_hex`; length and digits must match. |
| `hex_encode(borrow ptr list.List<uint8> bytes) -> string_owned` | Owned lower-case hex text | Encodes arbitrary bytes without separators. |
| `hex_decode(string hex) -> result.Result<list.List<uint8>, int>` | Owned byte list or error | Accepts upper/lower case. `Err(1)` for odd length, `Err(2)` for a non-hexadecimal character. |

Empty input to `hex_encode` produces an empty owned string. Empty input to
`hex_decode` produces an empty byte list. `digest_bytes` and `digest_hex`
produce independent owned results and do not modify the digest.

##### 3.3 SHA-256

```nirqoba
public class Sha256Context {
    public static function create() -> Sha256Context;
    public void function reset();
    public void function update(borrow ptr list.List<uint8> data);
    public void function update_string(string text);
    public void function update_byte(uint8 value);
    public HashDigest function finalize();
}

public HashDigest function sha256(borrow ptr list.List<uint8> data);
public HashDigest function sha256_string(string text);
public result.Result<HashDigest, int> function sha256_file(string path);
public result.Result<HashDigest, int> function sha256_file_with_buffer(
    string path,
    int buffer_size
);
```

- `update` borrows the byte list; the caller retains ownership.
- `update_string` hashes the raw UTF-8 bytes of `text`.
- `update_byte` hashes one byte.
- Empty updates are valid and change no state.
- `finalize` pads and finishes the current digest, returns a `HashDigest`, and
  resets the context to the empty-input state.
- `sha256_file` uses a 64 KiB buffer. `sha256_file_with_buffer` clamps any
  `buffer_size < 1` to `1`.

##### 3.4 SHA-512

```nirqoba
public class Sha512Context {
    public static function create() -> Sha512Context;
    public void function reset();
    public void function update(borrow ptr list.List<uint8> data);
    public void function update_string(string text);
    public void function update_byte(uint8 value);
    public HashDigest function finalize();
}

public HashDigest function sha512(borrow ptr list.List<uint8> data);
public HashDigest function sha512_string(string text);
public result.Result<HashDigest, int> function sha512_file(string path);
public result.Result<HashDigest, int> function sha512_file_with_buffer(
    string path,
    int buffer_size
);
```

`Sha512Context.finalize()` has the same lifecycle, ownership and buffer rules
as `Sha256Context`.

##### 3.5 Context memory use

Each context owns two deterministic buffers created by `create()`:

| Context | Block buffer | Schedule buffer | Approximate buffer bytes |
|---|---:|---:|---:|
| `Sha256Context` | 64 bytes | 64 x 4 bytes | 320 |
| `Sha512Context` | 128 bytes | 80 x 8 bytes | 768 |

Buffers are allocated once per context and are reused across `update`, `reset`
and `finalize` calls. CDMM releases them once when the context leaves scope.
There is no hidden global state and no per-update allocation.

---

#### 4. Finalization, Reset and Lifecycle

- `create()` returns an empty-input context. Its digest is the standard empty
  digest for the algorithm.
- `update*` accumulates input and compresses only full blocks. Partial bytes
  stay in the context block buffer.
- `finalize()` performs FIPS 180-4 padding: append `0x80`, append zero bytes
  until the length field position, then append the big-endian bit length. If
  there is not enough room for the length field, one extra block is compressed.
  SHA-256 appends a 64-bit bit length; SHA-512 appends a 128-bit bit length.
- After the final compression, `finalize()` copies the state words into the
  returned `HashDigest` and resets the context to the initial empty-input state.
  The context buffers remain allocated and can be reused immediately.
- Calling `finalize()` twice without new input returns the empty digest on the
  second call.
- `reset()` discards all buffered input and counters without returning a
  digest. Buffers and their addresses do not change.
- A finished `HashDigest` is independent of its context. Later updates, resets
  or finalize calls do not change an earlier digest.
- Separate contexts are independent. A single context must be used by one
  thread at a time; do not call methods on the same context concurrently.
- `finalize` does not clear or overwrite caller input lists.

---

#### 5. Ownership and Memory Rules

- `update*` and `digest_*` / `hex_encode` arguments use `borrow ptr` or
  `string` and remain owned by the caller.
- `HashDigest` is a value struct with no owned fields. Copying it copies its
  words and byte length; no cleanup hook is needed. This also makes digests safe
  to return from helpers, store in records and create inside loops without a
  cleanup obligation for the digest itself.
- `digest_hex`, `hex_encode`, `digest_bytes` and `hex_decode` return owned
  strings or byte lists. The caller's scope releases them through CDMM.
- Context classes own their block and schedule buffers. CDMM scope cleanup
  releases both buffers exactly once; do not call `memory.deallocate` on
  context fields and do not keep raw field pointers after the context dies.
- File hashing creates a context and an owned read chunk per loop iteration.
  Every chunk result is consumed or released by the switch handling before the
  next read. Error paths close the file and release the context and chunks.
- No global table, cache or live registry is used, so concurrent hashing on
  separate contexts has no shared ownership state.

---

#### 6. Errors and Limits

##### 6.1 Error values

- `hex_decode` uses `Err(1)` when the input length is odd and `Err(2)` when a
  character is not an ASCII hexadecimal digit. It returns `Ok(list)` otherwise.
- `sha256_file`, `sha512_file`, `sha256_file_with_buffer` and
  `sha512_file_with_buffer` return `Result<HashDigest, int>`. An `Err(code)`
  carries the filesystem error code from the `fs.File` open, read or close
  operation. The same rules apply to missing paths, directories passed as
  files, and read or close failures.
- A failed file hash returns no digest. Partial input is discarded when the
  context leaves scope.
- `digest_matches_hex` returns `false` for wrong length, wrong digits or an
  invalid expected character; it has no separate error value.

##### 6.2 Limits

- SHA-256 processes input lengths up to the FIPS 180-4 64-bit bit-length limit;
  the module tracks the byte count in one 64-bit word and shifts it to bits
  during padding. SHA-512 tracks a 128-bit byte count and emits the full 128-bit
  bit length.
- File hashing memory use is bounded by the read buffer plus the context
  buffers and the per-chunk list. It does not load the whole file into memory.
  The default buffer is 65,536 bytes; a buffer size below 1 is raised to 1.
  Very large buffer sizes are limited by available memory and list indexing
  width.
- One-shot `sha256` / `sha512` take an in-memory byte list; the caller provides
  that list and its size is limited by available memory and the list length
  type.
- The digest utilities do not normalize input text and do not accept wildcard
  or partial hex strings. A digest has a fixed 32- or 64-byte length.
- The module does not expose a streaming digest object. To hash a stream,
  create a context and call `update` on each chunk.
- No null bytes or invalid UTF-8 are produced by hex output. File hashing reads
  raw bytes, including zero bytes; Nirqoba string input uses the string's byte
  length, not a delimiter scan.

---

#### 7. Security Notes and Limitations

Read this section before using the module for security-sensitive work.

- **Not encryption or authentication.** Secure Hash Algorithms are one-way
  digests, not ciphers, MACs or digital signatures. This module does not encrypt
  data, authenticate messages, sign data or verify certificates.
- **Not password hashing.** SHA-256 and SHA-512 are fast general-purpose
  hashes. Do not hash passwords or other low-entropy secrets with them. Use a
  dedicated memory-hard password-hashing function (for example Argon2id,
  scrypt or bcrypt through a future opt-in library); none is included here.
- **No HMAC or keyed mode.** There is no HMAC, KMAC, HKDF or keyed hashing API
  in this module. Hashing a secret together with a message as
  `sha256(secret || message)` is not a secure MAC construction. Do not present
  this module as providing authenticated integrity.
- **No constant-time guarantee.** `digest_compare` and `digest_matches_hex`
  return early on the first mismatch. Their timing can reveal how many prefix
  characters match. No constant-time comparison has been implemented or
  validated. Do not use them to compare secret-derived values where timing
  matters. In particular, they are not suitable for MAC or token verification.
- **Digest values are not secret by default.** A `HashDigest` stores words in
  ordinary memory and `digest_hex` / `digest_bytes` create ordinary owned
  buffers. Zeroization, locked memory and memory-hardening APIs are not part of
  this phase.
- **Input validation is the caller's job.** The hash functions deliberately
  hash arbitrary bytes. They do not validate UTF-8, check file contents or
  reject NUL bytes. Length extension properties of SHA-256 and SHA-512 apply
  when they are used naively as MACs; that is a reason to use a proper MAC,
  not a property this module fixes.
- **Collision and preimage assumptions.** Security relies on the standard
  cryptographic assumptions for SHA-256 and SHA-512 as specified by FIPS 180-4.
  Truncated digests and custom post-processing are outside this module's scope.
- **No side-channel hardening claim.** The implementations avoid data-dependent
  branches based on message bytes, but no formal constant-time analysis, power
  analysis or fault-injection resistance is claimed. Treat secret keys as out of
  scope for this phase.
- **Error paths do not expose secrets.** File errors return filesystem error
  codes, not file contents. No logging is performed by this module.

---

#### 8. Cross-Platform and Platform Contract

- The hashing code is pure Nirqoba and contains no Windows-specific calls,
  pointers to OS structures or endianness assumptions. It is intended to port
  to other 64-bit targets without algorithm changes.
- File hashing uses `fs.File.open_existing` and `read_chunk` from
  `lib/std/fs.nrqba`; path syntax, file sharing and error codes therefore follow
  that layer's platform behavior. Paths are UTF-8 at the API boundary.
- Files are read as binary chunks. No newline translation, character encoding
  conversion or BOM handling is applied.
- `int` is the language's 64-bit machine word on current 64-bit targets.
  Buffer sizes, list lengths and digest lengths are checked against the
  platform's available address space.
- Current verification is on Windows x64 and native Linux x86_64 for the
  current release. Linux x86_64 is validated natively; macOS is unsupported and
  not built or claimed.
- Determinism contract: for the same byte sequence and algorithm, the digest
  and its hexadecimal form are identical across platforms, compilers and
  optimization levels. Correctness does not depend on host endianness.

---

#### 9. Hardware Acceleration Investigation

The current phase ships a portable baseline only. No SHA instruction-set
acceleration is enabled or claimed.

Findings from the existing compiler/runtime surface:

- The runtime exposes a general CPU feature query
  (`nrq_system_cpu_features` in the Windows system layer) with feature bits for
  SSE2, AVX and AVX2. It does not expose a SHA-NI detection bit and there is no
  hashing runtime dependency or crypto library linked into `nirqoba_runtime`.
- The compiler has target profile controls (`--target-profile`, `--target`,
  `--target-cpu`, `--target-features`) and LLVM optimization passes, but no
  per-function runtime dispatch mechanism for selecting an accelerated hashing
  backend from a portable build.
- Windows/x64 processors that implement SHA extensions can execute the
  SHA-256 round instructions (`SHA256RNDS2`, `SHA256MSG1`, `SHA256MSG2`, and
  related instructions). A future accelerated backend would need:
  1. CPU feature detection for SHA-NI (for example CPUID leaf 7 EBX bit 29,
     plus OS xstate enablement where relevant) exposed through the runtime or a
     platform crate.
  2. A portable scalar fallback that remains the correctness reference.
  3. A build or runtime dispatch path that selects the accelerated path only on
     supported CPUs, without breaking the portable target profile.
  4. Independent verification against the existing FIPS 180-4 known-answer
     vectors and incremental boundary tests on accelerated hardware.
- No compiler or runtime C++ change was made in this phase. Adding an
  accelerated path would be a later, separately verified change; until then all
  measurements and behavior belong to the portable baseline.

This investigation is recorded as future work, not as an implemented feature.

---

#### 10. Benchmark Baseline

The reproducible harness is in `benchmarks/hashing/`. Run:

```powershell
python benchmarks/hashing/run_benchmark.py
```

The runner compiles the benchmark with `-O2`, checks loop checksums and
validates digest output against Python `hashlib`, then writes `results.json`.

Baseline environment recorded in `results.json`:

- Compiler: `build/msvc-dev/bin/nirqoba.exe` (`Nirqoba version 1.008-beta`;
  configuration `RelWithDebInfo`, compile flag `-O2`)
- Platform: `win32`, AMD64
- CPU: `Intel64 Family 6 Model 154 Stepping 4, GenuineIntel`, 12 logical CPUs
- Workload input pattern: `byte[i] = (i * 37 + 11) % 256`

Measured baseline (see `benchmarks/hashing/README.md` for the full table and
`results.json` for raw metrics):

| Workload | Algorithm | Throughput (MiB/s) | Latency (us/hash) |
|---|---|---:|---:|
| Small one-shot, 64 B x 1000 | SHA-256 | 85.25 | 0.716 |
| Small one-shot, 64 B x 1000 | SHA-512 | 163.63 | 0.373 |
| Medium one-shot, 64 KiB x 16 | SHA-256 | 202.59 | 308.500 |
| Medium one-shot, 64 KiB x 16 | SHA-512 | 381.83 | 163.688 |
| Large one-shot, 1 MiB x 4 | SHA-256 | 209.44 | 4,774.75 |
| Large one-shot, 1 MiB x 4 | SHA-512 | 439.66 | 2,274.50 |
| Incremental, 4 KiB x 256 x 2 | SHA-256 | 217.56 | - |
| Incremental, 4 KiB x 256 x 2 | SHA-512 | 498.88 | - |
| File, 4 KiB buffer x 4, 1 MiB | SHA-256 | 111.82 | 8,943.25 |
| File, 16 KiB buffer x 4, 1 MiB | SHA-256 | 171.54 | 5,829.50 |
| File, 64 KiB buffer x 4, 1 MiB | SHA-256 | 161.08 | 6,208.25 |
| File, 4 KiB buffer x 4, 1 MiB | SHA-512 | 281.75 | 3,549.25 |
| File, 64 KiB buffer x 4, 1 MiB | SHA-512 | 236.98 | 4,219.75 |

Separated filesystem/streaming overhead (derived by subtracting the in-memory
1 MiB one-shot latency from each file run; includes open, read, chunk-list copy
and close):

| File workload | Overhead (us/hash) |
|---|---:|
| SHA-256, 4 KiB buffer | 4,168.50 |
| SHA-256, 16 KiB buffer | 1,054.75 |
| SHA-256, 64 KiB buffer | 1,433.50 |
| SHA-512, 4 KiB buffer | 1,274.75 |
| SHA-512, 64 KiB buffer | 1,945.25 |

Notes:

- Throughput uses MiB/s (1 MiB = 1,048,576 bytes). Latency is total time
  divided by iterations.
- Timings are machine-dependent and vary with background load. Compare changes
  on the same machine using raw `results.json` values.
- On this machine the portable SHA-512 path measured higher throughput than the
  portable SHA-256 path in the recorded baseline, which predates the
  native-`uint32` SHA-256 rewrite. Remaining byte-wise copy loops and the
  per-round `sha256_k` switch (a 64-entry table is a follow-up) remain
  optimization opportunities; both paths remain unoptimized portable baselines.
- No SHA-NI or other hardware acceleration is used in these numbers.

---

#### 11. Tests and Verification

The hashing phase adds these integration fixtures under
`tests/integration/positive/`:

| Fixture | Coverage |
|---|---|
| `std_hash_sha256_conformance` | FIPS 180-4 SHA-256 known-answer vectors: empty, `abc`, quick brown fox, two-block and multi-block NIST strings, UTF-8 text, bytes `0..255`, repeated `abc`, 64 zero bytes, block-boundary lengths 55/56/63/64/65/127/128/129 and one million `a` bytes. |
| `std_hash_sha512_conformance` | SHA-512 known-answer vectors for the same categories, including 128-byte block boundaries 55/56/111/112/127/128/129 and one million `a` bytes. |
| `std_hash_digest_utils` | `digest_hex`, lengths, `digest_bytes`, `digest_compare`, `digest_matches_hex` case handling, `hex_encode`, `hex_decode` errors and round trips. |
| `std_hash_incremental` | Uneven chunk splits, empty updates, byte-by-byte input, split UTF-8 string updates and mixed list/string/byte updates. |
| `std_hash_lifecycle` | Initial empty state, finalize auto-reset, repeated reuse, explicit reset, independent contexts and a 200-round create/finalize cleanup loop. |
| `std_hash_file` | Empty, small, binary with NUL, 100,000-byte large file vs in-memory hash, buffer sizes 1/2/7/64/4096/0/-5, odd buffers 17/37, Unicode filename/content, identical content under different names, missing-file and directory errors, cleanup. |
| `std_hash_boundaries` | Lengths 0..140 across all relevant block splits for SHA-256 and SHA-512, one-shot vs incremental, plus byte updates across boundaries. |
| `std_hash_binary` | NUL/high-byte patterns, zeros, `0xFF` repeats, alternating `00`/`FF`, and incremental equivalents. |
| `std_hash_altair_integrity` | Dependency verification and tamper detection, SHA-512 package checksum, source verification, artifact content ID, cache/new artifact comparison and missing-dependency errors. |

A memory-model case `tests/memory_model/hash_context_cleanup/` checks that
returned digests hold no heap text and that repeated context
create/finalize/destroy cycles release their buffers without double-free or
leaked strings.

The full suite is run with:

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo
./build/msvc-dev/tests/nirqoba_unit_tests.exe
```

Current release verification covers Windows x64 (`992/992` unit tests and
`1,520/1,520` integration/memory-model fixtures) and native Linux x86_64
(`1,010/1,010` unit tests and `1,504/1,520` integration/memory-model fixtures;
`16` platform skips are not counted as passes).

---


<a id="s19-21"></a>
### 19.21 `lib/std/compression.nrqba` Compression (CRC-32, DEFLATE, GZIP)

This section embeds the complete V2 compression reference: supported formats, CRC-32, raw DEFLATE (`inflate`/`deflate` with output limits), GZIP containers and streaming file helpers, error codes, ownership/cleanup, limits and security notes, tests and benchmarks.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

`compression` is a pure-Nirqoba implementation of the compression primitives
used by the archive module and by application code. It has no external
compression library dependency. The bit reader, bit writer, Huffman decoders,
LZ77 encoder, CRC-32 and GZIP container logic are compiled into the program.

The module was added in V2 Micro-Phase 4 (release `1.011-beta`).

#### Supported Formats

| Format | Direction | Scope |
|---|---|---|
| CRC-32 (IEEE 802.3) | one-shot and incremental | Reversed polynomial `0xEDB88320`, 8 shifts per byte, no global mutable table |
| Raw DEFLATE (RFC 1951) | decompression | Stored, fixed Huffman and dynamic Huffman blocks |
| Raw DEFLATE (RFC 1951) | compression | Greedy LZ77 with a 32 KiB single-slot hash table and fixed Huffman codes; automatically falls back to stored blocks when that is smaller |
| GZIP (RFC 1952) | decompression | One or more concatenated members, optional header fields (`FEXTRA`, `FNAME`, `FCOMMENT`, `FHCRC`), member CRC-32 and ISIZE verification |
| GZIP (RFC 1952) | compression | Deterministic single member with a 10-byte header (`MTIME=0`, `OS=255`), raw DEFLATE payload, CRC-32 and ISIZE |

GZIP is a container format. It is not encryption, authentication or a
signature scheme. See `docs/archive.md` for how DEFLATE is used inside ZIP.

#### Public API

##### Constants

```nrqoba
public const int ERR_INVALID_ARGUMENT = 1;
public const int ERR_TRUNCATED = 2;
public const int ERR_MALFORMED = 3;
public const int ERR_CHECKSUM = 4;
public const int ERR_LIMIT = 5;
public const int ERR_IO = 6;
public const int64 DEFAULT_MAX_OUTPUT = 268435456;
```

`DEFAULT_MAX_OUTPUT` is 256 MiB. It caps the expanded size for `inflate` and
`gzip_decompress`.

##### CRC-32

```nrqoba
var compression.Crc32 crc = compression.Crc32.create();
crc.reset();
crc.update_byte(49 as uint8);
crc.update(&bytes);
let uint32 sum = crc.finalize();
let uint32 whole = compression.crc32(&bytes);
```

| Member | Behavior |
|---|---|
| `Crc32.create() -> Crc32` | Creates a context with an empty stream; no heap allocation |
| `reset()` | Starts a new stream |
| `update_byte(uint8 value)` | Appends one byte |
| `update(borrow ptr list.List<uint8> data)` | Appends all bytes in the buffer |
| `finalize() -> uint32` | Returns the checksum of bytes added since creation or reset |
| `crc32(borrow ptr list.List<uint8> data) -> uint32` | One-shot checksum |

`Crc32` has no owned fields and needs no explicit cleanup.

##### Raw DEFLATE

```nrqoba
let result.Result<list.List<uint8>, int> packed = compression.deflate(&input);
switch (packed) {
    case Result.Ok(list.List<uint8> bytes): {
        let result.Result<list.List<uint8>, int> back = compression.inflate(&bytes);
        // ...
    }
    case Result.Err(int code): { /* handle error */ }
}
```

| Function | Behavior |
|---|---|
| `inflate(input)` | Decompresses one raw DEFLATE stream with the default 256 MiB output limit |
| `inflate_with_limit(input, max_output_bytes)` | Same with an explicit output byte limit; negative limit returns `ERR_INVALID_ARGUMENT` |
| `deflate(input)` | Compresses one raw DEFLATE stream; output is an owned byte list |

The decoder accepts stored, fixed-Huffman and dynamic-Huffman blocks and
verifies that the stream ends cleanly. Truncated input returns `ERR_TRUNCATED`;
invalid block types, malformed Huffman trees, bad back-references and trailing
garbage return `ERR_MALFORMED`. Exceeding the output limit returns `ERR_LIMIT`
and releases the partial output.

The encoder uses greedy LZ77 matches of 3 to 258 bytes with a 32 KiB distance
window and a single-slot hash table. It emits fixed Huffman codes when the
result is smaller than a stored-block encoding; otherwise it emits stored
blocks. The compressor is intentionally simple and deterministic. It does not
build dynamic Huffman trees.

##### GZIP containers

```nrqoba
let result.Result<list.List<uint8>, int> gz = compression.gzip_compress(&input);
let result.Result<list.List<uint8>, int> plain = compression.gzip_decompress_with_limit(&gz, 1048576);
```

| Function | Behavior |
|---|---|
| `gzip_compress(input)` | Returns a deterministic GZIP member with `MTIME=0` and `OS=255` |
| `gzip_decompress(input)` | Decompresses one or more members with the default 256 MiB total output limit |
| `gzip_decompress_with_limit(input, max_output_bytes)` | Same with an explicit total output limit |
| `gzip_compress_file(source_path, destination_path)` | Streaming file compression with a 64 KiB chunk size |
| `gzip_compress_file_with_buffer(source_path, destination_path, chunk_size)` | Streaming file compression with a caller-selected chunk size; values below 1 return `ERR_INVALID_ARGUMENT` |
| `gzip_decompress_file(source_path, destination_path)` | Decompresses a file using the default output limit |
| `gzip_decompress_file_with_limit(source_path, destination_path, max_output_bytes)` | Same with an explicit output limit |

`gzip_decompress` validates each member header, skips or verifies optional
fields, rejects reserved flag bits and non-DEFLATE methods, verifies CRC-32 and
ISIZE for every member, and rejects trailing garbage.

`gzip_compress_file_with_buffer` reads bounded chunks and writes one GZIP member
per chunk into the destination file. Peak memory is bounded by one chunk plus
its compressed member. The result is a standard concatenated GZIP stream that
this module and common GZIP tools read. An empty source produces one complete
empty GZIP member rather than a 0-byte file. `gzip_decompress_file` reads the
compressed file into memory and writes the expanded output in one call; it is
not a streaming decompressor.
File compression returns `ERR_INVALID_ARGUMENT` before truncating either file
when the source and destination refer to the same file. Two checks run before
any open: a lexical absolute-path comparison (separator, `.`/`..`, and ASCII
case variants) and a physical identity check through `fs.same_file`. The
runtime identity check opens both paths and compares volume serial plus file
index on Windows, or `st_dev` plus `st_ino` on POSIX, so hard links, junctions,
symlinks, 8.3 short names, `\\?\` prefixes, trailing dot/space aliases and
non-ASCII case variants are detected. The lexical check still catches a
same-path spelling when one or both files do not exist yet (and runs on every
platform, so ASCII case variants are conservatively refused on case-sensitive
filesystems too); the physical check runs whenever both paths exist, even if
`path.absolute` fails. If either path is missing, the identity check returns
`Err` and the normal open path reports the file error. A residual TOCTOU window
remains between the identity check and the later open: the comparison is not
an atomic compare-and-open operation.

`gzip_decompress_file_with_limit` requires the count returned by
`fs.write_bytes` to equal the expanded output length and returns `ERR_IO` on a
mismatch. The runtime contract makes that check meaningful: `write_bytes`
returns `Ok(input_len)` only after the runtime reports that every byte was
written and the handle closed successfully, so a short write or close failure
surfaces as an error rather than `Ok(count)`. Destination contents are still
replaced only after a successful expansion; failures preserve the prior
destination when the file could not be opened or written.

##### Error codes

| Code | Name | Meaning |
|---:|---|---|
| 1 | `ERR_INVALID_ARGUMENT` | Invalid argument or unsupported parameter |
| 2 | `ERR_TRUNCATED` | Input ended before a complete stream or header |
| 3 | `ERR_MALFORMED` | Malformed DEFLATE stream or GZIP header |
| 4 | `ERR_CHECKSUM` | CRC-32 or GZIP FHCRC verification failed |
| 5 | `ERR_LIMIT` | Configured output limit exceeded |
| 6 | `ERR_IO` | File open, read or write failed in a file helper |

#### Ownership and Cleanup

- Every function takes borrowed input (`borrow ptr list.List<uint8>` or borrowed
  paths) and returns a new owned `list.List<uint8>` on success. Callers own the
  returned list and release it with normal CDMM scope cleanup.
- `Crc32` has no owned resources.
- File helpers open and close every file handle on both success and failure
  paths. They do not retain references to caller buffers.
- On error, partially built output lists are released by their local scope.

#### Limits and Security Notes

- Output expansion is bounded by `DEFAULT_MAX_OUTPUT` or the explicit limit.
  `inflate` and `gzip_decompress` stop before allocating past the limit.
- The decoder validates lengths, distances, tree shapes and member sizes. It
  does not trust header fields.
- GZIP ISIZE is checked against the expanded size of each member.
- `gzip_compress_file_with_buffer` is bounded in memory, but
  `gzip_decompress_file` loads the compressed input and expanded output into
  memory. Use `gzip_decompress_with_limit` when decompressing untrusted data.
- File compression refuses same-file source/destination paths before opening
  either file (lexical plus `fs.same_file` physical identity checks), and file
  decompression verifies the exact written byte count.
- No encryption, digital signature, password handling or authentication is
  provided.
- The encoder is a portable baseline. It does not claim a specific compression
  ratio or speed compared with native libraries.

#### Tests and Benchmarks

- `tests/integration/positive/std_compression_crc32`
- `tests/integration/positive/std_compression_deflate`
- `tests/integration/positive/std_compression_inflate`
- `tests/integration/positive/std_compression_gzip` (Python-generated fixtures,
  including multiple members, optional fields, bad CRC, bad method, truncated
  data)
- `tests/integration/positive/std_compression_stream` (Python `gzip.decompress`
  verification of streaming output)
- `tests/integration/positive/std_compression_gzip_file` — file helper round
  trips, empty payload/source, same-path rejection with source preservation,
  exact/below/zero/negative output limits, destination preservation on failure,
  malformed/missing input, write failures and cleanup; platform-neutral and
  passed on both Windows x64 and Linux x86_64.
- `tests/integration/positive/std_compression_gzip_same_path_alias` (Windows) —
  extended-length `\\?\` and trailing-dot spellings of the source are rejected
  with `ERR_INVALID_ARGUMENT` and the source is preserved; `fs.same_file`
  recognises the alias, reports `Err` for a missing path, and cleanup succeeds.
  Unit test `FsStreamRuntimeTest.SameFileComparesPhysicalIdentity` covers the
  runtime identity check directly, including a hard link. This fixture is
  skipped on Linux.
- `tests/memory_model/std_compression_cleanup` (repeated deflate, inflate, GZIP
  compress and decompress cycles; live owned text must return to zero)
- `benchmarks/archive_compression/` records reproducible throughput, compressed
  sizes and streaming file compression timings. See its README for the recorded
  baseline.

---


<a id="s19-22"></a>
### 19.22 `lib/std/archive.nrqba` Archive Foundations (ZIP/TAR)

This section embeds the complete V2 archive reference: format selection, constants and data structures, name validation, `ArchiveWriter`/`ArchiveReader`, free functions, error codes, extraction preflight and security protections, known limitations, examples, tests and benchmarks.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

`archive` provides pure-Nirqoba archive creation, inspection, entry reading and
defensive extraction for ZIP and POSIX ustar TAR containers. It uses the
pure-Nirqoba CRC-32 and DEFLATE implementation in `lib/std/compression.nrqba`.
It has no external zip, tar or compression library dependency.

The module was added in V2 Micro-Phase 4 (release `1.011-beta`).

#### Format Selection

| Format | Support | Reason |
|---|---|---|
| ZIP | Create, list, read entries, extract | Practical package format; supports per-entry DEFLATE and stored methods, central-directory metadata, data-descriptor entries and random-access reading |
| TAR | Create, list, read entries, extract | Simple POSIX ustar container; no compression itself; useful for source/package payloads and deterministic archives |
| GZIP | Supported by `compression`; not wrapped as an archive format | GZIP is a single-stream compression container, not a multi-entry archive. It composes with TAR when compressed tarballs are needed |

Supported ZIP subset:

- Stored (`0`) and DEFLATE (`8`) compression methods.
- Local headers, central directory and end-of-central-directory record.
- Data-descriptor entries (general-purpose flag bit 3); sizes and CRC are read
  from the central directory and local headers are cross-checked.
- UTF-8 names, directories, file metadata (size, compressed size, CRC-32,
  method, kind, modified time).
- ZIP64, multi-disk archives, encryption, patched data and other compression
  methods are rejected as unsupported.

Supported TAR subset:

- POSIX ustar headers with prefix/name splitting and header checksum
  verification against unsigned and signed historical sums.
- Regular files and directories; symlink, hard-link and other type flags are
  reported as unsafe entry kinds and refused by extraction.
- Writer emits ustar headers only. Names that cannot fit the 100-byte name and
  155-byte prefix fields return `ERR_UNSUPPORTED`.
- GNU/PAX extension records are not interpreted as names; they are parsed as
  opaque entries and refused by extraction rather than followed.

TAR has no stored per-entry checksum. `ArchiveEntry.crc32` for TAR entries is
computed over the payload during parsing so callers and extraction can verify
it.

#### Public API

##### Constants

```nrqoba
public const int ERR_INVALID_ARGUMENT = 1;
public const int ERR_UNSUPPORTED = 2;
public const int ERR_MALFORMED = 3;
public const int ERR_TRUNCATED = 4;
public const int ERR_UNSAFE_PATH = 5;
public const int ERR_UNSAFE_ENTRY = 6;
public const int ERR_LIMIT = 7;
public const int ERR_CHECKSUM = 8;
public const int ERR_EXISTS = 9;
public const int ERR_IO = 10;
public const int ERR_NOT_FOUND = 11;

public const int FORMAT_UNKNOWN = 0;
public const int FORMAT_ZIP = 1;
public const int FORMAT_TAR = 2;

public const int METHOD_STORED = 0;
public const int METHOD_DEFLATE = 8;
public const int METHOD_AUTO = -1;

public const int ENTRY_FILE = 0;
public const int ENTRY_DIRECTORY = 1;
public const int ENTRY_SYMLINK = 2;
public const int ENTRY_OTHER = 3;

public const int64 DEFAULT_MAX_ENTRIES = 4096;
public const int64 DEFAULT_MAX_ENTRY_SIZE = 268435456;
public const int64 DEFAULT_MAX_TOTAL_SIZE = 536870912;
public const int64 DEFAULT_MAX_COMPRESSION_RATIO = 1000;
```

##### Data structures

```nrqoba
public struct ArchiveEntry {
    public string_owned name;
    public int64 size;
    public int64 compressed_size;
    public uint32 crc32;
    public int method;
    public int kind;
    public int64 modified_time;
}

public struct ArchiveInfo {
    public int format_kind;
    public list.List<ArchiveEntry> entries;
}

public struct ExtractOptions {
    public bool overwrite;
    public int64 max_entries;
    public int64 max_entry_size;
    public int64 max_total_size;
    public int64 max_compression_ratio;
}

public ExtractOptions function default_extract_options() {
    return ExtractOptions {
        overwrite: false,
        max_entries: DEFAULT_MAX_ENTRIES,
        max_entry_size: DEFAULT_MAX_ENTRY_SIZE,
        max_total_size: DEFAULT_MAX_TOTAL_SIZE,
        max_compression_ratio: DEFAULT_MAX_COMPRESSION_RATIO
    };
}
```

##### Name validation

| Function | Behavior |
|---|---|
| `canonical_entry_name(string raw) -> Result<string_owned, int>` | Validates and canonicalizes an entry name to a relative `/`-separated path without a trailing slash; unsafe names return `ERR_UNSAFE_PATH` |
| `is_safe_entry_name(string raw) -> bool` | Convenience wrapper returning true when canonicalization succeeds |

Rejected names include empty names, NUL/control bytes, invalid UTF-8, leading
`/` or `\`, UNC prefixes, drive-letter prefixes (`C:`), colons anywhere,
Windows-illegal characters (`<`, `>`, `"`, `|`, `?`, `*`), `..` components,
components ending in a dot or space, and Windows reserved device names (`CON`,
`PRN`, `AUX`, `NUL`, `COM1`-`COM9`, `LPT1`-`LPT9`, with or without extension,
case-insensitive). `.` components and duplicate separators are removed.

##### ArchiveWriter

```nrqoba
var archive.ArchiveWriter writer = archive.ArchiveWriter.create_zip();
let added = writer.add_file("docs/readme.txt", &bytes);
let result.Result<bool, int> written = writer.write_to_file("package.zip");
```

| Function | Behavior |
|---|---|
| `create_zip() -> ArchiveWriter` | Creates an empty ZIP writer |
| `create_tar() -> ArchiveWriter` | Creates an empty TAR writer |
| `format() -> int` | Returns `FORMAT_ZIP` or `FORMAT_TAR` |
| `entry_count() -> int` | Number of entries added |
| `exists(string name) -> bool` | Case-insensitive (ASCII) membership test; invalid names answer false |
| `add_directory(string name)` | Adds an empty directory entry at time 0 |
| `add_directory_with_time(string name, int64 modified_time)` | Adds a directory entry with Unix-seconds metadata |
| `add_file(string name, borrow ptr list.List<uint8> data)` | Adds a file with automatic method selection |
| `add_file_with_time(name, data, modified_time)` | Same with metadata |
| `add_file_with_options(name, data, modified_time, preferred_method)` | `METHOD_AUTO`, `METHOD_STORED`, or `METHOD_DEFLATE` (ZIP only; TAR returns `ERR_UNSUPPORTED` for DEFLATE) |
| `add_file_from_path(archive_name, source_path)` | Reads a filesystem file and adds it; missing source returns `ERR_NOT_FOUND` |
| `add_fs_file(archive_name, source_path)` | Reads a file and records its modification time (milliseconds converted to Unix seconds) |
| `to_bytes() -> Result<list.List<uint8>, int>` | Serializes the archive; the writer stays usable |
| `write_to_file(string path)` | Writes the archive, replacing an existing file |
| `write_new_file(string path)` | Writes only when the path does not exist; the check and write are separate filesystem calls |

`METHOD_AUTO` uses DEFLATE when it makes the ZIP entry smaller and stored
otherwise. TAR always stores payloads uncompressed. Entry names are
canonicalized when added; duplicate names are rejected case-insensitively with
`ERR_EXISTS`. Payload bytes are copied into the writer's pool, so callers may
release their buffers immediately after adding an entry.

##### ArchiveReader

```nrqoba
let result.Result<archive.ArchiveReader, int> opened = archive.open_archive("package.zip");
switch (opened) {
    case Result.Ok(archive.ArchiveReader reader): {
        print(reader.entry_count());
        let bytes = reader.read_entry(0, 1048576);
    }
    case Result.Err(int code): { /* handle error */ }
}
```

| Function | Behavior |
|---|---|
| `ArchiveReader.open(string path) -> Result<ArchiveReader, int>` | Reads and parses a ZIP or TAR file; missing path is `ERR_NOT_FOUND` |
| `ArchiveReader.from_bytes(borrow ptr list.List<uint8> data) -> Result<ArchiveReader, int>` | Parses archive bytes from memory; the reader owns a copy |
| `create(fmt, raw_bytes, entry_list, offsets, method_list) -> ArchiveReader` | Low-level constructor for already-parsed data |
| `format() -> int` | Returns `FORMAT_ZIP` or `FORMAT_TAR` |
| `entry_count() -> int` | Number of entries |
| `entry_at(int index) -> Result<ArchiveEntry, int>` | Returns an owned metadata copy; invalid index is `ERR_INVALID_ARGUMENT` |
| `names() -> list.List<string_owned>` | Returns copied entry names |
| `contains(string name) -> bool` | Trailing `/` and `\` are ignored on both sides; directory names can be tested with or without a trailing slash |
| `info() -> ArchiveInfo` | Returns an owned metadata snapshot |
| `read_entry(int index, int64 max_output) -> Result<list.List<uint8>, int>` | Returns the expanded bytes of one file entry after size and CRC-32 verification; `max_output <= 0` uses the default 256 MiB limit |
| `extract_to(string destination, ExtractOptions options) -> Result<bool, int>` | Extracts all entries into a destination directory |

##### Free functions

| Function | Behavior |
|---|---|
| `open_archive(path)` | Same as `ArchiveReader.open` |
| `open_archive_bytes(data)` | Same as `ArchiveReader.from_bytes` |
| `list_archive_bytes(data)` | Returns owned `ArchiveInfo` from memory |
| `list_archive_file(path)` | Returns owned `ArchiveInfo` from a file; missing file is `ERR_NOT_FOUND` |
| `extract_archive_bytes(data, destination, options)` | Lists and extracts archive bytes |
| `extract_archive_file(archive_path, destination, options)` | Opens and extracts an archive file |

##### Errors

| Code | Name | Meaning |
|---:|---|---|
| 1 | `ERR_INVALID_ARGUMENT` | Invalid argument, name shape or options |
| 2 | `ERR_UNSUPPORTED` | Unsupported format feature, method, encryption or TAR deflate request |
| 3 | `ERR_MALFORMED` | Invalid structure, duplicate/colliding entries, bad TAR checksum or local/central mismatch |
| 4 | `ERR_TRUNCATED` | Archive or entry ended early |
| 5 | `ERR_UNSAFE_PATH` | Unsafe entry name, unsafe destination or reparse-point path |
| 6 | `ERR_UNSAFE_ENTRY` | Symlink, hard link, special entry or directory payload |
| 7 | `ERR_LIMIT` | Entry count, entry size, total size or compression ratio limit exceeded |
| 8 | `ERR_CHECKSUM` | ZIP CRC-32 or TAR computed checksum mismatch |
| 9 | `ERR_EXISTS` | Destination entry or archive name already exists, overwrite is disabled, or an overwrite target aliases an on-disk name through non-ASCII case folding |
| 10 | `ERR_IO` | Filesystem open, read, write, metadata, backup or rollback-cleanup failure; readonly target |
| 11 | `ERR_NOT_FOUND` | Input archive or source path does not exist |

#### Extraction Safety and Behavior

Extraction has two phases. Preflight runs before any directory or file is
created:

1. Options are validated; negative limits return `ERR_INVALID_ARGUMENT`.
2. Destination and existing path prefixes are checked. A destination file (not
   directory), a destination reparse point, or a reparse point in any existing
   prefix returns `ERR_UNSAFE_PATH`/`ERR_IO`.
3. Entry count, per-entry size, total expanded size and compression ratio are
   checked against `ExtractOptions`. The ratio check is exact: the floor
   quotient and remainder are computed so an entry is rejected when
   `size > compressed_size * max_compression_ratio` (any fractional amount above
   the limit is rejected), without overflow.
4. Every entry kind must be a regular file or directory; symlinks, hard links
   and other kinds return `ERR_UNSAFE_ENTRY`.
5. Every entry name is canonicalized; traversal, absolute, drive, UNC, reserved
   device and other unsafe names return `ERR_UNSAFE_PATH`.
6. Duplicate names (ASCII case-insensitive) and file/directory prefix conflicts
   return `ERR_MALFORMED`. Because Windows filesystems fold some non-ASCII names
   that preflight does not fold, extraction rechecks each newly created target;
   a collision such as `Ä.txt`/`ä.txt` returns `ERR_EXISTS` and rolls back
   instead of overwriting the earlier entry.
7. Existing target conflicts follow `options.overwrite`: existing directories
   are reused, existing files fail with `ERR_EXISTS` unless overwrite is true,
   and readonly targets fail with `ERR_IO`. Existing path prefixes that are
   reparse points fail with `ERR_UNSAFE_PATH`. For every existing file that
   would be overwritten (`overwrite=true`), preflight also checks each existing
   path component against the parent directory listing: a component must match
   the on-disk spelling byte-for-byte or differ only by ASCII case. A non-ASCII
   alias returns `ERR_EXISTS` before any output is written, so two entries
   cannot replace the same pre-existing file under `overwrite=true`. An archive
   entry such as `ädir/file.txt` triggers this rejection only when its target
   directory or file already exists on disk under the differently cased name
   (for example an existing `Ädir`); fresh paths with no existing component
   are unaffected by this check, and non-existing non-ASCII duplicate targets
   are still caught at the exclusive-create recheck/rollback. This check needs
   directory-listing permission (`fs.list_dir`) on the destination and existing
   parent directories; a listing failure returns `ERR_IO`.
8. For every file entry, its declared size and CRC-32 are verified before any
   output is created. Stored payloads are checked in place inside the archive
   buffer; deflate payloads are bounded-inflated and checksummed. TAR entries
   also verify the checksum computed during parse.

Only after preflight succeeds does extraction create the destination root (if
missing), create parent directories, and write files. Every created directory
and file target is opened through the secure filesystem layer
(`fs.open_secure()`): the runtime pins the destination root and every strict
ancestor directory with `FILE_FLAG_OPEN_REPARSE_POINT` handles without delete
sharing, validates each opened directory is not a reparse point, and opens the
final target with `FILE_FLAG_OPEN_REPARSE_POINT` plus a post-open attribute
check. New file targets use exclusive creation (`CREATE_NEW`), so a concurrent
replace or reparse-point swap cannot redirect the write; an ancestor or target
reparse point fails with Win32 error `1921` (`ERROR_CANT_RESOLVE_FILENAME`)
mapped to `ERR_UNSAFE_PATH`. There is no check-then-open window on the
validated path components once the secure open begins. A newly created target
file is recorded for rollback only after the exclusive open succeeds, so a
create failure or partial write of a new entry is removed. Before a
pre-existing file is truncated under `overwrite`, its bytes are streamed in
bounded 64 KiB chunks into a destination-local backup under
`<destination>/nrqba_archive_backup/`; backup failures return `ERR_IO` without
modifying the target. The backup directory is reserved: preflight rejects any
archive entry named `nrqba_archive_backup` or under it with
`ERR_UNSAFE_PATH`, so archive paths cannot overwrite or replace backups. An
existing reserved directory must be a real directory (reparse points are
refused), and the source and backup handles are opened once with secure path
handling; the backup is created exclusively as `backup_<n>.tmp` (the next
index is tried when an old backup already occupies that name) and receives
every byte through that same open handle rather than being closed and
reopened. Hard-link targets are still overwritten through the link because
extraction truncates the target path's contents. If a later directory or file
write fails, newly created files and directories are removed in reverse order
and every replaced file is restored from its backup with a bounded secure
copy. Backups and the reserved directory are removed after a successful
extraction. Any removal, restore or backup-cleanup failure makes extraction
return `ERR_IO` instead of leaving cleanup failures silent. A failed backup
copy or open-failure cleanup removes its backup and attempts to remove the
reserved directory; if removal fails, the leftover stays at the known
`<destination>/nrqba_archive_backup/` path. A failed restore also leaves its
backup there for manual recovery, and backup-cleanup failure after a successful
extraction returns `ERR_IO` while the extracted files remain.

##### Security protections

- Path traversal: `..` in any position, including backslash variants, is
  refused.
- Absolute paths, Unix `/`, Windows `\`, UNC `\\server\share`, drive-letter
  prefixes and colons are refused.
- Windows device names, illegal characters, trailing dots/spaces and control
  bytes are refused.
- Archive symlinks/hard links/special entries are refused, even when a valid
  entry precedes them.
- Directory reparse points (junctions and symlinks) in the destination or in an
  existing path prefix are detected through filesystem attributes during
  preflight and again by the handle-anchored secure traversal when the target
  is created or opened; either check refuses them with `ERR_UNSAFE_PATH`.
- Decompression bombs are bounded by entry count, per-entry size, total size and
  expanded/stored ratio limits.
- Entry boundaries and sizes are checked against the archive byte length, and
  local headers are cross-checked with central-directory metadata.
- Studio/other format limitations: ZIP64, multi-disk archives, encryption, data
  encryption, non-0/8 methods, TAR GNU/PAX long names, TAR links and preserving
  POSIX permissions/ownership/timestamps are not supported.

##### Known limitations

- The archive reader holds the whole archive in memory. Archive entry reading
  and extraction decode each entry into a bounded in-memory buffer.
- Deflate entries are inflated during extraction preflight and again when
  written, so a valid deflate payload is decoded twice. This keeps the
  preflight-before-any-write guarantee without caching decoded payloads in
  memory. Stored payloads are verified in place during preflight and copied
  only when written.
- Secure extraction relies on Windows handle-anchored traversal; the
  path-component validation and exclusive target open no longer use separate
  check-then-open calls. This behaviour was validated on Windows x64 only;
  other platforms treat `open_secure()` as a hint and were not built or tested
  for this release. Secure traversal costs measurable extraction time: on
  Windows x64 the recorded medians changed `zip_extract_us` `8981 -> 14134`
  (`1.574x`), `tar_extract_us` `14703 -> 23171` (`1.576x`) and
  `zip_directory_extract_us` `7887 -> 22155` (`2.809x`), with `0/7` sessions
  faster; the security price is retained.
- On case-insensitive filesystems, overwriting an existing target whose on-disk
  spelling differs from the archive name only by non-ASCII case is rejected
  conservatively with `ERR_EXISTS`, even for a single entry, because matching
  spellings are checked through directory listings rather than full Unicode
  case folding. Spell the archive entry as the existing file is spelled on
  disk when replacement is intended.
- Rollback backups require read access to the existing target and
  create/write access inside the destination root (the system temp directory
  is no longer used); either failure returns `ERR_IO` before the target is
  changed. Failed restore or backup cleanup may leave `backup_<n>.tmp` files in
  the known destination-local `nrqba_archive_backup/` directory, and
  backup-cleanup failure after a successful extraction returns `ERR_IO` while
  the extracted files remain. Restore still reads the backup through a secure
  path-based copy, so another actor with write access to the destination could
  change backup bytes before restore; hard-link targets are still overwritten
  through the link. Overwriting a pre-existing file requires `fs.list_dir`
  permission on the destination and existing parent directories; listing
  failure returns `ERR_IO`. Non-existing non-ASCII duplicate targets are
  caught only at the exclusive-create recheck/rollback. The `Result<bool, int>`
  API reports a rollback, restore or backup-cleanup failure only as `ERR_IO`
  (it cannot identify the failed path or return the leftover backup path), and
  recovery runs only for handled extraction errors, not process termination or
  power loss. Extract untrusted archives into a fresh destination with
  `overwrite=false`.
- Filesystem metadata restoration is limited to archive metadata reporting.
  Extracted files do not receive archived permissions, ownership or timestamps.
- Long entry paths are subject to the host operating system's path length
  limits during extraction (for example, Windows path limits on deep fixtures).
- `write_new_file` is a cooperative existence-check helper, not an atomic lock.
- ZIP timestamps use DOS 2-second resolution and are converted to UTC Unix
  seconds.

#### Examples

Create a ZIP archive:

```nrqoba
import archive;
import list;
import result;

int function main() {
    var archive.ArchiveWriter writer = archive.ArchiveWriter.create_zip();
    var list.List<uint8> data = list.list_new<uint8>(4);
    list.list_push<uint8>(&data, 65 as uint8);
    list.list_push<uint8>(&data, 66 as uint8);
    let added = writer.add_file("docs/letters.txt", &data);
    let written = writer.write_to_file("letters.zip");
    if (added.is_ok() && written.is_ok()) {
        print("written");
    }
    return 0;
}
```

List and extract defensively:

```nrqoba
import archive;
import result;

int function main() {
    let result.Result<archive.ArchiveReader, int> opened = archive.open_archive("letters.zip");
    switch (opened) {
        case Result.Ok(archive.ArchiveReader reader): {
            let archive.ArchiveInfo info = reader.info();
            let result.Result<bool, int> extracted =
                reader.extract_to("out", archive.default_extract_options());
        }
        case Result.Err(int code): { print(code); }
    }
    return 0;
}
```

#### Tests

- `std_archive_roundtrip`: ZIP/TAR round trips, metadata, overwrite policy,
  writer path validation, empty archives and large payloads.
- `std_archive_external`: Python-generated ZIP/TAR fixtures, including data
  descriptors, stored/deflated entries, directories, Unicode names and long
  names.
- `std_archive_interop`: Python `zipfile`/`tarfile` independently validate
  archives created by Nirqoba.
- `std_archive_negative`: traversal, absolute, drive, UNC, backslash, reserved
  names, symlinks/hard links, duplicates, prefix conflicts, bad CRC, encrypted
  and unsupported methods, truncated/corrupt data, bombs and limits.
- `std_archive_reparse`: refuses directory junctions as destination, as existing
  destination prefixes, and inside destination paths.
- `std_archive_adversarial`: exact compression-ratio boundary
  (floor/remainder), Unicode case-collision rollback, partial/corrupt entry
  rollback, reserved backup path/non-ASCII overwrite-target collision, and
  cleanup of all created paths. Windows security validation; fixture skipped on
  Linux.
- `std_archive_preflight`: extraction preflight failures leave no output, empty
  and Unicode entries round-trip, overwrite and collision policy, and
  reparse-point/unsafe-target rejection through the secure extraction path.
  Platform-neutral; passed on both Windows x64 and Linux x86_64.
- `std_archive_overwrite_rollback`: on case-insensitive filesystems, non-ASCII
  case aliases of pre-existing targets are rejected under `overwrite=true`
  without modifying the original, distinct Unicode paths still overwrite
  correctly, and a multi-entry failure rollback restores overwritten files and
  cleans up. Windows security validation; fixture skipped on Linux.
- `std_archive_cleanup` memory-model test: repeated writer, reader and metadata
  cycles return live owned text to zero.
- `tests/tools/generate_archive_fixtures.py` regenerates the deterministic
  Python fixtures.

#### Benchmarks

`benchmarks/archive_compression/` measures ZIP/TAR creation, parsing and
extraction on a 64 KiB payload together with DEFLATE, CRC-32 and GZIP
operations. See its README and `results.json` for the recorded baseline.

---


<a id="s19-23"></a>
### 19.23 `lib/std/json.nrqba` & `lib/std/tomlsupport.nrqba` Serialization and Data Interchange

This section embeds the complete V2 serialization guide for the canonical `tomlsupport` TOML module (renamed from `toml` in `1.082-beta`; `import toml;` no longer exists) and the `json` module: shared design, limits and ownership rules, TOML parse/build/typed access/file-loading/serialization APIs, JSON parse/serialize/`JsonDocument` APIs, examples, specification compatibility and limitations, validation/benchmark baseline and remaining Altair dependencies.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This guide documents the TOML 1.0.0 and RFC 8259 JSON modules added for
Nirqoba V2 Micro-Phase 2. Both modules are stored in `lib/std/`:

- `lib/std/tomlsupport.nrqba` — `import tomlsupport;`
- `lib/std/json.nrqba` — `import json;`

Both are written in Nirqoba and use flat node-pool documents owned by CDMM.
No public API exposes Windows or runtime details. `Nirqoba.toml` parsing by
the compiler is separate; this phase does not change the compiler or runtime.

The TOML module was renamed from `lib/std/toml.nrqba` (`import toml;`) to the
canonical `lib/std/tomlsupport.nrqba` (`import tomlsupport;`) in V2 Micro-Phase
20. Nirqoba has no module re-export mechanism, so the old module name is no
longer available; every standard-library consumer in the repository was
migrated to `tomlsupport`, and all parsing, typed access, diagnostics, builders,
mutation and serialization APIs keep the same names and semantics under the new
module namespace.

---

#### 1. Shared design

##### 1.1 Structured values

Both modules represent a document as a pool of nodes identified by `int32`
handles. Each node has a kind, an owned string slot, numeric slots, and links to
its first child and next sibling. Tables and arrays therefore have no recursive
value layout in the language, and a document releases every owned string and
backing list deterministically when its scope ends.

- A missing or invalid handle is `TOML_NONE` / `JSON_NONE` (`-1`).
- Table entries keep insertion order. Serialization walks that order, so output
  is deterministic for the same document.
- Handles are not references into a separate heap allocation. They stay valid
  while their document is alive, including after other nodes are added.
- Removing a property detaches the node from its parent. The node and its
  strings stay in the pool until the whole document is dropped.
- Builder operations reject attaching a node to itself, to an ancestor (which
  would form a cycle), or to a second parent while it is still attached; they
  return `false` and preserve the document's sibling and key invariants.
  Removing an entry or replacing it through `object_set`/`table_set` detaches
  the old node so it can be reused later.

##### 1.2 Shared internal helper module

`lib/std/text_codec.nrqba` is an internal module shared by JSON and TOML. It
provides UTF-8 validation, per-sequence length checks, replacement of invalid
bytes with U+FFFD, safe UTF-8 code-point appends, byte-table appends, hex-digit
conversion and hexadecimal escape emission. It has no public document API; use
`json` or `tomlsupport` directly.

##### 1.3 Error objects and positions

`JsonError` and `TomlError` have the same shape:

```nrqba
public struct JsonError {
    public int32 line;
    public int32 column;
    public string_owned message;
}

public struct TomlError {
    public int32 line;
    public int32 column;
    public string_owned message;
}
```

Lines and columns are 1-based. Columns count bytes from the start of the line,
not Unicode code points. The first error stops parsing; later text is not
reported. Serialization errors from `try_stringify` use line `0` and column `0`.
The message is an owned string released with the error value.

##### 1.4 Limits

- Maximum nesting depth defaults to `128` containers for both formats.
- `parse_with_depth(input, max_depth)` changes the limit per call; a limit below
  `1` is raised to `1`.
- The depth count applies to nested arrays and inline tables in TOML, and to
  arrays and objects in JSON.
- Input is loaded into memory as one string. Neither module is a streaming
  parser.
- TOML integers are signed 64-bit (`int64`). Out-of-range integer tokens are
  rejected. JSON integers that fit in `int64` stay exact; a JSON integer that
  does not fit becomes a `double`. Both formats use IEEE-754 `double` for
  fractional and exponent numbers.

##### 1.5 Ownership rules

- A parsed document is returned by value inside `Result.Ok`; the document owns
  all its nodes, strings and list blocks. Dropping the document drops them.
- `doc.as_string(...)`, `doc.entry_key(...)`, `doc.key_at(...)` and
  `tomlsupport.text_of(...)` return borrowed views into the document. Do not use
  a view after the document is dropped.
- `tomlsupport.stringify`, `json.stringify`, `json.stringify_pretty`,
  `json.stringify_node` and `tomlsupport.try_stringify` return a newly owned
  `string_owned` (or a `Result` containing one). Release it with normal scope
  rules.
- Builder functions copy a string value into the pool. Reusing or copying a
  node handle inside the same document does not copy the node.
- Errors own their message string; dropping the error releases it.

---

#### 2. TOML module (`import tomlsupport;`)

Target: **TOML 1.0.0**. The parser is a recursive-descent parser with TOML
table-definition state, not a line-by-line key/value splitter.

##### 2.1 Constants

```nrqba
public const int32 TOML_STRING = 1;
public const int32 TOML_INTEGER = 2;
public const int32 TOML_FLOAT = 3;
public const int32 TOML_BOOL = 4;
public const int32 TOML_DATETIME = 5;
public const int32 TOML_LOCAL_DATETIME = 6;
public const int32 TOML_LOCAL_DATE = 7;
public const int32 TOML_LOCAL_TIME = 8;
public const int32 TOML_ARRAY = 9;
public const int32 TOML_TABLE = 10;
public const int32 TOML_NONE = -1;
public const int32 TOML_DEFAULT_MAX_DEPTH = 128;
```

##### 2.2 Date/time value

```nrqba
public struct TomlDateTime {
    public int32 year;
    public int32 month;
    public int32 day;
    public int32 hour;
    public int32 minute;
    public int32 second;
    public int32 nanosecond;
    public bool has_date;
    public bool has_time;
    public bool has_offset;
    public int32 offset_minutes;
}
```

| TOML form | Kind | `has_date` | `has_time` | `has_offset` |
|---|---|---|---|---|
| Offset date-time | `TOML_DATETIME` | true | true | true |
| Local date-time | `TOML_LOCAL_DATETIME` | true | true | false |
| Local date | `TOML_LOCAL_DATE` | true | false | false |
| Local time | `TOML_LOCAL_TIME` | false | true | false |

`nanosecond` is the fractional second padded or truncated to 9 digits.
`offset_minutes` is signed minutes east of UTC. The parser validates month and
day (including leap years), hour 0–23, minute 0–59, second 0–59, offset range
and the exact ISO-8601-like spelling accepted by TOML 1.0.0. It accepts `T`,
`t` or one space between date and time, and `Z` or `z` for UTC.

##### 2.3 Parsing API

```nrqba
public result.Result<TomlDocument, TomlError> function parse(string input);
public result.Result<TomlDocument, TomlError> function parse_with_depth(
    string input,
    int32 max_depth
);
public result.Result<TomlDocument, TomlError> function parse_file(string path);
```

- `parse(input)`: parses one complete document with the default depth limit.
- `parse_with_depth(input, max_depth)`: same with an explicit depth limit.
- `parse_file(path)`: legacy convenience wrapper that reads a UTF-8 file through
  `fs.read_text` and parses it. A read failure returns `TomlError` at line 1,
  column 1 with the filesystem error code in the message; its result type is
  unchanged for existing callers. New code should prefer `load_file`, which
  classifies filesystem and parse failures separately and preserves the path.

###### File loading API

```nrqba
public const int32 TOML_FILE_IO = 1;
public const int32 TOML_FILE_PARSE = 2;

public struct TomlFileError {
    public int32 kind;
    public string_owned path;
    public int32 line;
    public int32 column;
    public int32 io_code;
    public string_owned message;
}

public result.Result<TomlDocument, TomlFileError> function load_file(string path);
public result.Result<TomlDocument, TomlFileError> function load_file_with_depth(
    string path,
    int32 max_depth
);
public string function file_error_kind_name(int32 kind);
public string_owned function format_file_error(borrow ptr TomlFileError error);
```

- `load_file(path)` reads the complete file as UTF-8 text through `fs.read_text`
  and parses it with the default nesting limit. `load_file_with_depth` takes an
  explicit limit; a limit below `1` is raised to `1`.
- Failure kinds are separate: `TOML_FILE_IO` means the path could not be read
  and no TOML was parsed (`io_code` is the platform `fs` error code, line and
  column are `1`); `TOML_FILE_PARSE` means the file was read but its TOML syntax
  is invalid (`io_code` is `0`, line and column are the parser's 1-based
  position). `message` is `"unable to read TOML file: <reason> (error N)"` for
  I/O failures and the parser message for syntax failures. Missing files,
  unreadable paths and directories therefore report `TOML_FILE_IO` rather than
  crashing or being misclassified as malformed TOML.
- `error.path` is an owned copy of the caller's path, so it stays valid after
  the call. `path` is not normalized or resolved against a hidden current
  directory: `load_file` reads exactly the path it is given and performs no
  global or cached state lookup.
- An empty file is a valid empty TOML document; a large file is read whole into
  memory before parsing, since the parser is not streaming.
- The reader's file contents are owned by the call and released when it
  returns. On success the returned `TomlDocument` owns all nodes and strings; on
  failure the returned `TomlFileError` owns `path` and `message`, which are
  released with the error value.
- `file_error_kind_name(kind)` returns `"io"`, `"parse"` or `"unknown"`.
  `format_file_error` returns an owned string formatted as
  `path:line:column: message`.

A leading UTF-8 BOM is accepted. Input must be valid UTF-8; invalid byte
sequences are rejected before parsing. Newlines may be LF or CRLF. A bare CR is
rejected.

###### Supported TOML syntax

- Comments (`#` to end of line), spaces and tabs. Comments are rejected inside
  strings only where the string itself is malformed; `#` inside a string is
  data.
- Bare keys (`A-Z`, `a-z`, `0-9`, `_`, `-`), basic quoted keys, literal quoted
  keys, dotted keys with optional whitespace around dots, and quoted segments
  containing dots or spaces.
- Basic strings with `\b`, `\t`, `\n`, `\f`, `\r`, `\"`, `\\`, `\uXXXX` and
  `\UXXXXXXXX`; literal strings with no escapes.
- Multiline basic and literal strings, including trimming of the first newline
  after the opening delimiter, embedded single/double quotes (up to two before
  the closing delimiter), and line-ending backslash trimming in multiline basic
  strings.
- Decimal integers with optional sign, underscores between digits, and
  unsigned `0x`, `0o`, `0b` prefixed integers. Leading zeros are rejected for
  decimal values; signs on non-decimal integers are rejected.
- Floats with fraction and/or exponent, underscores between digits, and
  `inf`, `+inf`, `-inf`, `nan`, `+nan`, `-nan`.
- Booleans `true` and `false`.
- Offset date-time, local date-time, local date and local time values.
- Arrays spanning lines, with comments and a trailing comma permitted.
- Inline tables on one line, with dotted keys allowed, no newlines and no
  trailing comma.
- Standard tables `[a.b]`, nested tables, implicit parent tables, arrays of
  tables `[[a.b]]`, and sub-tables under the most recent array element.

###### Table and duplicate rules enforced

- A key cannot be defined twice, including through dotted keys.
- A table header cannot redefine an explicit table, a table created by dotted
  keys, or an inline table.
- An implicit table created only as a parent in `[a.b]` can later be declared
  with `[a]`; a table declared with `[a]` cannot be declared again.
- A table cannot be redefined as an array of tables (`[a]` then `[[a]]`) and an
  array of tables cannot be redefined as a table.
- Inline tables are immutable: later dotted keys or headers cannot extend them.
- Dotted keys cannot cross a non-table value.
- Arrays of tables append one table per `[[name]]`; nested `[name.child]` and
  `[[name.child]]` headers attach to the most recent element of `name`.

Unsupported TOML 1.0.0 behavior is reported as an error, not guessed. TOML 1.1
features are outside this phase.

##### 2.4 `TomlDocument` builder and access API

```nrqba
public class TomlDocument {
    public static function create() -> TomlDocument;
    public int32 function root();
    public void function set_root(int32 node_id);
    public int32 function node_count();

    public int32 function make_string(string value);
    public int32 function make_integer(int64 value);
    public int32 function make_float(double value);
    public int32 function make_bool(bool value);
    public int32 function make_datetime_text(int32 date_kind, string raw);
    public int32 function make_array();
    public int32 function make_aot_array();
    public int32 function make_table();

    public bool function array_push(int32 arr_id, int32 child_id);
    public bool function table_set(int32 table_id, string key, int32 child_id);
    public bool function table_remove(int32 table_id, string key);
    public bool function insert_key(int32 table_id, string key, int32 child_id);

    public int32 function kind(int32 id);
    public bool function is_string(int32 id);
    public bool function is_integer(int32 id);
    public bool function is_float(int32 id);
    public bool function is_bool(int32 id);
    public bool function is_datetime(int32 id);
    public bool function is_array(int32 id);
    public bool function is_table(int32 id);
    public bool function is_array_of_tables(int32 id);
    public bool function is_aot(int32 id);

    public string function as_string(int32 id);
    public string function text_of(int32 id);
    public int64 function as_integer(int32 id);
    public double function as_float(int32 id);
    public bool function as_bool(int32 id);
    public TomlDateTime function as_datetime(int32 id);
    public int32 function len(int32 id);

    public int32 function get(int32 table_id, string key);
    public int32 function find_key(int32 table_id, string key);
    public bool function has_key(int32 table_id, string key);
    public string function key_at(int32 table_id, int32 index);
    public int32 function at(int32 container_id, int32 index);
    public int32 function first_child_of(int32 id);
    public int32 function last_child_of(int32 id);
    public int32 function next_sibling_of(int32 id);
    public string function entry_key(int32 id);

    public void function set_location(int32 id, int32 line, int32 column);
    public int32 function line_of(int32 id);
    public int32 function column_of(int32 id);
}
```

Parameter and return notes:

- `create()` creates a document whose root is an empty table with state
  `EXPLICIT`. `root()` returns its handle. `set_root(node_id)` accepts only a
  valid table node.
- `make_*` append a node and return its handle. `make_integer` stores an exact
  `int64`; `make_float` stores `double`. `make_datetime_text` accepts one of
  kinds `TOML_DATETIME`..`TOML_LOCAL_TIME` and stores validated text; invalid
  kinds return `TOML_NONE`. The parser validates the text it passes.
- `make_aot_array()` creates an array marked as an array of tables. Tables
  appended to it are serialized as repeated `[[name]]` headers.
- `table_set` inserts or replaces a key. Replacement keeps the key's position
  and detaches the previous node. `insert_key` adds only a new key and returns
  `false` for duplicates. `table_remove` detaches a key and returns whether it
  existed. All three reject invalid handles, cycles (self or ancestor
  attachment) and children that are already attached elsewhere; `table_set` and
  `insert_key` return `false` without modifying the document on those
  rejections. Replacement and removal detach the old node so it can be reused.
- `array_push` appends a child node to an array (ordinary or array of tables).
  It rejects cycles and already-attached children in the same way, returning
  `false` without modifying the document.
- Tables keep an internal open-addressing key index in addition to the sibling
  list, so `find_key`/`get`/`has_key` do not scan every sibling of a wide table.
  Stale slots are validated against the live parent link and entry key before a
  match is returned, and the index is rebuilt when it grows; removal and
  replacement remain correct without eagerly erasing slots. `find_key` still
  returns `TOML_NONE` for non-tables and missing keys.
- `kind` returns a `TOML_*` constant or `TOML_NONE` for an invalid handle.
- Type inspectors return `false` for an invalid or mismatched handle.
- `as_string` returns `""` unless the node is a string. `text_of` returns raw
  text for string and date/time nodes, otherwise `""`. `as_integer`,
  `as_float`, `as_bool` return zero/false on mismatch. `as_datetime` returns a
  zeroed `TomlDateTime` for non-date nodes.
- `len` returns child count for tables/arrays, byte length for strings, and `0`
  otherwise.
- `get`/`find_key` return the child handle or `TOML_NONE`. `at` indexes either
  an array or a table's entry order. `key_at` returns the key of a table entry.
  `entry_key` returns the key stored on a child node.
- `set_location` records a 1-based source position for a node; the parser sets
  it while parsing. `line_of` and `column_of` return the stored line and byte
  column, or `0` for builder-created nodes without a source position or for an
  invalid handle.
- Internal parser state helpers (`table_state`, `set_table_state`,
  `make_table_with_state`) are public so the module's free functions can use
  them; application code normally does not call them.

##### 2.5 TOML serialization API

```nrqba
public string_owned function stringify(borrow mut ptr TomlDocument doc);
public result.Result<string_owned, TomlError> function try_stringify(
    borrow mut ptr TomlDocument doc
);
```

`stringify` emits deterministic TOML from the document root:

- Root scalar/array values come first in insertion order, then standard child
  tables in order, then arrays of tables in order.
- Bare keys are emitted unquoted when they contain only `A-Z`, `a-z`, `0-9`,
  `_` or `-`; all other keys use escaped basic quoted keys. Header paths use the
  same escaping.
- Strings use escaped basic strings with quotes, backslashes and control
  characters escaped; valid Unicode is written as UTF-8.
- Integers use decimal digits. Floats always keep a decimal point or exponent
  (for example `2.0`, not `2`), and `inf`/`nan` stay TOML special floats.
- Booleans use `true`/`false`. Date/time nodes emit their validated source text.
- Arrays and inline tables use `[...]` and `{...}` value syntax. Tables that
  appeared as inline tables in the source are serialized as standard table
  headers, and dotted-key tables become standard headers; the parsed structure
  is equivalent and round-trips.
- Arrays of tables emit one `[[path]]` header per element, with nested headers
  under each element.

`stringify` replaces invalid UTF-8 bytes in strings and keys with U+FFFD so the
output stays valid UTF-8/TOML. `try_stringify` rejects any invalid UTF-8 string
or key with `Err` at line 0, column 0 instead. Both functions preserve the
window of supported values; parse → stringify → parse round trips are covered by
the integration fixtures.

##### 2.6 Typed configuration access and diagnostics

The typed helpers sit on top of the existing `TomlDocument` node pool. They do
not parse a second time, copy the document or re-serialize it, and they stay
schema-agnostic: required keys, allowed-key sets and value ranges are chosen by
the consumer such as a project manifest loader.

```nrqba
public const int32 TOML_DIAG_MISSING = 1;
public const int32 TOML_DIAG_TYPE = 2;
public const int32 TOML_DIAG_STRUCTURE = 3;
public const int32 TOML_DIAG_UNEXPECTED = 4;
public const int32 TOML_DIAG_VALUE = 5;

public struct TomlDiagnostic {
    public int32 code;
    public string_owned path;
    public int32 line;
    public int32 column;
    public string_owned expected;
    public string_owned actual;
    public string_owned message;
}

public enum TomlLookup<T> {
    Found(T),
    Missing,
    Invalid(TomlDiagnostic)
}

public struct TomlSection {
    public int32 node;
    public string_owned path;
}
```

- `TomlSection` is a node handle plus its TOML-style diagnostic path. The
  handle is valid only while the document that produced it lives.
- `TomlLookup<T>` separates an absent key (`Missing`) from a present key that
  cannot satisfy the requested type (`Invalid`). `Found` carries the typed
  value. A found `string` is a borrowed view into the document.
- `TomlDiagnostic.path` quotes non-bare keys as TOML does and uses `[index]`
  for array elements, for example `package.name`, `package."build-mode"` or
  `target[1].path`. `line` and `column` are 1-based positions of a parsed value
  or table header; they are `0`/`0` for builder-created nodes and unavailable
  locations. Missing-key diagnostics use the parent section's position.
- `expected` and `actual` hold the expected type name and the actual kind name
  (`string`, `integer`, `float`, `boolean`, `datetime`, `local_datetime`,
  `local_date`, `local_time`, `array`, `array of tables`, `table` or
  `missing`). `message` is human-readable context. Type diagnostics repeat the
  expected/found wording in both `message` and the formatted diagnostic suffix.

Section constructors and name helpers:

```nrqba
public TomlSection function root_section(borrow mut ptr TomlDocument doc);
public TomlSection function section(int32 node_id, string path);
public string function kind_name(int32 kind);
public string function diagnostic_code_name(int32 code);
```

`root_section` returns the root table with an empty path. `section` wraps a
known node handle with a caller-supplied path; the caller keeps the document
alive. Child sections append TOML-quoted keys to the parent path. `kind_name`
and `diagnostic_code_name` map constants to the names above and to
`missing_key`, `type_mismatch`, `invalid_structure`, `unexpected_key` and
`invalid_value`.

Optional and required lookups, each taking
`(borrow mut ptr TomlDocument doc, borrow ptr TomlSection parent, string key)`:

```nrqba
public TomlLookup<string> function optional_string(...);
public TomlLookup<int64> function optional_integer(...);
public TomlLookup<double> function optional_float(...);
public TomlLookup<bool> function optional_bool(...);
public TomlLookup<TomlDateTime> function optional_datetime(...);
public TomlLookup<TomlSection> function optional_array(...);
public TomlLookup<TomlSection> function optional_array_of_tables(...);
public TomlLookup<TomlSection> function optional_table(...);

public result.Result<string, TomlDiagnostic> function require_string(...);
public result.Result<int64, TomlDiagnostic> function require_integer(...);
public result.Result<double, TomlDiagnostic> function require_float(...);
public result.Result<bool, TomlDiagnostic> function require_bool(...);
public result.Result<TomlDateTime, TomlDiagnostic> function require_datetime(...);
public result.Result<TomlSection, TomlDiagnostic> function require_array(...);
public result.Result<TomlSection, TomlDiagnostic> function require_array_of_tables(...);
public result.Result<TomlSection, TomlDiagnostic> function require_table(...);
```

- Required lookups return the typed value or `Err` with the same diagnostic an
  optional lookup would place in `Invalid`; for an absent key the error is
  `TOML_DIAG_MISSING` at the parent section position.
- An optional lookup whose parent section is not a table returns
  `Invalid`/`Err` with `TOML_DIAG_STRUCTURE`.
- There is no implicit conversion: an integer is not accepted as a float, a
  float is not accepted as an integer, and strings are not parsed into numbers
  or booleans. Exact `int64` values, special floats, and date/time kind flags,
  nanoseconds and offsets pass through unchanged from the node storage.

Nested traversal and existing-node value checks:

```nrqba
public result.Result<TomlSection, TomlDiagnostic> function element_section(
    borrow mut ptr TomlDocument doc,
    borrow ptr TomlSection array_section,
    int index
);
public result.Result<TomlSection, TomlDiagnostic> function element_table(
    borrow mut ptr TomlDocument doc,
    borrow ptr TomlSection array_section,
    int index
);
public result.Result<string, TomlDiagnostic> function value_string(...);
public result.Result<int64, TomlDiagnostic> function value_integer(...);
public result.Result<double, TomlDiagnostic> function value_float(...);
public result.Result<bool, TomlDiagnostic> function value_bool(...);
public result.Result<TomlDateTime, TomlDiagnostic> function value_datetime(...);
```

- `element_section` indexes an array and reports non-array or out-of-bounds
  access as `TOML_DIAG_STRUCTURE`, with path `arr[index]` for an element.
- `element_table` additionally requires the element to be a table; it is the
  traversal primitive for `[[array_of_tables]]` entries.
- `value_string`, `value_integer`, `value_float`, `value_bool` and
  `value_datetime` type-check a section's existing node without another key
  lookup. They take `(borrow mut ptr TomlDocument doc, borrow ptr TomlSection section_value)`.

Strict keys, consumer value errors and formatting:

```nrqba
public result.Result<bool, TomlDiagnostic> function validate_allowed_keys(
    borrow mut ptr TomlDocument doc,
    borrow ptr TomlSection section_value,
    borrow ptr list.List<string_owned> allowed
);
public TomlDiagnostic function value_error(
    borrow mut ptr TomlDocument doc,
    borrow ptr TomlSection section_value,
    string message
);
public string_owned function format_diagnostic(borrow ptr TomlDiagnostic diagnostic);
```

- `validate_allowed_keys` walks table entries in insertion order and returns
  `Err` with `TOML_DIAG_UNEXPECTED` for the first key not in `allowed`. A
  non-table section returns `TOML_DIAG_STRUCTURE`. The consumer decides which
  keys are allowed at each schema level.
- `value_error` builds a `TOML_DIAG_VALUE` diagnostic at the section's path and
  position for semantic checks such as version spelling or numeric ranges. It
  does not inspect the value itself; the consumer decides whether the check
  failed.
- `format_diagnostic` returns an owned string formatted as
  `path:line:column: message`, appending ` (expected X, found Y)` when
  `expected` is non-empty. An empty path is printed as `<root>`.

All helpers borrow the document and section; none mutates the document, and
none adds schema rules to the generic parser.

---

#### 3. JSON module (`import json;`)

Target: **RFC 8259**. The module rejects malformed input instead of accepting
it silently.

##### 3.1 Constants and value kinds

```nrqba
public const int32 JSON_NULL = 0;
public const int32 JSON_BOOL = 1;
public const int32 JSON_NUMBER = 2;
public const int32 JSON_STRING = 3;
public const int32 JSON_ARRAY = 4;
public const int32 JSON_OBJECT = 5;
public const int32 JSON_NONE = -1;
public const int32 JSON_DEFAULT_MAX_DEPTH = 128;
```

##### 3.2 Parsing API

```nrqba
public result.Result<JsonDocument, JsonError> function parse(string input);
public result.Result<JsonDocument, JsonError> function parse_with_depth(
    string input,
    int32 max_depth
);
public result.Result<JsonDocument, JsonError> function parse_file(string path);
```

- `parse` requires one complete JSON value with optional RFC 8259 whitespace.
  Trailing non-whitespace content is an error.
- `parse_with_depth` sets the nesting limit for this call.
- `parse_file` reads a UTF-8 file with `fs.read_text`; read failures become
  `Err` at line 1, column 1 with the filesystem error code in the message.

Parsing behavior:

- Input must be valid UTF-8. Truncated sequences, overlong encodings, UTF-8
  surrogates and code points above U+10FFFF are rejected.
- Values: objects, arrays, strings, numbers, `true`, `false` and `null`.
- Strings: `\"`, `\\`, `\/`, `\b`, `\f`, `\n`, `\r`, `\t`, `\uXXXX`, UTF-16
  surrogate pairs, raw UTF-8. Unescaped control bytes below 0x20 are rejected.
  Lone or malformed surrogates are rejected. The `\u0000` NUL escape is
  rejected explicitly because Nirqoba strings cannot store embedded NUL bytes.
- Numbers follow strict JSON grammar: no leading `+`, no leading zero before
  another digit, a digit required after `.` and after an exponent marker, and
  digits required in the exponent. An integer token without fraction/exponent
  that fits in `int64` is accumulated directly from the input bytes without
  allocating a substring and stored exactly as an integer node. Out-of-range
  integers and fractional/exponent forms are parsed from one exact-length copy
  and stored as `double`; if a value overflows to infinity it becomes a
  non-finite number node (see serialization below).
- Duplicate object keys use the last value while keeping the original key
  position. Insertion order is preserved.
- Comments and trailing commas are rejected.

##### 3.3 Serialization API

```nrqba
public string_owned function stringify(borrow mut ptr JsonDocument doc);
public string_owned function stringify_pretty(
    borrow mut ptr JsonDocument doc,
    int32 indent
);
public string_owned function stringify_node(
    borrow mut ptr JsonDocument doc,
    int32 node_id
);
public result.Result<string_owned, JsonError> function try_stringify(
    borrow mut ptr JsonDocument doc
);
```

- `stringify` emits compact JSON for the document root.
- `stringify_pretty` emits pretty JSON with `indent` spaces per nesting level;
  a negative indent is treated as `0`. Arrays and objects with no entries emit
  `[]` and `{}` on one line.
- `stringify_node` emits compact JSON for any node in the document.
- Object keys and entries are emitted in insertion order.
- Exact integer nodes emit `int64` decimal digits. Double nodes use
  `string.from_float` formatting.
- Strings escape quote, backslash and control characters (`\b`, `\f`, `\n`,
  `\r`, `\t`, and other controls as `\u00XX`). Valid UTF-8 is emitted directly
  through a plain-run scan that copies each unescaped segment in one slice
  append; valid text skips the sanitized copy, while invalid text is sanitized
  to U+FFFD first.
- RFC 8259 has no NaN or Infinity. Plain serialization emits `null` for a
  non-finite number so output stays valid JSON. `try_stringify` rejects a
  non-finite number with `Err` at line 0, column 0.
- Plain serialization replaces invalid UTF-8 bytes in strings and keys with
  U+FFFD. `try_stringify` rejects invalid strings or keys with `Err` at line 0,
  column 0. Use `try_stringify` when the input must be valid without silent
  replacement.

##### 3.4 `JsonDocument` API

```nrqba
public class JsonDocument {
    public static function create() -> JsonDocument;
    public int32 function root();
    public void function set_root(int32 node_id);
    public int32 function node_count();

    public int32 function make_null();
    public int32 function make_bool(bool value);
    public int32 function make_number(double value);
    public int32 function make_int(int64 value);
    public int32 function make_string(string value);
    public int32 function make_array();
    public int32 function make_object();

    public bool function array_push(int32 arr_id, int32 child_id);
    public bool function object_set(int32 obj_id, string key, int32 child_id);
    public bool function object_remove(int32 obj_id, string key);

    public int32 function kind(int32 id);
    public bool function is_null(int32 id);
    public bool function is_bool(int32 id);
    public bool function is_number(int32 id);
    public bool function is_integer(int32 id);
    public bool function is_string(int32 id);
    public bool function is_array(int32 id);
    public bool function is_object(int32 id);

    public bool function as_bool(int32 id);
    public double function as_number(int32 id);
    public int64 function as_int(int32 id);
    public string function as_string(int32 id);
    public int32 function len(int32 id);

    public int32 function get(int32 obj_id, string key);
    public bool function has_key(int32 obj_id, string key);
    public int32 function at(int32 container_id, int32 index);
    public string function key_at(int32 obj_id, int32 index);
    public int32 function value_at(int32 obj_id, int32 index);
    public int32 function first_child_of(int32 id);
    public int32 function next_sibling_of(int32 id);
    public string function entry_key(int32 id);
}
```

Notes:

- `make_int` stores an exact signed 64-bit integer. `make_number` stores a
  `double`; the two kinds share `is_number`. `is_integer` is true only for the
  exact integer storage. This lets `9007199254740993` survive parse and
  serialize without double rounding.
- `object_set` inserts a new key or replaces an existing key in place (same
  position). `object_remove` detaches a key and returns whether it existed.
  Duplicate keys parsed from input follow the same rule: the last value wins
  and the key keeps its first position.
- `array_push` and `object_set` maintain parent links and reject attaching the
  parent to itself, attaching an ancestor (a cycle), or attaching a child that
  is already attached to another parent; they return `false` without modifying
  the document. Replacement and removal detach the old node before attaching or
  returning.
- Objects keep an internal open-addressing key index in addition to the
  sibling list, so `get`/`has_key` do not walk every entry. Sibling links are
  doubly linked, so replacing or removing an entry does not scan its neighbors.
  Index slots are validated against the live parent and entry key; when an
  insertion would pass half the capacity, capacity doubles first and the index
  is then rebuilt. Stale slots left by removal or replacement are ignored until
  that rebuild and can make the table grow under replace/remove churn. The
  public API and entry order are unchanged.
- `get`/`has_key` look up object properties. `at` indexes array elements or
  object entries by insertion order; `key_at` returns an entry key and
  `value_at` is an alias of `at`. `at`/`key_at`/`value_at` still walk siblings
  from the first entry, so indexing a single position is linear in that
  position. `first_child_of`/`next_sibling_of` iterate containers in order.
- `as_bool`, `as_number`, `as_int`, `as_string` return zero/false/`""` on a
  mismatched kind. `as_int` returns the exact integer for integer nodes and
  truncates a double (use `as_number` for floating-point values).
- `len` is child count for arrays/objects, byte length for strings, and `0` for
  other kinds. `kind` returns `JSON_NONE` for invalid handles.

---

#### 4. Examples

##### 4.1 TOML

```nrqba
import result;
import string;
import tomlsupport;

int function main() {
    let string_owned src = "[package]\nname = \"demo\"\nversion = \"0.1.0\"\n"
        + "deps = [{ path = \"../utils\" }]\n";
    let result.Result<tomlsupport.TomlDocument, tomlsupport.TomlError> parsed =
        tomlsupport.parse(src);
    switch (parsed) {
        case Result.Ok(tomlsupport.TomlDocument d): {
            var tomlsupport.TomlDocument doc = d;
            let int32 pkg = doc.get(doc.root(), "package");
            print(doc.as_string(doc.get(pkg, "name")));
            let string_owned out = tomlsupport.stringify(&doc);
            print(out);
        }
        case Result.Err(tomlsupport.TomlError e): {
            print(e.line);
            print(e.column);
            print(e.message);
            return 1;
        }
    }
    return 0;
}
```

##### 4.2 TOML typed configuration and file loading

```nrqba
import list;
import result;
import tomlsupport;

int function main() {
    let result.Result<tomlsupport.TomlDocument, tomlsupport.TomlFileError> loaded =
        tomlsupport.load_file("altair.toml");
    switch (loaded) {
        case Result.Ok(tomlsupport.TomlDocument d): {
            var tomlsupport.TomlDocument doc = d;
            let tomlsupport.TomlSection root = tomlsupport.root_section(&doc);
            let result.Result<tomlsupport.TomlSection, tomlsupport.TomlDiagnostic> pkg_r =
                tomlsupport.require_table(&doc, &root, "package");
            switch (pkg_r) {
                case Result.Ok(tomlsupport.TomlSection pkg): {
                    let result.Result<string, tomlsupport.TomlDiagnostic> name_r =
                        tomlsupport.require_string(&doc, &pkg, "name");
                    switch (name_r) {
                        case Result.Ok(string name): { print(name); }
                        case Result.Err(tomlsupport.TomlDiagnostic diag): {
                            print(tomlsupport.format_diagnostic(&diag));
                            return 1;
                        }
                    }
                    let tomlsupport.TomlLookup<int64> port_l =
                        tomlsupport.optional_integer(&doc, &pkg, "port");
                    switch (port_l) {
                        case tomlsupport.TomlLookup.Found(int64 port): { print(port); }
                        case tomlsupport.TomlLookup.Missing: { print("no port"); }
                        case tomlsupport.TomlLookup.Invalid(tomlsupport.TomlDiagnostic diag): {
                            print(tomlsupport.format_diagnostic(&diag));
                        }
                    }
                }
                case Result.Err(tomlsupport.TomlDiagnostic diag): {
                    print(tomlsupport.format_diagnostic(&diag));
                    return 1;
                }
            }
        }
        case Result.Err(tomlsupport.TomlFileError error): {
            print(tomlsupport.file_error_kind_name(error.kind));
            print(tomlsupport.format_file_error(&error));
            return 1;
        }
    }
    return 0;
}
```

For string-based input, use `tomlsupport.parse` or `tomlsupport.parse_with_depth`
and match `TomlError`; typed helpers are the same as in the example above.
Manifest schema checks (`validate_allowed_keys`, `value_error`) remain in the
consumer, as shown in `tests/integration/positive/std_toml_file_altair` and
`examples/altair_toml_loader/`.

##### 4.3 JSON

```nrqba
import json;
import result;

int function main() {
    let result.Result<json.JsonDocument, json.JsonError> parsed =
        json.parse("{\"id\":9007199254740993,\"ok\":true,\"items\":[\"a\",\"b\"]}");
    switch (parsed) {
        case Result.Ok(json.JsonDocument d): {
            var json.JsonDocument doc = d;
            let int32 root = doc.root();
            print(doc.as_int(doc.get(root, "id")));
            print(doc.len(doc.get(root, "items")));
            doc.object_remove(root, "ok");
            let string_owned compact = json.stringify(&doc);
            let string_owned pretty = json.stringify_pretty(&doc, 2 as int32);
            print(compact);
            print(pretty);
        }
        case Result.Err(json.JsonError e): {
            print(e.line);
            print(e.column);
            print(e.message);
            return 1;
        }
    }
    return 0;
}
```

---

#### 5. Specification compatibility and limitations

##### 5.1 TOML 1.0.0

Implemented and tested:

- All TOML 1.0.0 value forms, keys, dotted/quoted keys, comments, arrays,
  inline tables, standard tables, nested tables, arrays of tables, string
  escapes, multiline strings, numeric forms and the four date/time forms.
- Duplicate-key and table-definition rules listed in section 2.3.
- Line and byte-column error positions, depth limits and invalid UTF-8
  rejection.

Documented limits:

- TOML 1.1 extensions are not implemented.
- Fractional seconds beyond 9 digits are accepted and truncated to nanoseconds.
- Seconds must be 00–59, matching TOML 1.0.0; leap second `60` is rejected.
  No UTC normalization or timezone conversion is performed.
- Integer values are limited to signed 64-bit range.
- Typed access is schema-agnostic: required keys, allowed-key sets and
  semantic value ranges belong to the consumer (for example a manifest loader),
  not to the generic parser. `value_error` only constructs the diagnostic for a
  check the consumer already made; there is no declarative schema, default
  value or `serde`-style derivation layer.
- In the current compiler build, binding the direct `TomlSection` returns from
  `root_section`/`section` or the direct `TomlDiagnostic` return from
  `value_error` can leave one owned text slot live per binding due to aggregate
  return cleanup. `Result` and `TomlLookup` returns do not show this behavior;
  cleanup-sensitive code can construct the struct literal or receive it through
  `Result` instead. This is a compiler limitation outside the TOML module.
- `stringify` normalizes dotted-key and inline-table layout to standard tables;
  it does not preserve comments, whitespace, quoting style or exact numeric
  spelling. The logical TOML values round-trip.
- No streaming parser and no serializer error result from plain `stringify`
  beyond the documented U+FFFD replacement; use `try_stringify` for strict
  UTF-8 checking.
- File loading reads the whole file into memory and takes an explicit path;
  there is no streaming file loader, search-path probing, caching or implicit
  current-directory lookup in `tomlsupport`. Manifest validation and semantic
  cross-file checks belong to the consumer (see `examples/altair_toml_loader/`).

##### 5.2 RFC 8259 JSON

Implemented and tested:

- All JSON value forms, object/array nesting, string escapes, `\uXXXX` and
  surrogate pairs, strict number grammar, valid UTF-8 input, trailing-content
  rejection, line/column errors, duplicate-key last-wins behavior, compact and
  pretty output, and exact 64-bit integers.

Documented limits:

- Integers outside signed 64-bit range and fractional numbers use IEEE-754
  `double`; precision beyond binary64 is not preserved.
- A syntactically valid number that overflows `double` becomes non-finite.
  Plain `stringify` writes `null`; `try_stringify` rejects it.
- Duplicate object keys keep the last value (there is no duplicate-key error in
  RFC 8259).
- Plain `stringify` replaces invalid UTF-8 with U+FFFD; use `try_stringify` for
  strict rejection.
- The escaped NUL character `\u0000` is rejected (see parsing notes); all
  other Unicode scalar values, including escaped control characters U+0001 to
  U+001F, are supported.
- No streaming parser, JSON Pointer, JSON Patch, schema validation or
  JSON-to-TOML conversion in this phase.

##### 5.3 Cross-platform contract

Future non-Windows implementations must keep these public contracts:

- UTF-8 text input and output; invalid UTF-8 rejected on parse.
- The same supported value forms and specification limits.
- Deterministic insertion-order serialization and deterministic error reporting.
- 1-based line and byte-column positions; serializer errors at line/column 0.
- Configurable depth limits and strict `try_stringify` checks.
- Typed lookup distinguishes `Missing` from `Invalid` without coercion, reports
  diagnostics with key path, expected/actual type and source position, and
  preserves exact `int64` and date/time semantics.
- Document ownership by the returned value; borrowed string views valid only
  while the document lives.
- `parse_file` path and read errors reported as `JsonError` / `TomlError` with
  the platform filesystem code in the message. `tomlsupport.load_file` and
  `load_file_with_depth` distinguish `TOML_FILE_IO` from `TOML_FILE_PARSE`,
  preserve the explicit path and source position, and expose the same
  `TomlFileError` fields and formatting on every supported platform.

##### 5.4 Platform notes

No platform-specific calls are used. The `fs` mapping converts UTF-8 to UTF-16
on Windows and uses POSIX paths on Linux; both Windows x64 and native Linux
x86_64 are validated for the current release (`1.1-stable`); macOS is
unsupported/not built.

---

#### 6. Validation and benchmark baseline

Integration fixtures:

- `tests/integration/positive/std_toml_api/` — all TOML types, builder API,
  `parse_file`, error positions and TOML round trip.
- `tests/integration/positive/std_toml_conformance/` — 82 valid/invalid syntax
  checks covering strings, numbers, dates, arrays, inline tables, table rules
  and depth limits.
- `tests/integration/positive/std_toml_index_invariants/` — TOML key-index growth past the initial slot count, duplicate rejection, removal and reinsertion of the same node, `table_set` replacement, sibling table isolation and lookups after many removals.
- `tests/integration/positive/std_toml_altair_manifest/` — realistic package
  manifest with dependencies, dev-dependencies, build targets, profiles,
  platform tables and environment tables.
- `tests/integration/positive/std_json_api/` — all JSON values, exact 64-bit
  integers, Unicode/surrogates, file parsing, property removal, pretty output,
  non-finite handling, invalid input and depth limits.
- `tests/integration/positive/std_json_conformance/` — 68 RFC 8259 valid and
  invalid cases covering literals, strings, numeric grammar, containers,
  trailing content, comments and depth boundaries, including four object index
  and mutation cases (wide-object growth, duplicate-key order, mutation
  serialization and detached-node reuse).
- `tests/integration/positive/std_json_index_invariants/` — JSON object key
  index growth and rebuild, duplicate-key first-position/last-value rules,
  replacement, first/middle/last removal, detached-node reuse, sibling object
  isolation, serialization order, numeric boundary parsing and escape
  round-trips.
- `tests/integration/positive/std_serialization_safety/` — JSON/TOML builder
  rejection of self-attachment, duplicate attachment and cycles; TOML
  dotted-key and table-header depth limits; stringification of resulting valid
  documents.
- `tests/integration/positive/std_toml_serializer/` — deterministic TOML output
  for quoted and escaped keys, control strings, floats, special values,
  dates, arrays, inline tables, empty and nested tables, and nested arrays of
  tables, including idempotent reparse and `try_stringify`.
- `tests/integration/positive/std_serialization_utf8/` — invalid UTF-8 parse
  rejection, sanitization, `try_stringify` and control-character escapes.
- `tests/integration/positive/std_toml_typed_access/` — typed optional and
  required lookups for every value kind, missing-vs-invalid separation, exact
  `int64` minimum/maximum, no integer/float coercion, date/time flags and
  offsets, nested sections, array-of-tables traversal, strict allowed keys,
  consumer `value_error`, diagnostic formatting, builder-node `0:0` positions,
  and malformed/deep-input parser errors.
- `tests/integration/positive/std_toml_altair_typed/` — realistic Nirqoba-only
  `altair.toml` manifest consumed through the typed API: package metadata,
  version, toolchain, source include/exclude directories, two `[[target]]`
  entries, dependencies and dev-dependencies, dev/release profiles and
  environment tables, with strict keys at schema levels, dynamic dependency
  iteration, semantic range checks and a typed stringify round trip.
- `tests/integration/negative/std_toml_typed_diagnostics/` — exact
  missing/type/structure/unexpected/value diagnostics including key paths,
  line/column positions, expected/actual types and formatted text.
- `tests/memory_model/std_toml_typed_cleanup/` – eight parse/lookup/diagnostic
  rounds with `file.text_live_count()` returning to zero.
- `tests/integration/positive/std_toml_file_loading/` – `load_file` and
  `load_file_with_depth` success paths, UTF-8 paths, missing-file and directory
  `TOML_FILE_IO` classification, malformed-file `TOML_FILE_PARSE` positions,
  depth-limit errors, empty and large files, path preservation, formatting and
  the legacy `parse_file` wrapper.
- `tests/integration/positive/std_toml_file_altair/` – a generic Altair-shaped
  disk manifest loaded and validated through `tomlsupport.load_file`, with
  traversal of targets and dependencies; schema violations and malformed TOML
  produce source-positioned diagnostics, and missing files produce classified
  I/O errors.
- `tests/memory_model/std_toml_file_cleanup/` — repeated successful loads and
  every file-loading error path with `file.text_live_count()` returning to
  zero.
- `tests/integration/positive/altair_manifest_foundation/` — Nirqoba-only
  Altair configuration foundation: valid manifest with three targets and three
  dependencies, lexical manifest-relative path resolution, value-validation
  diagnostics for malformed manifests and missing-file I/O classification, with
  no warnings or errors.
- Module resolution fixtures: `tests/integration/projects/module_graph_dependencies/`
  (direct, transitive, diamond and repeated imports),
  `module_graph_missing_chain/` (missing transitive module with import chain),
  `module_graph_cycle_chain/` (three-module cycle with chain reporting),
  `module_mapping_conflict_loaded/` (mapping conflict against an already-loaded
  file), `tests/integration/negative/module_transitive_import_not_visible/`
  (imports stay module-scoped) and `tests/integration/positive/module_root_duplicate/`
  (duplicate root arguments resolve once).

Benchmarks: `benchmarks/serialization/` measures JSON and TOML parsing and
serialization over nested, numeric-heavy, string-heavy, realistic TOML
manifest and application-config documents, with fixed in-memory inputs and
separate timed phases. `benchmarks/toml_access/` parses one 2,508-byte project
manifest once, then times repeated typed lookups over every package, toolchain
and dependency entry (500 rounds), nested server/target/profile traversal
(300 rounds), and diagnostic construction plus formatting (500 rounds), each
with a validated checksum. `benchmarks/phase20_tooling/` measures repeated
disk `load_file` calls over a generated 8,962-byte manifest with 100
dependencies and 32 targets, missing and malformed file-error paths, and
compiler `check` wall time for a generated 34-file, 97-edge module graph with
repeated diamond imports and a compiled run. See the benchmark `README.md` and
`results.json` files for the measured machine-dependent baseline. Memory usage
is not measured by these benchmarks because there is no stable allocation
counter exposed for it; ownership and cleanup are covered by the existing unit,
integration and memory-model suites.

---

#### 7. Remaining Altair dependencies

Altair itself is not modified by this phase. Micro-Phase 19 enabled
manifest-consumption through typed lookups, and Micro-Phase 20 adds canonical
`tomlsupport` file loading (`load_file` / `load_file_with_depth`) that
separates I/O from parse failures and preserves the explicit path and source
position. Micro-Phase 21 audits the existing `tomlsupport`, filesystem, path,
process and module APIs and adds the smallest useful Altair configuration
foundation on top of them: a Nirqoba-only manifest loader with deterministic
manifest-relative path resolution, value-validation diagnostics and multiple
target/dependency traversal, using unqualified imported symbols.

The new `tests/integration/positive/altair_manifest_foundation/` fixture loads
a valid manifest with three targets and three dependencies (version-only,
path-only with lexical resolution and `../std` normalization), prints resolved
`entry_path` and dependency paths, and then reports value-validation diagnostics
for an invalid manifest (unknown root key, version without a dot, invalid target
kind, empty entry, dependency lacking both version and path) plus a missing-file
I/O classification. `examples/altair_toml_loader/` computes
`manifest_dir = dirname(manifest_path)` and resolves declared entry and
dependency paths lexically against that directory without touching the
filesystem. `path.join` remains qualified there because `string.join` is also
imported.

The Nirqoba-only fixtures `std_toml_altair_typed` and `std_toml_file_altair`
continue to exercise package metadata, version, toolchain, source
include/exclude directories, targets, dependencies/dev-dependencies and
profiles. `examples/altair_toml_loader/` remains a standalone Nirqoba-only
example of a loader; it is not an Altair project model. Remaining outside this
phase are Altair's own project model, dependency resolution, build graph,
compiler invocation and the mapping from those typed values into Altair's
diagnostics.

---


<a id="s19-24"></a>
### 19.24 `lib/std/net.nrqba`, `tls`, `url`, `http` Networking, TLS, URL & HTTP Guide

This section embeds the complete V2 networking guide: platform status (Windows x64 and Linux x86_64 validated; macOS unsupported), `net` types/addressing/DNS/TCP/UDP, socket lifecycle and error mapping, `tls` client with always-on verification and custom CA stores, `url` parsing/resolution/percent-encoding, blocking HTTP/1.1 client with redirects/limits/timeouts, incremental `HttpStream`, bounded-memory `download_to_file`/`upload_file`, security guarantees and limitations, Altair integration contract, testing/benchmarks and ownership rules.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This guide documents the networking foundation added in Nirqoba V2
Micro-Phase 7 (`1.018-beta`): IPv4/IPv6 addresses, DNS resolution, TCP, UDP,
TLS client transport, URL parsing, and an HTTP/1.1 client with streaming file
transfers. Micro-Phase 8 (`1.021-beta`) adds the validated Linux POSIX backend
and an OpenSSL TLS backend with verification always enabled.

The implementation is layered:

| Layer | Public module | Runtime implementation |
|---|---|---|
| Addresses, DNS, TCP, UDP | `lib/std/net.nrqba` | `runtime/include/nirqoba/runtime/net.h`, `runtime/src/socket_windows.cpp` (Windows), `runtime/src/net_linux.cpp` (Linux POSIX) |
| TLS client | `lib/std/tls.nrqba` | Schannel in `runtime/src/socket_windows.cpp`; OpenSSL in `runtime/src/tls_openssl.cpp` (Linux) |
| URL | `lib/std/url.nrqba` | Pure Nirqoba; reuses `net.parse_ipv4`/`parse_ipv6` |
| HTTP/1.1 client | `lib/std/http.nrqba` | Built on `url`, `net`, `tls`, `fs`, and `net`/`tls` C ABI calls |
| Local test servers | `tests/tools/networking/test_servers.py`, `benchmarks/networking/server.py` | Python standard library only; bind to `127.0.0.1` |

All network APIs in this release are **blocking**. Each operation accepts an
explicit millisecond timeout or uses a documented default. A negative timeout
waits without a deadline; zero is an immediate poll where the OS primitive
supports it. There is no async or cancellation token API in Phase 7.

There is no shell involvement in DNS, socket, TLS, URL, or HTTP operations.
Native OS networking, Schannel (Windows), and OpenSSL (Linux) are used
underneath; Nirqoba owns the public types, error model, parsing rules, limits,
ownership, and cleanup.

#### 1. Platform status

| Platform | DNS/TCP/UDP/listeners | TLS | Validation for current release |
|---|---|---|---|
| Windows x64 (MSVC) | Implemented with Winsock2 | Implemented with Schannel (TLS 1.2/1.3; SSLv2/3 and TLS 1.0/1.1 disabled) | Validated for `1.1-stable`: `992/992` unit tests, `1,520/1,520` integration and memory-model (`0` failed, `0` skipped), `452` parity checks, fixtures and benchmark |
| Linux x86_64 | Implemented in `runtime/src/net_linux.cpp` using POSIX sockets/poll/getaddrinfo | Implemented with OpenSSL in `runtime/src/tls_openssl.cpp` (TLS 1.2 minimum; compression disabled; OpenSSL 3.0.13 used for validation) | Validated for `1.1-stable` natively on Zorin OS 18.2 (Ubuntu 24.04 noble base), Linux `7.0.0-44-generic`, GCC 13.3.0, LLVM/MLIR 23.1.4: `1,010/1,010` unit, `1,504/1,520` integration and memory-model (`0` failed, `16` skipped: `15` win32 and `1` Vulkan, skips not counted as passes), focused networking/TLS/HTTP `9/9`, and Linux benchmark medians |
| macOS | No backend yet | Unsupported | **Not implemented or validated** |

Networking, TLS, URL and HTTP were validated for the current release
(`1.1-stable`) on both Windows x64 and natively on Linux x86_64 (Zorin OS
18.2, Linux `7.0.0-44-generic`, GCC 13.3.0, LLVM/MLIR 23.1.4): the full unit
suites, full integration and memory-model suites, repeated stress runs and
both benchmark runners completed. No QEMU TCG claim is made. macOS remains
unimplemented and unsupported.

Phase 17 hardening fixes cover Linux close wakeups, `POLLNVAL` and zero-length
handle checks, wildcard-family validation and `UdpSocket` validation in the net
layer, plus OpenSSL initialization, error draining, partial-write progress,
clean-close EOF handling, zero-length handle checks, allocation/registry
failure detail and URL resolve character validation in the TLS/URL layers.

**DNS deadlines:** finite-deadline TCP connect, UDP send-to and TLS connect
resolve hostnames through a fixed 4-worker, process-lifetime resolver pool;
the operation deadline covers DNS resolution plus connect/send/handshake, and
a timeout returns `NRQ_NET_ERR_TIMEOUT` with `ETIMEDOUT`. Queued timed-out
requests are removed, and abandoned in-flight lookups free their results when
the worker returns. `nrq_net_resolve`, `tcp_listen`, `udp_bind` and
`timeout_ms < 0` connect/send/TLS operations remain synchronous. The platform
resolver call cannot be cancelled, so a permanently hung lookup may occupy one
bounded worker after the caller times out. Windows source mirrors the bounded
pool; `KD-003` is resolved on Linux, with regression
`NetTest.LinuxDeadlinesCoverBlockedDnsResolution`.

#### 2. Network types and addressing (`import net;`)

##### 2.1 Public types

```nirqoba
public enum NetError {
    InvalidAddress, InvalidPort,
    ResolveFailed(int), ConnectFailed(int),
    Timeout, Closed, ConnectionReset,
    IoError(int), BindFailed(int), AcceptFailed(int),
    Unsupported, InvalidArgument
}
public struct Ipv4 { public uint8 a; public uint8 b; public uint8 c; public uint8 d; }
public struct Ipv6 { public uint16[8] groups; }
public enum IpAddress { V4(Ipv4), V6(Ipv6) }
public struct SocketAddress { public IpAddress address; public int port; }
public struct ResolvedAddress { public IpAddress address; public int family; }
public struct UdpDatagram {
    public string_owned address;
    public int port;
    public list.List<uint8> data;
}
```

`net.error_name(error) -> string_owned` returns stable names:
`invalid_address`, `invalid_port`, `resolve_failed`, `connect_failed`,
`timeout`, `closed`, `connection_reset`, `io_error`, `bind_failed`,
`accept_failed`, `unsupported`, `invalid_argument`.
`net.error_detail(error) -> int` returns the native platform error detail
carried by a variant, or `0`. Native details are platform-specific diagnostic
numbers, not portable error identifiers.

##### 2.2 Address parsing and formatting

- `net.parse_ipv4(text)` accepts four decimal octets `0..255` separated by
  `.`. Leading zeros in multi-digit octets (`01`), empty parts, whitespace,
  signs, and non-digit characters are rejected with `InvalidAddress`.
- `net.format_ipv4(ip)` emits dotted-decimal text without leading zeros.
- `net.parse_ipv6(text)` accepts full eight-group form, `::` compression, and
  a dotted IPv4 tail in the final 32 bits. Zone identifiers (`%eth0`) and
  whitespace are rejected. A second `::`, a lone leading/trailing single `:`,
  groups longer than four hex digits, or the wrong group count are rejected
  with `InvalidAddress`.
- `net.format_ipv6(ip)` emits lowercase hexadecimal with the longest run of
  two or more zero groups compressed to `::` (ties choose the leftmost run).
- `net.parse_ip(text)` returns `IpAddress.V4` or `IpAddress.V6`;
  `net.format_ip(address)` formats either kind.
- `net.parse_socket_address(host, port)` validates both parts: the host must
  be an IPv4/IPv6 literal (DNS names are not resolved here) and the port must
  be `1..65535`. It returns `InvalidAddress` / `InvalidPort` otherwise. The
  returned `SocketAddress` stores the port as `int`.

IPv4 and IPv6 are plain value structs, so they allocate nothing and can be
stored, passed, and copied freely. `SocketAddress` and `ResolvedAddress` are
also value types.

#### 3. DNS resolution

API:

```nirqoba
net.resolve(host) -> Result<list.List<ResolvedAddress>, NetError>
net.resolve_family(host, family) -> Result<list.List<ResolvedAddress>, NetError>
```

- `family` is `0` (both IPv4 and IPv6), `4`, or `6`; any other value or an
  empty host returns `InvalidAddress`.
- Resolution uses `GetAddrInfoW` on Windows and `getaddrinfo` on Linux.
  Returned addresses preserve the native resolver order, with duplicate
  formatted entries removed.
- A resolution failure returns `ResolveFailed(native_code)`; there is no
  silent fallback to a hard-coded address. An empty result is a failure.
- `TcpStream.connect` and `TlsStream.connect` resolve a hostname and try the
  returned addresses in order until one connects or the connect deadline is
  exhausted. If a timeout occurs, the attempt stops and returns `Timeout`.
- Resolution is **blocking** and has no individual DNS timeout or cancellation
  argument; the OS resolver controls its own timeout behavior. Connect timeout
  bounds connection attempts after resolution, not the resolver call itself.
- Literal IPv4 and IPv6 hosts are accepted by the resolver and by `connect`
  through the same path.

#### 4. TCP

##### 4.1 API

```nirqoba
net.TcpStream.connect(host, port, timeout_ms) -> Result<TcpStream, NetError>
stream.is_open() -> bool
stream.set_read_timeout(timeout_ms)
stream.set_write_timeout(timeout_ms)
stream.read(max_bytes) -> Result<list.List<uint8>, NetError>
stream.read_with_timeout(max_bytes, timeout_ms) -> Result<list.List<uint8>, NetError>
stream.write(borrow ptr list.List<uint8> data) -> Result<int, NetError>
stream.write_with_timeout(borrow ptr list.List<uint8> data, timeout_ms) -> Result<int, NetError>
stream.write_text(string text) -> Result<int, NetError>
stream.into_raw() -> ptr void
stream.close() -> Result<bool, NetError>

net.TcpListener.bind(host, port, backlog) -> Result<TcpListener, NetError>
listener.local_port() -> int
listener.is_open() -> bool
listener.accept(timeout_ms) -> Result<TcpStream, NetError>
listener.close() -> Result<bool, NetError>
```

`net.tcp_connect(host, port)` and `net.tcp_connect_timeout(host, port, timeout_ms)`
are convenience wrappers for `TcpStream.connect`.

##### 4.2 Behavior and ownership

- `TcpStream.connect` accepts ports `1..65535`. `timeout_ms < 0` waits without
  a deadline; `0` is an immediate poll. Connect uses non-blocking sockets and a
  deadline, and tries each resolved address in order.
- `write` and `write_text` complete all bytes before returning success; a
  partial native write is continued until the whole buffer is sent or the write
  timeout expires. `read(max_bytes)` returns up to `max_bytes` bytes; an empty
  list means the peer closed the connection cleanly. Callers must handle
  partial reads themselves.
- Remote closure is reported by a zero-length read when the peer sent a clean
  FIN. A reset or aborted connection maps to `ConnectionReset` or
  `IoError(detail)` depending on the native result. A read on a closed local
  stream returns `Closed`.
- Timeouts map to `Timeout`. `ConnectFailed(detail)` carries the native error
  for a failed connection (for example `WSAECONNREFUSED` or a failed
  non-blocking connect status).
- `close()` is idempotent and sets the handle to null. `Drop` closes an
  unclosed handle exactly once, including on error paths and early returns.
  `into_raw()` transfers ownership to the caller for integration with the HTTP
  transport; after it returns, the stream object no longer closes the handle.
- Optional per-stream read and write timeouts are stored on the object.
  `set_read_timeout` / `set_write_timeout` affect subsequent operations; the
  `*_with_timeout` helpers temporarily override and restore the stored value.
- `TcpListener.bind("", port, backlog)` binds a wildcard address; `port` may
  be `0` to request an ephemeral port, reported by `local_port()`. `accept`
  returns a new `TcpStream` that owns its accepted socket and inherits the
  accept timeout as its default read/write timeout.
- Large transfers do not require the whole payload to be in memory at the
  socket layer: callers choose buffer sizes and use repeated `read`/`write`
  calls. `TcpStream.write` still takes one byte list per call, so callers that
  need bounded upload memory should feed fixed-size chunks (the HTTP streaming
  layer does this from files).

#### 5. UDP

##### 5.1 API

```nirqoba
net.UdpSocket.open(family) -> Result<UdpSocket, NetError>       // family 4 or 6
net.UdpSocket.bind(host, port, family) -> Result<UdpSocket, NetError>
socket.local_port() -> int
socket.send_to(host, port, borrow ptr list.List<uint8> data, timeout_ms) -> Result<int, NetError>
socket.send_text_to(host, port, text, timeout_ms) -> Result<int, NetError>
socket.receive_from(max_bytes, timeout_ms) -> Result<UdpDatagram, NetError>
socket.close() -> Result<bool, NetError>
```

- `family` must be `4` or `6`. `bind` accepts port `0` for an ephemeral port
  and reports the chosen port through `local_port()`.
- Datagram boundaries are preserved. Payload validation rejects negative
  lengths and lengths above `65507` bytes (IPv4 UDP payload limit) with
  `InvalidArgument`; receive `max_bytes` is `1..65535`.
- `send_to` returns the number of bytes sent and `receive_from` returns the
  sender address as text, the source port, and the received bytes.
- **UDP does not guarantee delivery, ordering, duplicate suppression, or
  congestion control.** The module exposes datagram semantics only and does
  not claim reliable transport.
- On Windows a received datagram larger than `max_bytes` reports an I/O error
  (`WSAEMSGSIZE`); Linux may silently truncate a datagram that exceeds the
  buffer. Portable callers should size receive buffers for the expected
  payload.
- `close()` and `Drop` release the socket handle deterministically. On Linux,
  closing a socket from another thread wakes a blocked read/accept/receive
  with `Closed`.

#### 6. Socket lifecycle and error mapping

Every runtime handle is stored in an opaque registry token owned by a
`TcpStream`, `TcpListener`, `UdpSocket`, or `TlsStream`. Native functions
validate handles before use; closing twice is safe and succeeds; operations on a
closed handle return `Closed` in the Nirqoba wrappers. Handles are never
exposed as Windows-only `SOCKET` values in public types.

Runtime status codes shared by `net` and `tls` (in
`runtime/include/nirqoba/runtime/net.h`):

| Code | Name | Public mapping |
|---:|---|---|
| 0 | `NRQ_NET_OK` | success |
| 1 | `NRQ_NET_ERR_INVALID` | `InvalidArgument` (net) / `InvalidConfiguration` (TLS) |
| 2 | `NRQ_NET_ERR_DNS` | `ResolveFailed(detail)` |
| 3 | `NRQ_NET_ERR_CONNECT` | `ConnectFailed(detail)` |
| 4 | `NRQ_NET_ERR_TIMEOUT` | `Timeout` |
| 5 | `NRQ_NET_ERR_CLOSED` | `Closed` |
| 6 | `NRQ_NET_ERR_RESET` | `ConnectionReset` |
| 7 | `NRQ_NET_ERR_IO` | `IoError(detail)` |
| 8 | `NRQ_NET_ERR_UNSUPPORTED` | `Unsupported` |
| 9 | `NRQ_NET_ERR_TLS_HANDSHAKE` | `HandshakeFailed(detail)` |
| 10 | `NRQ_NET_ERR_TLS_VERIFY` | `CertificateRejected(detail)` |
| 11 | `NRQ_NET_ERR_TLS_IO` | `IoError(detail)` (TLS) / `TlsIoFailed(detail)` (HTTP) |
| 12 | `NRQ_NET_ERR_BIND` | `BindFailed(detail)` |
| 13 | `NRQ_NET_ERR_ACCEPT` | `AcceptFailed(detail)` |

The HTTP layer maps these into `http.HttpError` variants:
`ResolveFailed`, `ConnectFailed`, `Timeout`, `ConnectionClosed`,
`TlsHandshakeFailed`, `TlsCertificateRejected`, `TlsIoFailed`,
`TlsUnsupported`, and `IoError`, preserving native detail codes.

#### 7. TLS client (`import tls;`)

##### 7.1 Configuration and API

```nirqoba
public enum TlsError {
    InvalidConfiguration, ResolveFailed(int), ConnectFailed(int),
    Timeout, Closed, ConnectionReset, HandshakeFailed(int),
    CertificateRejected(int), IoError(int), Unsupported
}
public struct ClientConfig {
    public int connect_timeout_ms;
    public int read_timeout_ms;
    public int write_timeout_ms;
    public int trust_mode;       // 0 = system trust store, 1 = custom CA only
    public bool has_custom_ca;
    public string_owned ca_pem;
}

tls.is_supported() -> bool
tls.default_config() -> Result<ClientConfig, TlsError>
tls.custom_ca_config(string pem) -> Result<ClientConfig, TlsError>
tls.TlsStream.connect(host, port, borrow ptr ClientConfig config) -> Result<TlsStream, TlsError>
tls.TlsStream.connect_default(host, port) -> Result<TlsStream, TlsError>
tls.connect(host, port) -> Result<TlsStream, TlsError>
tls.connect_with_config(host, port, borrow ptr ClientConfig config) -> Result<TlsStream, TlsError>
```

Instances provide the same read/write/close surface as `TcpStream`:
`is_open`, `set_read_timeout`, `set_write_timeout`, `read`,
`read_with_timeout`, `write`, `write_with_timeout`, `write_text`, `into_raw`,
`close`, and deterministic `Drop` cleanup. Timeouts use the same millisecond
convention (`< 0` no deadline, `0` immediate poll). A negative
`connect_timeout_ms` is rejected as `InvalidConfiguration`. Note that
`ClientConfig.trust_mode == 1` is accepted only with `has_custom_ca == true`;
the convenience `custom_ca_config(pem)` sets both. The read/write timeouts are
stored at connect time; changing them through a config after connecting does
not alter an existing stream.

##### 7.2 Verification behavior

- **Certificate-chain verification and hostname verification are always
  enabled.** There is no insecure mode, no verification toggle, and no
  fallback to plaintext when TLS fails.
- `trust_mode == 0` uses the platform trust store: the Windows system
  certificate store through Schannel on Windows, and OpenSSL's default verify
  paths (the OS CA bundle) on Linux. `trust_mode == 1` uses an exclusive store
  built only from the supplied CA material, so only the supplied CA
  certificate(s) are trusted; hostname and chain verification still apply
  against that store.
- `custom_ca_config(pem)` accepts one or more PEM CA certificates or a single
  raw DER certificate. It copies the material into owned `ca_pem`, sets
  `trust_mode = 1` and `has_custom_ca = true`, and uses 30,000 ms default
  timeouts. Empty input returns `InvalidConfiguration`. The Linux loader
  accepts PEM certificate bundles and one raw DER certificate, and rejects
  material with trailing bytes after a DER certificate.
- Invalid configuration (empty host, port outside `1..65535`, negative connect
  timeout, trust mode other than 0/1, custom trust mode without CA material)
  returns `InvalidConfiguration`.
- Invalid/unparseable CA material fails closed during the connect attempt with
  `CertificateRejected` and a native detail (for example `ERROR_INVALID_DATA`
  on Windows or `X509_V_ERR_INVALID_CA` on Linux).
- Protocol policy disables SSLv2, SSLv3, TLS 1.0, and TLS 1.1 on Windows
  (`SP_PROT_SSL2/SSL3/TLS1_0/TLS1_1_CLIENT` disabled in `SCH_CREDENTIALS`) and
  sets `SSL_CTX_set_min_proto_version(TLS1_2_VERSION)` with
  `SSL_OP_NO_COMPRESSION` on Linux. Both backends negotiate TLS 1.2 or TLS 1.3.
  Both paths are covered by tests (TLS 1.2 test endpoint on port 19448 and
  default TLS 1.3 endpoint on port 19443).
- Certificate failures return `CertificateRejected(detail)` where detail is
  the native chain policy error (for example expired, untrusted root, or
  hostname mismatch). Handshake failures such as an old-protocol server or a
  plaintext HTTP peer return `HandshakeFailed(detail)`.
- On Windows the implementation builds the chain with `CertGetCertificateChain`
  and `CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, ...)`. On Linux
  OpenSSL performs chain, expiry, trust-anchor, and hostname/IP verification
  during `SSL_connect` (`SSL_VERIFY_PEER`, `SSL_set1_host` /
  `X509_VERIFY_PARAM_set1_ip_asc`); SNI is sent for DNS hostnames and omitted
  for IP literals. Neither backend enables online revocation checking, so
  revoked-certificate checking is not performed in this release. Private key
  material is never used or logged by the client, and diagnostics contain
  native status/detail codes only.
- On Linux, an abrupt peer close without TLS `close_notify` is reported as
  `ConnectionReset` during reads, matching the Windows reset mapping. Closing
  a TLS stream from another thread wakes a blocked read or write with `Closed`.
  The Linux backend uses nonblocking sockets with monotonic deadlines and sends
  through a custom BIO with `MSG_NOSIGNAL` so a closed peer cannot terminate the
  process with `SIGPIPE`.
- Custom `ClientConfig` values contain an owned `ca_pem` field. Pass configs by
  `borrow ptr` (as the API requires) rather than copying them by value; copying
  an owned struct creates two owners of the same text buffer. The included
  fixtures build configs through `custom_ca_config`/`default_config` and pass
  them by borrow.

##### 7.3 Platform trust-store notes

- Windows: the system trust store is the machine/user Windows certificate
  store used by Schannel (`CertGetCertificateChain` with the default engine).
- Linux: system trust is OpenSSL's default verify paths
  (`SSL_CTX_set_default_verify_paths()`), which read the distribution CA
  bundle. The Ubuntu 24.04 validation environment had the standard
  `ca-certificates` bundle installed. A system-trust connection to a
  test-CA-signed-only server is rejected as untrusted.
- Custom CA: only the supplied certificates are trusted because the chain
  engine uses an exclusive root store (`hExclusiveRoot` on Windows) or an
  otherwise-empty OpenSSL verify store. This is useful for local fixtures and
  private registries.
- macOS: no backend exists; TLS calls are unsupported on macOS.

#### 8. URL parsing and manipulation (`import url;`)

##### 8.1 API

```nirqoba
public enum UrlError {
    Empty, InvalidScheme, MissingHost, InvalidHost, InvalidPort,
    InvalidCharacter, InvalidEncoding, UnsupportedAuthority, Malformed
}
public struct Url {
    public string_owned scheme;
    public string_owned host;
    public int port;              // 0 means default for scheme
    public string_owned path;
    public string_owned query;
    public string_owned fragment;
    public bool has_query;
    public bool has_fragment;
    public bool is_ipv6_host;
}

url.parse(string input) -> Result<Url, UrlError>
url.format(borrow ptr Url value) -> string_owned
url.clone(borrow ptr Url value) -> Url
url.resolve(borrow ptr Url base, string reference) -> Result<Url, UrlError>
url.from_parts(scheme, host, port, path, query) -> Result<Url, UrlError>
url.error_name(error) -> string_owned
url.percent_encode(string input) -> string_owned
url.percent_encode_path(string input) -> string_owned
url.percent_encode_query(string input) -> string_owned
url.percent_decode(string input) -> Result<string_owned, UrlError>
url.is_valid_host(string host) -> bool
url.default_scheme_port(scheme) -> string_owned
url.default_port(scheme) -> int
url.effective_port(borrow ptr Url value) -> int
```

##### 8.2 Rules

- Only hierarchical URLs with an authority are accepted:
  `scheme://host[:port][/path][?query][#fragment]`. The scheme is lowercased
  and must start with an ASCII letter; `http` and `https` default to ports 80
  and 443.
- User information (`user@host`) is rejected with `UnsupportedAuthority`
  instead of being silently discarded. Backslashes, control characters,
  spaces (0x20 and below), DEL, and non-ASCII bytes in the raw URL are rejected
  with `InvalidCharacter`. Percent escapes are preserved in component text by
  `parse`; `percent_decode` validates and decodes `%HH` sequences and rejects
  malformed escapes with `InvalidEncoding`.
- Hosts are validated as a hostname, dotted IPv4 literal, or bracketed IPv6
  literal. Bracketed IPv6 is validated by `net.parse_ipv6` and stored in
  canonical compressed form without brackets; `format` re-adds brackets.
  Invalid hosts and ports return `InvalidHost` / `InvalidPort`. A bracketed
  address with junk after `]` or without `:port` is rejected.
- Parsing preserves the path text as given except that an empty path becomes
  `/`; dot-segment removal is applied by `url.resolve`. Fragments are retained
  in `Url` but are never sent in HTTP request targets.
- `url.resolve(base, reference)` implements RFC 3986-style relative
  resolution: absolute URLs, scheme-relative references, absolute paths,
  relative paths merged with the base directory, query-only references, and
  fragment-only references. Relative resolution removes dot segments (`.` and
  `..`). Unsupported/non-hierarchical schemes return `InvalidScheme`.
- `percent_encode` leaves RFC 3986 unreserved characters
  (`A-Z a-z 0-9 - . _ ~`) unchanged and encodes every other byte as `%HH`.
  `percent_encode_path`/`percent_encode_query` provide the corresponding
  path/query variants with their additional allowed characters.
- `from_parts` builds and validates a URL; an IPv6 host is bracketed in the
  composed text before parsing.
- `Url` owns its text fields. Local `Url` variables in std code are released
  with `drop.in_place<url.Url>(&value)` after use; callers that bind one to a
  `var` should do the same or pass it into an owned return path.

#### 9. HTTP/1.1 client (`import http;`)

##### 9.1 Scope and transport

`lib/std/http.nrqba` implements a blocking HTTP/1.1 client over cleartext HTTP
and HTTPS. It supports GET, HEAD, POST, PUT, PATCH, and DELETE; headers; text
and byte-list request bodies; streaming file uploads/downloads; chunked
responses; content-length and close-delimited responses; redirects; timeouts;
and explicit header/body size limits. Every request sends `Connection: close`
and uses one connection per request; connection reuse, HTTP/2, HTTP/3,
proxying, WebSocket upgrades, and request transfer encodings are deliberately
unsupported.

##### 9.2 Request API

```nirqoba
public enum HttpError {
    InvalidMethod, InvalidUrl(int), UnsupportedScheme, InvalidArgument,
    InvalidHeader, ResolveFailed(int), ConnectFailed(int), Timeout,
    TlsHandshakeFailed(int), TlsCertificateRejected(int), TlsIoFailed(int),
    TlsUnsupported, ConnectionClosed, ProtocolError(int),
    HeaderTooLarge(int), BodyTooLarge(int), Unsupported, RedirectLoop,
    RedirectScheme, IoError(int)
}

http.Request.create(method, url_text) -> Result<Request, HttpError>
http.request_create(method, url_text) -> Result<Request, HttpError>  // alias
http.is_supported_method(method) -> bool
request.set_header(name, value) / add_header(name, value) -> Result<bool, HttpError>
request.has_header(name) / header_value(name) / header_count()
request.header_name_at(index) / header_value_at(index)
request.set_body_text(text) -> Result<bool, HttpError>
request.set_body_bytes(borrow ptr list.List<uint8> data) -> Result<bool, HttpError>
request.set_body_file(path) -> Result<bool, HttpError>
request.body_size() -> int
request.copy_body() -> list.List<uint8>
request.body_file_length() -> Result<int64, HttpError>
request.open_body_file() -> Result<fs.File, HttpError>
request.clone_target() -> url.Url
request.add_query(name, value) -> Result<bool, HttpError>
request.set_follow_redirects(bool follow)
request.set_max_redirects(int max_redirects) -> Result<bool, HttpError>
request.set_limits(int max_header_bytes, int64 max_body_bytes)
request.set_timeouts(int connect_ms, int read_ms, int write_ms) -> Result<bool, HttpError>
```

- Methods are uppercased; `GET`, `HEAD`, `POST`, `PUT`, `PATCH`, and `DELETE`
  are accepted. `TRACE`, `CONNECT`, and other verbs return `InvalidMethod`.
- `Request.create` validates the URL through `url.parse`. Unsafe schemes
  return `UnsupportedScheme`; malformed URLs, invalid ports, CRLF/space/control
  injection, and other URL errors return `InvalidUrl`. (The current
  implementation reports `InvalidUrl(0)` rather than the specific
  `url.UrlError` variant.)
- Headers are stored as ordered case-insensitive name/value pairs.
  `set_header` replaces the first matching entry (extra duplicates added with
  `add_header` remain); `add_header` appends. Names must be RFC token ASCII,
  `1..256` bytes; values must be at most `16384` bytes with no CR, LF, NUL, or
  control bytes other than tab. Invalid input returns `InvalidHeader`.
  Request construction rejects `Transfer-Encoding` headers, duplicate `Host`,
  and conflicting `Content-Length` values; automatic headers supply `Host`,
  `Connection: close`, `Accept: */*`, `User-Agent: Nirqoba-HTTP/1.0`, and
  `Content-Length` when a body is present.
- `set_body_text`/`set_body_bytes` copy into an owned byte list and set
  `has_body`. `set_body_file` validates that the path exists and records
  `body_file`/`has_body_file`; the file is opened and streamed in 16 KiB
  chunks only when the request is sent. Setting one body kind clears the other.
- `add_query(name, value)` percent-encodes both name and value, appends to the
  URL query with `&` when needed, and replaces the existing query field
  through CDMM field cleanup. An empty name returns `InvalidArgument`.
- Defaults: follow redirects on, `max_redirects = 5` (valid range `0..50`;
  outside returns `InvalidArgument`), response header limit `65536` bytes,
  response body limit `67108864` bytes (64 MiB), and all timeouts `30000` ms.
  `set_limits` sets header/body limits; zero body limit means unlimited, and a
  negative body limit or non-positive header limit makes the request fail
  with `InvalidArgument` when its stream opens.
  `set_timeouts` rejects negative values with `InvalidArgument`.

##### 9.3 Response API

```nirqoba
http.Client.create() -> Client
http.Client.create_with_custom_ca(pem) -> Result<Client, HttpError>
client.send(borrow ptr Request request) -> Result<Response, HttpError>

public class Response {
    public int status;
    public string_owned status_text;
    public Headers headers;
    public list.List<uint8> body;
    public string_owned final_url;
    public int redirect_count;
    public int64 content_length;   // -1 when absent (chunked/close-delimited)
    public bool was_chunked;
    response.is_success() -> bool  // 200..299
    response.is_redirect() -> bool // 301,302,303,307,308
    response.header(name) -> string_owned
    response.has_header(name) -> bool
    response.text() -> string_owned
    response.length() -> int
}

http.send(borrow ptr Request request) -> Result<Response, HttpError>
http.get(url_text) -> Result<Response, HttpError>
http.post_text(url_text, content_type, text) -> Result<Response, HttpError>
http.open(borrow ptr Request request) -> Result<HttpStream, HttpError>
http.open_with_client(borrow ptr Request request, borrow ptr Client client) -> Result<HttpStream, HttpError>
```

- `Client.create()` uses the platform trust store. `create_with_custom_ca(pem)`
  creates a TLS client trusting only the supplied CA material (empty input
  returns `InvalidArgument`); it still enforces chain and hostname verification
  through `tls`.
- HTTP 4xx and 5xx statuses are returned as `Ok(Response)` with the received
  status, headers, and body. They are not transport errors. Transport, DNS,
  TLS, protocol, timeout, and limit failures are returned as `Err(HttpError)`.
- `Response.text()` decodes the body bytes into a UTF-8 text value skipping
  NUL bytes (Nirqoba text values are NUL-terminated); use the `body` byte list
  for exact binary data. `response.length()` reports byte length.
- Response head parsing validates the status line (`HTTP/1.0` or `HTTP/1.1`,
  three-digit final status `200..599`; interim 1xx responses are rejected with
  `ProtocolError`), header names/values, CRLF line endings, and framing.
  Malformed status lines, LF-only responses, malformed headers, invalid or
  conflicting `Content-Length`, duplicate `Transfer-Encoding`, unsupported
  transfer codings, `Content-Length` plus `Transfer-Encoding`, bad chunk sizes,
  bad chunk line endings, truncated bodies, and malformed trailers fail closed
  with `ProtocolError` or `Unsupported`.
- Header bytes are bounded by `max_response_header_bytes`, individual header
  lines by 16 KiB, header count by 256, and chunk trailers by 128 entries.
  Oversized response heads return `HeaderTooLarge`; bodies exceeding
  `max_body_bytes` return `BodyTooLarge`. These limits apply before unbounded
  buffering.
- Chunked responses accept chunk extensions and consume trailers without
  merging them into response headers. `was_chunked` records the transfer
  encoding. Close-delimited bodies end at EOF; content-length bodies require
  exactly the declared byte count and report truncation as `ProtocolError`.
- Redirect policy: 301/302 switch non-GET/HEAD methods to GET, 303 switches to
  GET and drops the body, and 307/308 preserve method and body. Relative and
  absolute HTTP(S) locations resolve with `url.resolve`. A loop or exceeding
  `max_redirects` returns `RedirectLoop`; redirects to a non-HTTP(S) scheme
  (including `file://`) return `RedirectScheme`; a malformed location returns
  `ProtocolError`. Locations remain subject to URL validation and
  credentials/userinfo rejection.
- `Client` contains owned `ca_pem` text and implements `Drop` so repeated
  client creation/destruction releases its text. Construct clients through the
  static helpers and pass them by borrow.

##### 9.4 HTTP error names

`http.error_name(error)` returns stable names:
`invalid_method`, `invalid_url`, `unsupported_scheme`, `invalid_argument`,
`invalid_header`, `resolve_failed`, `connect_failed`, `timeout`,
`tls_handshake_failed`, `tls_certificate_rejected`, `tls_io_failed`,
`tls_unsupported`, `connection_closed`, `protocol_error`, `header_too_large`,
`body_too_large`, `unsupported`, `redirect_loop`, `redirect_scheme`,
`io_error`. `http.error_detail(error)` returns the carried native/protocol
number or `0`.

#### 10. Streaming architecture

Streaming is provided both as incremental HTTP streams and as file
transfers:

```nirqoba
http.open(request) -> Result<HttpStream, HttpError>
http.open_with_client(request, client) -> Result<HttpStream, HttpError>
stream.read_chunk(max_bytes) -> Result<list.List<uint8>, HttpError>
stream.read_all() -> Result<list.List<uint8>, HttpError>
stream.status_code() / reason_phrase() / headers_copy()
stream.header_count() / header_name_at(i) / header_value_at(i) / header(name)
stream.content_length_value() / is_chunked() / bytes_received()
stream.is_complete() / final_url_text() / redirects_followed()
stream.finish()

http.download_to_file(borrow ptr Request request, borrow ptr Client client, path)
    -> Result<DownloadResult, HttpError>
http.upload_file(method, url_text, file_path, content_type)
    -> Result<Response, HttpError>

public class DownloadResult {
    public int status;
    public Headers headers;
    public string_owned final_url;
    public int redirect_count;
    public int64 bytes_written;
}
```

- `HttpStream` reads the response head eagerly, follows redirects, and then
  returns before the body is loaded. `read_chunk(max_bytes)` returns up to
  `max_bytes` bytes from content-length, chunked, or close-delimited bodies;
  an empty list means the body is complete. `is_complete()` becomes true only
  at the declared content-length count, the chunked terminator, or EOF for
  close-delimited bodies. `finish()` closes the transport and marks the stream
  complete; `Drop` on `NetChannel` also closes an unclosed handle.
- `download_to_file` streams the body through a reusable 16 KiB read buffer
  and writes each chunk to the destination file. Memory use stays bounded
  regardless of body size. On any transport, protocol, timeout, limit, or
  write failure it closes the file/stream, removes the partial destination
  file, and returns the error. Incomplete bodies are never reported as
  success. The `DownloadResult` carries status, copied headers, final URL,
  redirect count, and bytes written; HTTP 404/500 are still downloaded as
  valid responses.
- `upload_file` configures `set_body_file` and sends the request. The request
  body is read from the file in 16 KiB chunks by the request body sender; the
  file is never loaded whole into memory. `set_body_file` rejects missing
  files before a request is sent; send failures close the file and transport.
  The request body length is checked against the declared `Content-Length`.
- Buffered `Client.send` / `http.send` / `http.get` read the entire response
  into a byte list, bounded by `max_body_bytes` (default 64 MiB). Use
  `HttpStream` or `download_to_file` when the response can exceed that limit
  or when bounded memory is required.
- Buffers: `HttpStream` uses a growable 16 KiB read buffer; `download_to_file`
  uses a 16 KiB chunk buffer; `upload_file` uses 16 KiB file chunks. These are
  bounded by configuration, though the HTTP `Client.send` response body and
  the `list.List<uint8>` arguments of `net` writes are naturally proportional
  to the caller-supplied data.
- Timeouts are stored per request and applied to connects, reads, and writes.
  A slow header or slow body raises `Timeout`; `download_to_file` removes the
  partial file in that case. There is no cancellation token; callers can bound
  blocking calls with timeouts and can close streams explicitly.

#### 11. Security guarantees, threat model, and limitations

**Guarantees implemented and tested on Windows and Linux:**

- TLS certificate-chain and hostname verification are on by default and
  cannot be disabled through public APIs. Wrong host, expired, untrusted, old
  protocol, and plaintext-peer cases fail closed with specific errors.
- Custom CA mode uses an exclusive trust root; supplying invalid CA material
  returns `CertificateRejected` rather than falling back to system trust or
  plaintext. Linux tests cover PEM and DER custom CAs, DNS and IP-literal
  hosts, malformed CA rejection, and system-trust rejection of a private-CA
  certificate.
- Linux close from another thread wakes a blocked infinite-timeout TCP, TLS,
  listener or UDP operation with `Closed`; zero-length operations still check
  handle state, wildcard addresses must match the socket family, and repeated
  connect/echo/reject cycles leave the process descriptor count unchanged. The
  OpenSSL backend drains its error queue, continues partial writes, and treats
  a clean peer close as EOF while still mapping abrupt close without
  `close_notify` to `ConnectionReset`.
- Request headers reject CR/LF/NUL/control injection; URL parsing rejects
  control characters, spaces, backslashes, userinfo, and malformed percent
  escapes. HTTP request targets are checked for printable ASCII and an
  absolute path prefix.
- Strict response framing rejects invalid status lines, LF-only lines,
  malformed headers, invalid/conflicting content lengths, conflicting
  content-length/transfer-encoding, duplicate transfer-encoding, unsupported
  transfer codings, bad chunk sizes/line endings, truncated bodies, and
  malformed trailers. Header/body limits bound hostile metadata and buffered
  bodies.
- Redirect policy limits loops (default 5, max 50) and rejects non-HTTP(S)
  redirect schemes.
- Socket, TLS, file, request, and response cleanup is deterministic; the new
  memory-model fixture verifies repeated net/TLS/HTTP/streaming rounds return
  `file.text_live_count()` to zero.

**Threat model and remaining limitations (not claims of comprehensive
security):**

- No HTTP/2, HTTP/3, WebSocket, proxy, authentication, cookie, or content
  decompression support; only HTTP/1.1 is implemented.
- No connection reuse, pipelining, or connection pooling; every request opens
  a new TCP/TLS connection and sends `Connection: close`.
- Interim 1xx responses (including `100 Continue`) are rejected with
  `ProtocolError`; informational responses are not skipped or handled.
- No online certificate revocation (CRL/OCSP) checking; Windows chain
  validation uses chain policy without revocation flags and Linux does not
  configure CRL/OCSP fetching. No certificate pinning API.
- No general async DNS or cancellation API; `net.resolve` is synchronous.
  Finite-deadline connect/send/TLS operations bound hostname resolution plus
  the socket/TLS work with a fixed worker pool (the platform resolver call
  cannot be interrupted). Read/write/connect timeouts are deadline-based per
  operation and return `Timeout`. A permanently hung lookup may occupy one
  bounded pool worker after the caller times out.
- Linux networking and TLS are validated for the current release
  (`1.1-stable`) on Zorin OS 18.2 (Ubuntu 24.04 noble base) with GCC 13.3.0
  and OpenSSL 3.0.13 on a native host; focused networking/TLS/HTTP selection
  passed `9/9`. No QEMU TCG claim is made, and other distributions/OpenSSL
  versions are not yet covered by tests. Network fixtures and the benchmark
  use fixed loopback ports (`19180`, `19200`, `19201`, `19443` to `19448`), so
  networking suites and benchmarks must not run concurrently on the same
  host. macOS has no backend and is unsupported. The uncompiled POSIX remnants
  for macOS must not be treated as supported.
- UDP provides best-effort datagrams only; no reliability, ordering, retry,
  or flow control is promised. Datagram truncation behavior differs by
  platform (Windows returns an I/O error for oversized datagrams).
- HTTP request transfer encoding (client-side chunked uploads) is unsupported;
  uploads always use a known `Content-Length` from memory or a file.
- Text accessors skip NUL bytes; binary HTTP bodies must be consumed through
  the byte list/stream APIs.
- TLS configuration structs contain owned CA text. Do not copy
  `ClientConfig` by value; pass it by borrow.
- Certificates and keys under `tests/integration/fixtures/networking/certs`
  are test fixtures only and must never be used for real services.
- The header/body limits and parser are defensive but not a formal proof of
  security. Fuzzing, long-running stress testing, and macOS validation remain
  future work.

#### 12. Altair integration contract

This phase does not implement Altair, registries, dependency resolution, or
package management. The pieces available for a future remote retrieval layer
are:

- `http.Client` with default or custom CA trust for HTTPS package metadata and
  artifact downloads.
- `http.download_to_file` for bounded-memory download of archives/artifacts
  into a staging path, with partial files removed on failure and explicit
  timeout/limit policy.
- `http.get`/`http.send` and `http.error_name`/`error_detail` for structured
  status and failure reporting (4xx/5xx as `Ok(Response)`, transport/TLS/protocol
  failures as `Err(HttpError)`).
- Existing `fs`, `path`, `hash`, `archive`, and `compression` modules can
  verify and unpack downloaded content. A future Altair layer should integrate
  its own error taxonomy, signature/checksum verification, resume/retry policy,
  and concurrency/cancellation on top of these blocking foundations; those
  policies are not part of Phase 7.

#### 13. Testing and benchmarks

- Unit tests: `tests/unit/net_test.cpp` covers address/DNS validation, TCP
  echo/EOF/timeout, large transfer and accept timeout, refused connections and
  lifecycle, UDP (including receive-argument validation), legacy ABI, TLS
  availability/args, and handshake timeout/refused-connect handling. Linux
  adds an in-process OpenSSL test server and 5 TLS tests: PEM and DER custom CA
  round trips with DNS and IP hosts plus timeout/close semantics, verification
  failures (wrong host, expired, untrusted, system trust rejecting the test
  CA), close waking a blocked infinite read, descriptor cleanup, and malformed
  CA rejection. Linux also adds
  `NetTest.LinuxDeadlinesCoverBlockedDnsResolution`, which blocks a debug
  resolver hook and asserts the bounded timeout and pending-count drain for
  finite-deadline DNS. On Linux the `NetTest` suite and the Linux-only TLS
  runtime tests in `tests/unit/tls_runtime_test.cpp` cover these cases; on
  Windows the socket and TLS tests pass. Existing Windows-only socket and
  filesystem/process tests are registered conditionally in
  `tests/CMakeLists.txt`.
- Integration fixtures: `std_url_api`, `std_net_api`, `std_tls_api`,
  `std_http_api`, `std_http_security`, `std_http_streaming`, `std_http_https`.
  They use only controlled local servers and fixture certificates. All seven
  pass on Windows x64 and on native Linux x86_64 for the current release
  (`1.1-stable`; Zorin OS 18.2, OpenSSL 3.0.13). The full integration and
  memory-model suite ran `1,520/1,520` on Windows x64 (`0` failed, `0`
  skipped) and `1,504/1,520` on Linux (`0` failed, `16` skipped: `15`
  `win32`-target fixtures and `1` Vulkan ICD fixture; skips not counted as
  passes); the focused networking/TLS/HTTP selection passed `9/9`. The
  fixtures bind fixed loopback ports, so run them sequentially rather than in
  parallel.
- Memory-model fixture: `tests/memory_model/std_networking_cleanup` verifies
  repeated TCP/TLS/HTTP requests, streaming download/upload, and chunked
  reads leave zero live owned text allocations. It passes on Windows and
  Linux.
- Test tooling: `tests/run_tests.py --compiler PATH --filter REGEX
  --timeout SECONDS` runs only integration/memory-model cases whose relative
  path matches the regex and enforces a per-case wall-clock limit (default
  120 seconds; `0` disables); timed-out cases kill their process tree and
  fail. `tests/stress/run_linux_stress.py --binary PATH --filter SUBSTRING
  --repeat N --timeout SECONDS --fail-fast` repeats the unit test binary to
  expose flaky Linux behaviour.
- Benchmark: `benchmarks/networking/` contains `main.nrqba`, `server.py`,
  `run_benchmark.py`, `README.md`, and `results.json` for loopback TCP/UDP,
  TLS handshake, HTTP/HTTPS requests, streaming download/upload, and
  working-set observations. `run_benchmark.py` auto-detects the Linux compiler
  under `build/linux-dev/bin/nirqoba` when not on Windows and accepts
  `--compiler` and `--out`; it uses the same fixed ports as the integration
  servers and must not run alongside them. Recorded baseline results in
  `results.json` remain the Windows observations. Three native Linux runs were
  measured on the 4-CPU host (medians with observed ranges):
  `tcp_small_avg_us` `91.602` (`63.592` to
  `100.972`), `tcp_large_mib_s` `254.388` (`222.519` to `274.725`),
  `tcp_streamed_mib_s` `304.298` (`270.106` to `359.163`), `udp_mib_s`
  `12.306` (`8.875` to `13.671`), `tls_handshake_avg_us` `4425.25` (`3994.0`
  to `8403.75`), `http_avg_us` `912.49` (`712.18` to `1420.54`),
  `http_requests_per_s` `1095.902` (`703.958` to `1404.139`), `https_avg_us`
  `5424.55` (`4673.6` to `7398.75`), `https_requests_per_s` `184.347`
  (`135.158` to `213.968`), `download_mib_s` `187.935` (`119.129` to
  `208.921`), `upload_mib_s` `196.628` (`191.911` to `246.853`),
  `download_ws_delta_bytes` `65536` (`65536` each run), `upload_ws_delta_bytes`
  `0` (`0` to `16384`), and stream working-set peak/after deltas `0`. Loopback
  measurements with Python servers vary widely between runs; these are
  local single-machine observations, not universal performance claims. See the
  benchmark README for methodology, environment, and limitations.

#### 14. Document and ownership rules for new code

- Public network text crosses the boundary as UTF-8; there are no
  Windows-only type names in public APIs.
- New resource types implement `Drop` and expose idempotent `close()`.
- Owned strings and lists return from functions as `string_owned` /
  `list.List<T>` and are released by CDMM lexical cleanup. Owned struct fields
  replaced by assignment are freed with `drop.in_place<T>` before storing a new
  value; local owned `Url` values in std code are explicitly dropped after
  use. Owned HTTP clients implement `Drop` to release `ca_pem`.
- All new Nirqoba source files use the `.nrqba` extension. Tests and
  benchmarks use local endpoints only; never disable TLS verification to make a
  test pass.

---


<a id="s19-25"></a>
### 19.25 `lib/std/font`, `lib/std/image`, `lib/std/text_codec` (V2)

- **`lib/std/font/font.nrqba`** (`import font;`, links the `nirqoba_font` native library via `lib/std/font/Nirqoba.toml`): `Font` (`load_file(path) -> Result<Font, string_owned>`, `load_bytes(&bytes) -> Result<Font, string_owned>`, `line_metrics(pixel_height)`, `measure_text(text, pixel_height)`, `rasterize_glyph(codepoint, pixel_height)`, `bake_ascii_atlas(pixel_height) -> Result<FontAtlas, string_owned>`, `render_text_rgba(...)`, `destroy()`), value structs `FontMetrics`, `TextMetrics`, `GlyphBitmap`, `BakedGlyph`, `FontAtlas`, `TextBitmap`, plus helpers `atlas_glyph(atlas, codepoint)` and `text_bitmap_to_argb(&bmp)`.
- **`lib/std/image/image.nrqba`** (`import image;`, links the `nirqoba_image` native library via `lib/std/image/Nirqoba.toml`): `Image` (`load_file(path) -> Result<Image, string_owned>`, `load_bytes(&bytes) -> Result<Image, string_owned>`, `from_rgba(...) -> Result<Image, string_owned>`, `width()`, `height()`, `channels()`, `rgba_bytes()`, `byte_at(index)`, `get_pixel_rgba(x, y)`, `get_pixel_argb(x, y)`, `to_argb_pixels()`). **API change (`1.089-psi`):** `Image.from_rgba` returns `Result<Image, string_owned>` (error on invalid dimensions or a short RGBA buffer) instead of `Image`; callers must handle the result. Image decode and raw construction validate dimensions, arithmetic overflow and buffer lengths.
- **`lib/std/text_codec.nrqba`** (`import text_codec;`): internal shared helpers for UTF-8 validation/sequence checks, U+FFFD sanitization, UTF-8 code-point append, byte-table append and hexadecimal escapes, used by `json` and `tomlsupport`.
- Validation: `std_font_rasterize` and `std_image_decode` cover the validation paths; validated on Windows x64 and native Linux x86_64 for the current release (`1.1-stable`), macOS unsupported.

---

<a id="part-20"></a>
## Part 20: Compiler CLI, Optimization Pipelines, and `--debug` LLVM Translation

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 19](#part-19) | [Next: Part 21: Diagnostic Code Catalog](#part-21)

<a id="s20-1"></a>
### 20.1 Subcommands & Common Workflows

```powershell
# Version & target info (outputs: Nirqoba version 1.1-stable ...)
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
- **PGO runtime discovery:** `--pgo-generate` and `--pgo-use` link a matching `clang_rt.profile-<arch>.lib`. If `NIRQOBA_PROFILE_RUNTIME` is set, the optional path to a matching runtime must exist and is used without fallback; otherwise the driver searches the archive bundled next to the compiler, then the packaged LLVM toolchain's matching runtime. See PGO Runtime Discovery below.
- **Target profiles:** `--target-profile=portable` (default), `--native`, `--target-profile=explicit --target <triple> --target-cpu <cpu> --target-features <feats>`.
- **Inspection:** `--emit=ast|layout|tir|mlir|llvm|llvm-raw|obj`, `--inspect-cdmm`, `--remarks=all|missed|<pass>`, `--fast-math`, `--verbose`.
- **Warnings (V2):** `--warnings=<spec>` (baseline keywords `all`, `none`, `low`, `medium`, `high` and codes `NRQ4001`, `+NRQ4001`, `-NRQ4001`; also accepted as two arguments), `--warning-level=<low|medium|high>`, `--no-warnings`, `--warning-confirm=<auto|always|never>`. Accepted by `build`, `run`, `check` and `test`; unknown codes are usage errors. High-severity warnings prompt once per compilation; aborting exits with code `5` (user-requested cancellation). See `nirqoba help warnings` and 20.4/21.4.

---

<a id="s20-4"></a>
### 20.4 Complete CLI Reference (V2, including Warning Flags)

This section embeds the complete compiler CLI reference: commands, options, argument forwarding, multi-file projects and module search, artifact ownership, `--emit=layout`, standard-library and built-in overview, warning options and exit codes. The CLI source is `compiler/lib/CLI/Driver.cpp`; `nirqoba help <command>` is authoritative.

**Current Release:** `1.1-stable`

#### Commands

```text
nirqoba build [file.nrqba...] [options]
nirqoba run   [file.nrqba...] [options] [args...] [-- <args>...]
nirqoba check [file.nrqba...] [options]
nirqoba test  [options] [-- <args>...]
nirqoba new   <dir>
nirqoba version | --version
nirqoba help [command] | -h | --help
```

##### Key Options (`build` / `run`)

| Flag | Description |
|---|---|
| `-o <path>` | Output executable or object file path (`build`). |
| `--out-dir <dir>` | Directory for output or temporary build artifacts. |
| `--module-path <dir>` | Extra search directory for imported `.nrqba` modules (repeatable). |
| `--emit=<kind>` | Emit an intermediate stage and stop: `ast`, `layout`, `tir`, `mlir`, `llvm`, `llvm-raw`, `obj`. |
| `-O0`..`-O3`, `-Os`, `-Oz` | Optimization level (default: `-O2`; long form `--opt-level=<level>`). |
| `--ipo=<mode>` | Whole-program IPO policy: `standard` (default), `aggressive`, `minimal`. |
| `--pgo-generate` | Instrument binary to emit `default.profraw`. |
| `--pgo-use=<file>` | Optimize with a merged `.profdata` instrumentation profile. |
| `NIRQOBA_PROFILE_RUNTIME` (environment) | Optional path to a matching `clang_rt.profile-<arch>.lib`; if set, it must exist and is used without fallback. |
| `--pgo-sample=<file>` | Optimize with an LLVM sample profile. |
| `--pgo-cold=<mode>` | Cold-function optimization: `default`, `optsize`, `minsize`, `optnone`. |
| `--target-profile=<p>` | Target profile: `portable` (default), `native`, `explicit`. |
| `--native` | Shorthand for `--target-profile=native`. |
| `--target <triple>` | Explicit LLVM target triple (requires `explicit` profile). |
| `--target-triple <triple>` | Alias for `--target` (both `--target-triple T` and `--target-triple=T` are accepted). |
| `--target-cpu <cpu>` | Explicit CPU model or `native`. |
| `--target-features <f>` | Explicit LLVM target feature string (e.g. `+avx2`). |
| `--fast-math` | Allow FP reassociation and FMA contraction. |
| `--remarks[=mode]` | Print LLVM optimization remarks (`all`, `missed`, or a pass name like `loop-vectorize`). |
| `--inspect-cdmm` | Print every automated CDMM memory strategy decision to stderr. |
| `--debug` | Emit verified LLVM debug metadata (`!dbg`, `DICompileUnit`, `DISubprogram`), preserve relocatable TIR/MLIR locations, and enable Rust-style diagnostics with `= help:` hints. Zero overhead when omitted. |
| `--debug-enabled` | Development configuration: link `nirqoba_runtime_debug.lib` and enable GC instrumentation/tags and Rust-style diagnostics. |
| `--keep-artifacts` | Keep generated `.obj` and `.exe` after `nirqoba run`. |
| `--link-lib <name>` | Link an additional native library (e.g., `user32`, `gdi32`, `vulkan-1`); repeatable. |
| `--link-arg <arg>` | Forward a custom argument or path flag to the native linker; repeatable. |
| `--warnings=<spec>` | Warning selection: comma-separated baseline keywords (`all`, `none`, `low`, `medium`, `high`) and codes (`NRQ4001`, `+NRQ4001`, `-NRQ4001`). A positive-code-only spec selects exactly those codes. Also accepted as two arguments (`--warnings high`). |
| `--warning-level=<l>` | Minimum displayed warning level: `low` (default), `medium`, `high`. |
| `--no-warnings` | Disable all warnings. |
| `--warning-confirm=<m>` | High-severity warning prompt policy: `auto` (default; prompt only on an interactive terminal), `always` (prompt even with redirected/closed stdin), `never` (never prompt). Also accepted as two arguments. |
| `--verbose` | Print compilation stages and active optimization policies. |

Warning options are accepted by `build`, `run`, `check` and `test`; use
`nirqoba help warnings` for the catalog, examples and prompt behavior. Warning
codes are validated against the warning catalog and unknown codes are rejected
as usage errors. Warnings are non-fatal and separate from errors (see
[warnings.md](warnings.md)).

##### PGO Runtime Discovery

Both `--pgo-generate` and `--pgo-use` link a compiler-rt profile runtime that
matches the pinned LLVM 23 raw profile format. The driver resolves it in this
order:

1. `NIRQOBA_PROFILE_RUNTIME` if set; a missing file is an error and does not
   fall back.
2. The archive bundled next to the compiler: `../lib/clang_rt.profile-<arch>.lib`,
   `../../runtime/clang_rt.profile-<arch>.lib`, then the executable directory.
3. The packaged LLVM toolchain's matching runtime, if present.

The Windows runtime is built from vendored upstream LLVM `release/23.x`
compiler-rt profile sources in `runtime/third_party/compiler-rt/lib/profile/`
(`InstrProfilingPlatformWindows.c`, `WindowsMMap.c`, `WindowsMMap.h`) with
`COMPILER_RT_HAS_ATOMICS=1` and the static CRT, and installed as
`<build>/lib/clang_rt.profile-x86_64.lib`. On Linux the same vendored sources
build `nirqoba_pgo_profile_runtime` (`InstrProfilingPlatformLinux.c`, PIC,
`COMPILER_RT_HAS_ATOMICS=1`, `COMPILER_RT_HAS_FCNTL_LCK=1`,
`COMPILER_RT_HAS_FLOCK=1`, `COMPILER_RT_HAS_UNAME=1`) and install as
`<build>/lib/libclang_rt.profile-x86_64.a`. The pinned LLVM SDK does not ship
compiler-rt, and distribution runtimes can use a different raw profile version
that rejects the instrumentation LLVM 23 emits. The PGO round-trip fixtures
`pgo/profile_consumption_branch` and `pgo/profile_consumption_loop` run without
skips in the Windows x64 and native Linux x86_64 validation for `1.1-stable`.

##### Argument Forwarding (`run` and `test`)

- `nirqoba run script.nrqba arg1 arg2` forwards positional arguments after the `.nrqba` file to the executable (accessible via `import env; env.args()`).
- `nirqoba run script.nrqba -O2 -- --flag value` forwards everything after `--` verbatim.
- `nirqoba test -- <args>...` runs every test binary under the `Nirqoba.toml` project's `tests/` tree and forwards arguments after `--` to each test executable.

##### Multi-File Projects (`Nirqoba.toml`)

Running `nirqoba new <dir>` scaffolds a project containing `Nirqoba.toml`, `src/main.nrqba`, `src/greeting.nrqba`, and `README.md`. Inside a project directory, `nirqoba build`, `nirqoba run`, `nirqoba check`, and `nirqoba test` resolve the project graph automatically.

For ad-hoc multi-file invocations, modules reached through `import` are searched in the importer's directory first, then `--module-path` directories, and then the compiler's `lib/std/`, `lib/win32/`, and `lib/vulkan/` directories (`<exe_dir>/../lib/` in installed packages). For Vulkan builds linking `vulkan-1`, the driver automatically checks `%VULKAN_SDK%\Lib` and falls back to the bundled `lib/vulkan/vulkan-1.lib`.

Path imports support local aliases (`import "path/to/module" as alias;`) to disambiguate colliding filename stems, and companion libraries sharing a filename support `<dir>_<stem>` resolution (`import vulkan_types;`, `import win32_vulkan;`).

##### Compiler Artifact Ownership

- `build` stages `.obj` and `.exe` at unique sibling paths and publishes both atomically via `ArtifactTransaction` with hard-link rollback backups (`NRQ5010` on publication failure).
- `run` deletes temporary artifacts on exit unless `--keep-artifacts` is passed.
- `new` stages the scaffold in a `TemporaryDirectory` and refuses non-empty target directories.

##### Aggregate Layout Inspection (`--emit=layout`)

`--emit=layout` prints the byte size, alignment, interior padding, cache-line density, and field offsets chosen for every struct without generating code. Non-`@repr(C)` structs may reorder fields widest-alignment-first; `@repr(C)` structs preserve declaration order and C ABI layout.

##### Standard Library Modules, Native Libraries & Built-ins

Standard libraries live under `lib/std/`, `lib/win32/`, and `lib/vulkan/` and are imported directly (`list`, `hashmap`, `set`, `text_map`, `io`, `process`, `env`, `file`, `fs`, `path`, `glob`, `hash`, `compression`, `archive`, `json`, `tomlsupport`, `text_codec`, `net`, `tls`, `url`, `http`, `font`, `image`, `math`, `math3d`, `random`, `terminal`, `time`, `string`, `option`, `result`, plus Win32/Vulkan modules `types`, `user32`, `gdi32`, `graphics`, `audio`, `win32`, `win32_vulkan`, `vulkan_types`, `vulkan`, `swapchain`, `pipeline`). Core intrinsics such as `print(...)`, `input()`, `math.*`, `time.now()`, `system.exit(int)`, and `memory.*` are compiler-known and require no import. See [SYNTAX_GUIDELINES.md](SYNTAX_GUIDELINES.md), [system-programming.md](system-programming.md), [io.md](io.md), [serialization.md](serialization.md), [hashing.md](hashing.md), [compression.md](compression.md), [archive.md](archive.md), [networking.md](networking.md), [win32-api-reference.md](win32-api-reference.md), and [vulkan-reference.md](vulkan-reference.md) for the complete API references.

##### Exit Codes

| Code | Meaning |
|---|---|
| `0` | Success |
| `1` | Compilation or linking failure (diagnostics on stderr) |
| `2` | Invalid command-line usage |
| `3` | Input / file I/O error |
| `4` | Environment / toolchain error |
| `5` | User aborted at a High-severity warning prompt (user-requested cancellation, not a source error; pass `--warning-confirm=never` or answer `Y` to continue) |

#### Diagnostic Code Ranges

| Range | Stage |
|---|---|
| `NRQ1xxx` | Lexer errors (empty source, invalid escapes, unterminated literals, integer overflow) |
| `NRQ2xxx` | Parser errors (unexpected/missing tokens, unknown types, syntax errors) |
| `NRQ3xxx` | Semantic, type, generic, trait, visibility, ownership, and borrow-checker errors |
| `NRQ4xxx` | User-facing warnings (`NRQ4001`–`NRQ4003`, see [warnings.md](warnings.md)) and TIR verification / MLIR lowering internal/contract errors (error severity, `NRQ4001`–`NRQ4008`) |
| `NRQ5xxx` | Backend, optimization, PGO, target, object emission, linker, and artifact publication errors |

Warning codes (`warning[NRQ4001]`, `warning[NRQ4002]`, `warning[NRQ4003]`) are
validated against the warning catalog and filtered with the warning options;
internal TIR/MLIR contract failures remain `error[NRQ4xxx]` diagnostics and
cannot be disabled. See [SYNTAX_GUIDELINES.md](SYNTAX_GUIDELINES.md) for the
complete diagnostic code table and fix patterns.

---


<a id="part-21"></a>
## Part 21: Complete Diagnostic Code Catalog (`NRQ1005`–`NRQ5014`, incl. `NRQ4001`–`NRQ4003` Warnings)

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
| `NRQ2100` | Parser | Reserved future construct. | Replace with a supported `1.1-stable` construct. |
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
| `NRQ3043` | Sema | Closure captures a non-capturable binding (`register`, tracked working value, or another non-capturable binding). | Capture a plain `let`/`var` or owned binding instead; copy/`detach()` a working value before capturing. |
| `NRQ3044` | Sema | Closure capture depends on storage that dies with the defining scope and escapes through return, storage, assignment or a call boundary. | Keep the closure local, or capture owned values so the environment owns what it needs. |
| `NRQ3045` | Sema | Checked AST nesting exceeds the semantic analysis recursion bound. | Split deeply nested statements or expressions into smaller functions or blocks. |
| `NRQ3046` | TIR | Checked AST nesting exceeds the TIR lowering recursion bound. | Split deeply nested statements or expressions into smaller functions or blocks. |
| `NRQ4001` (warning, High) | Sema | Redundant module qualification: `module.symbol` / `alias.symbol` names a public symbol already available unqualified through an imported module. | Remove the module prefix; use the replacement suggestion. Qualification stays warning-free when it disambiguates, reaches a non-exported symbol or is shadowed. See `docs/warnings.md`. |
| `NRQ4002` (warning, Medium) | Sema | Redundant module alias: `import foo as foo;` repeats the module's existing name. | Remove the `as <alias>` clause. |
| `NRQ4003` (warning, Low) | Sema | Duplicate selective import (`import module.item;` written more than once). | Delete the repeated selective import. |
| `NRQ4001–NRQ4008` (error) | TIR / MLIR | Internal TIR/MLIR verification or ownership/borrow/drop contract failure. | Inspect with `--emit=tir --debug` and report if triggered by valid code. |
| `NRQ5001–NRQ5014` | Driver / Linker | File I/O, CLI usage, toolchain, link, extension (`.nrqba`), PGO, manifest (`Nirqoba.toml`), or test failure. | Check CLI flags, `.nrqba` extension, `Nirqoba.toml`, and linker output. |
| `NRQ5002` | Driver / Backend | Invalid command-line usage, or an explicit target triple/profile/CPU/feature that Nirqoba rejects — including non-64-bit architectures (GNUX32/MuslX32), because Nirqoba requires a 64-bit value layout. | Correct the command line; for x32 targets use a 64-bit target triple. |
| Exit code `5` | Driver | User aborted at a High-severity warning prompt (`Y` continues; `N`/blank/EOF aborts). | Pass `--warning-confirm=never`, answer `Y`, or suppress the warning with `--warnings`. |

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

<a id="s21-4"></a>
### 21.4 Compiler Warning System Reference (V2)

This section embeds the complete V2 warning system reference: the `NRQ4001`–`NRQ4003` catalog, warning levels, compiler flags and selection specification, diagnostic output, High-warning confirmation prompt, exit codes and tests.

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

V2 Micro-Phase 21 adds a configurable warning system with three severity
levels, stable warning codes, filtering, compiler flags and an interactive
confirmation prompt for High-severity warnings. Warnings are separate from
errors: they never change compilation semantics, never increment the error
count, and never cause a normal compilation failure.

#### Warning Catalog

| Code | Level | Summary | Typical fix |
|---|---|---|---|
| `NRQ4001` | High | A qualified name is already available unqualified through an imported module (`module.symbol` / `alias.symbol`). | Remove the module prefix and use the unqualified name. |
| `NRQ4002` | Medium | An import alias repeats the module's existing name (`import math as math;`). | Remove the redundant `as <alias>` clause. |
| `NRQ4003` | Low | The same selective import (`import module.item;`) is written more than once. | Delete the duplicate selective import. |

The catalog is defined in `compiler/include/nirqoba/Diagnostics/Diagnostic.h`
and `compiler/lib/Diagnostics/DiagnosticEngine.cpp`. Codes are case-insensitive
on the command line and are normalized to uppercase. Any code outside the
catalog is rejected by the CLI and by the warning filter rather than silently
accepted.

Warning codes share the `NRQ4xxx` range with the TIR/MLIR internal error codes
documented in `SYNTAX_GUIDELINES.md`. The two are distinguished by severity and
by the catalog: warnings are rendered as `warning[NRQ4xxx]` and can be filtered
with the warning options; internal TIR/MLIR contract failures remain
`error[NRQ4xxx]` diagnostics that cannot be disabled.

##### NRQ4001: Redundant module qualification

`NRQ4001` is the deprecation warning for qualification that the compiler can
prove is unnecessary. It is emitted with a source location on the qualified
root token, a message naming both the written form and replacement, a help
line, and a replacement suggestion:

```text
lib/std/env.nrqba:54:41: warning[NRQ4001]: module qualification 'list.list_new<string_owned>' is unnecessary; 'list_new<string_owned>' is already available unqualified
    var list.List<string_owned> table = list.list_new<string_owned>(0);
                                        ^~~~~~~~~~~~~~~~~~~~~~~~~~~
  = help: remove the module prefix; qualification is only needed to disambiguate an unqualified name or reach a symbol that is not exported
  = suggestion: list_new<string_owned>
```

The warning fires only when all of the following hold:

- The callee/expression is written with a module (or import-alias) prefix.
- That prefix resolves to a module import binding in the current module.
- The referenced symbol is public and reachable unqualified through the
  current module's import resolution, with the same winning resolution the
  unqualified name would receive (current module declarations, then selective
  imports, then a unique whole-module export). If an unqualified reference
  would be ambiguous, shadowed, private, or resolve to a different declaration,
  the qualification is considered legitimate and no warning is emitted.
- Selective-only imports do not trigger the warning; the symbol must already be
  reachable through a whole-module import, matching the "module qualification is
  unnecessary" rule.

The warning covers ordinary and generic function calls, member/variant access,
static calls, constants, struct literals and alias/struct constructors. Type
annotations (`let modlib.Point p = ...`) do not emit `NRQ4001`; the
qualification is only flagged at value/expression positions where the
unqualified replacement is directly interchangeable. Writing the suggestion is
semantics-preserving: the program compiles and runs identically before and
after removing the prefix.

Qualification remains required and warning-free when it disambiguates two
imported modules exporting the same unqualified name, when it reaches a symbol
not exported publicly, when a local or selective import shadows the name, or
when the qualified target differs from the unqualified winner.

##### NRQ4002: Redundant module alias

`import mathlib as mathlib;` binds a module to the name it already has.
`NRQ4002` reports the alias and suggests removing the `as <alias>` clause.
Non-selective and path imports participate; the warning is emitted at the
import's source location.

##### NRQ4003: Duplicate selective import

Writing `import mathlib.add;` twice in the same module reports `NRQ4003` at the
repeated import location. The duplicate is harmless and the warning is Low
severity.

#### Warning Levels

| Level | Meaning | Confirmation |
|---|---|---|
| Low | Stylistic cleanup; no behavioral concern. | Never prompts. |
| Medium | Likely redundant syntax. | Never prompts. |
| High | Deprecated or redundant form with a canonical replacement. | Prompts when interactive, subject to the confirmation policy. |

The default minimum level is Low (all catalog warnings are shown). Increasing
the minimum level (`medium`, `high`) hides lower-severity warnings.

#### Compiler Flags

Warning options are accepted by `build`, `run`, `check` and `test`, and are
also listed by `nirqoba help warnings`:

| Flag | Effect |
|---|---|
| `--warnings=<spec>` | Comma-separated selection specification (see below). |
| `--warning-level=<low\|medium\|high>` | Set the minimum displayed level. |
| `--no-warnings` | Disable every warning. Equivalent to `--warnings=none`. |
| `--warning-confirm=<auto\|always\|never>` | High-severity prompt policy. |

##### Selection Specification

A `--warnings` value is a comma-separated list of baseline keywords and warning
codes:

- **Baseline keywords:** `all`, `none`, `low`, `medium` (`med`), `high`. A
  baseline sets the minimum level and resets any previous selection or
  disable list; later tokens in the same specification apply relative to it.
- **Codes:** `NRQ4001` / `+NRQ4001` enables a specific code; `-NRQ4001`
  disables it.
- **Positive-only specifications select exactly those codes:**
  `--warnings=NRQ4001,NRQ4002` shows only `NRQ4001` and `NRQ4002`, regardless of
  their levels.
- **Baseline plus deltas:** `--warnings=high,+NRQ4003,-NRQ4001` starts from the
  High threshold, re-enables Low `NRQ4003`, and suppresses High `NRQ4001`.
- **Negative-only specifications** keep the current baseline and only remove
  the named codes (for example `--warnings=-NRQ4001`).
- A specification with only an empty token or an unknown code is a usage error
  with a message pointing at `nirqoba help warnings`.

Within a policy, a disabled code always wins over the threshold and over an
explicit positive entry. Warnings can also be accompanied by ordinary
compiler options in either the `--flag=value` or two-argument form.

Examples:

```powershell
nirqoba check main.nrqba --warnings=high
nirqoba check main.nrqba --warnings=high,+NRQ4003,-NRQ4001
nirqoba check main.nrqba --warnings=NRQ4001,NRQ4002
nirqoba check main.nrqba --warning-level=medium
nirqoba check main.nrqba --warnings=none
nirqoba build main.nrqba --warning-confirm=never
```

##### Diagnostic Output

Warnings render with the same source snippet and caret conventions as errors.
Release mode prints the help text as `  = help: ...` and the replacement as
`  = suggestion: ...`. Debug-style diagnostics (`--debug` /
`--debug-enabled`) render the fix as `= fix:`. Warnings are printed once,
immediately after semantic analysis, and are marked rendered so later pipeline
stages do not repeat them. Warning-free code emits no warning output.

#### High-Warning Confirmation

When at least one High-severity warning remains after filtering, the driver
prompts once, before lowering, with these exact lines on stderr:

```text
Do you want to ignore this warning and still continue anyway? (Not recommended)
Y = Confirm. N = Abort.
```

- **`Y` or `y`** (after trimming surrounding whitespace) confirms and
  compilation continues normally.
- **`N`, `n`, an empty line, any other answer, or end-of-file** aborts.
- Aborting is a user-requested cancellation, not a source error: the compiler
  exits with code **`5`**, prints no extra `error[...]` diagnostic, and does not
  lower or run the program.
- Low- and Medium-severity warnings never prompt.

The `--warning-confirm` policy controls the prompt:

| Mode | Behavior |
|---|---|
| `auto` (default) | Prompt only when standard input is an interactive terminal. Redirected, piped, closed or empty stdin continues without prompting, so non-interactive builds and tests never hang. |
| `always` | Prompt even when stdin is redirected or closed. A closed/empty stdin is read as EOF and aborts with exit code `5`. |
| `never` | Never prompt; continue automatically after printing the warnings. Use this in unattended pipelines. |

A single decision covers the whole compilation, even when several High
warnings were reported. Suppressing warnings (`--no-warnings`, `--warnings=none`,
or `-NRQ4001`) removes both the diagnostics and the prompt while leaving the
compiled program's behavior unchanged.

#### Exit Codes and Interaction With Errors

Normal compilation with warnings still exits `0` (or the program's exit code
for `run`). Warnings do not increment the diagnostic engine's error count. A
compilation that also has errors still exits `1` and reports the errors;
warnings do not turn into errors. The only nonzero exit caused by a warning is
the explicit High-warning abort, which exits `5`.

| Code | Meaning |
|---|---|
| `0` | Success |
| `1` | Compilation or linking failure (errors) |
| `2` | Invalid command-line usage |
| `3` | Input / file I/O error |
| `4` | Environment / toolchain error |
| `5` | User aborted at a High-severity warning prompt |

#### Tests

Positive fixtures cover the warning system:

- `warning_redundant_qualification`: ordinary/generic calls, constants, struct
  and generic constructors, enum variants, static calls, alias-qualified access
  and suggestions.
- `warning_qualification_legitimate`: local shadowing, selective-import
  priority and ambiguity disambiguation produce no `NRQ4001`.
- `warning_level_medium`, `warning_selection_codes`, `warning_negative_filter`,
  `warning_two_arg_filter`, `warning_disabled_preserves_output`: level
  thresholds, positive/negative/selection-only filters and unchanged runtime
  output when warnings are disabled.
- `warning_confirm_yes`, `warning_confirm_no`, `warning_confirm_always_eof`,
  `warning_auto_redirected_continues`, `warning_confirm_never_ignores_stdin`,
  `warning_medium_no_prompt`: confirmation prompt text, `Y`/`N` results, exit
  code `5`, prompt-once behavior, EOF/redirected stdin, and no prompt for
  Medium warnings.
- `warning_alias_qualification`, `warning_source_location`: alias-root
  qualification and exact caret locations.
- `cli/help_warnings`: `nirqoba help warnings` listing.

Negative coverage: `warning_with_error` verifies warnings remain separate from
errors. The existing import fixtures cover the underlying unqualified and
ambiguity behavior.

---


<a id="part-22"></a>
## Part 22: Compiler-Verified Reference Corpus & Idiomatic Cookbook

> **Navigation:** [Top](#nirqoba-syntax-guidelines--complete-language-reference) | [Prev: Part 21](#part-21) | [Next: Part 23: Cross-Language Migration & Anti-Patterns](#part-23)

Every single `.nrqba` program in Part 22 is drawn directly from Nirqoba `1.1-stable`'s passing integration and memory-model verification suites (`1,520/1,520` on Windows x64; `1,504/1,520` on native Linux x86_64, with `16` platform skips not counted as passes). Humans and AI agents can treat every pattern here as 100% compiler-verified ground truth.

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
MatchStmt       ::= 'match' Expr '{' MatchStmtArm+ '}'
MatchStmtArm    ::= Pattern ('if' Expr)? '=>' Block

(* V2 additions (see 2.8, 7.4, 11.4, 12.5, 13.5, 14.5, 16.5, 17.3 for full rules) *)
Pattern         ::= Wildcard | Binding | Literal | Range | Variant | Struct | Tuple
                  | Array | Or | Rest
RangePattern    ::= ConstExpr ('..=' | '..') ConstExpr?
OrPattern       ::= Pattern '|' Pattern
PropagateExpr   ::= 'propagate' UnaryExpr
ComptimeFunc    ::= 'comptime' Type 'function' Identifier GenericParams? '(' ParamList? ')' WhereClause? Block
ReadonlyType    ::= 'readonly' Type '&'
WorkingDecl     ::= ('let' | 'var')? Type Identifier '=' 'readonly' Identifier ';'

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

Before returning or saving any `.nrqba` file, verify all 28 checkpoints (1–18 V1 baseline plus 19–28 V2 additions):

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
18. **Compiler check:** When tools are available, verify with `nirqoba check <file.nrqba> --debug` and treat any `NRQ4xxx` warning as a cleanup prompt (`--warning-confirm=never` for non-interactive runs).
19. **Canonical imports:** Use unqualified imported names (`import fs; read_text(...)`) instead of redundant `module.symbol` qualification (`NRQ4001`); qualify only to resolve a real `NRQ3042` ambiguity or reach a non-exported symbol. `import toml;` is invalid — use `import tomlsupport;`.
20. **`propagate` and `?`:** Use `propagate expr` for Result/Option propagation and `Into` error conversion; `?` is Result-only exact-error-type shorthand. Never use `try`/`catch`/`throw`.
21. **`readonly` and working values:** `readonly T&` only as a local or parameter type (never returned, never a struct field); tracked working values `T w = readonly source;` require a mutable local plain-value `var` source and end with `commit()` or `detach()`; do not capture `register` bindings or working values in closures (`NRQ3043`).
22. **Compile time:** `comptime` precedes the return type; compile-time code cannot call runtime functions; `static_assert` messages are string literals; use `sizeof`/`alignof`/`type_name`/`is_*_type` only at compile time.
23. **Match statement vs expression:** `match x { P => expr }` produces a value; `match x { P => { stmt; } }` is a statement with block arms only — never mix the two in one `match`; exhaustiveness is required for both.
24. **Patterns:** Ranges `a..=b` / `a..b` use constant integer/char bounds; OR alternatives need identical binding names/types; array rest `..` appears once; `is` requires an ADT subject; struct-pattern fields must be `public` across modules.
25. **Generics:** Declare value parameters as `<T, const N: int>` and spell every generic argument when calling a template with value parameters; add generic aliases as `type Name<T> = Target;`; put method type parameters on the method, not the owner.
26. **Native concurrency builtins:** Use `thread.*`, `mutex.*`, `rwlock.*`, `condvar.*`, `sem.*`, `barrier.*`, `once.*`, `atomic.*`, `future.*`, `cancel.*`, `group.*` namespace functions; join/detach thread handles, destroy primitives and cancel tokens explicitly; handles are opaque tokens and are not auto-destroyed.
27. **Literal rules:** Numeric separators only between digits (`NRQ1014`); no string literal contains `\0` (`NRQ1013`); use `'\0'` char, `\e` and `\xNN` escapes; unsuffixed integers above `INT64_MAX` and out-of-range narrow suffixes are rejected.
28. **Thread/network/process discipline:** No shell command strings — pass argv to `process.Command`; all networking/TLS/HTTP APIs are blocking with explicit timeouts; TLS verification is always on with no insecure toggle; guard untrusted archive/compression/TOML/JSON input with the documented limits/defaults.
