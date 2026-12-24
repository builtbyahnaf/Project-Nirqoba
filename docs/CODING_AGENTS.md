# CODING_AGENTS.md: Writing Correct Nirqoba Code (`1.1-stable`)

> **Drop-In Companion:** Pair this file with [SYNTAX_GUIDELINES.md](SYNTAX_GUIDELINES.md) (the complete language reference with EBNF grammar, V2 feature references, standard library, Win32 and Vulkan APIs, CLI, warning system, diagnostic catalog and compiler-verified examples) and [NIRQOBA_DOCUMENTATION_FOR_AGENTS.md](NIRQOBA_DOCUMENTATION_FOR_AGENTS.md) (the `1.1-stable` compiler, runtime, standard library, memory model, diagnostics, testing, platform and validation reference). Together these three files are self-contained for generating valid Nirqoba `1.1-stable` code; no other documentation files are needed.

**Release and platform boundary (`1.1-stable`).** `1.1-stable` is validated on Windows x64 (unit `992/992`, integration and memory-model `1,520/1,520`, `0` failed/`0` skipped, parity `452`) and natively on Linux x86_64 (Zorin OS 18.2, Linux `7.0.0-44-generic`, GCC `13.3.0`, LLVM/MLIR `23.1.4`; unit `1,010/1,010`, integration and memory-model `1,504/1,520` — `0` failed, `16` skipped: `15` `win32`-target fixtures and `1` Vulkan ICD fixture, skips not counted as passes; stress `3/3`, PGO `2/2`). macOS is unsupported. Secure-open (`fs.open_secure() = 64`) is enforced on Windows and ignored as a hint on POSIX; archive secure extraction/rollback and same-path GZIP alias fixtures are Windows-only and skipped on Linux. Process captured output and mode-3 spool backlog are capped at 16 MiB per stream with `nrq_process_stream_truncated` reporting truncation. For the full platform/surface contract see **Release, Platform and Surface Contract** and **Part VIII — Platform, Validation and Release Engineering** in NIRQOBA_DOCUMENTATION_FOR_AGENTS.md.

---

## 1. Non-Negotiable Core Rules (Read First)

Follow these rules on **every** `.nrqba` file you generate. Violating the syntax and semantic rules causes compile errors; import-style rules are enforced as warnings (`NRQ4001`–`NRQ4003`).

1. **File extension is always `.nrqba`.** Never use `.nrq`, `.nq`, or `.nrb` (`NRQ5007`).
2. **Return type comes BEFORE `function`.** Write `int function add(int a, int b)`, `public void function run()`, `async int function fetch()`. Inside `class` bodies, both `public int function next()` and `public function next() -> int` are valid. **Never** write `fn add(a: int) -> int` at top level.
3. **Variable type comes BEFORE the variable name.** Write `let int x = 5;`, `var string_owned s = "" + "hi";`, or inferred `let x = 5;`, `var count = 0;`. **Never** write `let x: int = 5;` or `let mut x = 5;`.
4. **Closure parameters are the ONE exception that use `name: Type`.** Write `fn (x: int) -> int { return x + 1; }`, `|x: int| -> int { return x + 1; }`, `fn() -> void { ... }`, or `|| -> int { return 0; }`. Function types are `fn(int, int) -> int`; C function pointers are `ptr fn(int, int) -> int`. Closures have no `capture` clause; see rule 26 for capture modes and escape restrictions.
5. **`register` comes BEFORE `let` / `var`.** Write `register let base = 40;`, `register var i = 0;`. **Never** write `var register int i = 0;`. Never take `&` of a `register` binding or capture it in a closure (`NRQ3043`).
6. **Zero implicit numeric conversions.** Always cast explicitly with `as` (`x as double`, `1.5 as float`, `42 as int32`, `7 as int4`, `(0 - 1) as t1`, `ch as int`). Use canonical `0.963+` names (`int`, `int8`..`int64`, `uint`, `uint8`..`uint64`, `float`, `double`, `float16`, `int4`, `uint4`, `int12`, `int24`, `t1`), not legacy `i32`/`f64`. Note that integer literals default to `int` (64-bit), so arithmetic with `int32`/`uint32` requires matching casts like `(0 as int32) - h`.
7. **Pointers use prefix `ptr T` (not `T*` or `&T`).** Write `var ptr int p = &x;`, `borrow ptr List<T> xs`, `borrow mut ptr List<T> xs`, `owned ptr T items`.
8. **Null-initialized local pointers require `@Nullable`.** Write `@Nullable var ptr void raw = nullptr;`. Use `nullptr` (never `null` or `NULL`).
9. **Opaque `ptr void` handles are unowned FFI pointers.** Win32 handles (`HWND`, `HDC`, `HINSTANCE`, `LPVOID`) alias `ptr void`, travel as trivial unowned values, and never trigger `memory.deallocate`. Raw `ptr T` arguments convert implicitly to `ptr void` on `extern "C"` calls.
10. **Parentheses are mandatory on `if`, `while`, `for`, `switch`.** Write `if (x > 0) { ... }`, `while (i < n) { ... }`, `switch (v) { ... }`. **`match` omits parentheses**: `match val { ... }`.
11. **Use `switch` for multi-statement ADT branching; use `match` for value expressions and block-bodied `match` statements.** Both `match` forms use `=>` arms; `match` statements use `{ ... }` blocks for every arm (never mix block and expression arms), have no fallthrough, and each arm is its own scope.
    - Expression: `let int v = match r { Result.Ok(x) => x, Result.Err(e) => 0 };`
    - Statement: `match r { Result.Ok(x) => { print(x); }, Result.Err(e) => { return 1; } }`
    - `switch` statement: `switch (r) { case Result.Ok(int x): { print(x); } case Result.Err(int e): { return 1; } }` (use bare `Result.Ok` / `Result.Err` in `case` patterns, not `result.Result.Ok`).
12. **Semicolons terminate all statements and expression initializers**, including `let x = match v { ... };` and `let x = attempt f() fetch_error { ... };`.
13. **Implicit `self` in `class` and `impl` methods.** Do **not** declare `self` in the parameter list. Write `public int function current() { return self.value; }` and `void function drop() { ... }`.
14. **Imports are canonical unqualified (V2).** Write `import fs;` and call `read_text(...)`, `write_text(...)`, `read_bytes(...)` directly. Keep `module.symbol` qualification only to disambiguate a real ambiguity (`NRQ3042`) or reach a non-exported symbol; redundant qualification is the High-severity warning `NRQ4001`. Type annotations may stay module-qualified (`list.List<T>`, `result.Result<T, E>`, `win32.NativeWindow`) — `NRQ4001` does not flag type annotations. Unqualified lookup priority: local/parameters, current module, selective imports (`import module.item;`), whole-module public exports in stable import order, then qualified fallback. When two imported modules export the same public name, unqualified use is `NRQ3042` (qualify, alias, or use a selective import).
    - Path/module aliases: `import "sub/file1" as gfxlib;` (`gfxlib.CustomGfxAPI.getHardwareData()`); an alias replaces the default filename stem in that file (`file1.*` triggers `NRQ3011`); multiple same-stem files load as distinct modules; duplicate/conflicting import bindings emit `NRQ3032`; `private` access still emits `NRQ3030`. `import foo as foo;` is the Medium warning `NRQ4002`; repeating `import module.item;` is the Low warning `NRQ4003`.
    - Selective imports still exist (`import module.item;`); missing module `NRQ3028`, cyclic import `NRQ3029`, duplicate module `NRQ3031`.
    - Companion library stem collisions resolve as `<dir>_<stem>` (`import vulkan_types;` -> `lib/vulkan/types.nrqba`, `import win32_vulkan;` -> `lib/win32/vulkan.nrqba`).
    - `import toml;` no longer exists — use `import tomlsupport;`.
