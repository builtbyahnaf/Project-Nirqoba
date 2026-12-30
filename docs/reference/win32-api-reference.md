# Win32 API Reference for Nirqoba (`0.996-prerelease`)

This reference documents every Nirqoba binding, `@repr(C)` layout, constant, and CDMM-safe wrapper in [lib/win32/](../lib/win32/). All signatures and byte layouts target Windows x64 (`x86_64-pc-windows-msvc`).

> **Companion Guides:**
> - Task-focused 2D engine walkthrough: [win32-game-engine.md](win32-game-engine.md)
> - Hardware-accelerated Vulkan 1.x 3D API reference: [vulkan-reference.md](vulkan-reference.md)
> - Complete Nirqoba syntax & FFI rules: [SYNTAX_GUIDELINES.md](SYNTAX_GUIDELINES.md)

---

## 1. Setup & Linking

### 1.1 Project Manifest (`Nirqoba.toml`)

[lib/win32/Nirqoba.toml](../lib/win32/Nirqoba.toml) configures the `win32` library package and its native Windows import libraries:

```toml
[package]
name = "win32"
version = "0.995.0"

[lib]
name = "win32"
path = "window.nrqba"

[build]
link_libs = ["user32", "kernel32", "gdi32", "winmm"]
```

Add `win32` to `[dependencies]` in your application's `Nirqoba.toml`. Nirqoba aggregates and deduplicates `link_libs` across all transitive path dependencies automatically:

```toml
[package]
name = "my_win32_app"
version = "0.1.0"

[bin]
name = "my_win32_app"
path = "src/main.nrqba"

[dependencies]
win32 = { path = "../path/to/lib/win32" }
```

### 1.2 Standalone CLI Linking

When building or running a standalone `.nrqba` file outside a `Nirqoba.toml` project, pass the Windows libraries you call on the command line:

```powershell
nirqoba run app.nrqba --link-lib user32 --link-lib kernel32 --link-lib gdi32 --link-lib winmm
```

### 1.3 Module Resolution & Import Aliasing

- **Search order:** Importer's directory -> `--module-path <dir>` / project dependency directories -> `lib/std/`, `lib/std/collections/`, `lib/win32/`, and `lib/vulkan/` (with automatic fallback to `<exe_dir>/../lib/` for installed toolchains).
- **Namespaced `<dir>_<stem>` resolution:** When a companion library shares a stem with another library, import it using `<dir>_<stem>`. Specifically, [lib/win32/vulkan.nrqba](../lib/win32/vulkan.nrqba) is imported as `import win32_vulkan;` (distinct from `import vulkan;` which loads [lib/vulkan/loader.nrqba](../lib/vulkan/loader.nrqba)).
- **Optional path import aliasing:** You can bind any local or subdirectory module to an alias using `import "path/to/mod" as alias;`, which replaces the default filename stem in that importing file and prevents module-name collisions.

### 1.4 Available Modules in `lib/win32/`

| Import | File | Purpose |
|---|---|---|
| `import types;` | [lib/win32/types.nrqba](../lib/win32/types.nrqba) | Win32 x64 type aliases, window/GDI constants, `@repr(C)` structs |
| `import user32;` | [lib/win32/user32.nrqba](../lib/win32/user32.nrqba) | `user32.dll` window/message/DC/input bindings, `VK_*`, `is_key_down` |
| `import kernel32;` | [lib/win32/kernel32.nrqba](../lib/win32/kernel32.nrqba) | `kernel32.dll` `QueryPerformanceCounter`, `QueryPerformanceFrequency` |
| `import time;` | [lib/win32/time.nrqba](../lib/win32/time.nrqba) | High-resolution QPC/QPF `Timer` class |
| `import gdi32;` | [lib/win32/gdi32.nrqba](../lib/win32/gdi32.nrqba) | `gdi32.dll` `SetDIBitsToDevice`, `SetStretchBltMode`, `StretchDIBits` |
| `import graphics;` | [lib/win32/graphics.nrqba](../lib/win32/graphics.nrqba) | `PixelBuffer` 32-bit ARGB framebuffer, software 2D rasterizers, GDI blitting |
| `import audio;` | [lib/win32/audio.nrqba](../lib/win32/audio.nrqba) | `winmm.dll` `PlaySoundA` flags and WAV playback helpers |
| `import win32;` | [lib/win32/window.nrqba](../lib/win32/window.nrqba) | `window_proc` callback and `NativeWindow` class |
| `import win32_vulkan;` | [lib/win32/vulkan.nrqba](../lib/win32/vulkan.nrqba) | `VK_KHR_win32_surface` struct, loader, and `VkSurfaceKHR` bridge |

