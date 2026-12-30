# TODO_FOR_LINUX.md

## Status

Linux x86_64 validation was performed natively for the `1.1-stable` tree
(including the `1.098-psi` work and post-1.098 follow-up commits); it was not
just inspected or emulated. Host/toolchain recorded for the run:

- **Distro/kernel:** Zorin OS 18.2, Linux 7.0.0-44-generic x86_64
- **CPU:** 12th Gen Intel(R) Core(TM) i5-1235U, 4 logical CPUs online
- **Compiler/linker toolchain:** GCC/G++ 13.3.0, CMake 3.31.6, Ninja 1.12.1,
  Python 3.12.3, OpenSSL 3.0.13, LLVM/MLIR 23.1.4 (in-repo
  `toolchain/llvm-23.1.4-linux`), dev/runtime libraries from
  `/tmp/opencode/sysroot`
- **Build:** fresh `build/linux-1098`, Ninja `RelWithDebInfo`, assertions ON,
  WERROR OFF, serial `-j1` (`cmake --build build/linux-1098 --parallel 1`),
  non-blocking `nirqoba_pgo_profile_runtime` built as
  `build/linux-1098/lib/libclang_rt.profile-x86_64.a`

Recorded native Linux results (all serial, no parallel build/test/benchmark):

- **Build:** succeeded serially (`/tmp/opencode/build-1098.log`,
  `BUILD_EXIT=0`; configure log `/tmp/opencode/configure-1098.log`).
- **Unit tests:** `1010/1010` passed (`/tmp/opencode/final-unit-1098.log`, exit
  0), including the new owned-text OOM sentinel and physical same-file tests
  (`tests/unit/file_owned_text_test.cpp`, `tests/unit/fs_stream_test.cpp`).
- **Integration and memory-model tests:** `1520` total, `1504` passed, `0`
  failed, `16` skipped (`/tmp/opencode/final-integration-1098.log`, exit 0).
  The skips were `15` `win32`-target fixtures and `1` Vulkan ICD fixture;
  skips were not counted as passes. The new platform-neutral
  `std_archive_preflight` and `std_compression_gzip_file` fixtures passed, as
  did the parser, ownership, comptime, JSON/TOML and SHA fixtures in the
  current tree. The Windows-only secure-open, archive rollback/adversarial,
  same-path GZIP alias and >4 GiB sparse-probe fixtures were among the `win32`
  skips.
- **Repeated stress:** `3/3` runs passed, `3030` test passes, `0` failures,
  `0` timeouts (`/tmp/opencode/final-stress-1098.log`, exit 0).
- **PGO fixtures:** `pgo/profile_consumption_branch` and
  `pgo/profile_consumption_loop` passed (`2/2`, `0` skipped;
  `/tmp/opencode/pgo-final-1098.log`, exit 0) using the vendored
  compiler-rt profile runtime built at
  `build/linux-1098/lib/libclang_rt.profile-x86_64.a` and
  `bin/llvm-profdata`.
- **Runtime-concurrency benchmark:** paired Linux run (`6` timed sessions plus
  `1` warmup, pinned to cores `[0, 1]`, matching work checksum
  `8304861834426496932`) against the `1.095-psi` baseline runtime library;
  raw samples, dispersion, digests and caveats are in
  `benchmarks/runtime_concurrency/results-1.098-linux-vs-1.095.json` and its
  README. The host was not idle (start load average `1.13`); most metrics were
  near parity with mixed win counts, while the two future create/complete
  metrics showed higher candidate medians (`0/6` and `1/5` session wins) and
  are recorded as observed deltas to recheck on an idle host, not a confirmed
  regression.
- **Archive/compression benchmark:** single native Linux run with the
  `1.098-psi` compiler, raw metrics/checksums in
  `benchmarks/archive_compression/results-1.098-linux.json` and documented in
  its README; compressed/archive sizes matched the historical Windows
  baseline. Single-run timings on a shared host are not used as performance
  claims.

The exact commands used:

```sh
export PATH=/tmp/opencode/tools:$PATH
export LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib
export LD_LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib
cmake -S . -B build/linux-1098 -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_PREFIX_PATH=/tmp/opencode/sysroot/usr \
  -DLLVM_DIR="$PWD/toolchain/llvm-23.1.4-linux/lib/cmake/llvm" \
  -DMLIR_DIR="$PWD/toolchain/llvm-23.1.4-linux/lib/cmake/mlir" \
  -DNIRQOBA_WERROR=OFF -DNIRQOBA_ENABLE_ASSERTS=ON
cmake --build build/linux-1098 --parallel 1
./build/linux-1098/tests/nirqoba_unit_tests
python3 tests/run_tests.py --compiler build/linux-1098/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180
python3 tests/run_tests.py --compiler build/linux-1098/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180 \
  --filter 'pgo/profile_consumption'
python3 tests/stress/run_linux_stress.py \
  --binary build/linux-1098/tests/nirqoba_unit_tests --repeat 3 --timeout 300
python3 benchmarks/archive_compression/run_benchmark.py \
  --compiler "$PWD/build/linux-1098/bin/nirqoba" \
  --configuration RelWithDebInfo \
  --out benchmarks/archive_compression/results-1.098-linux.json
python3 benchmarks/runtime_concurrency/run_benchmark.py \
  --baseline-lib build/linux-1095/lib/libnirqoba_runtime.a \
  --candidate-lib build/linux-1098/lib/libnirqoba_runtime.a \
  --baseline-rev 0aab1cd5 --candidate-rev ae6867bd \
  --baseline-config RelWithDebInfo --candidate-config RelWithDebInfo \
  --sessions 6 --warmup 1 \
  --out benchmarks/runtime_concurrency/results-1.098-linux-vs-1.095.json
```

The prior native Linux validation for `1.095-psi` (unit `1008/1008`,
integration/memory-model `1481/1492` with `11` platform/Vulkan skips, stress
`3/3`, PGO `2/2`) remains in git history; the run above supersedes it for the
current tree. Linux validation is not a substitute for Windows x64 validation
of the Windows-only source changed in `1.098-psi` (see `docs/TODO.md`).

## Resolved defect: LNX-01

- **Component:** `runtime/src/process_linux.cpp` executable lookups and launch.
- **Issue:** A bare command was resolved with `stat()`/`access(X_OK)` and later
  executed with `execve()`, leaving a TOCTOU window if a `PATH` candidate could
  be swapped between validation and execution.
- **Status:** **Fixed on Linux in `1.095-psi`** (commits `014bd498`,
  `c98d1f59`, with regressions `1f0f4ed0`, `5bcd4625`).
- **Correction:** candidates are opened once with `O_PATH|O_CLOEXEC`,
  validated with `fstat`/`faccessat(AT_EMPTY_PATH, X_OK)`, and the same opened
  descriptor is executed with `execveat(AT_EMPTY_PATH)`. Bare-name lookup uses
  only the child `PATH` (never an implicit parent CWD or parent `PATH` when
  `inherit_env=false`); relative `PATH` entries resolve against the child
  working directory. Explicit relative program paths retain parent-CWD meaning.
  Error reporting, cwd/env handling and PATH lookup are preserved by tests.
- **Unavoidable limits:** for a shebang script, the kernel must reopen the
  script by path, so the retry clears `FD_CLOEXEC` and uses `/dev/fd/N` (or
  `/proc/self/fd/N`); the interpreter is resolved by normal kernel shebang
  rules. Hosts without `/dev/fd` or `/proc/self/fd` may reject script retries.
  Explicit path strings are still subject to normal filesystem replacement
  semantics before the initial open; the guarantee is that validation and
  execution use the same opened object.

## Resolved defect: KD-003 / F-09 (deadline-aware DNS)

- **Component:** `runtime/src/net_linux.cpp`, `runtime/src/tls_openssl.cpp`,
  `runtime/src/dns_deadline.*`; Windows source mirror in `socket_windows.cpp`.
- **Status:** **Fixed on Linux in `1.095-psi`** (`bd6b8420`), with
  `NetTest.LinuxDeadlinesCoverBlockedDnsResolution`.
- **Correction:** finite-deadline TCP connect, UDP send-to and TLS connect
  resolve hostnames on a fixed 4-worker process-lifetime resolver pool and wait
  only until the operation deadline; timeout returns `NRQ_NET_ERR_TIMEOUT` with
  `ETIMEDOUT`. Queued timed-out requests are removed, and abandoned in-flight
  lookups free their results when the worker returns.
- **Remaining limits:** the platform resolver call cannot be cancelled, so a
  permanently hung lookup may keep one bounded pool worker occupied after the
  caller has timed out. `nrq_net_resolve`, `tcp_listen`, `udp_bind` and
  `timeout_ms < 0` connect/send/TLS remain synchronous and documented in
  `net.h`. The Windows worker-pool mirror was not compiled or tested here.

## Remaining platform gaps

- **Windows x64:** not built, tested or benchmarked on this Linux host for
  `1.1-stable` or its post-1.098 follow-ups. The snapshot release notes record
  author-side Windows x64 results (build parity `452`, post-follow-up unit
  `992/992`, integration/memory-model `1520/1520` with `0` skips, stress `3/3`
  on the `1.098-psi` tree not rerun for the follow-ups); those are historical
  Windows results, not reproduced by this Linux validation. Windows-only
  secure-open, archive rollback/adversarial, same-path GZIP alias and >4 GiB
  sparse-probe fixtures were skipped on Linux and are not counted as passes.
- **macOS:** unsupported and unvalidated.
- **Vulkan:** no Vulkan ICD was installed on the Linux host; the Vulkan fixture
  was skipped, not passed.
- **Secure-open semantics:** `fs.open_secure()` is a Windows handle-anchored
  traversal guarantee; on POSIX it is accepted as a hint, so the Windows
  reparse-point/TOCTOU adversarial fixtures remain Windows-only. The POSIX
  physical-identity same-file check (`st_dev`/`st_ino`) and owned-text OOM
  sentinel are compiled and unit-tested on Linux (`1010/1010` unit pass).
- **Full >4 GiB text destination allocation:** verified on Windows x64 with
  temporary probes (`file.read_text`, `file.read_text_owned`,
  `nrq_fs_read_text_copy` behind `fs.read_text`, and `fs.read_text` against a
  genuine `4,294,975,488`-byte sparse file; all markers and the trailing NUL
  verified, probes not committed fixtures). It was not run on this Linux host;
  the Windows sparse-probe fixture remains skipped on Linux and is not counted
  as a pass.
- **Benchmarks:** the runtime-concurrency and archive/compression results were
  taken on a shared non-idle host; treat deltas as paired observations, not
  universal performance claims.
- **sysroot note:** linking the PGO fixtures/benchmark required the local
  OpenSSL/sysroot library paths above; a missing dev symlink is a setup issue,
  not a skipped fixture.

## Deferred for `1.134-beta` (platform-aware language architecture)

**Status: deferred, not started, not claimed.** No Linux host build, unit
run, integration run, benchmark or runtime validation was performed for
`1.134-beta`. The native Linux results recorded above belong to `1.1-stable`
and its predecessors; they are history and do not validate the `1.134-beta`
compiler, platform model, `@cfg`, capability overrides, CLI or stdlib
changes. The Windows x64 validation for `1.134-beta` is recorded in
`docs/releases/VERSION_LOG_v2.md` and does not substitute for the checks below.
Nothing in this section is complete until a native Linux run is executed and
its exact results and commit are recorded here.