15. **Standard collections use module functions, not dot methods:**
    - `import list;` -> type `list.List<T>`, `list_new<T>(cap)`, `list_push<T>(&xs, v)`, `list_get<T>(&xs, i)`, `list_set<T>(&xs, i, v)`, `list_len<T>(&xs)`, `list_capacity<T>(&xs)`, `list_is_empty<T>(&xs)`, `list_clear<T>(&xs)`, `list_get_checked<T>(&xs, i)`, `list_index_of<T>(&xs, v)`.
    - `import hashmap;` -> type `hashmap.HashMap<K, V>`, `map_new<K, V>(cap)`, `map_put<K, V>(&m, k, hash, v)`, `map_get<K, V>(&m, k, hash)`, `map_contains<K, V>(&m, k, hash)`, `map_get_or<K, V>(&m, k, hash, fallback)`, `map_remove<K, V>(&m, k, hash)`, `map_len<K, V>(&m)`, `hash_int(k)`, `hash_bool(b)`, `hash_text(s)`, `hash_owned_text(&s)`.
    - `import set;` -> type `set.Set<T>`, `set_new<T>(cap)`, `set_add<T>(&s, v, hash)`, `set_contains<T>(&s, v, hash)`, `set_remove<T>(&s, v, hash)`, `set_len<T>(&s)`.
    - `import text_map;` -> `text_map_put<V>`, `text_map_get<V>`, `text_map_contains<V>`, `text_map_get_or<V>`, `text_map_len<V>`.
    - If an unqualified name is shadowed or ambiguous, qualify it with the module (`list.list_new<T>(cap)`); that qualification is warning-free when it is genuinely needed.
16. **Pass owning structs/classes (`List<T>`, `PixelBuffer`) by `borrow ptr` when reusing across frames.** Write `buffer.blit_alpha(&sprite, x, y);` and `list_len<uint8>(&buf)`. Rebinding an immutable `switch` payload to a local `var` before taking `&` satisfies borrow mutability checks.
17. **No `try`/`catch` exceptions.** Use `Result<T, E>` (`import result; result.ok(v)` / `result.err(e)`) and `Option<T>` (`import option; option.Option<T>.Some(v)` / `option.Option<T>.None`). `result.ok(v)` and `result.err(e)` are compiler-handled builtins; `Result<T, E>` and `Option<T>` come from their modules.
    - `propagate expr` is a hard keyword and prefix operator (binding like unary `-`): it accepts a call or binding (parentheses are transparent). On `Result.Err` it returns from the enclosing function after running the full cleanup path (defer, automatic cleanup, user `Drop`, owned arrays, CDMM exits in LIFO; consumed bindings suppress their own cleanup). Error conversion requires a unique `impl Into<F> for E { F function into(); }`; ambiguous conversions are rejected. Propagating an `Option` (`None`) is allowed only in an `Option`-returning function. `propagate` always targets the enclosing function and is not allowed in `comptime` code.
    - Postfix `?` remains Result-only with the exact error type; no conversion.
    - `attempt expr fetch_error { error_type E1 OR E2: fallback v; };`