---

## 2. ABI, Calling Conventions & CDMM Interop Rules

1. **Calling-convention annotations (`__stdcall` vs `__cdecl`):**
   - Win32 system DLLs (`user32.dll`, `kernel32.dll`, `gdi32.dll`, `winmm.dll`) use `extern "C" __stdcall` (or `extern "stdcall"` / `extern "system"`). Both declarations and call sites emit matching calling-convention attributes (`x86_stdcallcc` on x86, Win64 ABI on x64).
   - Variadic C functions (`...`) require caller-cleanup such as `extern "C" __cdecl` and forbid `__stdcall`.
2. **Opaque `ptr void` handles:**
   - Handles such as `HWND`, `HDC`, `HINSTANCE`, `HICON`, `HCURSOR`, `HBRUSH`, `HMENU`, and `LPVOID` are type aliases to `ptr void`.
   - CDMM treats unqualified `ptr void` as an unowned FFI handle: it passes by value without ownership transfer or automatic `memory.deallocate` on scope exit.
   - Any typed pointer `ptr T` converts implicitly to `ptr void` in `extern "C"` calls.
3. **`@Nullable` local pointers and `nullptr`:**
   - Local pointer or handle variables initialized with `nullptr` must carry `@Nullable`: `@Nullable var types.HWND h = nullptr;`.
   - Compare handles against `nullptr` (`if (hwnd == nullptr) { ... }`).
4. **`@repr(C)` visibility placement:**
   - Struct visibility modifiers (`public` / `private`) are accepted either before `@repr(C)` (`public @repr(C) struct POINT { ... }`) or after `@repr(C)` (`@repr(C) public struct RECT { ... }`).
5. **String coercion & explicit integer casts:**
   - Nirqoba `string` literals and values coerce to `types.LPCSTR` (`ptr byte`) on `...A` Win32 ANSI calls.
   - Unsuffixed integer literals have type `int` (64-bit signed). Always cast literals explicitly when passing `int32`, `uint32`, `int16`, or `types.DWORD` arguments (`800 as int32`, `0 as types.DWORD`).

---

## 3. Module `types` ([lib/win32/types.nrqba](../lib/win32/types.nrqba))

```nirqoba
import types;
```

### 3.1 Primitive & Handle Type Aliases

| Nirqoba Type | Underlying Definition | Size (x64) | Notes |
|---|---|---|---|
| `types.HWND` | `ptr void` | 8 B | Window handle (unowned FFI handle) |
| `types.HDC` | `ptr void` | 8 B | GDI device context handle |
| `types.HINSTANCE` | `ptr void` | 8 B | Module/application instance handle |
| `types.HICON` | `ptr void` | 8 B | Icon handle |
| `types.HCURSOR` | `ptr void` | 8 B | Cursor handle |
| `types.HBRUSH` | `ptr void` | 8 B | Brush handle |
| `types.HMENU` | `ptr void` | 8 B | Menu handle |
| `types.LPVOID` | `ptr void` | 8 B | Untyped pointer |
| `types.LPCSTR` | `ptr byte` | 8 B | Null-terminated ANSI C string pointer |
| `types.UINT` | `uint32` | 4 B | Unsigned 32-bit integer |
| `types.DWORD` | `uint32` | 4 B | Unsigned 32-bit double word |
| `types.BOOL` | `int32` | 4 B | Win32 boolean (`0` = FALSE, nonzero = TRUE) |
| `types.LONG` | `int32` | 4 B | Signed 32-bit integer |
| `types.WORD` | `uint16` | 2 B | Unsigned 16-bit word |
| `types.ATOM` | `uint16` | 2 B | Window class atom (`0` on failure) |
| `types.WPARAM` | `uint64` | 8 B | Message parameter (unsigned pointer-width) |
| `types.LPARAM` | `int64` | 8 B | Message parameter (signed pointer-width) |
| `types.LRESULT` | `int64` | 8 B | Window procedure return value |
| `types.WNDPROC` | `ptr fn(ptr void, uint32, uint64, int64) -> int64` | 8 B | C function pointer matching `WindowProc` |