### Scope of the `1.134-beta` changes that need Linux validation

- Platform model and target-OS/arch/ABI/endianness mapping
  (`compiler/lib/Platform/TargetPlatform.cpp`): the default Linux triple is
  `x86_64-unknown-linux-gnu` (or `aarch64-unknown-linux-gnu` on arm64 hosts
  per `cmake/NirqobaLLVMTargets.cmake`), which maps to `os: linux`,
  `abi: gnu` and 13 default capabilities without `terminal`.
- Platform builtins folded by Sema/comptime/TIR, `@cfg` parse-time selection
  and capability overrides.
- CLI `nirqoba target` and `--capability` parsing.
- `lib/std/platform.nrqba` (comptime wrappers and
  `path_separator()`/`line_ending()` Linux branches) and
  `lib/std/terminal.nrqba` (all 11 top-level declarations guarded by
  `@cfg(capability("terminal"))`; Linux default is an empty module).
- Driver target resolution, capability override application, cross-target
  executable rejection (`NRQ5015`, exit 2) and `lib/win32` search-path gating.

### 1. Compiler target/linker and POSIX/ABI gaps on Linux

- Confirm `resolve_target_configuration()` with `portable` (default),
  `native` and `explicit` profiles yields the expected Linux triple, CPU and
  features, and that host linking works with the Linux runtime archive
  (`target_is_host` true, `link_supported` true).
- Verify target resolution's 64-bit/triple checks and the `portable`/`native`
  conflict diagnostics natively.
- Check that `lib/win32` is not added to the include/module search path on a
  Linux host and that `lib/std`, `lib/vulkan` search paths still work.
- Verify the target platform reported for the Linux host has
  `os: linux`, `arch: x86_64` (on x86_64), `abi: gnu`, `endian: little`,
  `pointer-bits: 64`, `vendor: unknown`, `environment: gnu`, 13 capabilities
  (no `terminal`) and `executable-linking: supported`.
- Validate SysV x86_64 aggregate/ABI lowering and the existing POSIX runtime
  backends are not disturbed by the platform changes; re-run the existing
  Linux unit/integration coverage for them.

### 2. Stdlib gaps

- `lib/std/terminal.nrqba` has no POSIX console backend. Do not add
  `terminal` to the Linux default capability set until a Linux
  implementation exists and is validated; until then keep all declarations
  gated by `@cfg(capability("terminal"))` and keep the Linux default at 13
  capabilities.
- Audit other stdlib modules for whether any should gain capability contracts
  beyond `terminal`; `1.134-beta` only gates `terminal` and adds `platform`.
- Confirm `platform.current_os()` returns `"linux"`, `platform.is_linux()`
  is `true`, `platform.supports_terminal()` is `false` by default and `true`
  with `--capability=+terminal`, `path_separator()` returns `/`,
  `line_ending()` returns `\n`, and `is_host_target()`/`is_cross_target()`
  match the resolved target on the Linux host.

### 3. Conditional/capability validation checklist

- Native `PlatformTest`, `CfgTest`, `PlatformBuiltinTest` and `CliTest`
  (the platform unit tests were compiled and run only on Windows x64 for
  `1.134-beta`).
- Run windows-gated positive fixtures on Linux where applicable and confirm
  platform-gated fixtures skip rather than fail: `platform_cfg_os_branches`,
  `platform_cfg_conditional_imports`, `platform_cfg_capability_override`,
  `platform_cfg_capability_import_gate`, `platform_cfg_ir_elimination`,
  `platform_cfg_excluded_static_assert`, `platform_std_module_queries`,
  `platform_target_builtins`, `platform_target_command_*`,
  `platform_capability_override_*`, `platform_wora_cross_linux_elf`,
  `platform_terminal_unavailable_on_linux`, and the `target_profile_*`
  fixtures.
- Check fixture expectations that embed Windows host values (for example
  `platform_target_command_report`,
  `platform_target_command_capability_override`,
  `platform_target_command_multiple_overrides`,
  `platform_target_command_capability_cross`,
  `platform_capability_override_sequence`) and either extend them with
  Linux branches or mark them Windows-platform-gated so Linux results are
  honest.
- Verify negative fixtures `platform_linux_static_assert_on_windows` (targets
  Windows explicitly) and the cfg/builtin diagnostics still report `NRQ2015`,
  `NRQ2016`, `NRQ3015`, `NRQ3018`, `NRQ3047`, `NRQ5002` with expected exit
  codes on Linux.
- Add Linux-host-specific fixtures if needed for `portable` default triple,
  `is_host_target()` on Linux, and `-terminal`/`+terminal` ordering.

### 4. Cross-compilation checks from Linux

- From a Linux host, check and emit for a Windows x64 target:
  `--target-profile=explicit --target x86_64-pc-windows-msvc` with
  `nirqoba target`, `nirqoba check`, `--emit=llvm`, `--emit=llvm-raw` and
  `--emit=obj`. Expect the Windows platform report (`os: windows`, `abi:
  msvc`, 14 capabilities including `terminal`, `cross-compiling: yes`,
  executable linking unsupported), `target triple = "x86_64-pc-windows-msvc"`,
  the Windows `@cfg` arm selected, a COFF object and no `lib/win32` load
  unless imported under a true `@cfg`.
- Confirm linking an executable for the Windows target from Linux is
  rejected with `NRQ5015` and exit code 2, and that `--capability` overrides
  behave identically in cross mode.
- Do not claim cross-linking or execution support on either direction unless
  a runtime archive/linker design is implemented and validated separately.

### 5. Linux regression tests

- Run the full unit suite and the full `tests/run_tests.py` suite natively
  (with `--skip-memory-model` only if needed, recorded explicitly) and
  compare against the prior Linux baseline, distinguishing real failures
  from platform/Vulkan skips; never count skips as passes.
- Run the platform-focused filter natively:
  `--filter 'platform_|target_profile|target_triple'` plus the new
  `@cfg`/capability/target-command fixtures.
- Verify generated Linux x86_64 executables from the portable fixtures run
  and produce expected stdout/exit codes, and that object/assembly format
  checks see ELF/`elf64-x86-64` where expected.
- Record exact counts, skips, commit hashes and logs in this file and
  `docs/releases/VERSION_LOG_v2.md` when the run happens.

### 6. Graphics-repository integration considerations

- `github.com/builtbyahnaf/Nirqoba-Graphics` is a separate repository and
  must not be copied into or absorbed by this repository. Its GPU/Graphics
  sources and docs were out of scope for `1.134-beta` and were not modified
  or validated here.
- When Linux validation resumes, check integration from that separate repo
  against a native Linux Nirqoba build (platform queries in its build/config
  scripts, capability use, headless/CI builds), and record any findings
  there or in a dedicated follow-up milestone rather than duplicating the
  graphics code here.
- Preserve the existing GPU limitations recorded above and in
  `docs/reference/KNOWN_DEFECTS.md`; do not mark them resolved from this milestone.

### 7. Build tools and dependencies for the future Linux VM

- Same prerequisites as the historical native run: Linux x86_64 host,
  GCC/G++ 13+ (or compatible C++20 compiler), CMake 3.31+, Ninja 1.12+,
  Python 3.12+, OpenSSL 3.0 dev libraries, and the in-repo
  `toolchain/llvm-23.1.4-linux` LLVM/MLIR 23.1.4 build. A matching
  compiler-rt profile runtime (`build/.../lib/libclang_rt.profile-x86_64.a`)
  is needed only for PGO fixtures; those were not part of the `1.134-beta`
  validation scope.
- Keep builds serial (`--parallel 1`) on the shared VM so results match
  earlier records; note the actual distro, kernel, CPU and tool versions in
  the run log.

### 8. Exact future VM commands (to run and record; not yet run for `1.134-beta`)

```sh
# Environment from the historical native run; adjust paths to the VM.
export PATH=/tmp/opencode/tools:$PATH
export LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib
export LD_LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib

cmake -S . -B build/linux-1134 -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_PREFIX_PATH=/tmp/opencode/sysroot/usr \
  -DLLVM_DIR="$PWD/toolchain/llvm-23.1.4-linux/lib/cmake/llvm" \
  -DMLIR_DIR="$PWD/toolchain/llvm-23.1.4-linux/lib/cmake/mlir" \
  -DNIRQOBA_WERROR=OFF -DNIRQOBA_ENABLE_ASSERTS=ON
cmake --build build/linux-1134 --parallel 1

./build/linux-1134/tests/nirqoba_unit_tests
./build/linux-1134/tests/nirqoba_unit_tests PlatformTest
./build/linux-1134/tests/nirqoba_unit_tests CfgTest
./build/linux-1134/tests/nirqoba_unit_tests PlatformBuiltinTest
./build/linux-1134/tests/nirqoba_unit_tests CliTest

./build/linux-1134/bin/nirqoba target
./build/linux-1134/bin/nirqoba target \
  --target-profile=explicit --target x86_64-pc-windows-msvc \
  --capability=+terminal

python3 tests/run_tests.py --compiler build/linux-1134/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180 \
  --filter 'platform_|target_profile|target_triple'
python3 tests/run_tests.py --compiler build/linux-1134/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180

# Cross-target checks from Linux to Windows x64 (check/IR/obj only; exe must fail NRQ5015).
PROBE=path/to/cross_probe.nrqba  # fixture with @cfg(os("windows"))/@cfg(os("linux")) arms
./build/linux-1134/bin/nirqoba check --target-profile=explicit \
  --target x86_64-pc-windows-msvc "$PROBE"
./build/linux-1134/bin/nirqoba build --emit=llvm --target-profile=explicit \
  --target x86_64-pc-windows-msvc "$PROBE"
./build/linux-1134/bin/nirqoba build --emit=obj --target-profile=explicit \
  --target x86_64-pc-windows-msvc "$PROBE"
./build/linux-1134/bin/nirqoba build --target-profile=explicit \
  --target x86_64-pc-windows-msvc "$PROBE"   # must exit 2 with NRQ5015
```

Exit criteria for closing this section: all of the above run on the recorded
Linux VM, with exact results committed to this file and
`docs/releases/VERSION_LOG_v2.md`; skipped platform fixtures are reported as skips,
not passes; any failure is diagnosed and either fixed with tests or recorded
as a known defect. Until then `1.134-beta` Linux support remains deferred.

## Deferred for `1.138-beta` (fine-grained conditional compilation & portable module architecture)

**Status: deferred, not started, not claimed.** No Linux host build, unit run,
integration run, benchmark, ELF executable run or runtime validation was
performed for `1.138-beta`. All prior native Linux results in this file belong
to `1.1-stable` and its predecessors; the `1.134-beta` section above remains
deferred as written, and neither validates this milestone. Windows x64
validation for `1.138-beta` is recorded in `docs/releases/VERSION_LOG_v2.md`; it uses
Windows-hosted cross-target checks for Linux and does not substitute for the
native checks below. Nothing in this section is complete until a native Linux
run is executed and its exact results and commit are recorded here. Until
then `1.138-beta` Linux support is not claimed.