18. **Use `interface` + `impl`, not `trait`.** `trait` is reserved post-1.0 (`NRQ3036`). Write `interface Foo { ... }` and `impl Foo for Bar { ... }`. Standard operator traits (`Add`, `Sub`, `Eq`) and `Drop` are implemented via `impl Add for T`, `impl Drop for T`. Generics work on functions, structs, enums, classes, interfaces, `impl` blocks, methods and aliases; see rule 23.
19. **Entry point `main` takes zero parameters.** Write `int function main() { return 0; }` or `void function main() { }`. Read CLI arguments and environment variables via `import env;`: `args()`, `env.var("KEY")`, `env.exit(code)`. `var` stays module-qualified (`env.var(...)`) because it is a keyword; `Err(203)` means the variable is missing. `exists`, `set`, `remove`, `entries` are canonical unqualified unless ambiguous with another import.
20. **FFI calling conventions & string escapes:** Annotate Win32 FFI declarations with `extern "C" __stdcall` (or `extern "stdcall"` / `extern "system"`) and C variadics with `extern "C" __cdecl` (never combine `__stdcall` with `...`). String and char literals support `\e` (`0x1B`) and `\xNN` two-digit hex escapes for ANSI/VT sequences. A string literal cannot contain `\0` (`NRQ1013`); use the char literal `'\0'` instead.
21. **String `+` requires two strings; `file.read_text` returns `string`.** Writing `"" + int_val` is rejected (`NRQ3015`: operator `'+'` requires numeric operands when either side is non-string; there is no implicit `int -> string` coercion). Serialize integers to ASCII digit bytes via `list.List<uint8>` + `write_bytes` (or format via `extern "C" __cdecl` `snprintf`). Built-in `file.read_text(path)` returns a borrowed process-lifetime `string` (not `string_owned`); use `file.read_text_owned(path)` for `string_owned` or `read_bytes(path)` for owned byte buffers.
22. **Patterns use one recursive syntax (V2).** Forms: wildcard `_`; binding `n` / `int n`; at-binding `whole @ Pattern`; literals (`42`, `-1`, `'a'`, `2.5`, `"ready"`, `true`); inclusive range `a..=b`; exclusive/open range `a..b` (integers and chars only); alternatives `Pattern | Pattern` (identical bindings required); variants (`Option.Some(v)`, generic `Option<int>.Some(v)`); struct `Point { x, y, .. }`; tuple; fixed array `[a, .., last]` (one rest `..`, any position). Guards must be `bool`. `@` around a resource-owning payload is rejected; duplicate binding names are rejected; unreachable arms are analyzed. `is` applies to ADT subjects only (top-level variant/literal/binding; nested payloads use full patterns) and its bindings are borrowed. `match`/`switch`/`is`/destructuring on a `readonly T&` loads the referent and yields borrowed, non-owning bindings. `let`/`var` destructuring is irrefutable and non-consuming (rejects resource/owned/array-view subjects).
23. **Generics (V2).** Type parameters `<T>` work on functions, structs, enums, classes, interfaces, `impl` blocks, methods and type aliases. Compile-time value parameters `<T, const N: int>` are non-negative `int` constants accepted on generic free functions only (type and value parameters may be interleaved; calls follow declared order, and runtime value-generic calls must spell every generic argument). `where` bounds combine with `+` (`where T: Describable + Sized`); aggregate bounds follow the generic parameter list, before `{`. Generic type aliases `type Single<T> = Box<T>;` are transparent and take no value parameters. Same-named generic functions form overload sets ranked by the number of `where` constraints; an equal top count is ambiguous; alpha-equivalent duplicates are rejected. Generic `comptime` templates support type/value arguments but are not overloadable and cannot be methods. `async` generic functions and `async` generic methods are rejected. Generic methods cannot declare value parameters or shadow the owner's type/value parameters. Impl selection prefers the expected return type, then sorted interface name.
24. **Compile-time evaluation (`comptime`, V2).** `comptime` goes before the return type: `comptime int function square(int n)`, `comptime T function first<T, const N: int>(T[N] values)`. Compile-time code cannot call runtime functions and runtime code cannot call `comptime` functions. Module-level/statement `static_assert(condition[, "message"]);` checks at compile time; module `const` initializers evaluate lazily and may reference later constants and other modules. Supported values: scalars, strings, fixed arrays, tuples, structs, enums and ADT values; not `string_owned`, pointers, views, tasks, channels or resources. Introspection built-ins: `sizeof`, `alignof`, `type_name`, `is_integer_type`, `is_unsigned_type`, `is_float_type`, `is_bool_type`, `is_pointer_type`, `is_array_type`, `is_struct_type`, `is_enum_type`. Supported control flow includes `if`/`while`/`for`, patterns, `switch`, `is`, destructuring and `match`; no `goto`, `defer`, `async`, `attempt`, method calls or indirect calls. Limits: 100,000 nodes, 200,000 steps, depth 64, 1,024 aggregate elements, 1,024 generic instances.
25. **`readonly T&` and tracked working values (V2).** `readonly T&` is a local declaration or parameter type only — never a return type or struct field. Write `var Point source = Point { x: 1, y: 2 }; readonly Point& view = source;`. A tracked working value is declared `Point working = readonly source;` (or `var Point working = readonly source;`) where `source` is a mutable local `var` plain value that is not itself a working value; an immutable `let` source is rejected. Supported sources are plain scalars, enums, fixed arrays (including nested), tuples, structs of supported plain fields and non-owned `string`; dynamic/owned arrays, pointers, tasks, channels, function values and `Drop` resources are rejected. Operations: `hasChanges()`, `updated()`, `update()`/`refresh()`, `commit()`, `detach()` (each returns `bool` except `detach()`, which copies out a plain value and consumes the working binding); first write copies lazily and later writes are conflict-checked against the source version. Writing through a `readonly` reference is `NRQ3015`; reassigning it is `NRQ3014`; it cannot escape through return, and taking `&source` is rejected while a tracked working value shares the source's storage. A working value cannot be used in user struct methods, is not thread-synchronized, and an outer working value cannot be detached inside a loop. Tracked working values cannot be captured by closures (`NRQ3043`).
26. **Closures (V2).** Capture modes: plain value by value, owned/`Drop` values moved, shared handles retained, mutable cells via `closure.alloc_cell`, nested captures. `register` bindings and tracked working values cannot be captured (`NRQ3043`); copy the value or `detach()` the working value first. Borrowed, `readonly`, manual and arena captures are non-escaping (`NRQ3044`) — they cannot leave their defining scope through return, storage, array/tuple/shared-cell placement, assignment or a call boundary (checked through bindings, conditionals, casts, `readonly`, `propagate`, `match` and `attempt`). Capturing a `readonly T&` and dereferencing it inside a non-escaping closure remains supported.
27. **Native concurrency builtins use namespace functions, not new types (V2).** Handles are explicit opaque tokens (`ptr byte` or inferred); callers join/detach/destroy them explicitly — no automatic destroy insertion. `thread.spawn(fn() -> void { ... })` (or `thread.spawn(fn(value: int) -> void { ... }, 7)`) takes a capture-free closure and returns a handle; see Section 3 for the full `thread.*`, `mutex.*`, `rwlock.*`, `condvar.*`, `sem.*`, `barrier.*`, `once.*`, `atomic.*`, `future.*`, `cancel.*` and `group.*` surface. `atomic.*` supports 1/2/4/8-byte aligned integer/char values with orderings `relaxed=0, consume=1, acquire=2, release=3, acq_rel=4, seq_cst=5`. Coroutine tasks still use `async`/`await`/`task_scope`, channels and `task.configure`; the worker pool adds priority lanes. See 16.5 in SYNTAX_GUIDELINES.md for full semantics.
28. **Literal rules (V2).** Underscores in numeric literals must sit between digits of the same component (`1_000` is valid; `_1`, `1_`, `1__0` emit `NRQ1014`); unsuffixed decimal literals above `INT64_MAX` and narrow-suffix literals outside their range are rejected. String literals cannot contain `\0` (`NRQ1013`) — use the char literal `'\0'`. `\e` (`0x1B`) and `\xNN` are valid escapes.
29. **Deep nesting is bounded (V2).** The parser (`NRQ2004`), semantic analysis (`NRQ3045`) and TIR lowering (`NRQ3046`) all enforce recursion limits; split deeply nested expressions, statements or types into smaller functions or blocks.
30. **Warnings and the CLI (V2).** Warnings are separate from errors: `NRQ4001` (High, redundant module qualification), `NRQ4002` (Medium, redundant alias `import foo as foo;`), `NRQ4003` (Low, duplicate selective import). Filter with `--warnings=<spec>` (baseline keywords `all`, `none`, `low`, `medium`/`med`, `high`; codes `NRQ4001`, `+NRQ4001`, `-NRQ4001`; also accepted as two arguments), `--warning-level=<low|medium|high>` or `--no-warnings` (equivalent to `--warnings=none`); accepted by `build`, `run`, `check` and `test`. Unknown codes or an empty token are usage errors (`NRQ5002`). High-severity warnings prompt once on stderr after semantic analysis and before lowering; `Y` continues, `N`/blank/EOF aborts with exit code **`5`** (user-requested cancellation) unless `--warning-confirm=never`. `--warning-confirm=<auto|always|never>` defaults to `auto` (prompt only on an interactive terminal). Low and Medium warnings never prompt. Use `nirqoba help warnings` and `nirqoba help <command>` for the built-in reference.

---

## 2. Canonical Templates (Copy & Adapt)

### 2.1 Minimal Program & CLI Arguments
```nirqoba
import env;
import list;
import string;

int function main() {
    var list.List<string_owned> argv = args();
    var int i = 0;
    while (i < list_len<string_owned>(&argv)) {
        print(at(&argv, i));
        i += 1;
    }
    return 0;
}
```

### 2.2 Encapsulated Class with `static` Constructor
```nirqoba
class Counter {
    private int count;

    public static function new(int start) -> Counter {
        return Counter { count: start };
    }

    public int function next() {
        self.count = self.count + 1;
        return self.count;
    }
}
```

### 2.3 ADT Enum + Exhaustive `match` + Guard
```nirqoba
enum Shape {
    Circle(int),
    Rect(int, int),
    Point
}

int function area(Shape s) {
    return match s {
        Shape.Circle(r) if r > 0 => r * r * 3,
        Shape.Circle(r) => 0,
        Shape.Rect(w, h) => w * h,
        Shape.Point => 0
    };
}
```

### 2.4 Error Handling (`Result`, `propagate`, `?`, and `attempt ... fetch_error`)
```nirqoba
import result;

enum ParseErr { Empty, OutOfRange }

result.Result<int, ParseErr> function check_value(int n) {
    if (n == 0) { return result.err(ParseErr.Empty); }
    if (n > 100) { return result.err(ParseErr.OutOfRange); }
    return result.ok(n);
}

int function load_or_default(int n) {
    let int v = attempt check_value(n) fetch_error {
        error_type Empty OR OutOfRange: fallback 1;
    };
    return v;
}

// Explicit propagation: the failure leaves this function with full cleanup.
result.Result<int, ParseErr> function doubled_or_error(int n) {
    let int v = propagate check_value(n);
    return result.ok(v * 2);
}
```

