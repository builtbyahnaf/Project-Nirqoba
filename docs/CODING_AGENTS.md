# CODING_AGENTS.md: Writing Correct Nirqoba Code (`1.0-stable`)

> **Drop-In Companion:** Pair this file with [SYNTAX_GUIDELINES.md](SYNTAX_GUIDELINES.md) (complete 15,000+ line reference with EBNF grammar, stdlib, Win32 & Vulkan APIs, diagnostics, and compiler-verified examples). For graphics APIs, see [win32-api-reference.md](win32-api-reference.md) and [vulkan-reference.md](vulkan-reference.md). For process, environment, filesystem, path and glob APIs, see [system-programming.md](system-programming.md). For explicit stdout/stderr writes and one-shot process execution (`process.run`, `Output`, `SpawnError`), see [io.md](io.md). For TOML and JSON parsing, document models and serialization, see [serialization.md](serialization.md). For SHA-256/SHA-512 hashing, incremental and streaming APIs, digest utilities and security limits, see [hashing.md](hashing.md). For ZIP/TAR archive reading, writing and defensive extraction, see [archive.md](archive.md). For CRC-32, DEFLATE and GZIP compression APIs, see [compression.md](compression.md). For unqualified, selective and aliased import resolution, see [imports.md](imports.md). Together with `SYNTAX_GUIDELINES.md`, these docs are self-contained for generating 100% valid Nirqoba `1.0-stable` code. For the 1.0-stable compiler, runtime, standard library, memory model, diagnostics, tests and release process itself, use [NIRQOBA_DOCUMENTATION_FOR_AGENTS.md](NIRQOBA_DOCUMENTATION_FOR_AGENTS.md) (post-1.0 V2 development is documented separately when V2 is ready).

---

## 1. Non-Negotiable Core Rules (Read First)

Follow these 21 hard rules on **every** `.nrqba` file you generate. Violating any of them causes an immediate compile error:

1. **File extension is always `.nrqba`.** Never use `.nrq`, `.nq`, or `.nrb` (`NRQ5007`).
2. **Return type comes BEFORE `function`.** Write `int function add(int a, int b)`, `public void function run()`, `async int function fetch()`. Inside `class` bodies, both `public int function next()` and `public function next() -> int` are valid. **Never** write `fn add(a: int) -> int` at top level.
3. **Variable type comes BEFORE the variable name.** Write `let int x = 5;`, `var string_owned s = "" + "hi";`, or inferred `let x = 5;`, `var count = 0;`. **Never** write `let x: int = 5;` or `let mut x = 5;`.
4. **Closure parameters are the ONE exception that use `name: Type`.** Write `fn (x: int) -> int { return x + 1; }` or `|x: int| -> int { return x + 1; }` or `|| -> int { return 0; }`. Function types are `fn(int, int) -> int`; C function pointers are `ptr fn(int, int) -> int`.
5. **`register` comes BEFORE `let` / `var`.** Write `register let base = 40;`, `register var i = 0;`. **Never** write `var register int i = 0;`. Never take `&` of a `register` binding or capture it in an escaping closure.
6. **Zero implicit numeric conversions.** Always cast explicitly with `as` (`x as double`, `1.5 as float`, `42 as int32`, `7 as int4`, `(0 - 1) as t1`, `ch as int`). Use canonical `0.963+` names (`int`, `int8`..`int64`, `uint`, `uint8`..`uint64`, `float`, `double`, `float16`, `int4`, `uint4`, `int12`, `int24`, `t1`), not legacy `i32`/`f64`. Note that integer literals default to `int` (64-bit), so arithmetic with `int32`/`uint32` requires matching casts like `(0 as int32) - h`.
7. **Pointers use prefix `ptr T` (not `T*` or `&T`).** Write `var ptr int p = &x;`, `borrow ptr List<T> xs`, `borrow mut ptr List<T> xs`, `owned ptr T items`.
8. **Null-initialized local pointers require `@Nullable`.** Write `@Nullable var ptr void raw = nullptr;`. Use `nullptr` (never `null` or `NULL`).
9. **Opaque `ptr void` handles are unowned FFI pointers.** Win32 handles (`HWND`, `HDC`, `HINSTANCE`, `LPVOID`) alias `ptr void`, travel as trivial unowned values, and never trigger `memory.deallocate`. Raw `ptr T` arguments convert implicitly to `ptr void` on `extern "C"` calls.
10. **Parentheses are mandatory on `if`, `while`, `for`, `switch`.** Write `if (x > 0) { ... }`, `while (i < n) { ... }`, `switch (v) { ... }`. **`match` omits parentheses**: `match val { ... }`.
11. **Use `switch` for multi-statement ADT branching; use `match` for value expressions.**
    - Expression: `let int v = match r { Result.Ok(x) => x, Result.Err(e) => 0 };`
    - Statement block: `switch (r) { case Result.Ok(int x): { print(x); } case Result.Err(int e): { return 1; } }` (use bare `Result.Ok` / `Result.Err` in `case` patterns, not `result.Result.Ok`).