### Scope of the `1.138-beta` changes that need Linux validation

- **Parser nested `@cfg` filtering** (`compiler/lib/Frontend/Parser.cpp`):
  conditional struct fields, class fields/methods, enum variants, interface
  methods and associated types, impl methods/associated declarations, trait
  members, nested declarations where the grammar permits, member annotation
  ordering, active conflict detection (`NRQ2018`) and `Program::ExcludedDecl`
  recording.
- **New `@cfg` predicates**: `vendor`, `environment`, `pointer_bits(32|64)`,
  `host_abi`, `config`; target-vs-host-vs-configuration separation. `config`
  is driven by repeatable CLI `--cfg-symbol=<name>` / `--cfg-symbol <name>`
  and shown as `cfg-symbols: ...` in `nirqoba target` when present.
- **Semantic excluded-member handling** (`compiler/lib/Sema/TypeChecker.cpp`):
  `NRQ2017` for uses of excluded declarations/members across struct init,
  calls, fields, enum variants, methods, name uses and annotations, with
  dedupe; excluded fields out of layout, excluded enum variants out of
  representation, excluded methods out of overloads and conformance.
- **Conditional layout/ABI**: target-specific `@repr(C)` struct layouts,
  alignment/padding/offsets, deterministic conditional enum representation,
  Linux SysV x86_64 layout for conditional arms, and object emission for the
  Linux target (`platform_cfg_conditional_abi_layout_cross_obj` fixture).
- **Portable module overlays** (`compiler/lib/Driver/ModuleResolver.cpp`,
  `CompilationPipeline.cpp`): `lib/platform/<selector>/<module>.nrqba`
  discovery and specificity selection (OS/arch/ABI/environment components,
  `common` fallback), no wrong-platform loading, missing implementation
  `NRQ2020`, ambiguous selector `NRQ2019`, overlay import cycles.
- **Stdlib and CLI**: `lib/std/platform.nrqba` new wrappers `current_abi()`,
  `current_vendor()`, `current_environment()`, `current_endian()`; `nirqoba
  target --cfg-symbol` output; `--cfg-symbol` validation (`NRQ5002` exit 2).

### 1. Native Linux parser and semantic validation

- Build the compiler and unit tests natively and run the parser/CLI tests:
  `nirqoba_unit_tests CfgTest` (36 tests on Windows x64), `CfgTest` covers
  nested fields/class/enum/interface/impl, active conflicts, invalid
  predicates, excluded records, new predicates and `pointer_bits`; run it and
  record the exact native count.
- Run `nirqoba_unit_tests CfgSemanticsTest` (4 TypeChecker tests on Windows
  x64) and `CliTest` (includes `--cfg-symbol` parsing, `target` with symbols,
  missing/invalid symbol diagnostics). Record exact native counts and any
  Linux-only failures.
- Verify nested `@cfg` syntax/diagnostics natively: `NRQ2015` invalid
  predicate/value/argument, `NRQ2016` unknown capability, `NRQ2017` excluded
  declaration/member use message and dedupe, `NRQ2018` conflicting active
  arms, `NRQ2001` import ordering.
- Confirm declaration ordering and visibility of surviving members are
  preserved and that excluded members are syntax-checked but not registered.
- Confirm `@cfg` remains rejected on statements/expressions, and that
  `@repr(C)` remains top-level-only with conditional fields.

### 2. Nested conditional declaration tests

- Run the new positive fixtures natively on Linux where they are not
  Windows-platform-gated, and add Linux-specific arms or dedicated fixtures
  where expectations embed Windows outputs:
  `platform_cfg_nested_fields`, `platform_cfg_nested_fields_linux_check`,
  `platform_cfg_conditional_enum`, `platform_cfg_conditional_class_members`,
  `platform_cfg_conditional_interface_impl`,
  `platform_cfg_default_predicates`, `platform_cfg_configured_predicates`,
  `platform_cfg_cross_host_target_predicates`,
  `platform_cfg_conditional_generic_overloads`,
  `platform_cfg_windows_isolation`,
  `platform_cfg_windows_isolation_linux_check`,
  `platform_cfg_conditional_abi_layout_cross_obj`.
- Run the negative fixtures natively and verify exact codes/exit status:
  `platform_cfg_excluded_struct_use_negative`,
  `platform_cfg_conflict_struct_negative`,
  `platform_cfg_conflict_member_negative`,
  `platform_cfg_invalid_pointer_bits_negative`,
  `platform_cfg_unknown_nested_predicate_negative`,
  `platform_cfg_symbol_invalid_negative`,
  `platform_cfg_excluded_enum_variant_negative`,
  `platform_cfg_excluded_class_method_negative`,
  `platform_cfg_interface_missing_impl_negative`,
  `platform_cfg_excluded_generic_overload_negative`,
  `platform_cfg_pointer_bits_range_negative`,
  `platform_cfg_conflict_method_negative`.
- Confirm `platform_cfg_unknown_predicate` reports the expanded predicate
  list including `config`, `vendor`, `environment`, `pointer_bits` and
  `host_abi`.
- Re-verify Windows-gated fixtures skip rather than fail on Linux and record
  skips as skips, never as passes.

### 3. POSIX-specific implementation selection

- Verify `lib/platform/common`, `linux`, `x86_64`, `linux-x86_64` (and
  order-insensitive `x86_64-linux`) overlays resolve deterministically on a
  Linux host, with specificity based on distinct matched categories (OS,
  arch, ABI, environment) and `common` at specificity 0.
- Run overlay fixtures natively: `platform_portable_overlay_windows`,
  `platform_portable_overlay_linux_cross`,
  `platform_overlay_common_fallback`, `platform_overlay_specificity_wins`,
  `platform_overlay_missing_negative`, `platform_overlay_ambiguous_negative`,
  `platform_overlay_cycle_negative`.
- Verify a Linux-native import of a portable overlay loads only the Linux
  arm, never `lib/platform/windows/*` or `lib/win32`, and that Windows-only
  modules remain unloadable on Linux unless imported under a true `@cfg`.
- Add or run a Linux-native POSIX backend fixture if the overlay selection
  is to be demonstrated beyond `check`/IR/object emission. No POSIX terminal
  backend exists yet; do not add `terminal` to the Linux default capability
  set as part of this milestone.
- Confirm missing applicable implementation reports `NRQ2020` and
  equal-specificity ties report `NRQ2019` with selector/path details on Linux,
  and that ordinary missing modules still report `NRQ2028` when no overlay
  candidate exists.

### 4. Linux type-layout and ABI verification

- Validate target-specific `@repr(C)` layouts natively: conditional fields
  produce the Linux SysV x86_64 size/alignment/offsets, excluded Windows
  pointer fields do not contribute padding or size, and conditional enum
  variants produce deterministic Linux representation.
- Check `--emit=layout` on the nested-field and ABI fixtures natively and
  record exact sizes/alignments/offsets for `x86_64-unknown-linux-gnu`; the
  Windows-hosted cross checks are not a native execution check.
- Confirm LLVM lowering and object emission for conditional layouts use the
  Linux triple/data layout and produce ELF64 x86-64 objects
  (`file format elf64-x86-64`) when built natively and cross-targeted.
- Verify conditional interface/impl conformance and generic overload
  resolution on Linux: excluded members do not enter conformance or overload
  sets; using an excluded member reports `NRQ2017` with the Linux triple.

### 5. Linux module resolution and standard-library gaps

- Verify module overlay discovery works when the project root and
  `--module-path`/search roots differ on Linux, including the case where a
  `lib/platform` candidate exists but no selector matches. Document the
  discovery roots in the native run log.
- Confirm `lib/std/platform.nrqba` new wrappers on Linux: `current_abi()`
  returns `gnu`, `current_vendor()` returns `unknown` on
  `x86_64-unknown-linux-gnu`, `current_environment()` returns `gnu` (or the
  actual distro/triple environment), `current_endian()` returns `little`;
  `pointer_bits()` is 64.
- Standard-library gaps unchanged from `1.134-beta`: no POSIX terminal
  backend (`terminal` absent by default, module empty unless overridden);
  other OS-specific modules (Win32, Vulkan) still rely on explicit imports
  and OS docs. There is no capability-gated replacement for `terminal` yet,
  and no project manifest integration for capabilities or config symbols.
- Verify `terminal` remains an empty module on Linux and conditional imports
  under `@cfg(capability("terminal"))` are dropped by default, including
  when combined with `@cfg(config("..."))` and target predicates.

### 6. Linux cross-compilation regression coverage

- From a Linux host, cross-target Windows x64 (`x86_64-pc-windows-msvc`)
  with the new predicates and overlays: verify `nirqoba target` reports
  `os: windows`, `abi: msvc`, `vendor: pc`, `environment: msvc`,
  `pointer-bits: 64`, 14 capabilities including `terminal`, `cross-compiling:
  yes`, `executable-linking: unsupported`; `nirqoba check`, `--emit=llvm`,
  `--emit=llvm-raw` and `--emit=obj` select only Windows arms, resolve
  `lib/platform/windows/*` (never `linux/*`), and emit a COFF object.
- Verify `@cfg(host_os("linux"))`/`@cfg(host_abi("gnu"))` stay true for the
  Linux host while target predicates see Windows, including
  `platform_cfg_cross_host_target_predicates`; verify `config(...)` and
  `--cfg-symbol` do not alter the cross target.
- Confirm cross-target executable linking from Linux to Windows is still
  rejected with `NRQ5015` exit 2, and that missing/ambiguous overlay
  diagnostics (`NRQ2020`/`NRQ2019`) behave identically in cross mode.
- Do not claim cross-linking or execution support unless a runtime
  archive/linker design is implemented and validated separately.

### 7. Required toolchains and dependencies for the future Linux VM

- Same prerequisites as the historical native run: Linux x86_64 host,
  GCC/G++ 13+ (or compatible C++20 compiler), CMake 3.31+, Ninja 1.12+,
  Python 3.12+, OpenSSL 3.0 dev libraries, and the in-repo
  `toolchain/llvm-23.1.4-linux` LLVM/MLIR 23.1.4 build. A matching
  compiler-rt profile runtime (`build/.../lib/libclang_rt.profile-x86_64.a`)
  is needed only for PGO fixtures, which are outside the `1.138-beta` scope.
- A Windows-target cross object check needs only LLVM's target backend (COFF
  emission); it does not need a Windows linker, sysroot or runtime archive.
- Keep builds serial (`--parallel 1`) on the shared VM so results match
  earlier records; note the actual distro, kernel, CPU, compiler, Ninja,
  Python and LLVM versions in the run log.
- Do not modify or absorb the separate `Nirqoba-Graphics` repository during
  Linux validation; its graphics sources/docs remain out of scope for this
  milestone.

### 8. Exact future VM commands (to run and record; not yet run for `1.138-beta`)