### 2.5 Structured Async Concurrency + Channel
```nirqoba
async int function producer(Channel<int> ch) {
    bool s1 = await channel.send(ch, 10);
    bool s2 = await channel.send(ch, 20);
    channel.close(ch);
    return 0;
}

int function main() {
    var ch = channel.create<int>(4);
    defer channel.release(ch);
    task_scope {
        Task<int> p = launch producer(ch);
        var int item = 0;
        while (await channel.receive(ch, &item)) {
            print(item);
        }
        int done = await p;
    }
    return 0;
}
```

### 2.6 C / Win32 FFI (`extern "C" __stdcall` / `__cdecl` & `@repr(C)`)
```nirqoba
public type HWND = ptr void;

@repr(C)
struct PointC {
    public int32 x;
    public int32 y;
}

extern "C" __stdcall void function Sleep(uint32 ms);
extern "C" __cdecl int32 function printf(ptr byte fmt, ...);
```

### 2.7 Binary Asset Loading (`read_bytes`) + `switch` on `Result`
```nirqoba
import fs;
import list;
import result;

int function main() {
    let result.Result<list.List<uint8>, int> loaded = read_bytes("assets/sprite.bin");
    switch (loaded) {
        case Result.Ok(list.List<uint8> bytes): {
            var list.List<uint8> buf = bytes;
            print(list_len<uint8>(&buf));
        }
        case Result.Err(int err_code): {
            print("load_failed");
            return 1;
        }
    }
    return 0;
}
```

### 2.8 Native Win32 2D Game Loop (`lib/win32/` + `lib/std/math.nrqba`)
```nirqoba
import math;
import user32;
import time;
import audio;
import graphics;
import win32;

int function main() {
    var win32.NativeWindow window = NativeWindow.create(
        "AppClass", "Nirqoba 2D", 800 as int32, 600 as int32, true
    );
    if (!window.is_valid()) { return 1; }

    var time.Timer timer = Timer.create();
    var graphics.PixelBuffer screen = PixelBuffer.create(800 as int32, 600 as int32);
    var graphics.PixelBuffer sprite = PixelBuffer.create(16 as int32, 16 as int32);
    sprite.clear(PixelBuffer.pack_argb(180 as uint32, 255 as uint32, 80 as uint32, 40 as uint32));

    play_sound("assets/start.wav");

    var double t = 0.0;
    while (window.poll_events()) {
        t = t + timer.tick_seconds();
        if (is_key_down(VK_ESCAPE)) { window.request_close(); }
        screen.fill_gradient((t * 60.0) as uint32);
        let int bob = (sin(t * 4.0) * 12.0) as int;
        screen.blit_alpha(&sprite, window.mouse_x() as int, (window.mouse_y() as int) + bob);
        screen.present(window.handle());
    }
    stop_sound();
    return 0;
}
```

### 2.9 Module Import Aliasing (`import "path/to/mod" as alias;`)
```nirqoba
import "sub/file1" as gfxlib;
import "dir_a/util" as util_a;
import "dir_b/util" as util_b;

int function main() {
    print(gfxlib.CustomGfxAPI.getHardwareData());
    let gfxlib.GfxCaps caps = gfxlib.GfxCaps { width: 10, height: 20 };
    print(gfxlib.compute_pixels(caps));
    print(util_a.compute(5));
    print(util_b.compute(5));
    return 0;
}
```

### 2.10 Tracked Working Value over a `readonly T&` (V2)
```nirqoba
struct Point {
    public int x;
    public int y;
}

int function main() {
    var Point source = Point { x: 1, y: 2 };
    Point working = readonly source;
    working.x = 9;
    if (working.hasChanges() && working.commit()) {
        print(source.x);
    }
    let Point copy = working.detach();
    return copy.x;
}
```

### 2.11 Compile-Time Evaluation, `static_assert`, Generics & Aliases (V2)
```nirqoba
comptime int function square(int n) {
    return n * n;
}

static_assert(square(4) == 16, "comptime square mismatch");

struct Box<T> {
    public T value;
}

type Single<T> = Box<T>;

T function first<T, const N: int>(T[N] values) {
    return values[0];
}

interface Describable { string function label(); }
interface Sized { int function size(); }

T function reveal<T>(T value) where T: Describable + Sized {
    print(value.label());
    print(value.size());
    return value;
}
```

### 2.12 `match` Statement, Ranges & `is` Patterns (V2)
```nirqoba
enum Token {
    Number(int),
    Word(string),
    End
}

void function report(Token token) {
    match token {
        Token.Number(n) if n >= 0 && n <= 9 => { print("digit"); },
        Token.Number(n) => { print(n); },
        Token.Word(text) => { print(text); },
        Token.End => { print("end"); }
    }
}

bool function is_word(Token token) {
    return token is Token.Word;
}

bool function in_range(int value) {
    return match value {
        -10..=10 => true,
        _ => false
    };
}
```

### 2.13 Native Concurrency Builtins (`thread.*`, `mutex.*`) (V2)
```nirqoba
import io;

int function main() {
    let ptr byte worker = thread.spawn(fn() -> void {
        write_stdout("worker");
    });
    thread.join(worker);

    let ptr byte m = mutex.create();
    mutex.lock(m);
    mutex.unlock(m);
    mutex.destroy(m);
    return 0;
}
```

---

## 3. Standard Library Quick Map (`lib/std/`)

Public exports of an imported module are called unqualified (canonical `1.1-stable` style); qualify with `module.name` only to disambiguate (`NRQ3042`) or reach a non-exported declaration. Type annotations may stay module-qualified.

