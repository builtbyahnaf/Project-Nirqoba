# Cross-Compilation

**Status:** partial and explicitly bounded; extended in `1.138-beta` with
nested `@cfg`, configuration symbols and portable platform overlays.
Cross-target resolution, conditional compilation, checking, IR emission and
object emission are implemented and were validated on a Windows x64 host
targeting Linux x86_64. Cross-target linking and execution are not
implemented. Native Linux validation of the compiler is deferred
(`TODO_FOR_LINUX.md`).

## What Works

The target is resolved before any module is loaded, so every compile-time
answer (`@cfg`, platform builtins, `const` folding, capability queries) sees
the cross target, not the host. The host stays visible separately through
`host_os()`, `host_arch()`, `host_triple()`, `host_os("...")` and
`host_arch("...")`.

On a Windows x64 host, the following cross-target Linux x86_64 workflows were
verified:

| Workflow | Command shape | Verified result |
|---|---|---|
| Inspect the resolved platform | `nirqoba target --target-profile=explicit --target x86_64-unknown-linux-gnu` | Prints target triple, `os: linux`, `abi: gnu`, `cross-compiling: yes`, `executable-linking: unsupported`, no `terminal` capability |
| Check target-dependent code | `nirqoba check --target-profile=explicit --target x86_64-unknown-linux-gnu file.nrqba` | `static_assert` and `@cfg` select the Linux branch; exit 0 without emitting code |
| Inspect unoptimized IR | `nirqoba build --emit=llvm-raw --target-profile=explicit --target x86_64-unknown-linux-gnu file.nrqba` | Contains the selected `@cfg` declarations, not the Windows arm |
| Inspect LLVM module metadata | `nirqoba build --emit=llvm --target-profile=explicit --target x86_64-unknown-linux-gnu file.nrqba` | `target triple = "x86_64-unknown-linux-gnu"` and Linux data layout, no `x86_64-pc-windows` |
| Emit an object file | `nirqoba build --emit=obj --target-profile=explicit --target x86_64-unknown-linux-gnu file.nrqba` | Writes an ELF64 x86-64 object (`file format elf64-x86-64`), not COFF |
| Override capabilities for the cross target | add `--capability=+terminal` (or `-name`) | Capability set in parser, checks and `nirqoba target` reflects the override without changing OS identity |
| Select target-specific members and layout | `nirqoba check --target-profile=explicit --target x86_64-unknown-linux-gnu examples/portable/main.nrqba` | Nested fields/methods/impls for Linux are active, Windows members are excluded from layout and conformance; emitted object for `abi_record.nrqba` uses Linux layout |
| Resolve portable module overlays for the cross target | same `examples/portable/main.nrqba` with an import resolved from `lib/platform/` | Linux selector file is loaded; Windows selector and Windows-only modules are never opened |
| Combine configuration symbols with a cross target | add `--cfg-symbol=<name>` to `check`/`build` | `@cfg(config("..."))` sees the symbol without changing the target triple or ABI |
| Validate target identity separately from host | `@cfg(host_os("windows"))` / `@cfg(host_abi("msvc"))` on the Windows host cross target | Host predicates stay true for the Windows host while `os("linux")`, `vendor`, `environment`, `pointer_bits` see the Linux target |

The output name for `--emit=obj` is `main.obj` regardless of the target's
object format; the format follows the target triple (COFF for Windows, ELF
for Linux).

### Example

```nirqoba
import platform;

static_assert(target_os() == "linux", "linux target");
static_assert(target_is_cross(), "cross target");
static_assert(!has_capability("terminal"), "terminal not claimed on linux");
static_assert(platform.is_cross_target(), "stdlib query");

@cfg(os("windows"))
int function platform_code() { return 1; }

@cfg(os("linux"))
int function platform_code() { return 2; }

int function main() {
    return platform_code();
}
```