```sh
# Environment from the historical native run; adjust paths to the VM.
export PATH=/tmp/opencode/tools:$PATH
export LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib
export LD_LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib

cmake -S . -B build/linux-1138 -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_PREFIX_PATH=/tmp/opencode/sysroot/usr \
  -DLLVM_DIR="$PWD/toolchain/llvm-23.1.4-linux/lib/cmake/llvm" \
  -DMLIR_DIR="$PWD/toolchain/llvm-23.1.4-linux/lib/cmake/mlir" \
  -DNIRQOBA_WERROR=OFF -DNIRQOBA_ENABLE_ASSERTS=ON
cmake --build build/linux-1138 --parallel 1

./build/linux-1138/tests/nirqoba_unit_tests CfgTest
./build/linux-1138/tests/nirqoba_unit_tests CfgSemanticsTest
./build/linux-1138/tests/nirqoba_unit_tests PlatformTest
./build/linux-1138/tests/nirqoba_unit_tests PlatformBuiltinTest
./build/linux-1138/tests/nirqoba_unit_tests CliTest

./build/linux-1138/bin/nirqoba target
./build/linux-1138/bin/nirqoba target --cfg-symbol=use_alt
./build/linux-1138/bin/nirqoba target \
  --target-profile=explicit --target x86_64-pc-windows-msvc \
  --capability=+terminal

# Native platform/cfg/overlay fixtures.
python3 tests/run_tests.py --compiler build/linux-1138/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180 \
  --filter 'platform_|target_profile|target_triple|cfg_'

# Examples: native Linux run/check and Windows cross check.
./build/linux-1138/bin/nirqoba run examples/portable/main.nrqba
./build/linux-1138/bin/nirqoba check examples/portable/main.nrqba
./build/linux-1138/bin/nirqoba check examples/portable/diagnostics/conflicting_arms.nrqba
./build/linux-1138/bin/nirqoba check \
  examples/portable/diagnostics/missing_implementation/main.nrqba  # NRQ2020 on Linux
./build/linux-1138/bin/nirqoba build --emit=obj examples/portable/main.nrqba
./build/linux-1138/bin/nirqoba check --target-profile=explicit \
  --target x86_64-pc-windows-msvc examples/portable/main.nrqba
./build/linux-1138/bin/nirqoba check --target-profile=explicit \
  --target x86_64-pc-windows-msvc \
  examples/portable/diagnostics/missing_implementation/main.nrqba

# Cross-target checks from Linux to Windows x64 (check/IR/obj only; exe must fail NRQ5015).
PROBE=tests/integration/positive/platform_cfg_cross_host_target_predicates/main.nrqba
./build/linux-1138/bin/nirqoba check --target-profile=explicit \
  --target x86_64-pc-windows-msvc "$PROBE"
./build/linux-1138/bin/nirqoba build --emit=llvm --target-profile=explicit \
  --target x86_64-pc-windows-msvc "$PROBE"
./build/linux-1138/bin/nirqoba build --emit=obj --target-profile=explicit \
  --target x86_64-pc-windows-msvc "$PROBE"
./build/linux-1138/bin/nirqoba build --target-profile=explicit \
  --target x86_64-pc-windows-msvc "$PROBE"   # must exit 2 with NRQ5015
python3 tests/run_tests.py --compiler build/linux-1138/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180
```

### 9. Implementation changes required before Linux can be considered supported

- Complete and record every native check above with exact counts, skips,
  command output, commit hash and VM environment details in this file and
  `docs/releases/VERSION_LOG_v2.md`; fix any Linux-only failure in source/tests rather
  than weakening expectations.
- Resolve any Linux-specific mismatch in overlay discovery roots, selector
  matching, parser diagnostics, layout lowering or ELF object emission found
  by the native run, and add regression fixtures for each fix.
- Add a validated POSIX terminal backend before adding `terminal` to the
  Linux default capability set; until then Linux default stays at 13
  capabilities and `lib/std/terminal.nrqba` stays an empty module there.
- Keep cross-target executable linking rejected until a Linux runtime archive,
  cross-linker and sysroot design are implemented and validated.
- Provide native Linux validation results for the existing compiler, stdlib
  and runtime regression suites in addition to the new `1.138-beta`
  platform/cfg fixtures before claiming Linux support for this milestone.

Exit criteria for closing this section: all of the above run on the recorded
Linux VM, with exact results committed to this file and
`docs/releases/VERSION_LOG_v2.md`; skipped platform fixtures are reported as skips,
not passes; any failure is diagnosed and either fixed with tests or recorded
as a known defect. Until then `1.138-beta` Linux support remains deferred.


---

## `1.143-beta` deferred Linux work (not validated)

**Status:** Windows x64 is the only validated target for `1.143-beta`. No
native Linux build, unit run, integration/memory-model run, POSIX FFI probe or
ELF executable validation was performed for this milestone. Native Linux
validation from `1.1-stable` and the `1.134-beta`/`1.138-beta` deferred records
above remain historical and do not validate this milestone. All work below must
run in a separate Linux VM effort; do not add `terminal` to the Linux default
capability set or claim Linux terminal support until it passes.

### 1. POSIX terminal backend requirements for NirqoTUI (future framework work)

- Implement a NirqoTUI-owned POSIX terminal backend (not core Nirqoba) using
  `termios`/`tcgetattr`/`tcsetattr`, `ioctl`/`TIOCGWINSZ` for size and
  `TIOCSWINSZ`/SIGWINCH handling, and raw/cbreak mode setup/restore.
- Input must read bytes from the tty, handle `EINTR`/partial reads, parse
  UTF-8 and escape sequences (arrows/function keys, mouse SGR/X10, focus,
  bracketed paste, modifiers) and deliver resize events. It must not use the
  Windows legacy `ReadConsoleInputA` model.
- Output must produce exact UTF-8 ANSI/VT sequences without CRT buffering,
  with alternate screen, cursor visibility, synchronized output, SGR
  style/color-depth fallback, SGR reset and cursor-position restoration owned
  by NirqoTUI's serializer and session guard.
- Session restore must save/restore termios flags, cursor visibility, SGR
  state, alternate screen and any enabled mouse/focus/paste modes on normal
  exit, early return, propagated errors and as far as possible on signals
  (SIGINT/SIGTERM/SIGQUIT/SIGHUP) or panic. Forced `SIGKILL`/process death
  cannot run cleanup; document that limit.
- Do not add a POSIX backend to `lib/std/terminal.nrqba` in `1.143-beta` or
  expose Windows-only declarations as portable Linux APIs. Keep the Linux
  capability default at 13 without `terminal`.

### 2. `termios`, `ioctl`, and terminal input handling requirements

- Raw mode: clear `ICANON`, `ECHO`, `ISIG` (or handle signals deliberately),
  `IEXTEN`, `IXON`, `ICRNL` as required; set non-blocking or use `poll`/`select`
  timeouts; restore the exact original `termios` saved before changes.
- Read paths: test partial UTF-8 sequences across reads, invalid bytes,
  combining marks, CJK, emoji ZWJ/VS16/regional indicators, bracketed paste
  chunks, mouse reports, resize during input, EOF/hangup, and EINTR retry.
- Output paths: test exact bytes with `write(2)` complete-write loops,
  embedded NUL-free UTF-8, large frames, partial writes under a slow pty,
  broken pipe/EPIPE behavior (SIGPIPE masked per runtime), and ordering with
  `print` (runtime shares stdout mutex in `io_linux.cpp`).
- Control/session behavior: verify signal handlers/restoration, terminal
  resize, foreground/background process-group behavior (`tcsetpgrp` if
  required), and that a child process cannot leave the parent pty raw after a
  handled failure.

### 3. POSIX waiting and timing implementations

- `runtime/src/time_linux.cpp` contains compile-parity implementations of
  `nrq_monotonic_ns` (`CLOCK_MONOTONIC`), `nrq_time_sleep_ms`/`us`
  (`nanosleep` with EINTR loop), wall clock (`CLOCK_REALTIME`) and stubs for
  handle waiting. Build and validate them natively; verify monotonic
  non-decreasing behavior, nanosecond scaling, EINTR handling, large duration
  conversion and overflow validation.
- Replace or extend the handle-wait stubs with a validated POSIX design (for
  example `poll`/`epoll` over a fd or eventfd abstraction) while keeping
  `ptr void` handle ownership explicit and documenting that POSIX handles are
  not Windows HANDLEs. Do not pretend the current stubs wait successfully.
- Validate deadline saturation, remaining-time rounding, elapsed helpers,
  timeout-aware waiting, early wakeup re-check loops, cancellation/interruption
  policy, and no exact-sleep/FPS claims on Linux.

### 4. UTF-8 terminal input/output behavior

- Verify Linux runtimes preserve exact UTF-8 bytes through `io.write_stdout`
  and `print`; no locale/code-page conversion should occur in the runtime.
- Validate `std/unicode` on Linux natively: strict UTF-8 validation, invalid/
  truncated sequences, NUL scalar handling, UTF-16 surrogate pairs (even
  though Linux terminals use UTF-8), grapheme count/boundary/next, display width
  for combining/CJK/emoji/ZWJ/RI/modifiers, and safe slicing.
- Confirm `tests/unit/unicode_test.cpp` executes the complete official 1187-line
  Unicode 15.1 `GraphemeBreakTest` fixture on Linux and passes. Confirm the
  generated tables (`scripts/generate_unicode_tables.py`) reproduce the
  committed `runtime/src/unicode_tables.inc` byte-for-byte on Linux.

### 5. Native ABI and FFI validation

- Build/run real native Linux FFI probes for `extern "C"` calling convention,
  pointer/out-pointer, fixed-width integers, opaque handles, `@repr(C)` layout,
  arrays/UTF-16 buffers, callbacks (`qsort` and a POSIX callback such as
  `pthread_create`/`signal`), and native errno/return error retrieval. Do not
  use mocked FFI.
- Confirm `__stdcall`/`__cdecl` declarations behave as intended on x86_64
  System V ABI and that Windows-only probes remain excluded by `platforms`
  metadata rather than accidentally passing as Linux ABI proof.
- Add Linux-appropriate native interop checks if a future POSIX backend needs
  them (`open`/`read`/`write`/`poll`/`close`, `termios`, `ioctl`), while keeping
  the OS-specific abstractions outside core stdlib.

### 6. Linux Unicode and display-width test execution

- Run fixtures using only the repository's Python/Nirqoba test runner and the
  committed official Unicode fixture under `tests/unicode/`.
- Verify `UnicodeTest`, `TimeWallClockTest`, `IoTest`, new `nirqotui_*`
  fixtures (only those marked portable or explicitly adapted; Windows-only
  console fixtures must skip) and the existing terminal capability tests.
- Validate `platform.supports_terminal()` is false for default Linux targets,
  true only with `--capability=+terminal`, and `lib/std/terminal.nrqba`
  remains empty by default. Keep cross-target executable linking rejected as
  documented for `1.138-beta`.

### 7. Linux cleanup and signal-handling considerations

- Verify `Drop`/`defer`/owning field cleanup on Linux for native file
  descriptors, `fs.File`, process handles and threads; run the cleanup
  memory-model fixtures and add FD-leak probes if needed.
- POSIX signal handling cannot be treated as equivalent to Win32
  `SetConsoleCtrlHandler`: document async-signal-safety limits, handler
  restoration, `sigaction` flags, EINTR interactions and process-group signal
  delivery. Test cleanup across normal exit, early return, propagated Result
  errors, partial initialization, transfer, repeated close, and signal-based
  interruption where safe.