### 3.2 Window Class, Style, Message & GDI Constants

| Category | Constant | Type | Value |
|---|---|---|---|
| **Class styles** | `CS_VREDRAW` | `uint32` | `0x0001` |
| | `CS_HREDRAW` | `uint32` | `0x0002` |
| **Window styles / pos** | `WS_OVERLAPPEDWINDOW` | `uint32` | `0x00CF0000` |
| | `CW_USEDEFAULT` | `int32` | `-2147483648` |
| **ShowWindow commands** | `SW_HIDE` | `int32` | `0` |
| | `SW_SHOWNORMAL` | `int32` | `1` |
| | `SW_SHOW` | `int32` | `5` |
| **PeekMessage flags** | `PM_NOREMOVE` | `uint32` | `0x0000` |
| | `PM_REMOVE` | `uint32` | `0x0001` |
| **Window messages** | `WM_CREATE` | `uint32` | `0x0001` |
| | `WM_DESTROY` | `uint32` | `0x0002` |
| | `WM_CLOSE` | `uint32` | `0x0010` |
| | `WM_QUIT` | `uint32` | `0x0012` |
| | `WM_MOUSEMOVE` | `uint32` | `0x0200` |
| | `WM_LBUTTONDOWN` | `uint32` | `0x0201` |
| | `WM_LBUTTONUP` | `uint32` | `0x0202` |
| | `WM_RBUTTONDOWN` | `uint32` | `0x0204` |
| | `WM_RBUTTONUP` | `uint32` | `0x0205` |
| **Window user data** | `GWLP_USERDATA` | `int32` | `-21` |
| **GDI constants** | `BI_RGB` | `uint32` | `0` |
| | `DIB_RGB_COLORS` | `uint32` | `0` |
| | `SRCCOPY` | `uint32` | `0x00CC0020` |
| | `COLORONCOLOR` | `int32` | `3` |
| | `HALFTONE` | `int32` | `4` |

### 3.3 `@repr(C)` Structures (Exact x64 ABI Layout)

#### `types.POINT` (8 bytes, align 4)
```nirqoba
public @repr(C) struct POINT {
    public LONG x;
    public LONG y;
}
```

#### `types.RECT` (16 bytes, align 4)
```nirqoba
@repr(C)
public struct RECT {
    public LONG left;
    public LONG top;
    public LONG right;
    public LONG bottom;
}
```

#### `types.BITMAPINFOHEADER` (40 bytes, align 4)
Use a negative `biHeight` (`-height`) for top-down row order matching `PixelBuffer` indexing.
```nirqoba
public @repr(C) struct BITMAPINFOHEADER {
    public DWORD biSize;          // offset 0  (4B) - set to sizeof(types.BITMAPINFOHEADER) as DWORD
    public LONG biWidth;          // offset 4  (4B)
    public LONG biHeight;         // offset 8  (4B) - negative = top-down DIB
    public WORD biPlanes;         // offset 12 (2B)
    public WORD biBitCount;       // offset 14 (2B)
    public DWORD biCompression;   // offset 16 (4B)
    public DWORD biSizeImage;     // offset 20 (4B)
    public LONG biXPelsPerMeter;  // offset 24 (4B)
    public LONG biYPelsPerMeter;  // offset 28 (4B)
    public DWORD biClrUsed;       // offset 32 (4B)
    public DWORD biClrImportant;  // offset 36 (4B) -> 40 bytes total
}
```

#### `types.BITMAPINFO` (44 bytes, align 4)
```nirqoba
public @repr(C) struct BITMAPINFO {
    public BITMAPINFOHEADER bmiHeader;
    public DWORD bmiColors;
}
```

#### `types.MSG` (48 bytes, align 8)
Includes 4 bytes of internal alignment padding after `message` and 4 bytes of tail padding after `pt`:
```nirqoba
public @repr(C) struct MSG {
    public HWND hwnd;       // offset 0  (8B)
    public UINT message;    // offset 8  (4B) + 4B padding
    public WPARAM wParam;   // offset 16 (8B)
    public LPARAM lParam;   // offset 24 (8B)
    public DWORD time;      // offset 32 (4B)
    public POINT pt;        // offset 36 (8B) + 4B tail padding -> 48 bytes total
}
```

