# Win32 Native Application & 2D Game Engine Guide (`0.996-prerelease`)

> **Full API & 3D References:**
> - Complete Win32 FFI bindings, `@repr(C)` structs & `PixelBuffer` reference: [win32-api-reference.md](win32-api-reference.md)
> - Hardware-accelerated Vulkan 1.x 3D & `win32_vulkan` surface bridge: [vulkan-reference.md](vulkan-reference.md)

This guide documents Nirqoba's native Windows application and 2D game engine foundation introduced across `0.992-prerelease` through `0.996-prerelease`. Every API in this guide compiles directly to native x64 machine code with zero garbage-collector overhead on release paths and deterministic CDMM cleanup for all buffers and assets.

---

## 1. Architecture Overview

| Layer | Modules | Backing System Libraries / Runtime |
|---|---|---|
| **Core Win32 ABI & Types** | [lib/win32/types.nrqba](../lib/win32/types.nrqba) | Exact Windows x64 `@repr(C)` structs (`POINT`, `MSG`, `WNDCLASSEXA`, `BITMAPINFOHEADER`, `BITMAPINFO`), type aliases (`HWND`, `HDC`, `HINSTANCE`, `WNDPROC`, etc.), and message constants |
| **Windowing & Input** | [lib/win32/user32.nrqba](../lib/win32/user32.nrqba), [lib/win32/window.nrqba](../lib/win32/window.nrqba) | `user32.dll`, `kernel32.dll` (`NativeWindow`, `window_proc`, `PeekMessageA`, `GetAsyncKeyState`, `WM_MOUSEMOVE` / `WM_LBUTTONDOWN` / `WM_LBUTTONUP`) |
| **High-Resolution Timing** | [lib/win32/kernel32.nrqba](../lib/win32/kernel32.nrqba), [lib/win32/time.nrqba](../lib/win32/time.nrqba) | `kernel32.dll` (`QueryPerformanceCounter` / `QueryPerformanceFrequency` wrapped in `Timer`) |
| **Software 2D Graphics & GDI** | [lib/win32/gdi32.nrqba](../lib/win32/gdi32.nrqba), [lib/win32/graphics.nrqba](../lib/win32/graphics.nrqba) | `gdi32.dll`, `user32.dll` (CDMM-owned `PixelBuffer`, ARGB `blit_alpha`, `fill_rect`, `draw_circle`, `SetDIBitsToDevice`) |
| **Hardware Audio** | [lib/win32/audio.nrqba](../lib/win32/audio.nrqba) | `winmm.dll` (`PlaySoundA`, `play_sound`, `play_sound_loop`, `stop_sound`) |
| **Game Math & Physics** | [lib/std/math.nrqba](../lib/std/math.nrqba) | `ucrt` / `libm` (`sin`, `cos`, `tan`, `sqrt`, `atan2`, `pow`, `abs`, `floor`, `ceil`, float32 variants, `Vec2`) |
| **Binary Asset Loading** | [lib/std/fs.nrqba](../lib/std/fs.nrqba), [runtime/src/fs.cpp](../runtime/src/fs.cpp) | `nirqoba_runtime.lib` (`nrq_fs_read_bytes`, `fs.read_bytes` -> `Result<List<uint8>, int>`, `fs.write_bytes`, `fs.exists`, `fs.file_size`) |
| **Vulkan Surface Bridge** | [lib/win32/vulkan.nrqba](../lib/win32/vulkan.nrqba) | `VK_KHR_win32_surface` (`VkWin32SurfaceCreateInfoKHR`, `create_win32_surface`) bridging `NativeWindow` to Vulkan |
| **Console / TUI Utilities** | [lib/std/terminal.nrqba](../lib/std/terminal.nrqba), [lib/std/time.nrqba](../lib/std/time.nrqba), [lib/std/random.nrqba](../lib/std/random.nrqba) | Win32 Console API raw mode + ANSI/TrueColor, synchronous `time.sleep_ms`, deterministic `Rng` |

---

## 2. Project Configuration (`Nirqoba.toml`)

`lib/win32/Nirqoba.toml` declares its native link dependencies under `[build]`:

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

When your application manifest depends on `win32`, Nirqoba automatically aggregates `link_libs` and `link_args` from your manifest and all transitive path dependencies:

```toml
[package]
name = "my_2d_game"
version = "0.1.0"

[bin]
name = "my_2d_game"
path = "src/main.nrqba"

[dependencies]
win32 = { path = "../path/to/lib/win32" }
```

For standalone single-file builds outside a `Nirqoba.toml` project, pass system libraries explicitly on the CLI:

```powershell
nirqoba run app.nrqba --link-lib user32 --link-lib gdi32 --link-lib winmm
```

---

## 3. Win32 ABI, Calling Conventions & Opaque Handles