| Import | Key Types & Functions |
|---|---|
| `import list;` | `list.List<T>`, `list_new<T>`, `list_push<T>`, `list_get<T>`, `list_set<T>`, `list_len<T>`, `list_capacity<T>`, `list_is_empty<T>`, `list_clear<T>`, `list_get_checked<T>`, `list_index_of<T>` |
| `import hashmap;` | `hashmap.HashMap<K, V>`, `map_new<K, V>`, `map_put<K, V>`, `map_get<K, V>`, `map_contains<K, V>`, `map_get_or<K, V>`, `map_remove<K, V>`, `map_len<K, V>`, `hash_int`, `hash_bool`, `hash_text`, `hash_owned_text` |
| `import set;` | `set.Set<T>`, `set_new<T>`, `set_add<T>`, `set_contains<T>`, `set_remove<T>`, `set_len<T>` |
| `import text_map;` | `text_map_put<V>`, `text_map_get<V>`, `text_map_contains<V>`, `text_map_get_or<V>`, `text_map_len<V>` |
| `import string;` | `split`, `join`, `at`, `to_lower`, `to_upper`, `starts_with`, `ends_with`, `replace`, `code_points`, `code_points_owned`, `is_ascii_space(char)`, `trim_start`, `trim_end`, `index_of`, `substring`, `parse_int(string) -> Result<int64, int>`, `parse_float(string) -> Result<double, int>` |
| `import file;` | `file.File` (`Drop`), `file.Metadata`, `open`, `remove`, `rename`, `mkdir`, `list_dir`, `list_dir_count`, `list_dir_entry`, `metadata`, `size_of`, `modified_time_of` |
| `import fs;` | `read_bytes`, `write_bytes`, `read_text`, `write_text`, `append_text`, `append_bytes`, `exists`, `file_size`, `is_file`, `is_dir`, `create_dir`, `create_dir_all`, `remove_file`, `remove_dir`, `remove_dir_all`, `rename`, `copy_file(src, dst, overwrite)`, `move_file(src, dst, overwrite)`, `same_file(first, second)`, `metadata`, `modified_time_ms`, `set_readonly`, `file_type`, `list_dir`, `current_dir`, `temp_dir`, `create_temp_file`, `create_temp_dir`, `walk(root) -> Result<List<WalkEntry>, int>`, `error_message`; structs `FileMetadata`, `WalkEntry`; open-mode constants `open_read`/`open_write`/`open_append`/`open_create`/`open_truncate`/`open_exclusive`/`open_secure`; seek constants `seek_begin`/`seek_current`/`seek_end`; streaming `fs.File` (`open(path, mode)`, `open_existing(path)`, `is_open`, `read_chunk(max_bytes)`, `write_bytes`, `write_text`, `flush`, `seek(offset, origin)`, `tell`, `size`, `close`, `Drop`); `open_secure()` and `create_dir*`/`remove_file`/`remove_dir*` use pinned non-reparse traversal on Windows (POSIX ignores the bit as a hint) |
| `import path;` | `is_unc`, `is_absolute`, `drive`, `join`, `join_all`, `normalize` (emits `/`, preserves UNC roots), `absolute`, `dirname`, `basename`, `stem`, `extension`, `with_extension`, `relative` (lexical, not canonicalization) |
| `import glob;` | `matches(pattern, path)`, `glob(pattern)`, `glob_excluding(pattern, excludes)`, `glob_many(patterns, excludes, include_hidden)`; supports `*`, `?`, whole-component `**`, deterministic sorted unique results, hidden policy and one shared traversal cache per request |
| `import io;` | `write_stdout(string) -> bool`, `write_stderr(string) -> bool`; exact bytes, no newline/encoding/shell, empty string is a no-op returning `true`, `false` on failure, per-stream lock shared with `print` |
| `import process;` | `Command` (`new(program)`, `arg`, `args`, `working_directory`, `inherit_environment`, `set_env`, `remove_env`, `set_stdio`, `set_output_file`, `redirect_stdout`, `redirect_stderr`, `spawn`, `run`, `Drop`); `Process` (`wait`, `is_running`, `exit_status`, `terminate`, `write_stdin`, `write_stdin_text`, `close_stdin`, `stdout_text`, `stderr_text`, `stdout_bytes`, `stderr_bytes`, `read_stream_bytes`, `read_stdout_bytes`, `read_stderr_bytes`, `close`, `Drop`); `Output` (`exit_code`, `stdout`, `stderr`); `SpawnError` (`ProgramNotFound`, `PermissionDenied`, `InvalidWorkingDirectory`, `IoError(int)`); `ExitStatus`; `StreamChunk`; free `process.run(&command)`; `current_executable`, `error_message`, `stdio_inherit`/`stdio_pipe`/`stdio_null`/`stdio_stream`, `stream_stdin`/`stream_stdout`/`stream_stderr`. No shell is involved; `run()` sets stdin to null and captures stdout/stderr text; non-zero exit code is `Ok(Output)`; captured output and mode-3 spool backlog are capped at 16 MiB per stream (`nrq_process_stream_truncated` reports truncation); Linux launches via opened-file `open`/`fstat`/`faccessat`/`execveat` |
| `import env;` | `Entry`, `args() -> list.List<string_owned>`, `exists(string)`, `env.var(string) -> result.Result<string_owned, int>` (`Err(203)` when missing; keep qualified), `set(name, value)`, `remove(name)`, `entries()`, `exit(int)` |
| `import math;` | Constants `PI`, `TAU`, `HALF_PI`, `E`, `DEG_TO_RAD`, `RAD_TO_DEG`; `sin`, `cos`, `tan`, `sqrt`, `atan2`, `pow`, `abs`, `floor`, `ceil`, `round`, `fmod`; float32 `sinf`/`cosf`/`tanf`/`sqrtf`/`atan2f`/`powf`/`absf`/`floorf`/`ceilf`; `deg_to_rad`, `rad_to_deg`, `clamp`, `lerp`; `Vec2` (`vec2_new`, `vec2_add`, `vec2_sub`, `vec2_scale`, `vec2_dot`, `vec2_length`, `vec2_normalize`) |
| `import math3d;` | `@repr(C)` `Vec3` (12B), `Vec4` (16B), column-major `Mat4` (64B `float[16]`): `vec3_new`/`zero`/`add`/`sub`/`neg`/`scale`/`dot`/`cross`/`length_sq`/`length`/`normalize`/`lerp`/`distance`, `vec4_new`/`from_vec3`/`dot`/`add`/`scale`/`length`/`normalize`, `mat4_zero`/`identity`/`get`/`set`/`transpose`/`mul`/`mul_vec4`/`translate`/`scale`/`rotate_x`/`rotate_y`/`rotate_z`/`rotate_axis`, `perspective_vk`, `look_at_vk` |
| `import time;` | `now_unix_sec()`, `now_unix_ms()`, `now_unix_us()`, `monotonic_ms()`, `monotonic_us()`, `sleep_ms(int32)`, `sleep_ms_u32(uint32)`, `DateTime.from_unix_ms(int64)`, `format_iso8601(int64 ms)`. In projects depending on `lib/win32`, `import time;` resolves to `lib/win32/time.nrqba` (`Timer`: `create`, `tick_seconds`, `tick_ms`, `elapsed_seconds`, `frequency`, `reset`) |
| `import random;` | `random.Rng` (`from_seed`, `from_entropy`, `new`, `with_stream`, `next_u32`, `next_u64`, `next_int(int64, int64)`, `range(int, int)`, `next_float`, `next_double`, `next_float_range`, `next_bool(double prob)`, `shuffle_ints`, `shuffle`); `splitmix64(uint64)` |
| `import terminal;` | `terminal.Terminal` (`new`, `is_tty`, `is_raw_mode`, `enable_raw_mode`, `disable_raw_mode`, `write_ansi`, `clear_screen`, `move_cursor`, `set_fg_rgb`, `set_bg_rgb`, `reset_style`, `hide_cursor`, `show_cursor`, `flush`, `poll_key`), `terminal.KeyEvent` (`is_present`, `is_key_down`, `key_code`, `character`, `modifiers`) |
| `import option;` | `option.Option<T>` (`Some(T)`, `None`), `option_unwrap_or<T>` (payload or fallback) |
| `import result;` | `result.Result<T, E>` (`Ok(T)`, `Err(E)`), `result.ok(v)`, `result.err(e)` (compiler-handled builtins), `result_unwrap_or<T, E>`, `.is_ok()`, `.is_err()`, `.unwrap()` |
| `import hash;` | `HashDigest`, `digest_hex`, `digest_bytes`, `digest_length`, `digest_hex_length`, `digest_compare`, `digest_matches_hex`, `hex_encode`, `hex_decode`; `Sha256Context`/`Sha512Context` (`create`, `reset`, `update`, `update_string`, `update_byte`, `finalize`); module functions `sha256(bytes)`, `sha256_string(string)`, `sha256_file(path)`, `sha512(bytes)`, `sha512_string(string)`, `sha512_file(path)` plus `_with_buffer` file variants; SHA-256 uses native `uint32` state, schedule and rounds (320-byte buffers), digest stored in `uint64[8]` low bits |
| `import compression;` | `Crc32` (`create`, `reset`, `update_byte`, `update`, `finalize`), `crc32(bytes)`, `inflate(data)`, `inflate_with_limit(data, max)`, `deflate(data)`, `gzip_compress(data)`, `gzip_decompress(data)`, `gzip_decompress_with_limit(data, max)`, `gzip_compress_file`, `gzip_compress_file_with_buffer`, `gzip_decompress_file`, `gzip_decompress_file_with_limit`, `DEFAULT_MAX_OUTPUT`, and error constants `ERR_INVALID_ARGUMENT`/`ERR_TRUNCATED`/`ERR_MALFORMED`/`ERR_CHECKSUM`/`ERR_LIMIT`/`ERR_IO`; file helpers reject same-path source/destination with `ERR_INVALID_ARGUMENT`, empty source writes one complete empty GZIP member, and `gzip_decompress_file_with_limit` checks the `fs.write_bytes` count (`ERR_IO` on mismatch) |
| `import archive;` | `ArchiveEntry`, `ArchiveInfo`, `ExtractOptions` (`default_extract_options`), `ArchiveReader` (`create`, `open`, `from_bytes`, `format`, `entry_count`, `entry_at`, `names`, `contains`, `info`, `read_entry`, `extract_to`), `ArchiveWriter` (`create_zip`, `create_tar`, `format`, `entry_count`, `exists`, `add_directory`, `add_directory_with_time`, `add_file`, `add_file_with_time`, `add_file_with_options`, `add_file_from_path`, `add_fs_file`, `to_bytes`, `write_to_file`, `write_new_file`), free `open_archive`, `open_archive_bytes`, `list_archive_bytes`, `list_archive_file`, `extract_archive_bytes`, `extract_archive_file`, `canonical_entry_name`, `is_safe_entry_name`; `FORMAT_*`, `METHOD_*`, `ENTRY_*`, `ERR_*` constants; extraction opens targets through `fs.open_secure()` on Windows, reserves `nrqba_archive_backup` (`ERR_UNSAFE_PATH`), and uses destination-local `backup_<n>.tmp` overwrite backups/rollback (`ERR_EXISTS`/`ERR_IO`) |
| `import json;` | `JsonDocument` (`create`, `parse(input)`, `parse_with_depth`, `parse_file(path)`, `root`, `set_root`, `stringify`, `stringify_node`, `stringify_pretty`, `try_stringify`; node builders `make_null`/`bool`/`number`/`int`/`string`/`array`/`object`, `array_push`, `object_set`; queries `kind`, `is_null`/`is_bool`/`is_number`/`is_integer`/`is_string`/`is_array`/`is_object`, `as_bool`/`as_number`/`as_int`/`as_string`, `len`, `get`, `has_key`, `object_remove`, `at`, `key_at`, `value_at`, `first_child_of`, `next_sibling_of`, `entry_key`), `JsonError`, `JSON_*`, `JSON_DEFAULT_MAX_DEPTH`; open-addressing object key index with `prev_sibling`, duplicate keys last value/first position, builder rejects cycles/already-attached children |
| `import tomlsupport;` | `TomlDocument` (`create`, `parse`, `parse_with_depth`, `parse_file`, `load_file`, `load_file_with_depth`, `root`, `set_root`, `find_key`, `insert_key`, `table_set`, `table_remove`, `get`, `has_key`, `kind`, `is_*`, `as_*`, `len`, `at`, `key_at`, `stringify`, `try_stringify`; builders `make_string`/`integer`/`float`/`bool`/`datetime_text`/`array`/`aot_array`/`table`), `TomlError`, `TomlFileError`, `TomlDiagnostic`, `TomlLookup<T>`, `TomlSection`, `TomlDateTime`, `root_section`, `section`, accessors `optional_string`/`optional_integer`/`optional_float`/`optional_bool`/`optional_datetime`/`optional_array`/`optional_array_of_tables`/`optional_table` and `require_string`/`require_integer`/`require_float`/`require_bool`/`require_datetime`/`require_array`/`require_array_of_tables`/`require_table`, `diagnostic_code_name`, `TOML_*`; **`import toml;` no longer exists**; tables keep an open-addressing key index with stale-slot validation and builder cycle/self-attach rejection |
| `import text_codec;` | `valid_utf8`, `sanitize_utf8`, `valid_sequence_length`, `hex_value`, `is_digit`, `append_byte`, `append_utf8_codepoint`, `append_hex4`, `append_hex8` |
| `import net;` | `NetError`, `Ipv4`, `Ipv6`, `IpAddress`, `SocketAddress`, `ResolvedAddress`, `UdpDatagram`, `parse_ipv4`, `format_ipv4`, `parse_ipv6`, `format_ipv6`, `parse_ip`, `format_ip`, `parse_socket_address`, `resolve`, `resolve_family`, `error_name`, `error_detail`, `tcp_connect`, `tcp_connect_timeout`; `TcpStream` (`connect`, `is_open`, `set_read_timeout`, `set_write_timeout`, `read`, `read_with_timeout`, `write`, `write_with_timeout`, `write_text`, `into_raw`, `close`), `TcpListener` (`bind`, `local_port`, `is_open`, `accept`, `close`), `UdpSocket` (`open`, `bind`, `local_port`, `send_to`, `send_text_to`, `receive_from`, `close`); all operations are blocking, with no socket cancellation API |
| `import tls;` | `TlsError`, `ClientConfig` (`default_config`, `custom_ca_config`), `TlsStream` (`connect`, `connect_default`, `is_open`, `set_read_timeout`, `set_write_timeout`, `read`, `read_with_timeout`, `write`, `write_with_timeout`, `write_text`, `into_raw`, `close`), `is_supported`, `error_name`, `error_detail`; certificate verification is always enabled (Windows Schannel, Linux OpenSSL; macOS unsupported) |
| `import url;` | `UrlError`, `Url`, `parse`, `format`, `clone`, `resolve`, `from_parts`, `percent_encode`, `percent_encode_path`, `percent_encode_query`, `percent_decode`, `default_scheme_port`, `default_port`, `effective_port`, `is_valid_host`, `error_name` |
| `import http;` | `HttpError`, `Headers` (`create`, `count`, `name_at`, `value_at`, `add`, `set`, `has`, `get`, `clone`, `is_valid_header_name`, `is_valid_header_value`), `Request` (`create`, `clone_target`, `body_size`, `copy_body`, `body_file_length`, `open_body_file`, `set_header`, `add_header`, `has_header`, `header_value`, `header_count`, `header_name_at`, `header_value_at`, `set_body_text`, `set_body_bytes`, `set_body_file`, `add_query`, `set_follow_redirects`, `set_max_redirects`, `set_limits`, `set_timeouts`, `is_supported_method`), `Client` (`create`, `create_with_custom_ca`, `send`), `Response` (`is_success`, `is_redirect`, `header`, `has_header`, `text`, `length`), `HttpStream` (`open`, `open_with_client`, `read_chunk`, `read_all`, `status_code`, `reason_phrase`, `headers_copy`, `header_count`, `header_name_at`, `header_value_at`, `header`, `content_length_value`, `is_chunked`, `bytes_received`, `is_complete`, `final_url_text`, `redirects_followed`, `finish`), `DownloadResult` (`is_success`, `header`, `download_to_file`, `upload_file`), free `send`, `get`, `post_text`, `open`, `open_with_client`, `download_to_file`, `upload_file`, `bytes_to_text` |
| `import font;` | Links native `nirqoba_font` via `lib/std/font/Nirqoba.toml`: `Font` (`load_file(path)`, `load_bytes(&bytes)`, `line_metrics`, `measure_text`, `rasterize_glyph`, `bake_ascii_atlas`, `render_text_rgba`, `destroy`, `Drop`), value structs `FontMetrics`, `TextMetrics`, `GlyphBitmap`, `BakedGlyph`, `FontAtlas`, `TextBitmap`, helpers `atlas_glyph`, `text_bitmap_to_argb`; `load_file`/`load_bytes`/`bake_ascii_atlas` return `Result<..., string_owned>` |
| `import image;` | Links native `nirqoba_image` via `lib/std/image/Nirqoba.toml`: `Image` (`load_file(path)`, `load_bytes(&bytes)`, `from_rgba`, `width`, `height`, `channels`, `rgba_bytes`, `byte_at`, `get_pixel_rgba`, `get_pixel_argb`, `to_argb_pixels`); `load_file`/`load_bytes`/`from_rgba` return `Result<Image, string_owned>` (`from_rgba` API change in `1.089-psi`; handle the result) |