#### `types.WNDCLASSEXA` (80 bytes, align 8)
```nirqoba
public @repr(C) struct WNDCLASSEXA {
    public UINT cbSize;            // offset 0  (4B) - set to sizeof(types.WNDCLASSEXA) as UINT
    public UINT style;             // offset 4  (4B)
    public WNDPROC lpfnWndProc;    // offset 8  (8B)
    public int32 cbClsExtra;       // offset 16 (4B)
    public int32 cbWndExtra;       // offset 20 (4B)
    public HINSTANCE hInstance;    // offset 24 (8B)
    public HICON hIcon;            // offset 32 (8B)
    public HCURSOR hCursor;        // offset 40 (8B)
    public HBRUSH hbrBackground;   // offset 48 (8B)
    public LPCSTR lpszMenuName;    // offset 56 (8B)
    public LPCSTR lpszClassName;   // offset 64 (8B)
    public HICON hIconSm;          // offset 72 (8B) -> 80 bytes total
}
```

---

## 4. Module `user32` ([lib/win32/user32.nrqba](../lib/win32/user32.nrqba))

```nirqoba
import user32;
```

### 4.1 `extern "C" __stdcall` Bindings

Note: `GetModuleHandleA` originates from `kernel32.dll` and is re-exported under `user32` for convenient window setup (`user32.GetModuleHandleA(nullptr)`).

```nirqoba
public extern "C" __stdcall types.HINSTANCE function GetModuleHandleA(
    types.LPCSTR lpModuleName
);

public extern "C" __stdcall types.ATOM function RegisterClassExA(
    ptr types.WNDCLASSEXA lpwcx
);

public extern "C" __stdcall types.BOOL function UnregisterClassA(
    types.LPCSTR lpClassName,
    types.HINSTANCE hInstance
);

public extern "C" __stdcall types.HWND function CreateWindowExA(
    types.DWORD dwExStyle,
    types.LPCSTR lpClassName,
    types.LPCSTR lpWindowName,
    types.DWORD dwStyle,
    int32 x,
    int32 y,
    int32 nWidth,
    int32 nHeight,
    types.HWND hWndParent,
    types.HMENU hMenu,
    types.HINSTANCE hInstance,
    types.LPVOID lpParam
);

public extern "C" __stdcall types.BOOL function DestroyWindow(types.HWND hWnd);
public extern "C" __stdcall types.BOOL function ShowWindow(types.HWND hWnd, int32 nCmdShow);

public extern "C" __stdcall types.BOOL function PeekMessageA(
    ptr types.MSG lpMsg,
    types.HWND hWnd,
    types.UINT wMsgFilterMin,
    types.UINT wMsgFilterMax,
    types.UINT wRemoveMsg
);

public extern "C" __stdcall types.BOOL function TranslateMessage(ptr types.MSG lpMsg);
public extern "C" __stdcall types.LRESULT function DispatchMessageA(ptr types.MSG lpMsg);

public extern "C" __stdcall types.LRESULT function DefWindowProcA(
    types.HWND hWnd,
    types.UINT msg,
    types.WPARAM wParam,
    types.LPARAM lParam
);

public extern "C" __stdcall types.BOOL function PostMessageA(
    types.HWND hWnd,
    types.UINT msg,
    types.WPARAM wParam,
    types.LPARAM lParam
);

public extern "C" __stdcall types.LRESULT function SendMessageA(
    types.HWND hWnd,
    types.UINT msg,
    types.WPARAM wParam,
    types.LPARAM lParam
);

public extern "C" __stdcall int64 function GetWindowLongPtrA(types.HWND hWnd, int32 nIndex);
public extern "C" __stdcall int64 function SetWindowLongPtrA(types.HWND hWnd, int32 nIndex, int64 dwNewLong);
public extern "C" __stdcall void function PostQuitMessage(int32 nExitCode);
public extern "C" __stdcall int16 function GetAsyncKeyState(int32 vKey);
public extern "C" __stdcall types.HDC function GetDC(types.HWND hWnd);
public extern "C" __stdcall int32 function ReleaseDC(types.HWND hWnd, types.HDC hDC);
public extern "C" __stdcall types.BOOL function GetClientRect(types.HWND hWnd, ptr types.RECT lpRect);
```

### 4.2 Virtual Key Constants & Keyboard Polling

