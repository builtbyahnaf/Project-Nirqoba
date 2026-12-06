# AGENTS.md — Writing Correct Nirqoba Code (`0.991-prerelease`)

> **Drop-In Companion:** Pair this file with [SYNTAX_GUIDELINES.md](SYNTAX_GUIDELINES.md) (complete 14,800+ line reference with EBNF grammar, stdlib APIs, diagnostics, and compiler-verified examples). Together, these two files are self-contained: drop both into any AI coding agent or project workspace to generate 100% valid Nirqoba `0.991-prerelease` code.

---

## 1. Non-Negotiable Core Rules (Read First)

Follow these 15 hard rules on **every** `.nrqba` file you generate. Violating any of them causes an immediate compile error:

1. **File extension is always `.nrqba`** — never `.nrq`, `.nq`, or `.nrb` (`NRQ5007`).
2. **Return type comes BEFORE `function`** — write `int function add(int a, int b)`, `public void function run()`, `async int function fetch()`. **Never** write `fn add(a: int) -> int` or `function add(a: int)`.
3. **Variable type comes BEFORE the variable name** — write `let int x = 5;`, `var string_owned s = "" + "hi";`, or inferred `let x = 5;`, `var count = 0;`. **Never** write `let x: int = 5;` or `let mut x = 5;`.
4. **Closure parameters are the ONE exception that use `name: Type`** — write `fn (x: int) -> int { return x + 1; }` or `|x: int| -> int { return x + 1; }` or `|| -> int { return 0; }`. Function types are `fn(int, int) -> int`.
5. **`register` comes BEFORE `let` / `var`** — write `register let base = 40;`, `register var i = 0;`. **Never** write `var register int i = 0;`. Never take `&` of a `register` binding or capture it in an escaping closure.
6. **Zero implicit numeric conversions** — always cast explicitly with `as` (`x as double`, `1.5 as float`, `42 as int32`, `7 as int4`, `(0 - 1) as t1`, `ch as int`). Use canonical `0.963+` names (`int`, `int8`..`int64`, `uint`, `uint8`..`uint64`, `float`, `double`, `float16`, `int4`, `uint4`, `int12`, `int24`, `t1`), not legacy `i32`/`f64`.
7. **Pointers use prefix `ptr T`**, not `T*` or `&T` — write `var ptr int p = &x;`, `borrow ptr List<T> xs`, `borrow mut ptr List<T> xs`, `owned ptr T items`.
8. **Parentheses are mandatory on `if`, `while`, `for`, `switch`** — `if (x > 0) { ... }`, `while (i < n) { ... }`, `switch (v) { ... }`. **`match` omits parentheses**: `match val { ... }`.
9. **Semicolons terminate all statements and expression initializers** — including `let x = match v { ... };` and `let x = attempt f() fetch_error { ... };`.
10. **Implicit `self` in `class` and `impl` methods** — do **not** declare `self` in the parameter list. Write `public int function current() { return self.value; }` and `void function drop() { ... }`.
11. **Standard collections use module functions, not dot methods** —
    - `import list;` -> `list.List<T>`, `list.list_new<T>(cap)`, `list.list_push<T>(&xs, v)`, `list.list_get<T>(&xs, i)`, `list.list_set<T>(&xs, i, v)`, `list.list_len<T>(&xs)`, `list.list_clear<T>(&xs)`, `list.list_get_checked<T>(&xs, i)`.
    - `import hashmap;` -> `hashmap.HashMap<K, V>`, `hashmap.map_new<K, V>(cap)`, `hashmap.map_put<K, V>(&m, k, hash, v)`, `hashmap.map_get<K, V>(&m, k, hash)`, `hashmap.map_contains<K, V>(&m, k, hash)`, `hashmap.map_remove<K, V>(&m, k, hash)`, `hashmap.hash_int(k)`, `hashmap.hash_text(s)`, `hashmap.hash_owned_text(&s)`.
    - `import set;` -> `set.Set<T>`, `set.set_new<T>(cap)`, `set.set_add<T>(&s, v, hash)`, `set.set_contains<T>(&s, v, hash)`, `set.set_remove<T>(&s, v, hash)`.
12. **No `try`/`catch` exceptions** — use `Result<T, E>` (`import result; result.ok(v)` / `result.err(e)`), `Option<T>` (`import option; option.Option<T>.Some(v)` / `option.Option<T>.None`), postfix `?`, or `attempt ... fetch_error { error_type E1 OR E2: fallback v; };`.
13. **Use `interface` + `impl`, not `trait`** — `trait` is reserved post-1.0 (`NRQ3036`). Write `interface Foo { ... }` and `impl Foo for Bar { ... }`. Standard operator traits (`Add`, `Sub`, `Eq`) and `Drop` are implemented via `impl Add for T`, `impl Drop for T`.
14. **Entry point `main` takes zero parameters** — write `int function main() { return 0; }` or `void function main() { }`. Read CLI arguments and environment variables via `import env;`: `env.args()`, `env.var("KEY")`, `env.exit(code)`.
15. **`string` is borrowed; `string_owned` is owned** — functions creating new strings return `string_owned`; `"" + borrowed` creates an owned copy. Pass owned collections/strings by `borrow ptr` when the caller must retain ownership.