12. **Semicolons terminate all statements and expression initializers**, including `let x = match v { ... };` and `let x = attempt f() fetch_error { ... };`.
13. **Implicit `self` in `class` and `impl` methods.** Do **not** declare `self` in the parameter list. Write `public int function current() { return self.value; }` and `void function drop() { ... }`.
14. **Cross-module access, import aliasing & namespaced libraries:** Structs, classes, and type aliases are module-qualified: write `geom.Point { x: 1, y: 2 }`, `alpha.Token::new(1)` (or `alpha.Token.new(1)`), and `types.HWND`.
    - Alias any path/module import per file via `import "sub/file1" as gfxlib;` (`gfxlib.CustomGfxAPI.getHardwareData()`). Aliasing replaces the default stem in that file (`file1.*` triggers `NRQ3011`) and disambiguates same-stem files (`import "dir_a/util" as util_a; import "dir_b/util" as util_b;`). Duplicate aliases emit `NRQ3032`; `private` access still emits `NRQ3030`.
    - Companion library stem collisions resolve as `<dir>_<stem>` (e.g., `import vulkan_types;` -> `lib/vulkan/types.nrqba`, `import win32_vulkan;` -> `lib/win32/vulkan.nrqba`).
15. **Standard collections use module functions, not dot methods:**
    - `import list;` -> `list.List<T>`, `list.list_new<T>(cap)`, `list.list_push<T>(&xs, v)`, `list.list_get<T>(&xs, i)`, `list.list_set<T>(&xs, i, v)`, `list.list_len<T>(&xs)`, `list.list_clear<T>(&xs)`, `list.list_get_checked<T>(&xs, i)`.
    - `import hashmap;` -> `hashmap.HashMap<K, V>`, `hashmap.map_new<K, V>(cap)`, `hashmap.map_put<K, V>(&m, k, hash, v)`, `hashmap.map_get<K, V>(&m, k, hash)`, `hashmap.map_contains<K, V>(&m, k, hash)`, `hashmap.map_remove<K, V>(&m, k, hash)`, `hashmap.hash_int(k)`, `hashmap.hash_text(s)`, `hashmap.hash_owned_text(&s)`.
    - `import set;` -> `set.Set<T>`, `set.set_new<T>(cap)`, `set.set_add<T>(&s, v, hash)`, `set.set_contains<T>(&s, v, hash)`, `set.set_remove<T>(&s, v, hash)`.
16. **Pass owning structs/classes (`List<T>`, `PixelBuffer`) by `borrow ptr` when reusing across frames.** Write `buffer.blit_alpha(&sprite, x, y);` and `list.list_len<uint8>(&buf)`. Rebinding an immutable `switch` payload to a local `var` before taking `&` satisfies borrow mutability checks.
17. **No `try`/`catch` exceptions.** Use `Result<T, E>` (`import result; result.ok(v)` / `result.err(e)`), `Option<T>` (`import option; option.Option<T>.Some(v)` / `option.Option<T>.None`), explicit `propagate expr` (Result or Option, with optional `impl Into<Target> for Source { Target function into(); }` conversion), postfix `?` (exact-type Result only), or `attempt ... fetch_error { error_type E1 OR E2: fallback v; };`.
18. **Use `interface` + `impl`, not `trait`.** `trait` is reserved post-1.0 (`NRQ3036`). Write `interface Foo { ... }` and `impl Foo for Bar { ... }`. Standard operator traits (`Add`, `Sub`, `Eq`) and `Drop` are implemented via `impl Add for T`, `impl Drop for T`.
19. **Entry point `main` takes zero parameters.** Write `int function main() { return 0; }` or `void function main() { }`. Read CLI arguments and environment variables via `import env;`: `env.args()`, `env.var("KEY")`, `env.exit(code)`.
20. **FFI calling conventions & string escapes:** Annotate Win32 FFI declarations with `extern "C" __stdcall` (or `extern "stdcall"` / `extern "system"`) and C variadics with `extern "C" __cdecl` (never combine `__stdcall` with `...`). String and char literals support `\e` (`0x1B`) and `\xNN` two-digit hex escapes for ANSI/VT sequences.
21. **String `+` requires two strings; `file.read_text` returns `string`.** Writing `"" + int_val` is rejected (`NRQ3015`: operator `'+'` requires numeric operands when either side is non-string; there is no implicit `int -> string` coercion). Serialize integers to ASCII digit bytes via `list.List<uint8>` + `fs.write_bytes` (or format via `extern "C" __cdecl` `snprintf`). Built-in `file.read_text(path)` returns a borrowed process-lifetime `string` (not `string_owned`); use `file.read_text_owned(path)` for `string_owned` or `fs.read_bytes(path)` for owned byte buffers.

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