| Constant | Value (`int32`) | Key |
|---|---|---|
| `VK_RETURN` | `0x0D` | Enter |
| `VK_SHIFT` | `0x10` | Shift |
| `VK_CONTROL` | `0x11` | Ctrl |
| `VK_ESCAPE` | `0x1B` | Escape |
| `VK_SPACE` | `0x20` | Spacebar |
| `VK_LEFT` | `0x25` | Left arrow |
| `VK_UP` | `0x26` | Up arrow |
| `VK_RIGHT` | `0x27` | Right arrow |
| `VK_DOWN` | `0x28` | Down arrow |
| `VK_A` | `0x41` | `A` key |
| `VK_D` | `0x44` | `D` key |
| `VK_S` | `0x53` | `S` key |
| `VK_W` | `0x57` | `W` key |

- **`public bool function is_key_down(int32 vk)`**: Calls `GetAsyncKeyState(vk)` and returns `state < (0 as int16)` (testing the high-order bit that indicates the key is currently held down).

---

## 5. Modules `kernel32` & `time` ([kernel32.nrqba](../lib/win32/kernel32.nrqba), [time.nrqba](../lib/win32/time.nrqba))

### 5.1 Module Precedence Note (`lib/win32/time.nrqba` vs `lib/std/time.nrqba`)

When a project lists `win32` in `[dependencies]` (or puts `lib/win32` on `--module-path`), `import time;` resolves to [lib/win32/time.nrqba](../lib/win32/time.nrqba) (`time.Timer`). Standard library synchronous thread sleeping (`time.sleep_ms`) lives in [lib/std/time.nrqba](../lib/std/time.nrqba); if you need OS `Sleep` inside a Win32 project, either import `"path/to/lib/std/time" as std_time;` or declare `extern "C" __stdcall void function Sleep(uint32 ms);`.

### 5.2 `kernel32` Bindings

```nirqoba
import kernel32;

public extern "C" __stdcall types.BOOL function QueryPerformanceCounter(
    ptr int64 lpPerformanceCount
);

public extern "C" __stdcall types.BOOL function QueryPerformanceFrequency(
    ptr int64 lpFrequency
);
```

### 5.3 `time.Timer` Class

```nirqoba
import time;

var time.Timer timer = time.Timer.create();
let double dt_sec = timer.tick_seconds();
let double dt_ms = timer.tick_ms();
let double total_sec = timer.elapsed_seconds();
```

| Member | Signature | Behavior |
|---|---|---|
| `create` | `public static function create() -> Timer` | Queries QPF and initial QPC baseline (`start_ticks`, `last_ticks`). |
| `frequency` | `public function frequency() -> int64` | Returns cached performance counter ticks per second. |
| `reset` | `public function reset() -> void` | Resets both `start_ticks` and `last_ticks` to current QPC value. |
| `tick_seconds` | `public function tick_seconds() -> double` | Advances `last_ticks` and returns elapsed seconds since the previous tick (`0.0` if non-positive). |
| `tick_ms` | `public function tick_ms() -> double` | Calls `tick_seconds() * 1000.0`. |
| `elapsed_seconds` | `public function elapsed_seconds() -> double` | Returns total seconds elapsed since `create()` or `reset()` without advancing `last_ticks`. |

---

## 6. Modules `gdi32` & `graphics` ([gdi32.nrqba](../lib/win32/gdi32.nrqba), [graphics.nrqba](../lib/win32/graphics.nrqba))

### 6.1 `gdi32` Bindings

```nirqoba
import gdi32;

public extern "C" __stdcall int32 function SetDIBitsToDevice(
    types.HDC hdc,
    int32 xDest,
    int32 yDest,
    types.DWORD w,
    types.DWORD h,
    int32 xSrc,
    int32 ySrc,
    types.UINT startScan,
    types.UINT cLines,
    types.LPVOID lpvBits,
    ptr types.BITMAPINFO lpbmi,
    types.UINT colorUse
);

public extern "C" __stdcall int32 function SetStretchBltMode(
    types.HDC hdc,
    int32 mode
);

public extern "C" __stdcall int32 function StretchDIBits(
    types.HDC hdc,
    int32 xDest,
    int32 yDest,
    int32 DestWidth,
    int32 DestHeight,
    int32 xSrc,
    int32 ySrc,
    int32 SrcWidth,
    int32 SrcHeight,
    types.LPVOID lpBits,
    ptr types.BITMAPINFO lpbmi,
    types.UINT iUsage,
    types.DWORD rop
);
```