- **Calling-convention annotations:** `extern "C"` accepts `__stdcall`, `__cdecl`, `__fastcall`, `__win64`, `__sysv64`, and `__vectorcall` (as well as string ABI forms `extern "stdcall"`, `extern "cdecl"`, `extern "system"`). Both the LLVM external declaration and every call site emit matching calling conventions (`x86_stdcallcc`, `ccc`, etc.). Variadic (`...`) declarations forbid callee-cleanup conventions such as `__stdcall`.
- **Opaque `ptr void` handles:** Win32 handles (`HWND`, `HDC`, `HINSTANCE`, `HICON`, `HCURSOR`, `HBRUSH`, `HMENU`, `LPVOID`) are type aliases to `ptr void`. Because `void` cannot be allocated by CDMM, unqualified `ptr void` values behave as trivial unowned FFI handles and never emit `memory.deallocate` on scope exit.
- **Exact x64 `@repr(C)` struct sizes** (visibility modifiers `public`/`private` may appear either before or after `@repr(C)`):
  - `types.POINT`: **8 bytes** (align 4)
  - `types.RECT`: **16 bytes** (align 4)
  - `types.BITMAPINFOHEADER`: **40 bytes** (align 4)
  - `types.BITMAPINFO`: **44 bytes** (align 4)
  - `types.MSG`: **48 bytes** (align 8, includes x64 alignment and tail padding)
  - `types.WNDCLASSEXA`: **80 bytes** (align 8)

---

## 4. Windowing, Keyboard & Mouse Input

`NativeWindow` encapsulates a native `HWND` and routes OS messages through `win32.window_proc`:

- `WM_DESTROY` (`0x0002`) invokes `PostQuitMessage(0)`.
- `WM_MOUSEMOVE` (`0x0200`), `WM_LBUTTONDOWN` (`0x0201`), and `WM_LBUTTONUP` (`0x0202`) extract signed 16-bit coordinates via `LOWORD`/`HIWORD` (`x = lparam & 0xFFFF`, `y = (lparam >> 16) & 0xFFFF`) and store packed per-HWND mouse state in `GWLP_USERDATA` (`-21`) via `SetWindowLongPtrA`. This design is multi-window safe and immune to struct moves.
- `window.poll_events() -> bool` drains `PeekMessageA(..., PM_REMOVE)` via `TranslateMessage` and `DispatchMessageA`, synchronizes mouse state, and returns `false` on `WM_QUIT` (`0x0012`).
- Immediate-mode keyboard polling uses `user32.is_key_down(user32.VK_ESCAPE)` (wrapping `GetAsyncKeyState`). Virtual key constants include `VK_ESCAPE`, `VK_SPACE`, `VK_LEFT`, `VK_UP`, `VK_RIGHT`, `VK_DOWN`, `VK_RETURN`, `VK_SHIFT`, `VK_CONTROL`, `VK_W`, `VK_A`, `VK_S`, and `VK_D`.

---

## 5. High-Resolution Timing (`Timer`)

```nirqoba
import time;

var time.Timer timer = time.Timer.create();
let double dt_sec = timer.tick_seconds();
let double dt_ms = timer.tick_ms();
let double total_sec = timer.elapsed_seconds();
```

`Timer` wraps Win32 `QueryPerformanceFrequency` and `QueryPerformanceCounter` with sub-microsecond precision.

---

## 6. Software 2D Rendering (`PixelBuffer` & `blit_alpha`)

`graphics.PixelBuffer` owns a flat heap buffer declared as `private owned ptr uint32 pixels`. CDMM deterministically frees the old backing array on `resize(new_w, new_h)` and frees the final allocation when the `PixelBuffer` leaves scope.

Key methods:
- `PixelBuffer.create(int32 width, int32 height) -> PixelBuffer`
- `PixelBuffer.pack_rgb(uint32 r, uint32 g, uint32 b) -> uint32`
- `PixelBuffer.pack_argb(uint32 a, uint32 r, uint32 g, uint32 b) -> uint32`
- `clear(uint32 color)`, `set_pixel(int32 x, int32 y, uint32 color)`, `get_pixel(int32 x, int32 y) -> uint32`
- `fill_rect(int32 rx, int32 ry, int32 rw, int32 rh, uint32 color)`
- `draw_circle(int32 cx, int32 cy, int32 radius, uint32 color)`
- `fill_gradient(uint32 phase)`
- `blit_alpha(borrow ptr PixelBuffer source, int dest_x, int dest_y)`: clips source and destination rectangles safely against all four viewport edges and blends each pixel using `Result = (Src * A + Dest * (255 - A)) / 255` with opaque (`A == 255`) and transparent (`A == 0`) fast paths.
- `data() -> borrow self ptr uint32` and `data_mut() -> borrow mut self ptr uint32`: borrowed raw pointers to the contiguous row-major 32-bit ARGB backing array for zero-overhead scanline reads/writes while ownership remains in `PixelBuffer`.
- `resize(int32 new_width, int32 new_height)`
- `present(types.HWND hwnd) -> int32`: 1:1 blit via `SetDIBitsToDevice` with a top-down 40-byte `BITMAPINFOHEADER` (`biHeight = -height`).
- `present_scaled(types.HWND hwnd) -> int32`: queries `GetClientRect` and scales the framebuffer to the window's current client area via `SetStretchBltMode(..., COLORONCOLOR)` + `StretchDIBits` (`SRCCOPY`), supporting resizable windows out of the box.
- `present_rect(types.HWND hwnd, int32 dest_x, int32 dest_y, int32 dest_w, int32 dest_h) -> int32`: stretches the framebuffer into an explicit destination rectangle (useful for aspect-ratio letterboxing or split views).

