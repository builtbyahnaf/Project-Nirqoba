# Linux Support

**Status:** deferred for `1.138-beta`. No Linux host build, test run or
runtime validation was performed for this milestone, and none is claimed
here. The compiler's Linux *target* behavior was exercised only from a
Windows x64 host (cross-target `check`, IR and object emission). The complete
list of unfinished Linux work and the exact future VM commands are recorded in
`TODO_FOR_LINUX.md`; earlier native Linux validation results for
`1.1-stable` remain recorded there as history, not as validation of
`1.138-beta`.

## What Is Implemented for Linux Targets

The platform model recognises Linux triples and maps them to compile-time
answers:

| Property | Linux x86_64 value |
|---|---|
| Triple | `x86_64-unknown-linux-gnu` on Linux x86_64 hosts (`aarch64-unknown-linux-gnu` is the default on Linux arm64 builds) |
| Mapping | `os: linux`, `arch: x86_64`, `abi: gnu`, `endian: little`, `pointer-bits: 64`, `vendor: unknown`, `environment: gnu` |
| Default capabilities | `allocator`, `async`, `console`, `core`, `environment`, `ffi`, `filesystem`, `memory`, `network`, `process`, `threading`, `time`, `tls` (13; `terminal` is not claimed) |
| `terminal` capability | Absent by default; `--capability=+terminal` can opt in for compile-time selection |
| Executable linking | Supported only when the host is Linux x86_64 (`target_is_host`); from a Windows host it is unsupported |

`lib/std/terminal.nrqba` guards all declarations with
`@cfg(capability("terminal"))`, so its Linux default is an empty module and
portable call sites fall back through `@cfg(not(capability("terminal")))`.
`lib/std/platform.nrqba` reports `current_os() == "linux"`, `is_linux() ==
true`, `path_separator() == "/"` and `line_ending() == "\n"` for a Linux
target, and `supports_terminal()` is `false` unless overridden. The
`1.138-beta` additions (`current_abi()`, `current_vendor()`,
`current_environment()`, `current_endian()`, nested `@cfg` members,
`lib/platform/<selector>/` overlays with `linux`/`x86_64` selectors, and
`--cfg-symbol`) are also validated only through Windows-hosted cross-target
checks; native Linux validation still needs the VM run recorded in
`TODO_FOR_LINUX.md`.

The existing runtime and standard library already contain POSIX/Linux
backends from the `1.061-beta` and `1.1-stable` work (filesystem, process,
environment, networking, TLS, concurrency, I/O). This milestone did not modify
those backends except where shared platform contracts required it, and did
not revalidate them.

## What Was Verified from Windows

Only cross-target compile-time behavior, from a Windows x64 host:

- `nirqoba target --target-profile=explicit --target x86_64-unknown-linux-gnu`
  reports the Linux platform, `cross-compiling: yes`, executable linking
  unsupported, and 13 capabilities (13 plus `terminal` with
  `--capability=+terminal`).
- `nirqoba check --target-profile=explicit --target x86_64-unknown-linux-gnu`
  checks Linux `static_assert`s and `@cfg` selection.
- `--emit=llvm-raw` selects the Linux `@cfg` branch; `--emit=llvm` emits
  `target triple = "x86_64-unknown-linux-gnu"` and Linux data layout.
- `--emit=obj` writes an ELF64 x86-64 object (`file format elf64-x86-64`).
- Negative fixtures confirm `@cfg(os("linux"))` and Linux-only assertions
  fail or disappear appropriately on a Windows target, that `terminal` is
  unavailable on a Linux target unless explicitly added, and that linking an
  executable for a cross target is rejected with `NRQ5015` exit 2.

These results show that Linux-specific source paths and target queries do
not interfere with Windows compilation. They are not Linux validation of the
compiler or runtime.

## Deferred Linux Work

The following remain unfinished for `1.134-beta` and are not claimed complete:

1. **Native Linux compiler build** with the in-repo LLVM/MLIR toolchain and
   CMake/Ninja configuration.
2. **Native Linux unit tests** for the new platform modules
   (`PlatformTest`, `CfgTest`, `PlatformBuiltinTest`, CLI tests) and the full
   unit suite.
3. **Native Linux integration validation** of the `platform_*` fixtures and
   the full fixture suite, including runtime-level checks.
4. **POSIX/ABI and linker validation** of the target model and driver on a
   Linux host: host triple detection (`x86_64-unknown-linux-gnu`), default
   capability set, host linking with the Linux runtime archive, and ELF
   executable output.
5. **Stdlib gaps**: `lib/std/terminal.nrqba` has no POSIX console backend;
   the Linux capability set omits `terminal` until that backend is
   implemented and validated. Other stdlib capability contracts beyond
   `terminal` are not yet audited per module.
6. **Conditional/capability validation on Linux**: run capability override
   fixtures (`--capability=+terminal` / `-name`), conditional-import gating
   and cross-host default selection (`is_linux()`, `is_host_target()`,
   `is_cross_target()`) natively.
7. **Cross-compilation checks from Linux**: compile/check Windows x64 targets
   from a Linux host (IR triple, COFF object) and confirm the same
   `NRQ5015` cross-link rejection.
8. **Linux regression suite mapping**: decide which existing fixtures should
   be enabled, skipped or adapted for the new platform docs, and run
   `tests/run_tests.py` natively.
9. **Graphics-repository integration considerations**: verify the separate
   `Nirqoba-Graphics` repository against a native Linux build once Linux is
   available; do not duplicate its code in this repository.
10. **Build tools/dependencies and exact VM commands**: see
    `TODO_FOR_LINUX.md` for the toolchain list and the commands to run in a
    Linux VM, which must be filled/run in the separate Linux validation
    effort.

## Limitations

- No native Linux results exist for `1.134-beta`; do not cite
  `1.1-stable` Linux counts as `1.134-beta` results.
- Linux capability defaults describe the compile-time contract only.
- `--capability=+terminal` on Linux only enables conditional compilation; the
  terminal module still requires a POSIX implementation to call at run time.
- Cross-target building from Windows stops at object/IR emission.