```text
nirqoba check --target-profile=explicit --target x86_64-unknown-linux-gnu main.nrqba
nirqoba build --emit=llvm-raw --target-profile=explicit --target x86_64-unknown-linux-gnu main.nrqba
```

Compiling for Linux requires the explicit profile; `--target` is rejected
under `portable` and `native` derives the host triple.

## What Is Not Supported

### Cross-target executable linking

`nirqoba build` (and `run`) with executable output for a target that differs
from the host is rejected early, before module loading, with exit code 2:

```text
error[NRQ5015]: cannot link an executable for target 'x86_64-unknown-linux-gnu': cross-target linking is not supported: the Nirqoba runtime archive is built for the host; use --emit=obj for cross-target compilation
```

Reason: the packaged Nirqoba runtime archive is built for the host, and the
driver has no cross runtime archive, cross sysroot or target linker
configuration. `--emit=obj`, `--emit=llvm`, `--emit=llvm-raw`, `--emit=tir`,
`--emit=mlir`, `--emit=ast`, `--emit=layout` and `nirqoba check` remain
available for cross targets.

### Cross-target execution

`nirqoba run` with a cross target fails with the same `NRQ5015` rule because
it links an executable. There is no emulator or remote-execution integration.

### Other triples

Triples other than Windows x64 and Linux x86_64 (for example AArch64 Linux)
are accepted by LLVM target parsing for IR/object emission as far as LLVM's
backend allows, but they have no runtime, capability defaults beyond `core`
unless the target OS matches the table, and no validation. Unsupported or
non-64-bit triples are rejected during target resolution. Treat non-Windows
x64 x86_64 targets as experimental.

## Cross-Compilation Configuration Surface

| Flag | Purpose |
|---|---|
| `--target-profile=explicit` | Required with `--target` |
| `--target <triple>` / `--target-triple <triple>` | Target triple |
| `--target-cpu <cpu>` | Target CPU model (or `native` under the explicit profile) |
| `--target-features <f>` | LLVM feature string such as `+avx2` |
| `--capability=<+|->name` (repeatable) | Add/remove compile-time capabilities for the target |
| `--cfg-symbol=<name>` (repeatable) | Add compile-time configuration symbols for `@cfg(config("..."))`; never changes the target |
| `--emit=<kind>` | Choose `obj`/IR/check stages instead of linking |

## How Cross-Target State Is Kept Honest

- `target_is_host` compares OS, architecture and ABI of target and host;
  `target_is_cross` is its inverse. Both are available in `@cfg` and as
  builtins.
- `link_supported` is true only when target equals host; the link note
  explains why. `nirqoba target` prints both.
- Capability defaults are computed from the target OS, then overrides apply.
  A cross build never inherits the host's `terminal` capability.
- The `lib/win32` search path is excluded unless the target OS is Windows.
- Platform overlay files are selected from `lib/platform/<selector>/` using
  the resolved target's OS, arch, ABI and environment; selector files for
  other targets are never opened. Missing applicable implementations report
  `NRQ2020` and ambiguous equal-specificity selectors report `NRQ2019`.
- Configuration symbols are applied to the same target platform passed to the
  parser and type checker; they do not alter triple, OS, ABI or capabilities.
- The emitted LLVM module carries the target triple and data layout selected
  by the resolved target configuration.

## Validation Status

Validated on Windows x64 only: target reports, cross-target checking, raw IR
branch selection, LLVM triple/data layout, ELF object output, capability
override on a cross target, negative fixtures for rejected executable linking
and rejected triples, and for `1.138-beta` nested conditional declarations,
configuration symbols, portable overlay selection/missing/ambiguous/cycle
diagnostics and cross-target conditional layout/object emission.

Not validated: building a Linux executable from Windows, running Linux output,
building the compiler or runtime natively on Linux for this milestone, native
Linux fixture results, or any AArch64/macOS/FreeBSD cross workflow. The
deferred work and the exact future VM commands are recorded in
`TODO_FOR_LINUX.md`.