---

## 2. Canonical Templates (Copy & Adapt)

### 2.1 Minimal Program & CLI Arguments
```nirqoba
import env;
import list;
import string;

int function main() {
    var list.List<string_owned> argv = env.args();
    var int i = 0;
    while (i < list.list_len<string_owned>(&argv)) {
        print(string.at(&argv, i));
        i += 1;
    }
    return 0;
}
```

### 2.2 Encapsulated Class with `static` Constructor
```nirqoba
class Counter {
    private int count;

    public static Counter function new(int start) {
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

### 2.4 Error Handling (`Result`, `?`, and `attempt ... fetch_error`)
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

### 2.6 C FFI (`extern "C"` & `@repr(C)`)
```nirqoba
@repr(C)
struct Vec2C {
    public float x;
    public float y;
}

extern "C" int32 function printf(ptr byte fmt, ...);
```

---

## 3. Standard Library Quick Map (`lib/std/`)

| Import | Key Types & Functions |
|---|---|
| `import list;` | `list.List<T>`, `list_new<T>`, `list_push<T>`, `list_get<T>`, `list_set<T>`, `list_len<T>`, `list_capacity<T>`, `list_is_empty<T>`, `list_clear<T>`, `list_get_checked<T>`, `list_index_of<T>` |
| `import hashmap;` | `hashmap.HashMap<K, V>`, `map_new<K, V>`, `map_put<K, V>`, `map_get<K, V>`, `map_contains<K, V>`, `map_get_or<K, V>`, `map_remove<K, V>`, `map_len<K, V>`, `hash_int`, `hash_bool`, `hash_text`, `hash_owned_text` |
| `import set;` | `set.Set<T>`, `set_new<T>`, `set_add<T>`, `set_contains<T>`, `set_remove<T>`, `set_len<T>` |
| `import text_map;` | `text_map_put<V>`, `text_map_get<V>`, `text_map_contains<V>`, `text_map_get_or<V>`, `text_map_len<V>` |
| `import string;` | `split`, `join`, `at`, `to_lower`, `to_upper`, `starts_with`, `ends_with`, `replace`, `code_points`, `code_points_owned` |
| `import file;` | `file.File` (`Drop`), `file.Metadata`, `open`, `remove`, `rename`, `mkdir`, `list_dir`, `list_dir_count`, `list_dir_entry`, `metadata`, `size_of`, `modified_time_of` |
| `import env;` | `env.args() -> list.List<string_owned>`, `env.var(string) -> result.Result<string_owned, int>`, `env.exit(int)` |
| `import option;` | `option.Option<T>` (`Some(T)`, `None`), `option_unwrap_or<T>` |
| `import result;` | `result.Result<T, E>` (`Ok(T)`, `Err(E)`), `result.ok(v)`, `result.err(e)`, `result_unwrap_or<T, E>`, `.is_ok()`, `.is_err()`, `.unwrap()` |

Built-in intrinsics needing **no `import`**: `print(x)`, `input()`, `sizeof(T)`, `math.sqrt/abs/floor/ceil/sin/cos`, `time.now()`, `system.exit(int)`, `file.read_text/write_text/append_text/exists`, `memory.owned_array<T>`, `memory.array_view<T>`, `memory.allocate<T>`, `memory.deallocate`, `drop.in_place<T>`, `gc.collect()`.

---

## 4. Agent Verification Workflow

When a shell and `nirqoba` compiler are available:

1. **Fast syntax & semantic check (with Rust-style `= help:` hints):**
   ```powershell
   nirqoba check path/to/file.nrqba --debug
   ```
2. **Compile and execute:**
   ```powershell
   nirqoba run path/to/file.nrqba
   ```
3. **Inspect automated CDMM memory choices or struct layout:**
   ```powershell
   nirqoba build path/to/file.nrqba --inspect-cdmm
   nirqoba build path/to/file.nrqba --emit=layout
   ```
4. **Build with LLVM debug metadata (`!dbg`, `DICompileUnit`, `DISubprogram`):**
   ```powershell
   nirqoba build path/to/file.nrqba --debug -O0 -o app_debug.exe
   ```

If any error occurs, look up the exact `NRQxxxx` code in [SYNTAX_GUIDELINES.md — Part 21](SYNTAX_GUIDELINES.md#part-21) and cross-check working examples in [Part 22](SYNTAX_GUIDELINES.md#part-22).