**Built-in intrinsics & namespaces needing no `import`:** `print(x)`, `input()`, `sizeof(T)`, `alignof(T)`, `type_name(T)`, `is_integer_type`/`is_unsigned_type`/`is_float_type`/`is_bool_type`/`is_pointer_type`/`is_array_type`/`is_struct_type`/`is_enum_type`, `static_assert(cond[, "message"])`, `math.sqrt`/`abs`/`floor`/`ceil`/`sin`/`cos` intrinsics, `time.now()`, `system.exit(int)`, built-in `file.read_text(path) -> string` (borrowed process-lifetime; use `file.read_text_owned(path) -> string_owned` for owned text), `file.write_text`/`append_text`/`exists`, `memory.owned_array<T>`, `memory.array_view<T>`, `memory.allocate<T>`, `memory.deallocate`, `drop.in_place<T>`, `gc.collect()`, `result.ok(v)`/`result.err(e)`, `channel.*`, `launch`, `task_scope`, `await`, `task.configure`, `task.set_priority`, `task.priority`, `task.set_current_priority`.

**Native concurrency builtins (no `import`, V2):**
- `thread.spawn(fn() -> void { ... })` / `thread.spawn(fn(value: int) -> void { ... }, n)`, `thread.join`, `thread.detach`, `thread.is_finished`, `thread.id`, `thread.current_id`, `thread.hardware_concurrency`, `thread.sleep_ms`, `thread.yield`, `thread.live_count`.
- `mutex.create`, `mutex.lock`, `mutex.try_lock`, `mutex.lock_for`, `mutex.unlock`, `mutex.is_locked`, `mutex.destroy` (exclusive, non-recursive, owner-checked).
- `rwlock.create`, `rwlock.read_lock`, `rwlock.try_read_lock`, `rwlock.read_lock_for`, `rwlock.write_lock`, `rwlock.try_write_lock`, `rwlock.write_lock_for`, `rwlock.read_unlock`, `rwlock.write_unlock`, `rwlock.destroy` (writer-preferring, non-recursive).
- `condvar.create`, `condvar.wait(cond, mutex)`, `condvar.wait_for(cond, mutex, ms)`, `condvar.notify_one`, `condvar.notify_all`, `condvar.destroy` (spurious wakeups are permitted — re-check the predicate in a loop).
- `sem.create(permits)`, `sem.acquire`, `sem.try_acquire`, `sem.acquire_for`, `sem.release`, `sem.count`, `sem.destroy`; `barrier.create`, `barrier.wait`, `barrier.parties`, `barrier.destroy` (reusable); `once.create`, `once.enter`, `once.is_done`, `once.finish`, `once.destroy`.
- `atomic.load`, `atomic.store`, `atomic.exchange`, `atomic.compare_exchange`, `atomic.fetch_add`, `atomic.fetch_sub`, `atomic.fetch_and`, `atomic.fetch_or`, `atomic.fetch_xor`, `atomic.is_lock_free`, `atomic.fence` (1/2/4/8-byte aligned integer/char only; orderings `0` relaxed, `1` consume, `2` acquire, `3` release, `4` acq_rel, `5` seq_cst).
- `future.complete`, `future.fail`, `future.cancel`, `future.wait`, `future.get`, `future.is_ready`, `future.status`, `future.error`, `future.live_count`, `future.then` (statuses `0` pending, `1` completed, `2` failed, `3` cancelled; one continuation — a new `then` replaces the previous one).
- `cancel.create`, `cancel.cancel`, `cancel.is_cancelled`, `cancel.wait`, `cancel.on_cancel`, `cancel.destroy`, `cancel.live_count`.
- `group.create`, `group.add`, `group.wait`, `group.cancel`, `group.count`, `group.destroy`.