### 6.2 Module-Level Alpha Helper

- **`public uint32 function blend_argb_pixel(uint32 src, uint32 dst)`**: Computes `((src_c * a) + (dst_c * (255 - a))) / 255` per red/green/blue byte and returns `0xFFRRGGBB`.

### 6.3 `graphics.PixelBuffer` Class

`PixelBuffer` owns a flat row-major 32-bit `0xAARRGGBB` heap buffer (`private owned ptr uint32 pixels`). CDMM frees the previous buffer automatically when `resize()` reassigns `self.pixels` and frees the buffer when `PixelBuffer` leaves scope. Dimensions below `1` are clamped to `1`.

| Method | Signature | Description |
|---|---|---|
| `PixelBuffer.pack_argb` | `static function pack_argb(uint32 a, uint32 r, uint32 g, uint32 b) -> uint32` | Packs 8-bit ARGB channels into `(a << 24) \| (r << 16) \| (g << 8) \| b`. |
| `PixelBuffer.pack_rgb` | `static function pack_rgb(uint32 r, uint32 g, uint32 b) -> uint32` | Packs opaque RGB with alpha `255`. |
| `PixelBuffer.create` | `static function create(int32 width, int32 height) -> PixelBuffer` | Allocates and zero-fills `width * height` pixels. |
| `width` / `height` | `function width() -> int32` / `function height() -> int32` | Returns buffer width or height in pixels. |
| `pixel_count` | `function pixel_count() -> int` | Returns `width * height`. |
| `data` | `borrow self ptr uint32 function data()` | Returns a read-only borrowed pointer to pixel `0` (`self` keeps ownership). |
| `data_mut` | `borrow mut self ptr uint32 function data_mut()` | Returns a mutable borrowed pointer for direct scanline / renderer writes. |
| `clear` | `function clear(uint32 color) -> void` | Fills all pixels with `color`. |
| `set_pixel` | `function set_pixel(int32 x, int32 y, uint32 color) -> void` | Sets pixel `(x, y)` with bounds clipping (out-of-range writes ignored). |
| `get_pixel` | `function get_pixel(int32 x, int32 y) -> uint32` | Reads pixel `(x, y)` (returns `0` when out of bounds). |
| `fill_rect` | `function fill_rect(int32 rx, int32 ry, int32 rw, int32 rh, uint32 color) -> void` | Draws a filled clipped rectangle (`rw <= 0 \|\| rh <= 0` is a no-op). |
| `draw_circle` | `function draw_circle(int32 cx, int32 cy, int32 radius, uint32 color) -> void` | Draws a filled clipped circle (`dx^2 + dy^2 <= r^2`). |
| `fill_gradient` | `function fill_gradient(uint32 phase) -> void` | Writes an animated RGB gradient across the framebuffer. |
| `blit_alpha` | `function blit_alpha(borrow ptr PixelBuffer source, int dest_x, int dest_y) -> void` | Clipped 2D sprite blit with opaque (`a == 255`) fast path and `blend_argb_pixel` for `0 < a < 255`. |
| `resize` | `function resize(int32 new_width, int32 new_height) -> void` | Allocates new zeroed pixel array and deterministically releases the old one via CDMM. |
| `present` | `function present(types.HWND hwnd) -> int32` | 1:1 top-down GDI blit via `GetDC`, `SetDIBitsToDevice`, and `ReleaseDC`. |
| `present_rect` | `function present_rect(types.HWND hwnd, int32 dest_x, int32 dest_y, int32 dest_w, int32 dest_h) -> int32` | Stretches buffer into `(dest_x, dest_y, dest_w, dest_h)` via `SetStretchBltMode(..., COLORONCOLOR)` + `StretchDIBits` (`SRCCOPY`). |
| `present_scaled` | `function present_scaled(types.HWND hwnd) -> int32` | Queries `GetClientRect` and calls `present_rect` to fill the window's current client area. |

Important: Pass sprite buffers by borrow (`screen.blit_alpha(&sprite, x, y);`) so the caller retains ownership of `sprite` across frames.

---

## 7. Module `audio` ([lib/win32/audio.nrqba](../lib/win32/audio.nrqba))