### 2.7 Binary Asset Loading (`fs.read_bytes`) + `switch` on `Result`
```nirqoba
import fs;
import list;
import result;

int function main() {
    let result.Result<list.List<uint8>, int> loaded = fs.read_bytes("assets/sprite.bin");
    switch (loaded) {
        case Result.Ok(list.List<uint8> bytes): {
            var list.List<uint8> buf = bytes;
            print(list.list_len<uint8>(&buf));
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
    var win32.NativeWindow window = win32.NativeWindow.create(
        "AppClass", "Nirqoba 2D", 800 as int32, 600 as int32, true
    );
    if (!window.is_valid()) { return 1; }

    var time.Timer timer = time.Timer.create();
    var graphics.PixelBuffer screen = graphics.PixelBuffer.create(800 as int32, 600 as int32);
    var graphics.PixelBuffer sprite = graphics.PixelBuffer.create(16 as int32, 16 as int32);
    sprite.clear(graphics.PixelBuffer.pack_argb(180 as uint32, 255 as uint32, 80 as uint32, 40 as uint32));

    audio.play_sound("assets/start.wav");

    var double t = 0.0;
    while (window.poll_events()) {
        t = t + timer.tick_seconds();
        if (user32.is_key_down(user32.VK_ESCAPE)) { window.request_close(); }
        screen.fill_gradient((t * 60.0) as uint32);
        let int bob = (math.sin(t * 4.0) * 12.0) as int;
        screen.blit_alpha(&sprite, window.mouse_x() as int, (window.mouse_y() as int) + bob);
        screen.present(window.handle());
    }
    audio.stop_sound();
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

---

## 3. Standard Library Quick Map (`lib/std/`)

| Import | Key Types & Functions |
|---|---|
| `import list;` | `list.List<T>`, `list_new<T>`, `list_push<T>`, `list_get<T>`, `list_set<T>`, `list_len<T>`, `list_capacity<T>`, `list_is_empty<T>`, `list_clear<T>`, `list_get_checked<T>`, `list_index_of<T>` |
| `import hashmap;` | `hashmap.HashMap<K, V>`, `map_new<K, V>`, `map_put<K, V>`, `map_get<K, V>`, `map_contains<K, V>`, `map_get_or<K, V>`, `map_remove<K, V>`, `map_len<K, V>`, `hash_int`, `hash_bool`, `hash_text`, `hash_owned_text` |
| `import set;` | `set.Set<T>`, `set_new<T>`, `set_add<T>`, `set_contains<T>`, `set_remove<T>`, `set_len<T>` |
| `import hash;` | `HashDigest`, `digest_hex`, `digest_bytes`, `digest_length`, `digest_hex_length`, `digest_compare`, `digest_matches_hex`, `hex_encode`, `hex_decode`, `Sha256Context`/`Sha512Context`, `sha256`/`sha512` (bytes or string), `sha256_file`/`sha512_file` with buffer variants |
| `import text_map;` | `text_map_put<V>`, `text_map_get<V>`, `text_map_contains<V>`, `text_map_get_or<V>`, `text_map_len<V>` |
| `import string;` | `split`, `join`, `at`, `to_lower`, `to_upper`, `starts_with`, `ends_with`, `replace`, `code_points`, `code_points_owned` |
| `import file;` | `file.File` (`Drop`), `file.Metadata`, `open`, `remove`, `rename`, `mkdir`, `list_dir`, `list_dir_count`, `list_dir_entry`, `metadata`, `size_of`, `modified_time_of` |
| `import fs;` | `fs.read_bytes`, `write_bytes`, `read_text`, `write_text`, `append_text`, `append_bytes`, `exists`, `file_size`, `is_file`, `is_dir`, `create_dir`, `create_dir_all`, `remove_file`, `remove_dir`, `remove_dir_all`, `rename`, `copy_file(src, dst, overwrite)`, `move_file(src, dst, overwrite)`, `metadata`, `modified_time_ms`, `set_readonly`, `file_type`, `list_dir`, `current_dir`, `temp_dir`, `create_temp_file`, `create_temp_dir`, `walk`, `error_message`, and streaming `fs.File` (`open`, `open_existing`, `read_chunk`, `write_bytes`, `write_text`, `flush`, `seek`, `tell`, `size`, `close`, `Drop`) |
| `import path;` | `is_unc`, `is_absolute`, `drive`, `join`, `join_all`, `normalize`, `absolute`, `dirname`, `basename`, `stem`, `extension`, `with_extension`, `relative` (lexical, not canonicalization) |
| `import glob;` | `matches(pattern, path)`, `glob(pattern)`, `glob_excluding(pattern, excludes)`, `glob_many(patterns, excludes, include_hidden)`; supports `*`, `?`, whole-component `**`, deterministic sorted unique results, hidden policy and shared traversal cache |
| `import process;` | `Command` (`new`, `arg`, `args`, `working_directory`, `inherit_environment`, `set_env`, `remove_env`, `set_stdio`, `spawn`), `Process` (`wait`, `is_running`, `exit_status`, `terminate`, `write_stdin`, `write_stdin_text`, `close_stdin`, `stdout_text`, `stderr_text`, `stdout_bytes`, `stderr_bytes`, `close`), `ExitStatus`, `current_executable`, `error_message`, `stdio_inherit`/`stdio_pipe`/`stdio_null`, `stream_stdin`/`stream_stdout`/`stream_stderr` |
| `import math;` | `PI`, `TAU`, `HALF_PI`, `E`, `sin`, `cos`, `tan`, `sqrt`, `atan2`, `pow`, `abs`, `floor`, `ceil`, `round`, `fmod`, float32 `sinf`/`cosf`/`tanf`/`sqrtf`/`atan2f`/`powf`/`absf`/`floorf`/`ceilf`, `deg_to_rad`, `rad_to_deg`, `clamp`, `lerp`, `Vec2` (`vec2_new`, `vec2_add`, `vec2_sub`, `vec2_scale`, `vec2_dot`, `vec2_length`, `vec2_normalize`) |
| `import math3d;` | `@repr(C)` `Vec3` (12B), `Vec4` (16B), column-major `Mat4` (64B `float[16]`): `vec3_new`/`zero`/`add`/`sub`/`neg`/`scale`/`dot`/`cross`/`length`/`normalize`/`lerp`/`distance`, `vec4_new`/`from_vec3`/`dot`/`add`/`scale`/`length`/`normalize`, `mat4_zero`/`identity`/`get`/`set`/`transpose`/`mul`/`mul_vec4`/`translate`/`scale`/`rotate_x`/`rotate_y`/`rotate_z`/`rotate_axis`, `perspective_vk`, `look_at_vk` |
| `import env;` | `Entry`, `args() -> list.List<string_owned>`, `exists(string)`, `var(string) -> result.Result<string_owned, int>` (`Err(203)` when missing), `set(name, value)`, `remove(name)`, `entries()`, `exit(int)` |
| `import time;` | `time.sleep_ms(int32)` (synchronous blocking OS sleep; in projects depending on `lib/win32`, `import time;` resolves to `lib/win32/time.nrqba` `Timer`) |
| `import random;` | `random.Rng` (`new(uint64)`, `with_stream(uint64, uint64)`, `next_u32()`, `next_u64()`, `next_int()`, `range(int, int)`, `next_double()`, `next_bool()`) |
| `import terminal;` | `terminal.Terminal` (`new`, `is_tty`, `is_raw_mode`, `enable_raw_mode`, `disable_raw_mode`, `write_ansi`, `clear_screen`, `move_cursor`, `set_fg_rgb`, `set_bg_rgb`, `reset_style`, `hide_cursor`, `show_cursor`, `flush`, `poll_key`), `terminal.KeyEvent` (`is_present`, `is_key_down`, `key_code`, `character`, `modifiers`) |
| `import option;` | `option.Option<T>` (`Some(T)`, `None`), `option_unwrap_or<T>` |
| `import result;` | `result.Result<T, E>` (`Ok(T)`, `Err(E)`), `result.ok(v)`, `result.err(e)`, `result_unwrap_or<T, E>`, `.is_ok()`, `.is_err()`, `.unwrap()` |

Built-in intrinsics needing **no `import`**: `print(x)`, `input()`, `sizeof(T)`, `math.sqrt/abs/floor/ceil/sin/cos`, `time.now()`, `system.exit(int)`, `file.read_text(path) -> string` (borrowed process-lifetime; use `file.read_text_owned(path) -> string_owned` for owned text), `file.write_text/append_text/exists`, `memory.owned_array<T>`, `memory.array_view<T>`, `memory.allocate<T>`, `memory.deallocate`, `drop.in_place<T>`, `gc.collect()`.

---

## 4. Win32 Native App & 2D Engine Quick Map (`lib/win32/`)

Add `win32 = { path = "<path>/lib/win32" }` under `[dependencies]` in `Nirqoba.toml` (auto-links `user32`, `kernel32`, `gdi32`, `winmm`):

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

See [win32-api-reference.md](win32-api-reference.md) for full `@repr(C)` layouts and signatures.

---

## 5. Vulkan 3D Foundation Quick Map (`lib/vulkan/`)

Add both `win32 = { path = "<path>/lib/win32" }` and `vulkan = { path = "<path>/lib/vulkan" }` under `[dependencies]` in `Nirqoba.toml` (auto-links `vulkan-1` using `%VULKAN_SDK%\Lib` or the bundled `lib/vulkan/vulkan-1.lib`):

| Import | Key Types & Functions |
|---|---|
| `import vulkan_types;` | Scalar aliases (`VkResult`, `VkBool32`, `VkFlags`, `VkDeviceSize`, `VkStructureType`, `CStr`), 20 `ptr void` handles (`VkInstance`, `VkPhysicalDevice`, `VkDevice`, `VkQueue`, `VkCommandBuffer`, `VkSurfaceKHR`, `VkSwapchainKHR`, `VkImage`, `VkImageView`, `VkShaderModule`, `VkPipelineLayout`, `VkRenderPass`, `VkPipeline`, `VkFramebuffer`, `VkCommandPool`, `VkSemaphore`, `VkFence`, etc.), `vk_make_api_version`, `VK_WAIT_INFINITE`, `VK_*` constants, 46 `@repr(C)` structs (`VkApplicationInfo` 48B, `VkInstanceCreateInfo` 64B, `VkSwapchainCreateInfoKHR` 104B, `VkGraphicsPipelineCreateInfo` 144B, etc.) |
| `import vulkan;` | `vkGetInstanceProcAddr`, `vkGetDeviceProcAddr`, `PFN_*` typedefs, `VulkanGlobal` (`load`, `is_valid`, `create_instance`), `VulkanInstance` (`load`, `is_complete`, `pick_physical_device`, `find_graphics_present_queue_family`, `create_device`, `destroy_surface`, `destroy`), `VulkanDevice` (`load`, `is_complete`, `wait_idle`, `get_queue`, `acquire_next_image`, `queue_submit`, `queue_present`, command pool/buffer & sync helpers, `destroy`) |
| `import swapchain;` | `clamp_u32`, `choose_surface_format`, `Swapchain` (`create`, `is_valid`, `handle`, `format`, `width`, `height`, `image_count`, `image_view`, `destroy`) |
| `import pipeline;` | `load_shader_module`, `create_color_render_pass`, `GraphicsPipeline` (`create`, `is_valid`, `handle`, `layout`, `destroy`), `create_framebuffers`, `destroy_framebuffers` |

Key Vulkan rules:
- Copy cached `vk_dev.pfn_*` function-pointer fields to a local `let` variable before calling (`let vulkan.PFN_vkCmdDraw fn_draw = vk_dev.pfn_cmd_draw; fn_draw(...);`).
- Use `shader_module:` (not `module:`) in `VkPipelineShaderStageCreateInfo`, annotate null handles with `@Nullable`, and destroy handles in reverse creation order after `vk_dev.wait_idle()`. See [vulkan-reference.md](vulkan-reference.md).

---

## 6. Agent Verification Workflow

When a shell and `nirqoba` compiler are available:

1. **Fast syntax & semantic check (with Rust-style `= help:` hints):**
   ```powershell
   nirqoba check path/to/file.nrqba --debug
   ```
2. **Compile and execute (single file or `Nirqoba.toml` project):**
   ```powershell
   nirqoba run path/to/file.nrqba
   nirqoba run path/to/win32_file.nrqba --link-lib user32 --link-lib gdi32
   ```
3. **Verify CDMM cleanup and runtime safety with development runtime:**
   ```powershell
   nirqoba run --debug-enabled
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

If any error occurs, look up the exact `NRQxxxx` code in [SYNTAX_GUIDELINES.md (Part 21)](SYNTAX_GUIDELINES.md#part-21), cross-check working examples in [Part 22](SYNTAX_GUIDELINES.md#part-22), or see [win32-game-engine.md](win32-game-engine.md), [win32-api-reference.md](win32-api-reference.md), and [vulkan-reference.md](vulkan-reference.md) for graphics and native API workflows.