Every concurrency handle is an explicit opaque token: join/detach or destroy it yourself (joins/detaches/destroys on retired or wrong-owner handles are runtime fatal errors). No shell is ever involved in process, filesystem, DNS, socket, TLS, URL or HTTP APIs — pass argv separately.

---

## 4. Win32 Native App & 2D Engine Quick Map (`lib/win32/`)

Add `win32 = { path = "<path>/lib/win32" }` under `[dependencies]` in `Nirqoba.toml` (auto-links `user32`, `kernel32`, `gdi32`, `winmm`). Call the exports unqualified after `import ...;`; keep `module.name` only to disambiguate. See SYNTAX_GUIDELINES.md 19.15 for the compact reference and Part 19 for the full API.

| Import | Key Types & Functions |
|---|---|
| `import types;` | `HWND`, `HDC`, `HINSTANCE`, `UINT`, `DWORD`, `WORD`, `BOOL`, `LONG`, `WPARAM`, `LPARAM`, `LRESULT`, `LPCSTR`, `LPVOID`, `WNDPROC`, `@repr(C)` `POINT` (8B), `RECT` (16B), `BITMAPINFOHEADER` (40B), `BITMAPINFO` (44B), `MSG` (48B), `WNDCLASSEXA` (80B), `WM_*`, `PM_REMOVE`, `GWLP_USERDATA`, `BI_RGB`, `DIB_RGB_COLORS`, `SRCCOPY`, `COLORONCOLOR`, `HALFTONE` |
| `import user32;` | `GetModuleHandleA`, `RegisterClassExA`, `UnregisterClassA`, `CreateWindowExA`, `DestroyWindow`, `ShowWindow`, `PeekMessageA`, `TranslateMessage`, `DispatchMessageA`, `DefWindowProcA`, `PostMessageA`, `SendMessageA`, `PostQuitMessage`, `GetWindowLongPtrA`, `SetWindowLongPtrA`, `GetAsyncKeyState`, `GetDC`, `ReleaseDC`, `GetClientRect`, `VK_*`, `is_key_down(int32)` |
| `import kernel32;` | `QueryPerformanceCounter`, `QueryPerformanceFrequency` |
| `import gdi32;` | `SetDIBitsToDevice`, `SetStretchBltMode`, `StretchDIBits` |
| `import audio;` | `PlaySoundA`, `SND_FILENAME`, `SND_ASYNC`, `SND_NODEFAULT`, `SND_LOOP`, `play_sound(string)`, `play_sound_loop(string)`, `stop_sound()` |
| `import time;` | `time.Timer` (`create`, `tick_seconds`, `tick_ms`, `elapsed_seconds`, `frequency`, `reset`) |
| `import graphics;` | `graphics.PixelBuffer` (`create`, `pack_rgb`, `pack_argb`, `clear`, `set_pixel`, `get_pixel`, `fill_rect`, `draw_circle`, `fill_gradient`, `blit_alpha`, `data`, `data_mut`, `resize`, `present`, `present_scaled`, `present_rect`, `width`, `height`, `pixel_count`), `blend_argb_pixel` |
| `import win32;` | `win32.window_proc`, `win32.NativeWindow` (`create`, `is_valid`, `handle`, `show`, `destroy`, `request_close`, `poll_events`, `mouse_x`, `mouse_y`, `is_mouse_down`, `post_mouse_move`, `post_mouse_button`) |
| `import win32_vulkan;` | `VK_KHR_SURFACE_EXTENSION_NAME`, `VK_KHR_WIN32_SURFACE_EXTENSION_NAME`, `VK_KHR_SWAPCHAIN_EXTENSION_NAME`, `VkWin32SurfaceCreateInfoKHR` (40B), `PFN_vkCreateWin32SurfaceKHR`, `load_create_win32_surface`, `create_win32_surface_hwnd`, `create_win32_surface` |