```nirqoba
import audio;
```

- **Constants (`uint32`):** `SND_SYNC` (`0x0000`), `SND_ASYNC` (`0x0001`), `SND_NODEFAULT` (`0x0002`), `SND_LOOP` (`0x0008`), `SND_NOSTOP` (`0x0010`), `SND_FILENAME` (`0x00020000`).
- **FFI Binding:** `public extern "C" __stdcall types.BOOL function PlaySoundA(types.LPCSTR pszSound, types.HINSTANCE hmod, types.DWORD fdwSound);`
- **Helpers:**
  - `audio.play_sound(string path) -> bool`: Asynchronous WAV playback with `SND_FILENAME | SND_ASYNC | SND_NODEFAULT` (never plays the Windows system beep if the file is missing).
  - `audio.play_sound_loop(string path) -> bool`: Continuous looping asynchronous WAV playback (`SND_FILENAME | SND_ASYNC | SND_LOOP | SND_NODEFAULT`).
  - `audio.stop_sound() -> void`: Stops active asynchronous playback (`PlaySoundA(nullptr, nullptr, 0 as types.DWORD)`).

---

## 8. Module `win32` ([lib/win32/window.nrqba](../lib/win32/window.nrqba))

```nirqoba
import win32;
```

### 8.1 `window_proc`

`public types.LRESULT function window_proc(types.HWND hwnd, types.UINT msg, uint64 wparam, int64 lparam)`:

- `WM_MOUSEMOVE` (`0x0200`): Extracts signed 16-bit `x` (`LOWORD`) and `y` (`HIWORD`), preserves current button-down bit from `GetWindowLongPtrA(hwnd, GWLP_USERDATA)`, and stores updated state in `GWLP_USERDATA`.
- `WM_LBUTTONDOWN` (`0x0201`): Updates `GWLP_USERDATA` with `(x, y, true)`.
- `WM_LBUTTONUP` (`0x0202`): Updates `GWLP_USERDATA` with `(x, y, false)`.
- `WM_DESTROY` (`0x0002`): Calls `user32.PostQuitMessage(0 as int32)`.
- All other messages forward to `user32.DefWindowProcA(hwnd, msg, wparam, lparam)`.

Storing packed mouse coordinates in per-HWND `GWLP_USERDATA` avoids raw `self` pointers in OS window slots, making `NativeWindow` safe across struct moves and multi-window applications.

### 8.2 `win32.NativeWindow` Class

| Method | Signature | Description |
|---|---|---|
| `NativeWindow.create` | `static function create(string class_name, string title, int32 width, int32 height, bool visible) -> NativeWindow` | Registers `WNDCLASSEXA` (`CS_HREDRAW \| CS_VREDRAW`, `lpfnWndProc: window_proc`), calls `CreateWindowExA` with `WS_OVERLAPPEDWINDOW` and `CW_USEDEFAULT`, and shows or hides according to `visible`. |
| `is_valid` | `function is_valid() -> bool` | Returns `self.hwnd != nullptr`. |
| `handle` | `function handle() -> types.HWND` | Returns the underlying `HWND`. |
| `show` | `function show() -> void` | Calls `ShowWindow(hwnd, SW_SHOW)`. |
| `destroy` | `function destroy() -> void` | Calls `DestroyWindow(hwnd)`, sets `hwnd = nullptr`, and marks closed. |
| `request_close` | `function request_close() -> void` | Posts `WM_CLOSE`, initiating clean `DestroyWindow` -> `WM_DESTROY` -> `WM_QUIT` teardown. |
| `poll_events` | `function poll_events() -> bool` | Drains `PeekMessageA(..., PM_REMOVE)` via `TranslateMessage` + `DispatchMessageA`, syncs `mx`/`my`/`mouse_down` from `GWLP_USERDATA`, and returns `false` once `WM_QUIT` arrives. |
| `mouse_x` / `mouse_y` | `function mouse_x() -> int32` / `function mouse_y() -> int32` | Returns client mouse coordinates synced by `poll_events()`. |
| `is_mouse_down` | `function is_mouse_down() -> bool` | Returns whether the left mouse button is currently down. |
| `post_mouse_move` | `function post_mouse_move(int32 x, int32 y) -> void` | Posts a synthetic `WM_MOUSEMOVE` message for automated testing. |
| `post_mouse_button` | `function post_mouse_button(bool down, int32 x, int32 y) -> void` | Posts a synthetic `WM_LBUTTONDOWN` (`true`) or `WM_LBUTTONUP` (`false`) at `(x, y)`. |

