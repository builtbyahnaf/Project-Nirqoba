# Windows Support

**Status:** implemented and validated on Windows x64 for `1.134-beta`. The
source tree keeps Windows and POSIX runtime backends, but only Windows x64
was built and tested in this milestone.

Windows x64 is the primary supported target and the host used for every
validation run recorded for `1.134-beta`.

## Defaults on Windows

| Property | Value |
|---|---|
| Default triple (`portable` profile) | `x86_64-pc-windows-msvc` |
| Target platform mapping | `os: windows`, `arch: x86_64`, `abi: msvc`, `endian: little`, `pointer-bits: 64`, `vendor: pc`, `environment: msvc` |
| Default capabilities | `allocator`, `async`, `console`, `core`, `environment`, `ffi`, `filesystem`, `memory`, `network`, `process`, `terminal`, `threading`, `time`, `tls` (14) |
| Executable linking | Supported when the target equals the host (`target_is_host`); the host runtime archive is linked |
| Module search paths | `lib/std/`, `lib/win32/`, `lib/vulkan/` (`lib/win32` only when the target OS is Windows) |
| Object format | COFF; `--emit=obj` writes `main.obj` |

`native` with no flags resolves to the host triple and host CPU/features on a
Windows x64 machine, which matches the default `portable` triple unless the
compiler was built for a different default.

## Capability-Gated Modules on Windows

- `lib/std/terminal.nrqba` is fully guarded with
  `@cfg(capability("terminal"))`. On Windows the capability is present, so
  `import terminal;` exposes `Terminal`, `KeyEvent` and the rest of the
  module as before.
- `--capability=-terminal` removes the capability for one invocation: the
  terminal module becomes empty, conditional imports of it are dropped, and
  portable fallbacks (`@cfg(not(capability("terminal")))`) are selected.
  `--capability=+terminal` restores it. Later overrides apply to earlier ones.
- Removing other capabilities (`-filesystem`, `-network`, ...) only changes
  what `@cfg` and `has_capability` report; it does not remove symbols from
  the runtime.

### Example

```nirqoba
import platform;

static_assert(target_os() == "windows", "windows target");
static_assert(has_capability("terminal"), "terminal available");

@cfg(capability("terminal"))
string function surface_name() { return "terminal"; }

@cfg(not(capability("terminal")))
string function surface_name() { return "portable"; }
```

## Windows-Specific Code

- Win32 bindings live in `lib/win32/` and are loaded only through explicit
  imports. Portable code should hide them behind a `@cfg(os("windows"))`
  facade (see [platform-abstraction.md](platform-abstraction.md) and
  [docs/portable-programming.md](../portable-programming.md)).
- `@repr(C)` structs may combine with `@cfg` in either order for ABI-exact
  layout on Windows.
- The existing `fs` secure-open guarantees, console handling, process
  launching and networking behavior documented in `docs/system-programming.md`,
  `docs/io.md` and `docs/networking.md` are unchanged by this milestone.
- The Windows x64 executable targets produced by the compiler were checked by
  running the generated binaries for the portable/Windows fixtures (see
  `docs/VERSION_LOG_v2.md` for the validation record).

## Limitations

- Only Windows x64 is a supported release target; 32-bit, ARM64 and other
  triples are rejected during target resolution or are unvalidated.
- Cross-target executable linking is not supported (`NRQ5015`, exit 2). From
  Windows you can `check`, emit IR and emit objects for Linux x86_64 targets,
  but not link or run a Linux executable.
- Capability overrides are compile-time contracts only; they do not disable
  runtime features or change linking.
- No `@cfg` on fields, statements or expressions, and no conditional
  annotations other than `@cfg`.
- The GPU/Graphics subsystem is out of scope for this milestone and was not
  modified or validated here; the pre-existing uncommitted GPU documentation
  changes in the workspace were left untouched.