- Confirm panic/abort/`system.exit`/SIGKILL limits are documented and that no
  Linux terminal session is promised to restore after forced termination.

### 8. Standard-library portability gaps

- `std/terminal.nrqba` is Windows-only; no POSIX terminal module/implementation
  exists. Do not mark Linux terminal available merely because cross-target
  compilation succeeds.
- `std/time.nrqba` handle waiting has Windows semantics (`WaitForSingleObject`,
  `ptr void` handles); Linux handle waiting and its API mapping remain
  deferred.
- `std/unicode.nrqba` and runtime `unicode.cpp` are portable sources compiled
  into both runtime configurations, but Linux native execution remains
  unvalidated.
- Known language/FFI gaps recorded in `docs/TODO.md` (no C `union`, bitfields,
  pointer-to-integer casts, mutable callback context/global state) apply on
  Linux too; do not silently substitute C++/Rust/Python for missing Nirqoba
  functionality.

### 9. Required dependencies and build tools for the VM

- Linux x86_64 host with GCC/G++ 13+ (C++20), CMake 3.31+, Ninja 1.12+,
  Python 3.12+ and the in-repo `toolchain/llvm-23.1.4-linux` LLVM/MLIR 23.1.4
  build; OpenSSL 3.0 dev libraries only for networking/TLS fixtures outside
  this milestone. PGO runtime (`libclang_rt.profile-x86_64.a`) is only needed
  for PGO fixtures, outside `1.143-beta` scope.
- Record distro/kernel, CPU, compiler, Ninja, Python, LLVM versions and the
  exact tree/commit hash in the native run log. Build serially on a shared VM.

### 10. Exact future VM build/test/integration procedures (not yet run for `1.143-beta`)

```sh
export PATH=/tmp/opencode/tools:$PATH
export LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib
export LD_LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib

cmake -S . -B build/linux-1143 -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_PREFIX_PATH=/tmp/opencode/sysroot/usr \
  -DLLVM_DIR="$PWD/toolchain/llvm-23.1.4-linux/lib/cmake/llvm" \
  -DMLIR_DIR="$PWD/toolchain/llvm-23.1.4-linux/lib/cmake/mlir" \
  -DNIRQOBA_WERROR=OFF -DNIRQOBA_ENABLE_ASSERTS=ON
cmake --build build/linux-1143 --parallel 1

./build/linux-1143/tests/nirqoba_unit_tests UnicodeTest
./build/linux-1143/tests/nirqoba_unit_tests TimeWallClockTest
./build/linux-1143/tests/nirqoba_unit_tests IoTest

python3 tests/run_tests.py --compiler build/linux-1143/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180 \
  --filter 'nirqotui_|std_terminal_|std_time_|std_io_|ffi_|platform_'

python3 tests/run_tests.py --compiler build/linux-1143/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180 \
  --filter 'memory_model/(drop_|propagate_result_cleanup|uninit_user_drop_partial|field_move_early_return|field_move_error_propagation|discarded_temporary_drop|generic_owned_text_cleanup|manual_automatic_cleanup|concurrency_cleanup|std_io_process_cleanup|std_process_stream_cleanup)'

# Unicode table reproducibility and portable probes (adapt Windows-only
# console probes; they must skip on Linux rather than claim console validation).
python3 scripts/generate_unicode_tables.py build/ucd build/unicode_tables_check.inc
cmp runtime/src/unicode_tables.inc build/unicode_tables_check.inc

# Native terminal/POSIX FFI work belongs to the future NirqoTUI Linux backend;
# do not treat Windows tests skipped on Linux as passed Linux results.
python3 tests/run_tests.py --compiler build/linux-1143/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180
```

Exit criteria: all applicable native Linux unit/integration/memory-model
checks pass with exact counts, Windows-only fixtures are explicitly reported
as skips, table generation is byte-reproducible, POSIX timing/handle-wait
behavior is validated or documented as unsupported, and no Linux terminal
support is claimed until a POSIX terminal backend exists and passes its own
session/signal tests on the VM.

---

## `1.147-beta` deferred Linux work (event-driven programming, callbacks, events, cancellation and monotonic timers) (not validated)

**Status:** Linux x86_64 was **not** built, run or validated for
`1.147-beta`. Windows x64 is the only validated target. Earlier native Linux
records in this file belong to earlier trees and milestones and do not validate
the additions below. No Linux event-wait, cancellation-signal or timer
behavior is claimed.

### Scope of the `1.147-beta` changes that need Linux validation

- **Events:** `runtime/include/nirqoba/runtime/event.h`,
  `runtime/src/event_windows.cpp` (Win32 kernel events and
  `WaitForMultipleObjects`) and `runtime/src/event_linux.cpp` (an explicit
  unsupported stub: create returns null, waits return `NRQ_EVENT_UNSUPPORTED`,
  `live_count` stays 0, destroy is a no-op). Event manual/auto-reset
  semantics, wait-any/wait-all, cancellation priority and runtime-shutdown
  waiter drain have no POSIX backend yet.
- **Cancellation wait signal:** `runtime/src/cancel_signal.h`,
  `cancel_signal_windows.cpp` and `cancel_signal_linux.cpp`. The Windows
  backend provides a native manual-reset wait signal leased by
  cancellation-aware event waits; the Linux source currently reports no native
  signal. The shared `cancel.cpp`/`future.cpp` callback-context, ownership
  release, clear/destroy reentrancy and install-loop changes still need native
  Linux thread-race validation.
- **Monotonic timers:** `runtime/include/nirqoba/runtime/timer.h` and
  `runtime/src/timer.cpp` are portable C++20 source (a lazily started service
  thread, monotonic clock and condition variables), but were not compiled,
  run or stress-tested natively on Linux for `1.147-beta`. Timer waiter
  tracking, cancellation polling slices, drift-aware repeating scheduling,
  overflow saturation and the static-destruction exit guard need Linux
  validation.
- **Shutdown order:** `runtime/src/io_linux.cpp` was updated to mirror the
  Windows order (`timer` -> `event` -> `cancel` -> `future` -> ...). The
  Linux shutdown drain/wakeup behavior needs to be exercised natively.
- **Compiler exposure:** `TypeChecker.cpp`/`TirToMlir.cpp` builtin checks,
  `event.*`/`timer.*` shadow guards and `RuntimeAttributes.h` attributes need
  native Linux compile/run regression checks (the source is shared, but no
  Linux build was recorded for this milestone).

### 1. POSIX event backend required before Linux event support

Implement `event_linux.cpp` instead of the unsupported stub, using a portable
interface equivalent to the event API: manual-reset and auto-reset events,
`set`/`reset`, tri-state `is_set` (or the documented auto-reset limitation),
signal-notification waits, wait-any (zero-based signaled index), wait-all,
monotonic deadline waits and bounded/infinite timeouts. The backend must
preserve the documented limits (up to 64 events for wait-any, 63 for
cancel-aware wait-any), reject duplicate/null cases, report
`INVALID`/`TOO_MANY`/`ERROR` as specified, and give cancellation priority over
a signaled event without consuming an auto-reset notification. POSIX
`poll`/`eventfd`/futex-based designs are acceptable only if they preserve
auto-reset consumption, wait-all semantics and multiple-waiter behavior; do
not silently emulate weaker semantics. Implement the POSIX cancellation wait
signal (or update the portable fallback contract and cancellation latency
documentation) and a Linux shutdown drain that wakes wait-all/wait-any waiters
before closing resources.

### 2. Native Linux unit and integration validation

Build natively and run the exact suites with reporting that does not count
skips as passes:

```sh
# after a native Linux configure/build such as build/linux-1147
./build/linux-1147/tests/nirqoba_unit_tests EventTest
./build/linux-1147/tests/nirqoba_unit_tests TimerTest
./build/linux-1147/tests/nirqoba_unit_tests CancelTest
./build/linux-1147/tests/nirqoba_unit_tests FutureTest
# then the full unit suite when feasible
./build/linux-1147/tests/nirqoba_unit_tests

python3 tests/run_tests.py --compiler build/linux-1147/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 \
  --filter 'callback_register_deregister|callback_context_ownership|callback_cleanup_outstanding|event_api_basic|event_cancel_aware_wait|event_coordination_worker|timer_api_basic|task_cancel_join_basic|task_async_error_propagation|event_create_bad_flag|event_wait_bad_timeout|timer_create_bad_interval|callback_then_ctx_bad_context|callback_then_owned_missing_release|event_timer_shadowed_locals|event_callback_timer_stress|std_cancel_api|std_future_api|task_cancellation_basic|task_scope_failure_cancels_siblings'

python3 tests/run_tests.py --compiler build/linux-1147/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 \
  --filter 'memory_model/(concurrency_cleanup|drop_|propagate_result_cleanup|uninit_user_drop_partial|field_move_early_return|field_move_error_propagation|discarded_temporary_drop|generic_owned_text_cleanup|manual_automatic_cleanup)'
```

Expected handling on Linux until the POSIX backend lands:

- The five **negative** compile-only fixtures
  (`event_create_bad_flag`, `event_wait_bad_timeout`,
  `timer_create_bad_interval`, `callback_then_ctx_bad_context`,
  `callback_then_owned_missing_release`) should produce the same diagnostics
  on every target and must pass natively.
- `event_timer_shadowed_locals` is portable shadowing regression and should
  pass natively.
- The runtime **win32** fixtures (`event_api_basic`, `event_cancel_aware_wait`,
  `event_coordination_worker`, `timer_api_basic`,
  `event_callback_timer_stress`) carry `"platforms": ["win32"]` and must be
  reported as explicit skips on Linux, not as passes. Once the POSIX event
  backend exists, add a native Linux event fixture set rather than merely
  removing the platform guard.
- Portable callback/task fixtures (`callback_*`,
  `task_cancel_join_basic`, `task_async_error_propagation`) should run
  natively and need validation with the explicit callback contexts.
- `EventTest`/`TimerTest` currently contain Windows-backed event assertions and
  must be split or guarded for non-Windows targets so unsupported behavior is
  reported as explicit skips/failures rather than crashes; Linux-specific
  backend tests must be added with the POSIX implementation.

### 3. Stress, concurrency and leak checks required on Linux

- Run `event_callback_timer_stress` natively once events/timers are ported,
  checking the eight invariants (100 fires, sum 4950, 100 cancellation
  callbacks, 200 releases, and all live-count baselines restored).
- Repeat stress runs and a thread-race stress set covering callback
  replacement, `clear_*` racing callback execution, `cancel.destroy` from its
  own callback, multiple waiters on auto-reset/manual-reset events, wait-all
  drain at shutdown and repeating timer coalescing. Record exact pass/fail/
  skip/timeout counts and exit codes; skips are not passes.
- Re-run `valgrind`/ASan or equivalent if available on the VM to check the
  timer service thread, token wait-signal lease release and callback context
  lifetime paths.

### 4. Build/toolchain record and exit criteria