---

## 9. Module `win32_vulkan` ([lib/win32/vulkan.nrqba](../lib/win32/vulkan.nrqba))

```nirqoba
import win32_vulkan;
```

Bridges `win32.NativeWindow` (`HWND`) directly to Vulkan's `VkSurfaceKHR` via `VK_KHR_win32_surface`:

- **Extension name constants:** `VK_KHR_SURFACE_EXTENSION_NAME` (`"VK_KHR_surface"`), `VK_KHR_WIN32_SURFACE_EXTENSION_NAME` (`"VK_KHR_win32_surface"`), `VK_KHR_SWAPCHAIN_EXTENSION_NAME` (`"VK_KHR_swapchain"`).
- **`VkWin32SurfaceCreateInfoKHR` (40 bytes, align 8):** `@repr(C)` struct containing `sType`, `pNext`, `flags`, `hinstance`, and `hwnd`.
- **`PFN_vkCreateWin32SurfaceKHR`:** `ptr fn(vulkan_types.VkInstance, ptr VkWin32SurfaceCreateInfoKHR, ptr void, ptr vulkan_types.VkSurfaceKHR) -> vulkan_types.VkResult`.
- **Functions:**
  - `load_create_win32_surface(vulkan_types.VkInstance instance) -> PFN_vkCreateWin32SurfaceKHR`
  - `create_win32_surface_hwnd(vulkan_types.VkInstance instance, types.HWND hwnd, borrow mut ptr vulkan_types.VkSurfaceKHR out_surface) -> vulkan_types.VkResult`
  - `create_win32_surface(vulkan_types.VkInstance instance, borrow ptr win32.NativeWindow window, borrow mut ptr vulkan_types.VkSurfaceKHR out_surface) -> vulkan_types.VkResult`

See [vulkan-reference.md](vulkan-reference.md) for the complete Vulkan 3D pipeline guide.

---

## 10. Extending Win32 & Complete Resizable App Example

You can declare additional Win32 functions directly in your module with `extern "C" __stdcall` (passing the corresponding `--link-lib` if outside `user32`/`kernel32`/`gdi32`/`winmm`):

```nirqoba
import types;

extern "C" __stdcall void function Sleep(types.DWORD dwMilliseconds);
extern "C" __stdcall int32 function MessageBoxA(
    types.HWND hWnd,
    types.LPCSTR lpText,
    types.LPCSTR lpCaption,
    types.UINT uType
);
```

### Complete Resizable 2D Software-Rendered App Example

```nirqoba
import math;
import types;
import user32;
import time;
import graphics;
import win32;

int function main() {
    var win32.NativeWindow window = win32.NativeWindow.create(
        "NirqobaWin32Sample",
        "Nirqoba Win32 Reference Demo",
        800 as int32,
        600 as int32,
        true
    );
    if (!window.is_valid()) {
        return 1;
    }

    var time.Timer timer = time.Timer.create();
    var graphics.PixelBuffer screen = graphics.PixelBuffer.create(400 as int32, 300 as int32);
    var graphics.PixelBuffer cursor_sprite = graphics.PixelBuffer.create(24 as int32, 24 as int32);
    cursor_sprite.clear(graphics.PixelBuffer.pack_argb(
        180 as uint32, 255 as uint32, 200 as uint32, 40 as uint32
    ));

    var double elapsed = 0.0;
    while (window.poll_events()) {
        elapsed = elapsed + timer.tick_seconds();
        if (user32.is_key_down(user32.VK_ESCAPE)) {
            window.request_close();
        }

        // Write pixels directly via borrowed mutable pointer, or use helper methods.
        screen.fill_gradient((elapsed * 60.0) as uint32);
        let int bob = (math.sin(elapsed * 4.0) * 16.0) as int;
        let int sx = (window.mouse_x() as int) / 2;
        let int sy = ((window.mouse_y() as int) / 2) + bob;
        screen.blit_alpha(&cursor_sprite, sx - 12, sy - 12);

        // Scales smoothly to fit any window client dimensions.
        screen.present_scaled(window.handle());
    }
    return 0;
}
```