Note: Pass sprite buffers to `blit_alpha` by borrow (`buffer.blit_alpha(&sprite, x, y)`) so the caller keeps ownership of `sprite` across every frame.

---

## 7. Binary Asset Loading (`lib/std/fs.nrqba`)

```nirqoba
import fs;
import list;
import result;

let result.Result<list.List<uint8>, int> loaded = fs.read_bytes("assets/sprite.bin");
switch (loaded) {
    case Result.Ok(list.List<uint8> bytes): {
        var list.List<uint8> buf = bytes;
        let int len = list.list_len<uint8>(&buf);
        let uint8 first = list.list_get<uint8>(&buf, 0);
        print(len);
        print(first as int);
    }
    case Result.Err(int code): {
        print("failed to load binary asset");
    }
}
```

`fs.read_bytes` calls the C++ runtime hook `nrq_fs_read_bytes` (`"rb"` mode), copies bytes into a CDMM-owned `List<uint8>`, and frees the temporary C buffer via `nrq_fs_free_bytes` before returning. Companion helpers: `fs.write_bytes(path, &bytes)`, `fs.exists(path)`, `fs.file_size(path)`.

---

## 8. Game Math & Hardware Audio

- **`import math;` ([lib/std/math.nrqba](../lib/std/math.nrqba)):** `sin`, `cos`, `tan`, `sqrt`, `atan2`, `pow`, `abs`, `floor`, `ceil`, `round`, `fmod`, float32 counterparts (`sinf`, `cosf`, `tanf`, `sqrtf`, `atan2f`, `powf`, `absf`, `floorf`, `ceilf`), constants (`PI`, `TAU`, `HALF_PI`, `E`, `DEG_TO_RAD`, `RAD_TO_DEG`), `clamp`, `lerp`, and `Vec2` vector operations.
- **`import audio;` ([lib/win32/audio.nrqba](../lib/win32/audio.nrqba)):** `audio.play_sound("sfx/jump.wav")` (non-blocking `SND_FILENAME | SND_ASYNC | SND_NODEFAULT`), `audio.play_sound_loop("music/theme.wav")`, and `audio.stop_sound()`.

---

## 9. Complete Verified 2D Game Loop

See the live multi-file fixture at [tests/integration/projects/win32_game_engine/src/main.nrqba](../tests/integration/projects/win32_game_engine/src/main.nrqba):

```nirqoba
import math;
import fs;
import list;
import result;
import types;
import user32;
import time;
import audio;
import graphics;
import win32;

int function main() {
    var win32.NativeWindow window = win32.NativeWindow.create(
        "NirqobaDemoClass",
        "Nirqoba 2D Engine",
        800 as int32,
        600 as int32,
        true
    );
    if (!window.is_valid()) { return 1; }

    var time.Timer timer = time.Timer.create();
    var graphics.PixelBuffer screen = graphics.PixelBuffer.create(800 as int32, 600 as int32);
    var graphics.PixelBuffer sprite = graphics.PixelBuffer.create(32 as int32, 32 as int32);
    sprite.clear(graphics.PixelBuffer.pack_argb(180 as uint32, 255 as uint32, 80 as uint32, 40 as uint32));

    audio.play_sound("assets/start.wav");

    var double elapsed = 0.0;
    while (window.poll_events()) {
        let double dt = timer.tick_seconds();
        elapsed = elapsed + dt;

        if (user32.is_key_down(user32.VK_ESCAPE)) {
            window.request_close();
        }

        let uint32 phase = (elapsed * 60.0) as uint32;
        screen.fill_gradient(phase);

        let int bob = (math.sin(elapsed * 4.0) * 20.0) as int;
        screen.blit_alpha(&sprite, (window.mouse_x() as int) - 16, (window.mouse_y() as int) - 16 + bob);
        screen.present(window.handle());
    }

    audio.stop_sound();
    return 0;
}
```