Record distro/kernel, CPU, compiler, CMake, Ninja, Python and LLVM versions
and the exact tree/commit hash used for the native Linux run; do not reuse
earlier `1.134-beta`/`1.138-beta`/`1.143-beta` results as validation for
`1.147-beta`. Exit criteria: a real POSIX event backend (or an explicitly
documented unsupported contract until implemented), native Linux compilation
and test results for all portable unit/integration/stress checks, explicit
platform skips for Windows-only fixtures, and no Linux event/timer validation
claimed before those results exist. Until then, Linux native validation
remains deferred exactly as stated above.

---

## `1.151-beta` deferred Linux validation (runtime hardening, HMMM/CDMM performance) (not validated)

### Scope of the `1.151-beta` changes that need Linux validation

- **Opened-handle identity and truncation:** new runtime APIs
  `nrq_fs_file_same` and `nrq_fs_file_truncate` in
  `runtime/include/nirqoba/runtime/fs_ops.h`, Windows
  `runtime/src/fs.cpp`, and Linux source `runtime/src/fs_linux.cpp`; std
  `File.same_file` / `File.truncate` in `lib/std/fs.nrqba`. The Linux source
  uses `fstat` (`st_dev`/`st_ino`) and `ftruncate`; it was not compiled or run
  natively for this milestone. The new unit tests
  `HandleIdentityDetectsHardLinksAndDistinctFiles` and
  `HandleTruncateResizesAndPreservesOffset` in
  `tests/unit/fs_stream_test.cpp` must pass on Linux, including read-only
  denial and preserved offset.
- **Handle-safe GZIP same-path flow:**
  `lib/std/compression.nrqba` opens the destination without `open_truncate`,
  compares open handles, rejects aliases before truncating, then uses
  `writer.truncate(0)` before writing. Native Linux validation must cover
  `std_fs_handle_identity_truncate`,
  `std_compression_gzip_truncate_existing`, and the existing
  `std_compression_gzip_same_path_alias` where platform guards apply; aliases,
  existing longer destinations, missing files and cleanup must behave as
  documented in `docs/stdlib/compression.md`.
- **Direct builder range copy:** compiler/Sema/lowering
  `string_builder.append_range` plus
  `nrq_string_builder_append_range` in
  `runtime/src/string_linux.cpp`; fixture
  `tests/integration/positive/string_builder_append_range` must compile and
  pass natively, including invalid/empty ranges and growth across appends.
- **JSON hot paths and checked serialization:** `lib/std/json.nrqba` changes
  (slot-table `index_rehash`, `INDEX_SHRINK_MIN_CAPACITY` shrink-to-floor,
  conservative `may_be_unserializable` hint, one-pass `write_node_strict`,
  validate-first fallback, parser helpers). Validate
  `std_json_api`, `std_json_conformance`, `std_json_index_invariants` (2500-key
  shrink block) and `std_json_serialization_checked` natively, preserving
  RFC 8259 output, UTF-8 handling and entry order.
- **HMMM/CDMM performance evidence:** the paired stdlib benchmark record
  `benchmarks/stdlib_perf/results-1.151-beta-windows-x64.json` is Windows x64
  only. `docs/memory-model/hmmm-performance.md` and
  `benchmarks/stdlib_perf/README.md` record observed wins and regressions; no
  Linux speedup, regression or allocator claim may be inferred from them.

### Required native Linux checks

```sh
# after a native Linux configure/build of this tree, for example build/linux-1151
./build/linux-1151/tests/nirqoba_unit_tests FsStreamRuntimeTest
./build/linux-1151/tests/nirqoba_unit_tests

python3 tests/run_tests.py --compiler build/linux-1151/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 \
  --filter 'std_fs_handle_identity_truncate|std_compression_gzip_truncate_existing|std_compression_gzip_same_path_alias|string_builder_append_range|std_json_api|std_json_conformance|std_json_index_invariants|std_json_serialization_checked'

# Windows-only fixtures must be reported as explicit skips, not passes.
# Re-run existing cleanup, archive, process and concurrency filters as
# regression coverage when the Linux host is available.
```

If a paired stdlib benchmark is desired on Linux, build with the native
compiler and run:

```sh
python3 benchmarks/stdlib_perf/run_paired.py \
  --baseline-rev 81e6c3b2 --candidate-rev worktree \
  --sessions 6 --warmup 1 \
  --out benchmarks/stdlib_perf/results-1.151-beta-linux-x64.json
```

Record the distribution/kernel, CPU, compiler, CMake/Ninja/Python/LLVM
versions and exact commit hash; do not reuse the `1.1-stable` Linux run as
validation for `1.151-beta`. Expected exit criteria: the new handle APIs and
Linux `append_range` compile and pass native unit/integration fixtures, JSON
and compression fixtures pass without regressions, Windows-only fixtures are
explicitly skipped rather than counted as passes, and any benchmark result is
reported with paired dispersion/win counts and the same acceptance caveats as
the Windows record. Until then, native Linux validation for `1.151-beta`
remains deferred.

---

## `1.155-beta` deferred Linux validation (reliability, memory safety, limit mitigation) (not validated)

Windows x64 was the only platform built and validated for `1.155-beta`.
Several runtime changes carry POSIX/Linux source mirrors that were **not
compiled or tested** on a Linux host in this milestone. The following section
records exactly what must be revalidated before any Linux claim is made.

### Scope of the `1.155-beta` changes that need Linux validation