---

## 5. Vulkan 3D Foundation Quick Map (`lib/vulkan/`)

Add both `win32 = { path = "<path>/lib/win32" }` and `vulkan = { path = "<path>/lib/vulkan" }` under `[dependencies]` in `Nirqoba.toml` (auto-links `vulkan-1` using `%VULKAN_SDK%\Lib` or the bundled `lib/vulkan/vulkan-1.lib`). See SYNTAX_GUIDELINES.md 19.17 and Part 19 for the full API.

| Import | Key Types & Functions |
|---|---|
| `import vulkan_types;` | Scalar aliases (`VkResult`, `VkBool32`, `VkFlags`, `VkDeviceSize`, `VkStructureType`, `CStr`), 20 `ptr void` handles (`VkInstance`, `VkPhysicalDevice`, `VkDevice`, `VkQueue`, `VkCommandBuffer`, `VkSurfaceKHR`, `VkSwapchainKHR`, `VkImage`, `VkImageView`, `VkShaderModule`, `VkPipelineLayout`, `VkRenderPass`, `VkPipeline`, `VkFramebuffer`, `VkCommandPool`, `VkSemaphore`, `VkFence`, etc.), `vk_make_api_version`, `VK_WAIT_INFINITE`, `VK_*` constants, 46 `@repr(C)` structs (`VkApplicationInfo` 48B, `VkInstanceCreateInfo` 64B, `VkSwapchainCreateInfoKHR` 104B, `VkGraphicsPipelineCreateInfo` 144B, etc.) |
| `import vulkan;` | `vkGetInstanceProcAddr`, `vkGetDeviceProcAddr`, `PFN_*` typedefs, `VulkanGlobal` (`load`, `is_valid`, `create_instance`), `VulkanInstance` (`load`, `is_complete`, `pick_physical_device`, `find_graphics_present_queue_family`, `create_device`, `destroy_surface`, `destroy`), `VulkanDevice` (`load`, `is_complete`, `wait_idle`, `get_queue`, `acquire_next_image`, `queue_submit`, `queue_present`, command pool/buffer & sync helpers, `destroy`) |
| `import swapchain;` | `clamp_u32`, `choose_surface_format`, `Swapchain` (`create`, `is_valid`, `handle`, `format`, `width`, `height`, `image_count`, `image_view`, `destroy`) |
| `import pipeline;` | `load_shader_module` (loads binary `.spv` files via `read_bytes`), `create_color_render_pass`, `GraphicsPipeline` (`create`, `is_valid`, `handle`, `layout`, `destroy`), `create_framebuffers`, `destroy_framebuffers` |

Key Vulkan rules:
- Copy cached `vk_dev.pfn_*` function-pointer fields to a local `let` variable before calling (`let vulkan.PFN_vkCmdDraw fn_draw = vk_dev.pfn_cmd_draw; fn_draw(...);`).
- Use `shader_module:` (not `module:`) in `VkPipelineShaderStageCreateInfo`, annotate null handles with `@Nullable`, and destroy handles in reverse creation order after `vk_dev.wait_idle()`.

---

## 6. Agent Verification Workflow

When a shell and the `nirqoba` compiler are available (`nirqoba --version` reports `Nirqoba version 1.1-stable`):

1. **Fast syntax & semantic check (with Rust-style `= help:` hints):**
   ```powershell
   nirqoba check path/to/file.nrqba --debug
   nirqoba check path/to/file.nrqba --warnings=high
   ```
   `check` accepts `--emit=ast` or `--emit=tir` only. Unknown warning codes or an empty token are usage errors (`NRQ5002`).
2. **Compile and execute (single file or `Nirqoba.toml` project):**
   ```powershell
   nirqoba run path/to/file.nrqba
   nirqoba run path/to/file.nrqba --link-lib user32 --link-lib gdi32
   nirqoba run path/to/file.nrqba -O2 -- --flag value
   ```
   `run` always emits and runs an executable; arguments after the file are forwarded, and `--` separates compiler options from program arguments.
3. **Verify CDMM cleanup and runtime safety with the development runtime:**
   ```powershell
   nirqoba run path/to/file.nrqba --debug-enabled
   ```
4. **Inspect automated CDMM memory choices or struct layout:**
   ```powershell
   nirqoba build path/to/file.nrqba --inspect-cdmm
   nirqoba build path/to/file.nrqba --emit=layout
   ```
5. **Build with LLVM debug metadata (`!dbg`, `DICompileUnit`, `DISubprogram`):**
   ```powershell
   nirqoba build path/to/file.nrqba --debug -O0 -o app_debug.exe
   ```
6. **Warnings, targets and project tests:**
   ```powershell
   nirqoba build path/to/file.nrqba --warnings=high,+NRQ4003,-NRQ4001
   nirqoba build path/to/file.nrqba --warning-level=medium
   nirqoba build path/to/file.nrqba --no-warnings
   nirqoba build path/to/file.nrqba --warning-confirm=never
   nirqoba build path/to/file.nrqba --target-profile=explicit --target-triple <triple>
   nirqoba test -- --verbose
   nirqoba help warnings
   ```
   `--target-triple` is the alias of `--target`; warning flags apply to `build`, `run`, `check` and `test`. `test` takes no source file and requires `Nirqoba.toml`; `new` takes only a project directory. `nirqoba help <command>` is authoritative for each command's flags.

**Exit codes:** `0` success; `1` compilation/linking failure; `2` invalid CLI usage; `3` input/file I/O error; `4` environment/toolchain error; `5` user aborted at a High-severity warning prompt (user-requested cancellation, not a source error).

If any error occurs, look up the exact `NRQxxxx` code in [SYNTAX_GUIDELINES.md Part 21](SYNTAX_GUIDELINES.md#part-21), cross-check working examples in [Part 22](SYNTAX_GUIDELINES.md#part-22), and use the platform, validation and release engineering reference in [NIRQOBA_DOCUMENTATION_FOR_AGENTS.md](NIRQOBA_DOCUMENTATION_FOR_AGENTS.md) (see **Release, Platform and Surface Contract** and **Part VIII — Platform, Validation and Release Engineering**).
