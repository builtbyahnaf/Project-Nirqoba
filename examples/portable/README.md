# Portable Nirqoba example

This directory is one Nirqoba source tree that demonstrates the `1.138-beta`
conditional-compilation and portable-module features:

1. **Portable type with target-specific fields** — `abi_record.nrqba` (and
   `PlatformFile` in `platform_contract.nrqba`) declares `@cfg` fields inside
   `@repr(C)` structures. Windows gets the handle and reserved pointer; Linux
   gets the `fd`. `sizeof` and `alignof` reflect only the active fields.
2. **Portable interface with OS-specific implementations** — `FileOps` in
   `platform_contract.nrqba` has conditional methods, and two `@cfg`-guarded
   `impl` blocks provide the Windows and Linux implementations. No separate
   interface system is introduced; excluded members do not take part in
   conformance.
3. **Module with conditional imports** — `main.nrqba` imports `win_registry`
   only under `@cfg(os("windows"))`; other targets never resolve or load it.
4. **Windows-only functionality isolated** — `lib/platform/windows/win_registry.nrqba`
   exists only in the Windows overlay, and `windows_only_feature()` is
   guarded by `@cfg`.
5. **Capability-based selection** — `capability_router.nrqba` selects the UI
   mode from `capability("terminal")` and `capability("console")`, with
   `all(...)`/`not(...)` combinations.
6. **Target-specific ABI layout** — `abi_record.nrqba` uses `@repr(C)` with
   conditional fields; on Windows `AbiRecord` has three 8-byte slots including
   the reserved pointer, on Linux it has three `int` slots (tag, fd, flags).
   The compiler emits the layout for the selected target.
7. **One source tree compiled for different targets** — the same `main.nrqba`
   runs natively on Windows and type-checks for
   `x86_64-unknown-linux-gnu` from the Windows host.
8. **Missing and conflicting implementation diagnostics** — see
   `diagnostics/` below.

## Build and run on Windows x64

```powershell
nirqoba run examples/portable/main.nrqba
```

Expected output:

```text
20
1
24
4
24
1
1
9
```

Override the compile-time capability set without changing the target:

```powershell
nirqoba run examples/portable/main.nrqba --capability=-terminal
```

The selected UI mode prints `0` instead of `1`.

## Cross-target checks (Windows host)

The same source tree resolves the Linux arms, Linux overlay module and Linux
ABI layout when compiled for a Linux target. Linking an executable still
requires a native Linux runtime, so this stops at checking or object/IR
emission:

```powershell
nirqoba check --target-profile=explicit --target x86_64-unknown-linux-gnu examples/portable/main.nrqba
nirqoba build --emit=llvm-raw --target-profile=explicit --target x86_64-unknown-linux-gnu examples/portable/main.nrqba
```

The emitted LLVM IR contains the Linux backend module (`linux_backend`) and
not the Windows backend (`windows_backend`) or `registry_id`.

## Compile-time configuration symbols

```powershell
nirqoba check --cfg-symbol=use_alt examples/portable/main.nrqba
```

`@cfg(config("use_alt"))` reads the symbol. Configuration symbols are a
separate compile-time input: they do not change the target triple, OS,
architecture or ABI, and they never change what the linker or runtime provides.

## Diagnostics examples

**Conflicting active arms** (`diagnostics/conflicting_arms.nrqba`):

```powershell
nirqoba check examples/portable/diagnostics/conflicting_arms.nrqba
```

Both arms match Windows, so the parser reports `NRQ2018` and names both
`@cfg(...)` predicates and the target triple.

**Missing platform implementation** (`diagnostics/missing_implementation`):

`main.nrqba` imports `missing_backend`, which exists only in the Windows
overlay directory. Checking the Windows target succeeds; checking the Linux
cross target reports `NRQ2020` because no implementation in `lib/platform`
applies to Linux:

```powershell
nirqoba check examples/portable/diagnostics/missing_implementation/main.nrqba
nirqoba check --target-profile=explicit --target x86_64-unknown-linux-gnu examples/portable/diagnostics/missing_implementation/main.nrqba
```

Ambiguous platform implementations report `NRQ2019`, and using a declaration
excluded for the selected target reports `NRQ2017` naming its `@cfg(...)`
predicate.