- **Process ABI additions and source mirrors:** new runtime entries in
  `runtime/include/nirqoba/runtime/process.h`: `nrq_process_wait_timeout`,
  `nrq_process_terminate_tree`, `nrq_process_write_stdin_timeout`, and
  `nrq_process_stream_truncated`, plus std wrappers in
  `lib/std/process.nrqba` (`wait_timeout`, `terminate_tree`,
  `write_stdin_timeout`/`write_stdin_text_timeout` returning `StdinWrite`,
  `stream_truncated`/`stdout_truncated`/`stderr_truncated`).
  `runtime/src/process_linux.cpp` carries source stubs/mirrors for these
  entries. On Linux, `terminate_tree` currently delegates to direct-child
  termination only (no process-group/subreaper containment); the Windows Job
  Object behavior (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`, suspended create /
  assign / resume, descendant termination before joining readers, bounded
  reader join with `CancelSynchronousIo`, overlapped named-pipe stdin) has no
  POSIX equivalent to validate. Compile and run the full
  `ProcessRuntimeTest` suite on Linux (including its Linux-specific cases),
  then verify the contract of the four new ABI entries on POSIX: bounded wait
  without reaping/terminating on timeout, timeout lower-bound semantics for
  `write_stdin_timeout`, `close_stdin` stopping a blocked writer, and
  truncation reporting for the 16 MiB per-stream caps.
- **Process truncation and spool-failure behavior:** mode-1 capture and mode-3
  unread spool are capped at 16 MiB per stream on Windows; confirm the Linux
  backend matches (drain-and-discard, `stream_truncated`, spool failure
  surfaced as an `ERR` from `read_stream_bytes` rather than truncation). The
  debug-only hook `nrq_debug_process_set_fail_spool` is Windows-test-only in
  this milestone; add a Linux equivalent or a platform-neutral failure test if
  the Linux backend needs the same fault injection.
- **Process integration and memory-model fixtures:**
  `tests/integration/positive/std_process_reliability`,
  `std_process_api`, `std_process_io`, `std_process_run`,
  `tests/integration/negative/std_process_errors`, and
  `tests/memory_model/std_process_stream_cleanup` must pass natively on Linux
  after the backend mirrors are compiled. Until then the new reliability
  fixture is validated on Windows x64 only.
- **Filesystem hard-link count:** `nrq_fs_link_count` in
  `runtime/include/nirqoba/runtime/fs_ops.h` with Linux source in
  `runtime/src/fs_linux.cpp` (POSIX `stat`/`st_nlink`) and std
  `fs.link_count` in `lib/std/fs.nrqba`. The assertions in
  `tests/unit/fs_stream_test.cpp`
  (`FsStreamRuntimeTest.HandleIdentityDetectsHardLinksAndDistinctFiles`) cover
  link count 2 through either name, link count 1 for an unlinked file,
  missing-path errors, and null arguments; they must pass natively on Linux.
- **Archive hard-link refusal, extraction journal, and recovery API:**
  `lib/std/archive.nrqba` refuses overwriting an existing target whose link
  count is greater than one (`ERR_UNSAFE_PATH`), writes and flushes a journal
  before changing targets, confirms backups with size/CRC (`K` records), and
  exposes `archive.recover_extraction` with `RecoveryReport`
  (see `docs/stdlib/archive.md`). `std_archive_recovery` and
  `std_archive_hardlink_overwrite` currently carry `"platforms": ["win32"]`,
  so Linux reports them as explicit skips. Linux validation must either make
  those fixtures platform-neutral where the archive code is shared or add a
  Linux-native equivalent covering: clean extraction leaves no journal,
  successful recovery, tampered backup CRC, unconfirmed backup, created-root
  removal, traversal rejection, malformed journal variants (14 cases), missing
  confirmed backup refusal, and retry after backup removal. Existing archive
  fixtures (`std_archive_preflight`, `std_archive_overwrite_rollback`,
  `std_archive_adversarial`, `std_archive_reparse`, `std_archive_roundtrip`,
  `std_archive_external`, `std_archive_interop`) must also be re-run on Linux
  to confirm journaling and link-count preflight did not regress them. Note
  that POSIX `stat` link counts and reparse-point behavior differ in source;
  verify `fs.link_count` returns ENOENT-equivalent failures for missing paths
  and that reparse/symlink checks map to the documented Linux errors.
- **DNS bounded queue and `Busy` errors:** the finite-deadline resolver pools
  in `runtime/src/dns_deadline.cpp` (Linux) and
  `runtime/src/socket_windows.cpp` (Windows) both declare four workers and a
  32-request waiting queue. Linux source returns `NRQ_NET_ERR_BUSY` with
  detail `0` when admission fails. `tests/unit/net_test.cpp`
  `DeadlineLookupsCoverBlockedDnsResolution` and
  `DnsPoolBoundsQueueAndRecoversAfterSaturation` were validated on Windows
  x64 in `1.155-beta`; re-run and confirm both on Linux. Also verify
  `NetError.Busy` / `TlsError.Busy` / `HttpError.Busy` mappings and
  `error_name`/`error_detail` in `lib/std/net.nrqba`, `lib/std/tls.nrqba`,
  and `lib/std/http.nrqba`, and re-run the `std_url_api`, `std_net_api`,
  `std_tls_api`, `std_http_api`, `std_http_security`, `std_http_streaming`,
  `std_http_https`, and `std_networking_cleanup` fixtures.
- **JSON mutation hot path:** `lib/std/json.nrqba` changed in
  `1.155-beta` (inline shrink precondition in `index_remove`, keeping
  `INDEX_SHRINK_MIN_CAPACITY = 1024` and the existing `at`/`as_int` bodies
  after paired testing rejected accessor inlining). Validate `std_json_api`,
  `std_json_conformance`, `std_json_index_invariants`,
  `std_json_mutation_positions`, `std_json_roundtrip`, and
  `std_json_serialization_checked` natively on Linux, including boundary
  access kinds and removal shrink behavior.
- **Async-sync cancellation rollback, TIR cleanup, QA2-03, SC-02/SC-03:**
  no runtime TIR, QA2-03, SC-02/SC-03, or async-sync code change was made in
  `1.155-beta`; the existing `1.151-beta` deferred Linux items above remain
  pending. If Linux validation is run, include the existing
  `async_sync_cancel_*`, cleanup/memory-model, and concurrency suites as
  regression coverage.

### Required native Linux checks for `1.155-beta`

```sh
# after a native Linux configure/build of this tree, for example build/linux-1155
./build/linux-1155/tests/nirqoba_unit_tests ProcessRuntimeTest
./build/linux-1155/tests/nirqoba_unit_tests FsStreamRuntimeTest
./build/linux-1155/tests/nirqoba_unit_tests NetTest
./build/linux-1155/tests/nirqoba_unit_tests

python3 tests/run_tests.py --compiler build/linux-1155/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 \
  --filter 'std_process_reliability|std_process_api|std_process_io|std_process_run|std_process_errors|std_process_stream_cleanup|std_archive_recovery|std_archive_hardlink_overwrite|std_archive_preflight|std_archive_overwrite_rollback|std_archive_adversarial|std_archive_roundtrip|std_url_api|std_net_api|std_tls_api|std_http_api|std_http_security|std_http_streaming|std_http_https|std_networking_cleanup|std_json_api|std_json_conformance|std_json_index_invariants|std_json_mutation_positions|std_json_roundtrip|std_json_serialization_checked'

# Fixtures carrying "platforms": ["win32"] must be reported as explicit skips,
# not passes. Add platform-neutral Linux equivalents where the std code is shared.
```

If a paired stdlib benchmark is desired on Linux, build with the native
compiler and run:

```sh
python3 benchmarks/stdlib_perf/run_paired.py \
  --baseline-rev fae67d81 --candidate-rev worktree \
  --sessions 6 --warmup 1 \
  --out benchmarks/stdlib_perf/results-1.155-beta-linux-x64.json
```

Record the distribution/kernel, CPU, compiler, CMake/Ninja/Python/LLVM
versions and exact commit hash; do not reuse the Windows `1.155-beta` record or
earlier Linux runs as validation. Expected exit criteria: the new process,
filesystem-link-count, archive-recovery, and DNS-queue code compiles on Linux;
the unit/integration filters above pass with only documented `win32` skips;
`ProcessRuntimeTest` and `NetTest` prove the new timeout/tree/busy contracts on
POSIX (or document the POSIX limitation explicitly in `docs/stdlib/io.md` and
`docs/stdlib/networking.md`); and any benchmark is reported with paired dispersion and
win counts. Until then, native Linux validation for `1.155-beta` remains
deferred.

## NVE `1.159-beta` native Linux validation (deferred)

NVE Milestone `1.159-beta` (strict static `verify { require ...; assert ...; }`,
verification IR through TIR/MLIR/LLVM, conservative static verifier) was
implemented and validated on Windows x64 only. The implementation is portable
C++ with no Windows-specific verification code, but no native Linux build, unit
run (`Nve` filter in `nirqoba_unit_tests`), integration run (`nve_` fixture
filter) or benchmark was performed for this milestone. Before claiming Linux
support, configure a fresh Linux build with the pinned LLVM/MLIR toolchain,
run the unit `Nve` suite and all `tests/integration/{positive,negative}/nve_*`
fixtures (the `nve_verify_runtime_*` and IR-metadata fixtures are
platform-neutral), and record the host/toolchain details and results here.
Until then, native Linux validation for `1.159-beta` remains deferred and
macOS remains out of scope.

## NVE `1.163-beta` native Linux validation (deferred)

NVE Milestone `1.163-beta` (Phase 4: contracts, `old()`, scoped/loop/object
invariants, call-site precondition discharge, compositional summaries and the
extended `NVE-MANIFEST-V2` verification IR) was implemented and validated on
Windows x64 only. The implementation is portable C++ with no Windows-specific
verification code, but no native Linux build, unit run (`Nve` filter in
`nirqoba_unit_tests`), integration run (`nve_` fixture filter) or benchmark was
performed for this milestone. Before claiming Linux support, configure a fresh
Linux build with the pinned LLVM/MLIR toolchain, run the unit `Nve` suite and
all `tests/integration/{positive,negative}/nve_*` fixtures (including the
`nve_contract_*` contract/invariant fixtures), check debug/release/`-O0`/`-O2`
consistency and record the host/toolchain details and results here. The
benchmark harness reads Windows process memory counters and must be ported to a
Linux-compatible peak-RSS measurement before it can be reproduced there. Until
then, native Linux validation for `1.163-beta` remains deferred and macOS
remains out of scope.

## Native input `1.167-beta` native Linux validation (deferred)

`1.167-beta` adds native input and I/O foundations: the input ABI in
`runtime/include/nirqoba/runtime/input.h`, shared runtime code in
`runtime/src/input_common.cpp` and `input_terminal.cpp`, Win32 backends in
`input_console_windows.cpp` and `input_window_windows.cpp`, the POSIX backend
in `runtime/src/input_linux.cpp`, the public `lib/std/input.nrqba` module, the
`examples/input/` examples, the `input_*` integration fixtures and the
`benchmarks/input/` benchmark. Windows x64 was built and validated. The Linux
backend is **source-level only**: it was written to compile on Linux targets
(`input_linux.cpp` uses `termios`, `poll`, `read`, `isatty`; `input_console_windows.cpp`
and `input_window_windows.cpp` are not compiled there and `user32` is a
Windows-only link dependency), but no native Linux configure, build, unit,
fixture or benchmark run was performed for this milestone.

Intended Linux contract to verify natively: `TERMINAL` uses the portable parser
and never blocks; `CONSOLE` requires `isatty(STDIN_FILENO)` (otherwise
`ERR_NOT_CONSOLE`), raw mode saves/restores `termios` idempotently and is
restored on destroy/shutdown, and bytes read from stdin are parsed by the
portable VT parser; `WINDOW` reports `ERR_UNSUPPORTED` rather than emulating
Win32.

### Required native Linux checks for `1.167-beta`

- Configure and build the runtime and tests natively (for example
  `build/linux-1167`). Confirm `input_linux.cpp` compiles cleanly with the
  project flags, that `input_common.cpp`/`input_terminal.cpp`/`input_linux.cpp`
  are the only input sources linked on Linux, and that no Win32 include or
  `user32` reference leaks into the Linux runtime.
- Run the input unit suites:

```sh
./build/linux-1167/tests/nirqoba_unit_tests Input
```

  `InputWindowTest` is compiled out by `_WIN32`; verify `InputTest`,
  `InputTerminalTest` and `InputEdgeTest` pass natively (31 Windows tests
  include 7 Windows-only window tests).

- Run the input integration fixtures:

```sh
python3 tests/run_tests.py --compiler build/linux-1167/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --filter 'input_'
```

  The five platform-neutral fixtures (`input_terminal_keyboard`,
  `input_terminal_mouse_focus_resize`, `input_framework_event_loop`,
  `input_terminal_unicode_errors`, `input_errors_and_cleanup`) must pass; the
  two `platforms: ["win32"]` fixtures (`input_console_raw`,
  `input_window_messages`) must be reported as explicit skips, not passes.

- Exercise `CONSOLE` natively against a pseudo-terminal: `isatty` gate and
  `ERR_NOT_CONSOLE` when stdin is redirected; `enable_raw`/`restore_raw`
  idempotency and `Drop`/shutdown restore checked with `tcgetattr`; blocking
  `wait`/`read_into` with a timeout; and pty bytes (UTF-8 text, arrows, SGR
  mouse, focus and resize reports) decoded through the portable parser.
  Confirm `Source.open_window()` fails with `ERR_UNSUPPORTED` and
  `last_error()` reports it.
- Run the benchmark natively and store the result separately from the Windows
  baseline:

```sh
python3 benchmarks/input/run_benchmark.py --compiler build/linux-1167/bin/nirqoba \
  --out build/linux-1167/input-results.json
```

  On Linux the runner expects `window_available == 0` and zero window events;
  do not copy the Windows `benchmarks/input/results.json` numbers as Linux
  validation.

Record the distribution/kernel, CPU, compiler, CMake/Ninja/Python/LLVM
versions and exact commit hash; do not reuse Windows runs or historical Linux
results as `1.167-beta` validation. Until these checks pass, native Linux
validation for `1.167-beta` remains deferred and macOS remains out of scope.

## NVE Phase 5 rejection engine (`1.171-beta`) validation - deferred

Native Linux validation for `1.171-beta` was not performed; Windows x64 is the
only validated target. The Phase 5 changes are compiler-side C++ (parser, Sema,
verifier, verification IR, TIR builder, tests) with no new platform-specific
runtime code. Until validated natively on Linux, treat the following as
deferred work, not as passing evidence:

- Build `nirqoba` and `nirqoba_unit_tests` with the Linux preset and run:

```sh
./build/linux-1171/tests/nirqoba_unit_tests Nve
```

  All 91 `Nve` tests (including `NveRejection.*`) must pass; record the exact
  commit, distribution/kernel, CPU and CMake/Ninja/Python/LLVM versions.

- Run the NVE integration fixtures:

```sh
python3 tests/run_tests.py --compiler build/linux-1171/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --filter 'nve_'
```

  All 139 `nve_*` fixtures (47 positive, 92 negative, including the 8 positive
  and 21 negative `nve_reject_*` fixtures) must pass with the same diagnostics
  and manifest V3 behaviour as Windows.

- Run the NVE benchmark natively and store results separately:

```sh
python3 benchmarks/nve/run_benchmark.py \
  --baseline <1.155-beta-linux-binary> \
  --candidate build/linux-1171/bin/nirqoba \
  --out build/linux-1171/nve-results-1.171-beta.json
```

Do not reuse the Windows `benchmarks/nve/results-1.171-beta.json` numbers or
historical `1.163-beta` results as Linux validation. macOS remains out of scope.

## Compiler correctness and Vulkan dependency closure (`1.175-beta`) validation - deferred

Native Linux validation for `1.175-beta` was not performed; Windows x64 is the
only validated target. The release fixes compiler-side C++ TIR/sema/lowering
and module-graph behavior plus shared Nirqoba Vulkan declarations/loader code;
until validated natively on Linux, treat the following as deferred work, not as
passing evidence. Record the exact commit, distribution/kernel, CPU and
CMake/Ninja/Python/LLVM versions for every run, and do not reuse the Windows
results below.

- Build `nirqoba` and `nirqoba_unit_tests` with the Linux preset, then run the
  NVE unit suite:

```sh
./build/linux-1175/tests/nirqoba_unit_tests Nve
```

  All 91 `Nve` unit tests must pass.

- Run the NVE integration fixtures (143 expected: 51 positive, 92 negative,
  including the two `nve_verify_unreachable_clauses`/`_o2` fixtures and the
  non-root-module closure fixtures):

```sh
python3 tests/run_tests.py --compiler build/linux-1175/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --filter 'nve_'
```

- Run the stale-receiver-call fixtures (5 expected):

```sh
python3 tests/run_tests.py --compiler build/linux-1175/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 \
  --filter 'receiver_same_call_'
```

  Expected outputs are `385\n70\n` for the minimal debug/`-O2`/`-O2
  --ipo=minimal` fixtures and `3503500\n7000\n` for the large-function
  stress fixtures.

- Run the import selection (50 expected on the Windows run):

```sh
python3 tests/run_tests.py --compiler build/linux-1175/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 \
  --filter 'dotted_package_|path_import_dotted_stem|import_|module_'
```

- Run the Vulkan selection (27 expected on the Windows run):

```sh
python3 tests/run_tests.py --compiler build/linux-1175/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --filter 'vulkan_'
```

  `vulkan_dynamic_rendering_bindings` validates only declarations/ABI and must
  run; `vulkan_dynamic_rendering_runtime` is marked `requires_vulkan` and must
  pass against an installed ICD or be reported as an explicit skip when no
  Linux Vulkan loader/ICD is present. A skip is not a pass. Do not claim
  dynamic-rendering device support or validation-layer-clean execution unless
  separately verified with the Linux loader, ICD and validation layers.

- Re-run the standalone Graphics consumer tests natively against this compiler
  and shared `lib/vulkan`, `lib/win32`, and `lib/std` (47 tests passed on
  Windows in a temporary copy, not in the Graphics repository). Record the
  Graphics checkout/hash, command and native results separately; the Windows
  `build/tmp-graphics-check` run is not Linux evidence.

macOS remains out of scope. Until these checks pass on Linux, native Linux
validation for `1.175-beta` remains deferred.

## NVE Phase 6 provenance and taint engine (`1.178-beta`) validation - deferred

Native Linux validation for `1.178-beta` was not performed; Windows x64 is the
only validated target for Phase 6. The implementation is portable C++ with no
Windows-specific provenance code (`compiler/include/nirqoba/NVE/Provenance.h`,
`compiler/lib/NVE/Provenance.cpp`, `compiler/lib/Sema/TypeChecker.cpp`,
`compiler/lib/Diagnostics/DiagnosticRenderer.cpp`, `lib/std/sanitize.nrqba`),
but no native Linux build, unit run, integration run or measurement was
performed for this milestone. Before claiming Linux support:

- Configure and build a fresh Linux tree with the pinned LLVM/MLIR toolchain
  (for example `build/linux-1178`, `RelWithDebInfo`, assertions ON) using the
  same repository build script/toolchain conventions used for the `1.175-beta`
  Linux checklist above.

- Run the NVE unit suite (historical `1.175-beta` count was 91/91) and the
  complete existing `nve_` integration selection:

```sh
python3 tests/run_tests.py --compiler build/linux-1178/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 \
  --filter 'nve_'
```

  Phase 6 adds 26 `nve_prov_*` fixtures (20 negative, 6 positive); the Windows
  x64 run passed 26/26. Run them explicitly and record the actual count:

```sh
python3 tests/run_tests.py --compiler build/linux-1178/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --filter 'nve_prov_'
```

- Run the targeted legacy regression batch used on Windows (66/66 passed
  there):

```sh
python3 tests/run_tests.py --compiler build/linux-1178/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --skip-memory-model \
  --filter 'sqlite_persistence|std_process_altair|std_process_run|stdin_input_line|closure_|attempt_|collections_list|file_read|http_|fs_'
```

- Verify the two `-O2` NVE integrity fixtures
  (`positive/nve_prov_manifest_integrity_o2`,
  `negative/nve_prov_verify_integrity_o2`) plus the earlier NVE manifest
  fixtures confirm `NVE-MANIFEST-V3` and `NRQ3053` behavior on Linux.

- Reproduce compile-time measurements using the engine's env-gated stats line
  and a Linux-compatible peak-RSS sampler (the Windows measurements used
  2 ms polling of process working set, which is not portable):

```sh
NIRQOBA_PROVENANCE_STATS=1 build/linux-1178/bin/nirqoba check \
  tests/integration/positive/nve_prov_validated_flows/main.nrqba
```

  Record analyzed functions, summaries, cache hits, memory entries and engine
  elapsed time for empty, validated-flow, SQLite project, Altair and a synthetic
  301-function probe. Do not reuse Windows timing/memory numbers as Linux
  evidence. A skipped test is not a pass.

macOS remains out of scope. Until these checks pass on Linux, native Linux
validation for `1.178-beta` remains deferred.

## NVE Phase 6.1 standard-library sink coverage closure (`1.181-beta`) validation - deferred

Native Linux validation for `1.181-beta` was not performed; Windows x64 is the
only validated target for Phase 6.1. The changes are portable C++ and standard
library code (`compiler/include/nirqoba/NVE/Provenance.h`,
`compiler/lib/NVE/Provenance.cpp`, `lib/std/sanitize.nrqba`), but no native
Linux build, unit run, integration run or measurement was performed for this
milestone. Before claiming Linux support:

- Build a fresh Linux tree with the pinned LLVM/MLIR toolchain (for example
  `build/linux-1181`, `RelWithDebInfo`, assertions ON) using the repository
  build conventions.
- Run the complete NVE unit suite and `nve_prov_` fixture selection (Windows
  x64 passed 91/91 unit tests and 60/60 fixtures):

```sh
python3 tests/run_tests.py --compiler build/linux-1181/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --filter 'nve_prov_'
python3 tests/run_tests.py --compiler build/linux-1181/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --filter 'nve_'
```

- Run the targeted standard-library batch used on Windows (63/63 passed
there):

```sh
python3 tests/run_tests.py --compiler build/linux-1181/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --skip-memory-model \
  --filter 'std_(url|http|tls|net_|process|json|toml|archive|compression|hash|fs_|path_fs)'
```

- Re-run the full repository regression suite (including
  `positive/comptime_cross_module` and
  `positive/qa_large_file_text_read_windows` where applicable) and the
  `-O2` integrity fixtures `positive/nve_prov_manifest_integrity_o2`,
  `negative/nve_prov_verify_integrity_o2` and
  `negative/nve_prov_url_query_o2`.
- Reproduce compile-time measurements with `NIRQOBA_PROVENANCE_STATS=1` and a
  Linux-compatible peak-RSS sampler; do not reuse Windows timing/memory numbers
  as Linux evidence. A skipped test is not a pass.

macOS remains out of scope. Until these checks pass on Linux, native Linux
validation for `1.181-beta` remains deferred.

## NVE Phase 7 runtime enforcement engine (`1.185-beta`) validation - deferred

Native Linux validation for `1.185-beta` was not performed; Windows x64 is the
only validated target for Phase 7. The new runtime policy/guard implementation
(`runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp`),
standard-library helpers (`lib/std/nve.nrqba`) and compiler/TIR lowering are
portable C++/Nirqoba code, but no native Linux build, unit run, integration
run, fail-closed environment probe or benchmark was performed for this
milestone. Before claiming Linux support:

- Build a fresh Linux tree with the pinned LLVM/MLIR toolchain (for example
  `build/linux-1185`, `RelWithDebInfo`, assertions ON) using the repository
  build conventions, and confirm `nirqoba --version` reports
  `Nirqoba version 1.185-beta`.
- Run the complete NVE unit suite (Windows x64 passed 102/102, including 11
  `NveRuntimeMode` tests) and the NVE integration selections (Windows x64
  passed 231/231 `nve_*` including 27/27 `nve_runtime_*`):

```sh
build/linux-1185/tests/nirqoba_unit_tests Nve
python3 tests/run_tests.py --compiler build/linux-1185/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --filter 'nve_runtime_' --skip-memory-model
python3 tests/run_tests.py --compiler build/linux-1185/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 300 --filter 'nve_' --skip-memory-model
```

- Validate a Release/optimized configuration (Windows x64 Release passed
  102/102 unit and 27/27 runtime fixtures): run the NVE unit suite and runtime
  fixtures with the optimized compiler, and inspect optimized IR/LTO output to
  confirm `nrq_nve_guard` calls remain side-effecting and are not removed,
  hoisted or constant-folded even when the predicate folds. Confirm an
  unverified program emits 0 guard call sites and a statically proven
  runtime/hybrid clause emits 0 guard call sites while a dynamically guarded
  clause emits a guard call site.
- Probe fail-closed runtime environment behavior on Linux: missing named
  allow-lists must deny (`capability`/`policy`/`trust_boundary`/`provenance`);
  malformed or empty `NIRQOBA_NVE_MAX_GUARDS` / `NIRQOBA_NVE_DEADLINE_MS` must
  latch `enforcement_error`; exceeding the guard budget or deadline must
  fail with category `resource_limit`; all guard failures must print
  deterministic `NRQ3061` diagnostics and exit 70 with no user cleanup.
- Port the runtime benchmark (`benchmarks/nve/run_runtime_benchmark.py`) to a
  Linux-compatible peak-RSS sampler (the Windows results used process working
  set polling), rerun the unverified, statically proven and dynamically guarded
  cases on Linux, and record Linux results separately. Do not reuse Windows
  timing, size or memory numbers as Linux evidence.
- Run the full repository regression suite on Linux and confirm no failures,
  including the pre-existing memory-model tests when supported.

A skipped test is not a pass. macOS remains out of scope. Until these checks
pass on Linux, native Linux validation for `1.185-beta` remains deferred.

## NVE Phase 8.1 memory safety integration (`1.189-beta`) validation - deferred

Native Linux validation for `1.189-beta` was not attempted on a Linux host: at
the start of Phase 8.1 the machine had no native Linux environment and
`wsl.exe -l -v` reported "The Windows Subsystem for Linux is not installed".
No Linux build, unit run, integration run or benchmark was performed or
claimed for this milestone; all 1.189-beta qualification results in
`reports/nve-1.189-beta.md` are Windows x64 only.

Outstanding steps to qualify `1.189-beta` on Linux (in addition to the
1.185-beta steps above, re-run against the 1.189-beta tree):

- Build a fresh Linux tree (`build/linux-1189`, `RelWithDebInfo`, assertions
  ON) with the pinned LLVM/MLIR toolchain and confirm `nirqoba --version`
  reports `Nirqoba version 1.189-beta` and the source version label in
  `CMakeLists.txt` is `1.189-beta`.
- Run the NVE unit suite including the new memory-safety analysis tests
  (`build/linux-1189/tests/nirqoba_unit_tests Nve`), the NVE integration
  selection (`--filter 'nve_'`), and the memory-model fixtures
  (`tests/memory_model`) without `--skip-memory-model`.
- Run the memory-safety fixtures (`--filter 'nve_memory_'`) in both
  `RelWithDebInfo` and `Release`; verify the optimized IR retains
  `nrq_nve_guard` calls for runtime-enforced memory obligations and emits no
  guard call sites for statically proven memory operations.
- Reproduce the memory-safety benchmark (`benchmarks/nve/run_memory_benchmark.py`)
  with a Linux-compatible peak-RSS sampler and record Linux compile-time,
  runtime, memory and executable-size numbers separately. Do not reuse Windows
  numbers as Linux evidence.
- Run the full repository regression suite and confirm no failures.

A skipped test is not a pass. macOS remains out of scope. Until these checks
pass on Linux, native Linux validation for `1.189-beta` remains deferred.
