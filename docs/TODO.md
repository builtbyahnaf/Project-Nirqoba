# Nirqoba TODOs and Known Limitations

This file records capabilities that are intentionally not complete in the
current checkout. It was originally created in V2 Micro-Phase 6 (`1.014-beta`)
to record portability and validation gaps. Audited on 2026-12-25 against
`docs/releases/VERSION_LOG_v2.md` through `1.147-beta`: stale entries already implemented
or closed in earlier releases were removed, and only remaining limitations,
deferred platform work and open capability gaps are retained.

## Residual limits from `1.1-stable` compiler/stdlib follow-ups

> Historical record note: the bullets in this section preserve the limits as
> recorded in `1.1-stable`. The `1.155-beta` and `1.151-beta` sections at the
> end of this file classify each relevant entry and record what was fixed,
> improved, accepted, deferred or left unresolved. In particular, the
> path-level GZIP identity-check TOCTOU for an existing destination, JSON index
> growth after bulk removals, the full checked-serialization pre-pass for clean
> parsed documents, and per-segment escaped-string copies were superseded in
> `1.151-beta`; `1.155-beta` closes the recorded JSON accessor/mutation
> regressions and records the archive, process, DNS, async-sync, TIR/QA2-03 and
> SC-02/SC-03 dispositions. The remaining sub-limits are restated in those
> sections.

All follow-ups originally tracked here were closed in `1.1-stable` (see
`docs/releases/VERSION_LOG_v2.md`); only the documented residual limits remain:

- **TIR cleanup limits:** generic owning-element teardown for an `owned_array`
  stays with container `Drop`/`OwnedSlab<T>` (the automatic scan covers
  `string_owned` slots); foreign-returned nested managed aggregates skip cleanup
  to avoid invalid free across allocator provenance; borrowed/deferred temporary
  pointee cleanup stays live to scope exit instead of expression exit.
- **Same-path GZIP limits:** inherent TOCTOU window between the identity check
  and open; the lexical check conservatively treats ASCII case variants as the
  same on case-sensitive filesystems; the identity check returns `Err` when
  either path is missing and leaves the normal open error to report it.
- **Archive rollback limits:** rollback reports only `ERR_IO` with no failed
  path; failed restore or backup cleanup may leave `backup_<n>.tmp` in
  `<destination>/nrqba_archive_backup/`; backup-cleanup failure leaves extracted
  files; backups require read access to the target, create/write access inside
  the destination root and directory-listing permission; non-existing non-ASCII
  duplicate targets are caught only at exclusive-create recheck/rollback; there
  is no process-kill, power-loss or concurrent-modification recovery; backup
  bytes could be changed by another actor with destination write access before
  restore; hard-link targets are still overwritten through the link. Extract
  untrusted archives into a fresh destination with `overwrite=false`.
- **Archive secure-open extraction cost:** about 1.57x slower for ZIP/TAR and
  2.81x for directory ZIP because every target and ancestor is validated through
  pinned handles. Retained as the measured cost of the security requirement; no
  optimization was attempted.
- **JSON/SHA limits (`1.102-beta`):** object index capacity does not shrink
  after removals; `alloc_node` still appends across many parallel lists per
  node; checked serialization validates nodes and UTF-8 in a full pass before
  serializing; escaped strings still copy per plain segment; SHA partial blocks
  and `update_string`/`update_byte` still copy byte-by-byte; incremental SHA
  timings were mixed so no incremental speedup is claimed; there is no SHA-NI
  or other hardware-accelerated path; native Linux x86_64 was not rerun for
  `1.102-beta`; table-driven CRC-32 variants were reverted in `1.097-psi`.
- **macOS:** unsupported and unvalidated. Linux x86_64 was validated natively
  in `1.1-stable`; newer milestones defer native Linux validation to
  `TODO_FOR_LINUX.md`.

## Runtime and concurrency residual limits (`1.095-psi`)

Closed in `1.095-psi` and removed from this file: F-09 deadline-aware DNS,
F-11 sync token generations, native Linux validation, eager cancellation
pruning for async waiters and complex-resource async-sync rollback. Remaining
limits:

- **Process stream cap policy (F-02):** mode-1 captured output and mode-3 unread
  spool backlog are capped at 16 MiB per stream; the reader keeps draining and
  discarding excess bytes so children cannot block on a full pipe.
  `nrq_process_stream_truncated(process, stream, out)` reports truncation.
  Callers needing larger output must drain incrementally or use another
  mechanism.
- **F-09 DNS limit:** the platform resolver itself cannot be cancelled, so a
  permanently stuck lookup can occupy one bounded worker after the caller times
  out. `nrq_net_resolve`, `tcp_listen`, `udp_bind` and `timeout_ms < 0`
  connect/send/TLS remain synchronous and documented. The Windows worker-pool
  mirror was untested in `1.095-psi`.
- **LNX-01 script limitation:** shebang scripts are retried with `FD_CLOEXEC`
  cleared so the kernel can reopen `/dev/fd/N` (or `/proc/self/fd/N`); the
  interpreter itself is resolved by normal kernel shebang rules. Explicit
  relative program paths retain parent-CWD meaning; relative `PATH` entries
  resolve against the child working directory. See `TODO_FOR_LINUX.md`.
- **Async sync cancellation limit:** rollback covers only direct awaited
  `mutex.lock`/`semaphore.acquire` calls, not indirect wrappers or arbitrary
  user code that acquires resources internally.
- **Condvar wake design:** the per-thread `CondvarWaiter` path is retained;
  lower-cost shared-resource waiter designs were evaluated and rejected as
  slower and less fair on Linux. It remains slower than the `1.091-psi`
  condvar ping-pong baseline where present.
- **Benchmark limits:** results are host-dependent; treat deltas as evidence
  only when paired sessions, dispersion and win counts agree.
- **Windows validation gap for `1.095-psi`:** no Windows build/test/benchmark
  was run on the Linux host for `1.095-psi`; its Windows edits were uncompiled
  there. Later Windows validation was recorded in `1.1-stable`.
- **macOS:** unsupported and unvalidated.

## Audit and hardening open items (`1.091-psi`)

Most `1.091-psi` findings were closed later; LNX-01, native Linux validation
and the PGO fixture skips were resolved in `1.095-psi`/`1.1-stable`. Remaining
open items:

- **STD-07 (documented `text_codec` behavior):** `lib/std/text_codec.nrqba`
  drops NUL and out-of-range code points by documented contract; TOML and JSON
  reject U+0000.
- **Source-only borrow-flow candidates:** SC-02 (flow-insensitive alias
  collection) and SC-03 (backward-branch loop spans) remain source-only
  candidates without a concrete failing regression fixture.
- **Known QA2-03 limits:** dynamic-index fixed-array element moves are rejected
  rather than tracked; dynamic/owned array element teardown loops and ADT
  payload nested-drop guards are not per-element guarded; `owned_array` element
  overwrite is not auto-destroyed; closure environment nested moves are only
  partly supported. These remain documented limitations.

## Linux and macOS runtime backends

**Status:** Linux POSIX backends exist for the runtime (`*_linux.cpp`) and the
compiler/runtime build and link on Linux x86_64 with the official LLVM/MLIR
23.1.4 SDK. Linux x86_64 was validated natively in `1.1-stable` (after earlier
Phase 17 validation), and the historical Windows-only Micro-Phase 6 checklist
previously retained here is closed for Linux and removed.

Native Linux validation for the newer `1.134-beta`, `1.138-beta` and `1.143-beta`
milestones remains deferred and is tracked in `TODO_FOR_LINUX.md`. macOS
remains unimplemented: no Darwin runtime backend or validation exists, and
macOS must not be reported as supported or passed until Darwin backends exist,
compile and pass the reproducible test procedures.

## Windows installer executable rebuild (packaging validation gap)

**Status:** the staged package, `payload.bin`, and the custom UI installer
(`build_installer_ui.bat` -> `NirqobaSetup.exe` / `NirqobaSetup_x86_64.exe`)
were last regenerated and verified from the `1.014-beta` compiler build; the
version log records no later rebuild, so the packaged compiler and standard
modules are stale relative to the current `1.143-beta` source tree. The
packed payload embeds the compiler, runtime libraries,
`process.nrqba`, and `io.nrqba` byte-for-byte. The separate Inno Setup script
(`windows_installer/build_scripts/build_installer.bat` ->
`nirqoba-setup.exe`) was not rebuilt because `ISCC.exe` (Inno Setup 6) is not
installed in this environment; that script returns exit code 3 when `ISCC.exe`
is missing.

**Required validation:** install Inno Setup 6, run
`build_installer.bat` against the regenerated
`windows_installer/dist/package`, and verify the resulting Inno Setup installer
contains the current compiler, runtime libraries, and standard modules
including `process.nrqba` and `io.nrqba`.

## Process output text and embedded NUL bytes

**Status:** `Process.stdout_text()` / `stderr_text()` and `process.Output`
strings preserve invalid UTF-8 byte sequences (no transcoding), but Nirqoba's
string consumer boundary is NUL-terminated, so embedded NUL bytes truncate text
accessors. Exact binary output including NUL is available through
`Process.stdout_bytes()` / `Process.stderr_bytes()` after `Command.spawn()`, or
incrementally and with bounded memory through `stdio_stream()` +
`Process.read_stream_bytes()` / `StreamChunk`; `process.run()` still returns
text fields only. Documented in `docs/stdlib/io.md`; a future API addition could
expose owned byte lists in `Output` if callers need exact binary capture
through the one-shot helper.
## Process I/O and child-process control (Micro-Phase 18) limitations

**Status:** implemented and validated on Windows x64 (see `docs/stdlib/io.md`). The
release adds `stdio_stream()` mode-3 spooled output with incremental binary-safe
reads, `set_output_file`/`redirect_stdout`/`redirect_stderr` mode-4 direct file
redirection, separate stdin locking so reaping/termination unblocks a blocked
writer, and broken-pipe normalization to error `109`. Linux POSIX mirrors were
written in `runtime/src/process_linux.cpp` but were not built or validated in
this Windows-only phase; Linux validation belongs to the separate Linux
workstream, and macOS remains unimplemented.

- **No process cancellation integration:** process operations are synchronous OS
  calls independent of the async scheduler and cancellation tokens. There is no
  process-level cancel token; canceling an async task does not interrupt a child
  `wait()` or `read_stream_bytes()`. Stop children with `terminate()`/`wait()`
  from another execution context and poll with `is_running()`/`exit_status()`.
- **Mode-3 spool uses disk for unread output:** bounded memory is achieved by
  spilling unread bytes to a temporary file in the system temp directory.
  Outstanding unread output consumes disk space until drained or closed, and a
  spool file creation/write failure is reported as an I/O error.
- **Mode-1 and `run()` output cap:** mode-1 captured output is capped at
  16 MiB per stream by the `1.095-psi` F-02 policy; excess bytes are drained
  and discarded and reported through `nrq_process_stream_truncated`. Use mode 3
  or mode 4 for larger child output.
- **Blocking stdin writes:** `write_stdin` can block when a child never reads.
  It must be unblocked by closing/terminating/reaping the child from another
  thread; there is no timeout or non-blocking stdin write API.
- **Windows pipe inheritance:** a grandchild that inherits a captured pipe
  handle keeps reader threads alive after the direct child exits until that
  handle closes; children that break away should not inherit capture pipes.
- **Platform validation:** Windows x64 was the only backend validated in
  Micro-Phase 18. Linux POSIX backends were later built and validated in the
  native Linux runs recorded in `docs/releases/VERSION_LOG_v2.md`; macOS process I/O
  remains unimplemented.
## Altair integration

**Status:** intentionally out of scope for this repository phase. The contract
for a separate Altair task is documented in `docs/stdlib/io.md` section 4; Altair was
not modified, no build graph or shell engine was added, and Phase 4 archive,
compression, and import-resolution work was preserved. Micro-Phase 19
(`1.078-beta`) added typed TOML configuration access and diagnostics,
Micro-Phase 20 (`1.082-beta`) added canonical `lib/std/tomlsupport.nrqba` file
loading plus a standalone loader example and fixtures, and Micro-Phase 21
(`1.086-beta`) added the Nirqoba-only `altair_manifest_foundation` fixture and
manifest-relative lexical path resolution in `examples/altair_toml_loader/`.
The Altair-side loader, project model, dependency resolution, build graph and
compiler invocation remain in Altair; the Phase 21 foundation does not check
that resolved paths exist or construct a build graph.

## Altair Phase 7 language and toolchain limitations (`0.1.39-rc`, 2026-12-25)

This section records the Nirqoba-side limitations verified while bringing
Altair to its `0.1.39-rc` release candidate. Each entry is a confirmed missing
or insufficient Nirqoba capability that constrains Altair, recorded with the
observed reproduction, expected and actual behavior, impact, required fix,
current mitigation, and acceptance criteria.

- **Original verified toolchain:** `Nirqoba version 1.1-stable` (LLVM/MLIR
  `23.1.4`, variant target `x86_64-pc-windows-msvc`) on Windows x64.
- **Update verification toolchain (2026-12-26):** `Nirqoba version 1.155-beta`
  (LLVM/MLIR `23.1.4`, variant target `x86_64-pc-windows-msvc`) on Windows x64,
  built from the current worktree. Each entry keeps its original `1.1-stable`
  evidence; the **Update** lines record what changed and what remains blocked.
- **Verified consumer:** Altair `0.1.39-rc` (`scripts/test.ps1`,
  `scripts/acceptance.ps1`, `scripts/package.ps1`, `scripts/test-install.ps1`,
  and `scripts/benchmark.ps1` executed against the installed toolchain).
- **Related records:** Altair records its own consumer-side blockers in its
  own `docs/TODO.md`; `TODO_FOR_LINUX.md` records the Linux validation
  gaps. Entries below are the language/toolchain blockers that require
  Nirqoba changes, not Altair workarounds.

Status labels follow the Altair missing-capability protocol:
`BLOCKED: Awaiting Nirqoba implementation` means the capability does not exist
in a verified form and must not be claimed or silently substituted.

---

### 1. Library artifact emission and reusable compilation units

- **Status:** PARTIALLY IMPLEMENTED (2026-12-26): object emission verified;
  static-library/archive and shared-library/DLL/import-library emission remain
  BLOCKED: Awaiting Nirqoba implementation
- **Update (2026-12-26):** `--emit=obj` emits an object file without linking
  and is verified and documented in `docs/compiler/cli.md`. Archive/static-
  library creation, DLL/import-library emission, and the documented library
  linking contract are still absent, so library output kinds remain blocked.
- **Capability name:** Separate compilation to object files and creation of
  static libraries, shared libraries/DLLs, and import libraries.
- **Purpose:** Altair must support `output.kind = static-library` and
  `output.kind = shared-library` and produce linkable library artifacts for
  real projects, not only whole-program executables.
- **Observed reproduction and evidence:**
  - A manifest requesting `output.kind = static-library` or
    `output.kind = shared-library` is rejected by Altair at planning time with
    `PLAN004` before any task runs, because the verified backend cannot produce
    the artifact honestly.
  - The verified Nirqoba workflow is whole-program: `nirqoba build` compiles
    and links one executable program. Although `-o` help text mentions an
    executable or object file path, there is no verified documented contract
    for emitting an object without linking, creating an archive (`.lib`), or
    emitting a DLL plus import library.
  - Attempting to compile and link separate translation units where more than
    one unit carries `main` fails during linking because each object carries
    its own entry point; no archive/static-library step is provided to package
    code independently of an entry point.
- **Expected behavior:**
  - A documented compile-to-object mode that emits an object file without
    requiring or linking `main`.
  - A documented archive/static-library creation mode producing a standard
    Windows `.lib` archive usable as a `--link-lib` input.
  - A documented shared-library/DLL mode producing the DLL and its import
    library with a stable symbol/export contract.
  - A documented link step that can consume produced objects/libraries and
    report missing symbols or libraries with actionable diagnostics.
- **Actual behavior:** Only whole-program executable emission is verified;
  library outputs are unsupported and Altair fails fast with `PLAN004` rather
  than emitting misleading artifacts.
- **Required API and semantics (minimal complete foundation):**
  - A way to request object emission (for example an explicit emit/link
    control such as `--emit=object` or a library target mode) that produces an
    object file and does not link or require an entry point.
  - Archive creation and shared-library/import-library emission with
    deterministic artifact naming and documented output paths.
  - Documented behavior for runtime initialization, symbol visibility/exports,
    and linking the resulting libraries into another Nirqoba executable.
  - Failure to produce a requested library artifact must fail with a clear
    diagnostic; partial outputs must not be reported as success.
- **Integration requirements:** Altair's Nirqoba backend will invoke the
  documented modes and forward library inputs through `linker.libraries` /
  `linker.options`. Task planning (`PLAN004`) will be relaxed only after the
  modes are implemented and independently verified.
- **Validation requirements:** Fixtures that build a static library from
  multiple sources without a `main`, link it into an executable that calls the
  exported function, and run the executable; the same for a shared library/DLL
  including import-library linking; confirm duplicate-symbol and missing-symbol
  failures report clear diagnostics; confirm artifacts are real libraries, not
  renamed executables.
- **Current mitigation:** Altair rejects non-executable output kinds with
  `PLAN004` and documents the limitation. External prebuilt static/import
  libraries can still be linked through `linker.libraries` with `--link-lib`.
- **Affected Altair subsystem:** Planner (`PLAN004`), Nirqoba backend, artifact
  naming, build model, fingerprinting, acceptance examples.
- **Dependencies:** Nirqoba compiler/linker driver support for object emission,
  archive creation, shared-library/DLL emission, and a documented linking
  contract.

### 2. Library search-directory option in the compiler driver

- **Status:** IMPLEMENTED (2026-12-26): `--link-search-path` verified in the
  Nirqoba compiler; Altair-side manifest adoption is separate Altair work
- **Update (2026-12-26):** `--link-search-path <dir>` (repeatable, also
  `--link-search-path=<dir>`) is implemented and documented in
  `docs/compiler/cli.md`. A missing or non-directory path reports `NRQ5002`
  (exit `2`); valid paths are forwarded as `/LIBPATH:<dir>` on Windows and
  `-L<dir>` on POSIX. End-to-end verified by linking an MSVC static library
  from a non-system directory; unit coverage is in `tests/unit/cli_test.cpp`.
  Unresolved-library diagnostics still come from the platform linker rather
  than a compiler-generated list of searched directories.
- **Capability name:** A verified compiler flag for specifying library search
  directories (for example `--link-search-path <dir>`), or documented search
  behavior for `--link-lib`.
- **Purpose:** Altair manifests need to link libraries that live in
  project-relative or absolute directories without embedding raw linker syntax
  or relying on ambient system paths.
- **Observed reproduction and evidence:**
  - Verified compiler flags accept `--link-lib <name>` and `--link-arg <arg>`
    only; help output documents no library search-directory option.
  - Altair forwards plain names or separator-containing paths through
    `linker.libraries` as repeated `--link-lib` arguments and raw entries
    through `linker.options` as repeated `--link-arg` arguments. It does not
    invent a search-directory manifest property because no verified compiler
    flag exists to implement it.
- **Expected behavior:** A documented, validated option that adds one or more
  directories to the library search path, forwarded arguments are preserved
  deterministically, and a missing library reports the searched directories (or
  at least the unresolved library) clearly.
- **Actual behavior:** Altair users must pass a full path in `linker.libraries`
  or raw linker arguments in `linker.options`; there is no first-class
  search-directory setting.
- **Required API and semantics (minimal complete foundation):**
  - A flag such as `--link-search-path <dir>` (naming follows Nirqoba compiler
    conventions) accepting repeated occurrences, with deterministic ordering
    and no shell parsing.
  - A documented diagnostic when a requested library cannot be found, ideally
    naming the search directories considered.
  - Documented behavior for relative paths and interaction with existing
    `--link-lib` resolution.
- **Integration requirements:** Once verified, Altair will add a dedicated
  manifest setting (for example `linker.search_paths` or `linker.library_paths`)
  resolved against the project root, validated, forwarded before libraries,
  and included in task fingerprints.
- **Validation requirements:** Tests that link a library from a non-system
  directory using the search path, verify ordering when multiple directories
  contain the same library name, and verify missing-library diagnostics when
  the directory does not contain the library.
- **Current mitigation:** Full or project-relative library paths in
  `linker.libraries` and raw `--link-arg` entries through `linker.options`.
- **Affected Altair subsystem:** Manifest schema/semantics, Nirqoba backend,
  planner, fingerprinting, documentation.
- **Dependencies:** Nirqoba compiler driver / linker invocation support.

### 3. Sandboxed script and expression evaluation capability

- **Status:** BLOCKED: Awaiting Nirqoba implementation (for procedural build
  configuration)
- **Update (2026-12-26):** No sandboxed evaluator, capability/effect policy,
  filesystem/environment/process/network restriction model, or deterministic
  script-evaluation contract was added. Process timeout and tree termination
  (item 7) are verified building blocks, but the evaluator itself remains
  absent and Altair remains declarative-only.
- **Capability name:** A safe, sandboxed evaluator or capability-restricted
  execution facility suitable for evaluating untrusted build-manifest logic.
- **Purpose:** Altair's `build.altair` is strictly declarative: it has no
  expressions, conditionals, loops, procedures, or imports. Any future
  procedural build scripting must be honest, deterministic, and safe; Altair
  cannot substitute an external interpreter or unsafe raw execution, and
  Nirqoba currently provides no verified sandbox/effect model for evaluating
  such logic.
- **Observed reproduction and evidence:**
  - The `.altair` grammar accepts only declarations, blocks, and literal
    values. Altair documents the declarative-only design and the exact blocker
    in its `docs/language/scripting.md`; the supported configuration model is
    declared profiles (`debug`, `release`, custom), output settings,
    `compiler.options` / `compiler.module_paths`, and
    `linker.libraries` / `linker.options`.
  - Nirqoba `1.1-stable` exposes no verified sandboxed evaluator API, no
    capability/effect restrictions for untrusted scripts, and no verified
    execution timeout or process-tree containment that would make running
    arbitrary build logic safe.
- **Expected behavior:** Either an embeddable evaluator with deterministic
  semantics and explicit capability limits (filesystem read/write scope,
  environment access, process spawning, network denial, resource/time limits,
  cancellation), or a documented language-level sandbox contract that Altair
  can rely on without inventing its own unsafe interpreter.
- **Actual behavior:** Altair remains declarative-only; no fake substitution or
  external interpreter is used. The absence of this capability is documented
  instead of claimed.
- **Required API and semantics (minimal complete foundation):**
  - A documented sandbox policy for evaluation: allowed filesystem roots
    (read vs write), environment visibility, process spawning permission,
    network denial, deterministic output, and resource/time caps.
  - Explicit error results when a script attempts a disallowed operation;
    no silent host access.
  - Deterministic evaluation order and repeatable results suitable for build
    fingerprinting.
  - Clear documentation of what a manifest script can and cannot observe.
- **Integration requirements:** Altair would first extend its own grammar and
  intermediate representation, then evaluate scripts only through the verified
  Nirqoba facility while preserving parse/validate/evaluate separation and
  including every build-affecting evaluated result in task fingerprints.
- **Validation requirements:** Tests that disallowed filesystem, environment,
  process, and network operations fail cleanly; deterministic evaluation across
  repeated runs; timeout/cancellation behavior; no host mutation outside the
  policy; malformed script diagnostics with locations.
- **Current mitigation:** Declarative profiles and tool/output settings cover
  Debug, Release, and custom configurations. Procedural scripting is
  explicitly unsupported and documented as blocked; no partial evaluator is
  present in production.
- **Affected Altair subsystem:** Manifest DSL grammar/frontend, semantic model,
  planning, fingerprinting, documentation.
- **Dependencies:** Nirqoba evaluator/interpreter and sandbox/effect model;
  resource limits and process-tree termination (see items 7 and 8 for related
  gaps).

### 4. `NRQ3037`: false non-exhaustive match and large-payload enum runtime crash

- **Status:** FIXED IN NIRQOBA (2026-12-26): `NRQ3037` regression and
  large-payload enum runtime probes verified; Altair-side workaround removal
  and loader-test migration remain Altair work
- **Update (2026-12-26):** Exhaustiveness checking now short-circuits on
  all-wildcard coverage in `compiler/lib/Sema/TypeChecker.cpp`, so exhaustive
  `Result<LoadedProject, ProjectLoadError>` and `Result<ProjectModel, int>`
  matches compile while genuinely missing arms still report `NRQ3037` and
  duplicate/unreachable arms report `NRQ3015`. A large-payload enum runtime
  probe exits `0` and prints the expected values (`1`, `154`, `7`). A temporary
  copy of Altair `src/` and `tests/` under `build/tmp-altair-check` with all
  four `is Result.Ok`/`Result.Err` loader-test checks rewritten as direct
  `match` passes `nirqoba check --warnings=all` (exit `0`, no diagnostics) and
  `nirqoba run tests/loader_test.nrqba` (`PASS: loader_test`, exit `0`). The
  real Altair repository was intentionally left untouched, so its workarounds
  still need consumer-side migration.
- **Capability name:** Correct exhaustiveness checking, matching, and value
  return for enums whose payloads own large nested aggregates.
- **Observed reproduction and evidence:**
  - `tests/loader_test.nrqba` matches
    `Result<LoadedProject, ProjectLoadError>`. `nirqoba check` reports
    `error[NRQ3037]: 'match' on enum 'result.Result<loader.LoadedProject, loader.ProjectLoadError>' does not cover Ok; name every variant or add a '_' arm`
    even though both `Result.Ok` and `Result.Err` arms are present; adding a
    `_` arm does not suppress the error. `switch` on the same value fails
    identically.
  - Matching `Result<ProjectModel, int>` reproduces the defect outside the
    loader. A local probe shows payload shape matters: a nested composite `W5`
    (504 bytes) and `W5` plus one `int` (512 bytes) match cleanly, while `W5`
    plus a `SourceLocation` (528 bytes), `W5` plus eight `int` fields, and
    `W5` plus `ToolOptions` (560 bytes) report the false `NRQ3037`. Flat `Big`
    structs with 200 `int` fields and a flat `BigDrop` with `List<int>` plus
    64 `int` fields (~536 bytes) match cleanly, so the trigger is nested
    owned-aggregate payload complexity rather than a simple byte threshold.
  - Replacing `Result` with a non-generic enum
    `ProjectLoadOutcome { Loaded(LoadedProject), Failed(ProjectLoadError) }`
    compiles, but the compiled program crashes with an access violation (exit
    `-1073741819`) as soon as the enum is returned or matched. A minimal local
    `ProbeOutcome` with a `LoadedProject` payload crashes before any `print`,
    even when constructing and returning its small `Failed` variant.
- **Expected behavior:** Exhaustiveness checking recognizes every declared
  enum variant regardless of payload size, ownership, or aggregate nesting;
  exhaustive matches compile and missing variants are still rejected; matching,
  `switch`, and `is` move/borrow/drop large owned payloads exactly once; enum
  return values with large owned payloads use correct Windows x64 ABI semantics
  and do not crash.
- **Actual behavior:** Valid exhaustive matches are rejected with `NRQ3037`,
  and returning/matching a large owned-payload enum can crash at runtime.
- **Required fix:** Correct the exhaustiveness checker, pattern-matching
  lowering, CDMM ownership/drop generation, and large-aggregate return ABI.
  No new syntax or stdlib API is required.
- **Integration requirements:** Once fixed and verified, replace the
  `is Result.Ok(...)` / `is Result.Err(...)` pattern tests in
  `tests/loader_test.nrqba` with direct `match (load_project(root))` arms and
  remove workaround notes from Altair. Keep the public loader contract as
  `Result<LoadedProject, ProjectLoadError>`.
- **Validation requirements:** Regression tests matching
  `Result<ProjectModel, int>` and `Result<LoadedProject, ProjectLoadError>`
  (with and without a `_` arm), the minimal nested `W5`/`W6` probe shapes, and
  a runtime test returning and matching a non-generic enum with a large owned
  payload on Windows x64; verify missing-variant negation still reports
  `NRQ3037`; run `nirqoba check --warnings=all` and Altair's full suite with
  direct `match` in the loader tests.
- **Current mitigation:** Altair uses `is Result.Ok(...)` / `is Result.Err(...)`
  pattern tests in `src/cli/commands.nrqba`, `src/platform/command.nrqba`,
  `tests/loader_test.nrqba`, and other large-`Result` call sites, and avoids
  `match`/`switch` on large-payload `Result` values and large non-generic
  payload enums. The `ProjectLoadOutcome` alternative was tested and rejected
  because of the runtime crash.
- **Affected Altair subsystem:** Loader (`src/project/loader.nrqba`), semantic
  result/model, CLI command handling, loader tests.
- **Dependencies:** Nirqoba enum exhaustiveness checker, pattern-matching
  lowering, ownership/drop generation, and Windows x64 aggregate return ABI.

### 5. `NRQ3041`: generic template instantiation convergence limit

- **Status:** PARTIALLY IMPROVED (2026-12-26): instantiation cap raised from
  128 to 4096; recursive/unbounded generic convergence remains BLOCKED:
  Awaiting Nirqoba implementation
- **Update (2026-12-26):** `kMaxTemplateInstances` was raised to `4096` with
  `kMaxTypeNesting = 32` and `kMaxSynchronousDepth = 32`. The recursive generic
  regression fixture still fails with `NRQ3041` at 32 nesting levels, so
  convergence is not solved; the full Altair analyzer graph was not
  re-validated against this cap in this pass.
- **Capability name:** Convergent generic template instantiation for
  standard-library collections of structs with owned fields across
  multi-module programs.
- **Observed reproduction and evidence:**
  - Adding generic `List<ResolvedPath>` operations (`list_push`, `list_len`,
    `list_get`) inside an imported project module while the full `frontend` +
    `semantic` import graph is reachable fails with
    `error[NRQ3041]: template 'list.List' needs more than 128 instantiations; the instantiation does not converge`
    at `lib/std/collections/list.nrqba:12`, followed by cascading `NRQ3033`
    ownership errors in `analyze`.
  - A standalone program using `list_push<Item>` and `list_len<Item>` on an
    identical owned-field struct compiles and runs, so the failure is
    graph-dependent rather than a simple per-type restriction. Adding
    `list_len<int>` in the same module did not trigger it; `list_new<ResolvedPath>`
    alone is accepted.
  - Adding `list_*` for a new `List<NewStruct>` element type to the main CLI
    graph also triggered the failure. The same limit triggers when the semantic
    analyzer graph and the `hash` module (pulled in by `manifest.load`) are
    reachable together; a probe importing only `manifest` and `semantic` fails
    with the same `NRQ3041`, while `manifest_text` + `semantic` compiles.
- **Expected behavior:** Template instantiation is cached per
  `(template, type arguments)` across the compilation unit and converges
  deterministically regardless of import graph or module order. Valid programs
  do not fail with a fixed instantiation-count cap; cyclic generic references
  terminate with a precise diagnostic; ownership and `Drop` generation for
  elements with owned fields remain correct.
- **Actual behavior:** Multi-module graphs restart or exhaust the 128
  instantiation budget and reject valid programs with `NRQ3041`.
- **Required fix:** Fix compiler generic instantiation caching/convergence and
  ownership/drop generation. No new syntax or stdlib API is required.
- **Integration requirements:** Once fixed and verified, remove the direct-slot
  write workaround in `src/project/path_reader.nrqba`, restore normal
  `list_push<ResolvedPath>` usage and `list_new<ResolvedPath>(0)` preallocation
  in `src/project/semantic.nrqba`, allow loader fingerprinting to compose
  `manifest.load` with `semantic.analyze_source`, and revisit flat-column
  storage only if it preserves public accessors and deterministic behavior.
- **Validation requirements:** A regression test importing the full analyzer
  graph and using `list_push`/`list_len`/`list_get` on `List<ResolvedPath>`;
  a compilation test importing `manifest` and `semantic` together (including
  `loader.load_project` with fingerprinting); verify
  `nirqoba check --warnings=all` and all Altair tests pass with workarounds
  removed.
- **Current mitigation:** `path_reader.read_path_array` writes directly into a
  preallocated `List<ResolvedPath>` slot and `semantic.analyze_project`
  preallocates path lists with `doc.value_count()`. The loader splits
  `manifest_text` from `manifest.load` and `LoadedProject` carries no
  fingerprint. Phase 4/5 modules (`TaskTable`, graph adjacency, `BuildPlan`,
  executor state) use flat parallel columns of `string_owned`/`int`/`bool`/
  `Diagnostic`. `src/core/command.nrqba` uses fixed `command_count()` /
  `command_at(index)` lookup instead of `List<CommandInfo>`, and
  `src/language/ast.nrqba` stores declaration/value kinds as `List<int32>`.
  Phase 7 added no new `List<NewStruct>` instantiations to the main graph. The
  main executable graph compiles at 64 `list_*` combinations.
- **Affected Altair subsystem:** Semantic analysis and path handling, loader and
  manifest fingerprinting, build task/graph/plan/executor storage, CLI command
  registry, AST kind columns.
- **Dependencies:** Nirqoba compiler generic template instantiation,
  ownership/drop generation, and import-graph reachability.

### 6. Compiler dependency information, machine-readable diagnostics, and target query

- **Status:** PARTIALLY IMPLEMENTED (2026-12-26): dep-info, JSON diagnostics,
  and `nirqoba target` verified; a full structured query of supported
  platforms/architectures and compiler option allowlist remains BLOCKED:
  Awaiting Nirqoba implementation
- **Update (2026-12-26):** `--dep-info <path>` writes the absolute, lexically
  normalized, forward-slash, sorted/unique list of every file read by module
  resolution (roots, transitive imports, stdlib, module paths) after module
  resolution even when later diagnostics fail; write failure reports `NRQ5016`
  (exit `1`). `--message-format=human|json` renders one JSON object per stderr
  line with stable `severity`, `code`, `file`, `line`, `column`, `message`,
  `help`, and `suggestion` fields, including driver-level errors.
  `nirqoba target` reports target/host/os/arch/abi/endian/pointer-bits/vendor/
  environment/target-is-host/cross-compiling/executable-linking/link-note/
  capabilities. Documented in `docs/compiler/cli.md`, unit-covered in
  `tests/unit/diagnostics_test.cpp` and `tests/unit/cli_test.cpp`, and verified
  end-to-end (dep-info on a successful build and failed `check`, JSON `NRQ3011`
  and `NRQ5002`, and unwritable dep-info `NRQ5016`). A structured query of
  supported platforms/architectures/compiler option allowlist beyond the
  current `nirqoba target` output remains absent.
- **Capability name:** Compiler-emitted dependency information (dep-info /
  import list), machine-readable diagnostics, and a stable target/capability
  query API.
- **Observed reproduction and evidence:**
  - `nirqoba` remains a whole-program compiler: it emits no dep-info, import
    list, or machine-readable dependency data.
  - Altair's compile fingerprint therefore hashes all discovered source files
    (content identities) plus manifest/plan/compiler/upstream context. This is
    correct but coarse: editing any discovered source invalidates the Nirqoba
    compile task. Language-level import tracking is not implemented or claimed.
  - Because no capability query exists, Altair encodes the verified
    self-contained flag allowlist for Nirqoba `1.1-stable` in its semantic
    validator and reports unsupported flags (`SEM014`).
- **Expected behavior:**
  - A documented dependency output (for example `--emit=dep-info` or a JSON
    file list) identifying the exact source and imported module files read for
    a build, with deterministic paths.
  - Machine-readable diagnostics (for example `--message-format=json`) with
    stable codes, locations, and severities.
  - A stable target/capability query (for example `--print-target-info` or
    `--print-cfg`) reporting the host target, supported platforms/architectures,
    and compiler options so tools do not hardcode version-specific flag lists.
- **Actual behavior:** Dependency information and query APIs are absent; only
  human-readable console diagnostics and whole-program compilation are
  available.
- **Required API and semantics (minimal complete foundation):** The outputs
  above with documented schemas, deterministic ordering, failure behavior on
  unwritable outputs, and compatibility guarantees within a release line.
- **Integration requirements:** Altair's Nirqoba backend will request dep-info
  during compilation, store the file list in task fingerprints, parse JSON
  diagnostics for structured reporting, and use target queries instead of
  hardcoded target tokens where available.
- **Validation requirements:** Tests that emitted dep-info lists exactly the
  files read (including transitive imports and module paths), changes to a
  non-imported file do not invalidate, malformed/missing dep-info fails the
  build cleanly, JSON diagnostics match exact codes/locations, and target query
  output matches actual build behavior.
- **Current mitigation:** Whole-program compile; content hashing of all
  discovered sources; hardcoded verified flag allowlist for `1.1-stable`.
- **Affected Altair subsystem:** Nirqoba backend, fingerprinting, incremental
  execution, semantic option validation, diagnostics rendering.
- **Dependencies:** Nirqoba compiler driver and diagnostic infrastructure.

### 7. Process timeouts, process-tree termination, and cross-platform process guarantees

- **Status:** IMPLEMENTED IN `1.155-beta` (verified 2026-12-26 on Windows x64):
  process timeout, tree termination, timed stdin writes, large concurrent
  stdout/stderr handling, and handle cleanup are present and tested; Linux
  paths were not re-run on Linux in this pass
- **Update (2026-12-26):** `lib/std/process.nrqba` provides
  `Process.wait_timeout`, `Process.terminate_tree`, `write_stdin_timeout`, and
  `write_stdin_text_timeout`, with process-tree containment documented.
  `ProcessRuntimeTest` passes 17/17 on Windows x64, including bounded wait
  timeout, grandchild tree termination before reap, pipe healing after detached
  grandchildren, timed stdin write/close, and large dual-stream I/O.
  Integration fixtures `std_process_reliability` and
  `std_process_altair_orchestration` pass. Altair-side build/tool timeout
  adoption remains Altair work.
- **Capability name:** Configurable process timeouts, explicit child process-tree
  termination, and documented cross-platform process semantics.
- **Observed reproduction and evidence:**
  - `lib/std/process.nrqba` provides `Command` (arguments, working directory,
    environment overrides, stdio configuration, `spawn`, `run`), `Process`
    (wait, exit status, terminate, stdin/stdout/stderr handling, close),
    `Output`, and `SpawnError`; Altair wraps this in
    `src/platform/command.nrqba`.
  - There is no timeout option (for example `wait_timeout` or a command
    timeout), no explicit process-tree kill (Windows Job Objects / POSIX
    process groups), and no documented cross-platform guarantee for process
    behavior.
- **Expected behavior:** A hung compiler or child process can be bounded by a
  configurable timeout; termination can kill the whole child tree deterministically;
  stdout/stderr capture cannot deadlock on large simultaneous output; handles
  are fully cleaned up; behavior and limitations are documented on each
  supported platform.
- **Actual behavior:** A hung `nirqoba` invocation blocks Altair's sequential
  executor indefinitely; Altair calls plain `run` and cannot cancel or
  tree-terminate. This blocks future timeout/cancellation features.
- **Required API and semantics (minimal complete foundation):**
  - Timeout-controlled wait/run returning a distinct timed-out result and
    killing the process tree before return.
  - Explicit `kill_tree` (or equivalent) with documented platform mechanisms.
  - Guarantees that no child process remains running after a timed-out or
    killed call returns, and that pipes/handles are closed.
- **Integration requirements:** Altair will expose a configurable build/tool
  timeout in its execution layer, invoke the verified process API, report
  timed-out tasks distinctly, and never report success for a killed process.
- **Validation requirements:** Tests for normal timeout expiry, timeout not
  triggering for fast processes, child-spawns-grandchild tree cleanup,
  simultaneous large stdout/stderr without deadlock, and deterministic
  nonzero/failure reporting on each supported platform.
- **Current mitigation:** Sequential execution with no timeout; Altair relies
  on the compiler finishing. This is a known limitation, not claimed as
  supported cancellation.
- **Affected Altair subsystem:** Command boundary, executor, toolchain backend,
  diagnostics/exit reporting.
- **Dependencies:** Nirqoba runtime and stdlib process implementation for
  Windows Job Objects and POSIX process groups.

### 8. Filesystem atomic replacement and advisory file locking

- **Status:** IMPLEMENTED (2026-12-26 on Windows x64): atomic replacement and
  advisory file locks verified; Linux implementation added but not run on Linux
- **Update (2026-12-26):** Runtime primitives `nrq_fs_write_atomic`,
  `nrq_fs_file_lock`, `nrq_fs_file_try_lock`, and `nrq_fs_file_unlock` were
  added (`runtime/include/nirqoba/runtime/fs_ops.h`, `runtime/src/fs.cpp`,
  `runtime/src/fs_linux.cpp`, `runtime/src/win32_errors_linux.h`), with stdlib
  `fs.write_atomic`, `fs.write_text_atomic`, `File.lock_shared`,
  `File.lock_exclusive`, `File.try_lock`, `File.try_lock_shared`, and
  `File.unlock` (`lib/std/fs.nrqba`). Unit tests `FsAtomicWriteTest` (2/2) and
  `FsAdvisoryLockTest` (2/2) and integration fixture `std_fs_atomic_lock`
  pass. Altair-side adoption of `write_atomic` and locks remains Altair work.
- **Capability name:** Documented atomic file write/replace and advisory
  cross-process file locking.
- **Observed reproduction and evidence:**
  - Nirqoba `1.1-stable` `fs` provides `rename`, `copy_file`, `move_file`,
    `metadata`, `same_file`, `create_temp_file`/`create_temp_dir`, `walk`, and
    basic read/write operations, but no documented atomic write/replace
    primitive and no file locking API.
  - Altair's `build_state.save_state` writes a `.tmp` sibling and calls
    `fs.rename`, removing the temp file on failure. This is best-effort
    atomicity only.
- **Expected behavior:** A documented atomic replace operation that writes a
  temporary file in the same directory, flushes/syncs as required, and
  atomically replaces the destination, with documented Windows and POSIX
  behavior. Advisory locks (`lock_shared`, `lock_exclusive`, `try_lock`,
  `unlock`) allow cooperating processes (builds, caches) to coordinate safely.
- **Actual behavior:** Concurrent Altair processes writing the same project
  state are not coordinated; the last writer wins, and failed or partial state
  is rejected by validation on the next load. Crash-time durability guarantees
  are not documented.
- **Required API and semantics (minimal complete foundation):**
  - `write_atomic(path, bytes)` (naming follows stdlib conventions) with
    same-directory temp creation, sync, atomic rename, cleanup on failure, and
    explicit typed errors.
  - Advisory lock API over an opened file or path with shared/exclusive/try
    semantics, release on close/drop, and documented behavior across processes
    and platforms.
  - Guarantees that readers see either the old complete file or the new
    complete file, never a partial write.
- **Integration requirements:** Altair will use `write_atomic` for build state
  (and future caches) and locks around state/cache updates, removing its
  best-effort temp-plus-rename code once verified.
- **Validation requirements:** Tests for atomic replacement under simulated
  write/rename failure, concurrent reader/writer behavior, cross-process lock
  exclusion and release on process exit, and cleanup of temp files on failure
  on each supported platform.
- **Current mitigation:** Altair writes a temporary sibling, renames it, and
  validates state on load; corrupt or partial state is discarded and rebuilt.
  Concurrent builds are not coordinated.
- **Affected Altair subsystem:** Build state persistence, fingerprint/cache
  files, future package/lockfile writes.
- **Dependencies:** Nirqoba `fs`/`file` runtime implementation and platform
  locking primitives (Windows `ReplaceFile`/`MoveFileEx` and file locks; POSIX
  `rename`/`fsync` and `flock`/`fcntl`).

---

### Relationship to the Altair-side record

Altair's `docs/TODO.md` records these same blockers from the consumer side,
including the `PLAN004` rejection for non-executable output kinds, the
declarative-only scripting model, the `is Result.Ok/Err` workaround, flat
column storage, and best-effort state persistence. When any entry above is
implemented and independently verified, update this file and Altair's
`docs/TODO.md` together, remove the corresponding workaround, and add the
validation coverage listed in the entry.

---
## TOML typed access and file loading (Micro-Phases 19-20) limitations

**Status:** typed access, diagnostics and file loading are implemented in
`lib/std/tomlsupport.nrqba` and validated on Windows x64. The generic TOML 1.0
parser and document model were audited and reused, not rewritten.

- Schema decisions stay in the consumer. The module does not provide a
  declarative schema, required-field list, default values, `serde`-style
  derivation, or an automatic allowed-key set; `validate_allowed_keys` and
  `value_error` are primitives the consumer calls at the schema levels it owns.
- `value_error` does not validate a value. The consumer performs semantic
  range/format checks and constructs the diagnostic only when a check fails.
- Type checking is strict and never coerces: integer and float kinds are
  distinct, and strings are not parsed into numeric or boolean values.
- `TomlDiagnostic` positions are value-start or table-header positions recorded
  by the parser. Builder-created nodes report line `0`, column `0`, and a
  missing key reports the parent section's position.
- TOML 1.1 extensions, streaming parsing, comment/whitespace preservation on
  serialize, and timezone conversion remain out of scope as documented in
  `docs/stdlib/serialization.md`.
- **Canonical module rename:** in Micro-Phase 20 `lib/std/toml.nrqba` was
  renamed to `lib/std/tomlsupport.nrqba` (`module tomlsupport;`). Nirqoba has no
  module re-export mechanism, so `import toml;` no longer exists; all in-repo
  consumers were migrated. External code must import `tomlsupport`.
- **File loading is explicit and whole-file:** `load_file` /
  `load_file_with_depth` take the exact path supplied, perform no search-path
  probing, caching or implicit current-directory lookup, and read the complete
  file into memory before parsing. There is no streaming file loader. Missing,
  unreadable and directory paths are `TOML_FILE_IO`; malformed TOML is
  `TOML_FILE_PARSE`.
- **Manifest schema stays outside `tomlsupport`:** required keys, allowed-key
  sets, target/dependency traversal and semantic checks belong to the loader
  consumer. `examples/altair_toml_loader/` is a standalone Nirqoba-only example,
  not an Altair project model or build tool.
- **Platform validation:** Micro-Phase 20 was built and validated on Windows
  x64 only. The file-loading API uses the existing platform-neutral `fs`
  module, but Linux/macOS parity was not re-run for this phase.
## Module dependency resolution (Micro-Phase 20)

**Status:** resolution hardening in
`compiler/lib/Driver/ModuleResolver.cpp` is implemented and validated on
Windows x64 with no new import syntax.

- **Canonical identity and deterministic ordering:** module files deduplicate
  by canonical path (case-folded on Windows); load order, dependency edges and
  remaining DFS traversal are deterministic. Symbols are registered once per
  module.
- **Diagnostic chains:** missing transitive modules and cycles report the
  import chain. Mapping conflicts are checked even when the target file was
  already loaded. Adding new syntax for explicit module aliases or versioned
  imports remains out of scope.
- **Validation scope:** the module-graph fixtures and `benchmarks/phase20_tooling/`
  were validated on Windows x64; cross-platform compiler behavior was not
  separately measured in this phase.

## Warnings and canonical unqualified imports (Micro-Phase 21) limitations

**Status:** the warning catalog, filtering flags and High-warning confirmation
are implemented and validated on Windows x64 for `build`, `run`, `check` and
`test`.

- **Catalog scope:** only `NRQ4001` (redundant module qualification, High),
  `NRQ4002` (redundant self-alias, Medium) and `NRQ4003` (duplicate selective
  import, Low) are catalogued. There are no warnings yet for unused imports or
  variables, naming/style rules or other lint-style checks. Unknown codes are
  rejected as CLI usage errors.
- **NRQ4001 coverage:** the warning requires the symbol to be reachable
  unqualified through a whole-module import; selective-only imports, shadowed
  or ambiguous names, private symbols and builtin interception are never
  flagged. Type annotations are not rewritten or warned about. The diagnostic
  is deduplicated per source site and is emitted during semantic analysis; it
  is not a general "qualified access is always wrong" rule.
- **Suppression is CLI-wide:** there is no source-level `allow`/`expect`
  attribute, inline suppression comment or per-file configuration. Suppression
  narrows the warning filter for the whole invocation; disabling warnings does
  not change generated code or runtime behavior.
- **Confirmation:** the High-warning prompt reads one line from stdin after
  semantic analysis and makes one decision for the whole compilation. Only
  `Y`/`y` continues; `N`, blank, other input or EOF aborts with exit code `5`.
  `--warning-confirm=auto` prompts only when stdin is an interactive terminal;
  unattended pipelines should pass `--warning-confirm=never`. There is no
  per-warning acknowledgment cache.
- **Code-range overlap:** warning codes `NRQ4001`–`NRQ4003` share the `NRQ4xxx`
  range with the TIR/MLIR internal error codes (`NRQ4001`–`NRQ4008`). They are
  distinguished by severity (`warning[...]` vs `error[...]`) and by the warning
  catalog; internal errors are not filterable.
- **Migration scope:** the 619 redundant qualifications removed from
  `lib/std`, `lib/win32`, `lib/vulkan` and `examples` are canonical for this
  checkout. External code may still emit `NRQ4001`; the diagnostic suggestion is
  the safe replacement. `path.join` stays qualified in the Altair loader
  examples because `string.join` is also imported and bare `join` would be
  ambiguous.
- **Platform validation:** Micro-Phase 21 was built and validated on Windows
  x64 only. The confirmation policy uses the platform console/TTY check; Linux
  and macOS were not re-run for this phase.

## Networking, TLS, URL and HTTP (Micro-Phase 7 gaps and deferred work)

**Status:** implemented and tested on Windows x64 in `1.018-beta`; Linux
networking and OpenSSL TLS were validated in Micro-Phase 8 (`1.021-beta`).
The items below are not complete and must not be reported as supported.

### Platform coverage

- **Linux validated natively in Phase 17 (Zorin OS 18.2 / Ubuntu 24.04 base,
  kernel 7.0.0-44, GCC 13.3.0, OpenSSL 3.0.13):**
  `runtime/src/net_linux.cpp` implements POSIX DNS, TCP, listeners, UDP and the
  legacy socket ABI, with atomic descriptor state and close-from-another-thread
  wakeups. `runtime/src/tls_openssl.cpp` implements verified OpenSSL TLS: TLS
  1.2 minimum, chain + hostname/IP verification always enabled, system trust
  via OpenSSL default verify paths, custom-CA-only exclusive verify store
  accepting PEM or one DER CA, nonblocking sockets with monotonic deadlines,
  `MSG_NOSIGNAL` BIO, and abrupt-EOF reset mapping. Unit `NetTest`, Linux TLS
  runtime unit tests, all networking integration fixtures, and
  `std_networking_cleanup` pass on Linux. The full `1.071-beta` Linux suite
  passed `1,375/1,386` with `11` platform/Vulkan skips, and the focused
  networking/TLS/HTTP selection passed `9/9`. An earlier Micro-Phase 8
  validation passed in an external Ubuntu 24.04 QEMU VM; other Linux
  distributions and OpenSSL versions have not been validated yet. Phase 17
  hardening fixes (Linux close-wake semantics, `POLLNVAL` and zero-length
  handle checks, wildcard-family validation and `UdpSocket` validation;
  OpenSSL initialization, error draining, partial-write and clean-close EOF
  handling, zero-length handle checks, allocation/registry failure detail, and
  URL resolve character validation) are recorded in `docs/releases/VERSION_LOG_v2.md`.
  The non-networking Linux unit failures previously listed here were resolved
  by the Linux compatibility work in `1.061-beta`.
- **macOS backend missing:** no Darwin implementation of the portable network
  ABI or TLS exists, and the Linux/POSIX code is not claimed for macOS.
  Implement a native backend (and TLS with verification on by default) before
  claiming macOS support.

### Protocol and API limitations

- **Blocking-only, no cancellation:** all DNS, connect, read, write, TLS and
  HTTP operations are blocking. There is no async runtime integration or
  cancellation token. Add cancellation/async support only with a defined
  ownership and shutdown model.
- **DNS timeout granularity:** `1.095-psi` added deadline-aware DNS for
  deadline-bearing TCP connect, UDP send-to and TLS connect through a fixed
  4-worker resolver pool; `nrq_net_resolve`, `tcp_listen`, `udp_bind` and
  negative-timeout calls remain synchronous and bounded only by OS resolver
  behavior, and a permanently stuck lookup can occupy one bounded worker.
  Add interruptible resolution or document a supported timeout strategy if
  required.
- **HTTP scope:** HTTP/1.1 only. No HTTP/2, HTTP/3, WebSocket upgrade, proxy
  support, authentication helpers, cookies, content decompression, or request
  transfer encoding (client chunked upload). Only `Connection: close`, one
  connection per request; no keep-alive reuse or connection pooling.
- **Interim responses:** 1xx responses (including `100 Continue`) are rejected
  as `ProtocolError`. Support or configurable handling is deferred.
- **TLS revocation and hardening:** the Windows chain policy does not enable
  online CRL/OCSP revocation checks; no certificate pinning or client
  certificates are supported. Add revocation policy and optional pinning only
  as explicit, verification-preserving APIs.
- **Default trust configuration:** system trust uses the Windows certificate
  store on Windows and OpenSSL default verify paths (the OS CA bundle) on
  Linux; other platforms are unsupported. TLS `ClientConfig` contains owned
  `ca_pem` text and must be passed by borrow; copying it by value aliases the
  owned buffer.
- **UDP datagram limits:** best-effort only; no reliability/order guarantees.
  Oversized receive payload behavior differs by platform (Windows reports an
  I/O error). Document or normalize platform behavior if portable truncation
  reporting is needed.
- **HTTP limits/error detail:** `Request.create` currently returns
  `InvalidUrl(0)` rather than preserving the specific `url.UrlError`. Preserve
  detailed URL error codes in a future revision if callers need them.
- **Altair:** not implemented. Only the reusable HTTP/streaming/TLS foundation
  and integration contract in `docs/stdlib/networking.md` are provided; registry,
  retries/resume, checksum/signature policy, concurrency and packaging remain
  future work.
- **Security assurance:** tests cover controlled local servers and malformed
  responses, but there is no fuzzing campaign, long-duration stress test, or
  third-party interoperability matrix yet. Add fuzzing for URL/HTTP parsers and
  broader negative tests before relying on the stack for hostile networks.
- **Benchmark validation:** loopback benchmark numbers are single-machine
  observations with Python test servers and show large run-to-run variance on
  this host (for example TCP large echo 685 vs 648 MiB/s across two
  `1.018-beta` runs, and an earlier idle-host run reported 1,045 MiB/s). Phase
  17 recorded three Linux runs on a 4-CPU native host; medians and ranges are
  in `docs/releases/VERSION_LOG_v2.md` and `docs/stdlib/networking.md` (`tcp_large_mib_s` median
  `254.388`, range `222.519` to `274.725`; `http_requests_per_s` median
  `1095.902`, range `703.958` to `1404.139`). Use repeated runs or medians and
  validate on other platforms before quoting performance claims.
## Concurrency (Micro-Phase 9) limitations

**Status:** implemented in `1.025-beta` and validated on Windows x64 with
focused unit, integration and memory-model suites plus the full Windows suite;
see `docs/stdlib/concurrency.md`. Phase 17 fixes negative timed waits, a cancelled
channel sender commit race, rendezvous capacity-0 behavior, atomic ordering
validation, cancel/future/thread teardown edges, scheduler cancellation
frame-drop and wait-any races, task timeout scope handling, and async sync
cancellation handoff rollback, and adds Linux filtered/timeout and stress test
tooling plus `benchmarks/concurrency/`. Linux x86_64 is validated in
`1.071-beta` on native Zorin OS 18.2 (4 CPUs, GCC 13.3.0, OpenSSL 3.0.13):
unit `877/877`, full integration and memory-model `1,375/1,386` (`11`
platform/Vulkan skips), repeated stress with zero failures/timeouts, and
benchmarks; full details are in `docs/releases/VERSION_LOG_v2.md`. Windows x64 was not
revalidated for `1.071-beta` on this Linux host. macOS is unsupported.

- **Linux validation and QEMU caveat:** Phase 17 validated Linux natively with
  the full suite, focused async/cancellation runs, and repeated stress (`10`
  fresh runs each for Scheduler, Cancel, AsyncSync, Channel, Future, Thread,
  Atomic and Sync; `1,640` test passes, `0` failures or timeouts). The earlier
  focused Linux concurrency run did not complete under an external Ubuntu
  24.04 QEMU TCG VM, and no reproducible QEMU harness is stored in the
  repository. Native validation does not claim anything about QEMU TCG behavior;
  timing-sensitive stress tests will be slower under emulation. Use
  `tests/run_tests.py --filter` and `tests/stress/run_linux_stress.py` to
  reproduce.
- **No automatic destroy insertion:** native thread, mutex, rwlock, condvar,
  sem, barrier, once, atomic, future, cancel and group handles require explicit
  destroy/join/detach calls for deterministic release; runtime shutdown retires
  leftovers, and stale or double-retired handles are fatal.
- **Capture-free thread entries:** `thread.spawn` supports a capture-free
  `fn() -> void` or a single integer argument; owned strings captured by native
  thread bodies are not automatically retained.
- **Single continuation:** only the most recent pending continuation is kept
  per future (registering replaces the previous one), and destroying a future
  from inside its own callback is forbidden. Results are 64-bit values with a
  separate error code; there is no typed payload.
- **Atomic limits:** only aligned 1/2/4/8-byte integer/char storage; no 16-byte
  operations and no atomic pointer type. `consume` is strengthened to
  `acquire`; lock-freedom is reported per width by the platform, never assumed.
- **Scheduler counters:** `nrq_scheduler_active_task_count()` includes
  suspended pending tokens and may settle asynchronously after completion;
  compare against a captured baseline rather than absolute zero. Task
  priorities are best-effort lane hints, not OS priorities, and do not preempt
  a running task.
- **No async I/O reactor:** `task.io_work`/`task.sleep` stay timer-backed and
  native sockets/files stay blocking; cancellation tokens do not interrupt an
  in-progress blocking syscall.
- **Concurrency benchmark observations:** `benchmarks/concurrency/` provides
  a local-only loopback TCP and task benchmark runner. Phase 17 measured three
  Linux runs on the 4-CPU host; medians and ranges are in
  `docs/releases/VERSION_LOG_v2.md` and `docs/stdlib/concurrency.md` (`tcp_small_avg_us` median
  `65.08`, `tcp_bulk_mib_s` median `291.822`, `tasks_per_s` median
  `263643.554`). Results vary widely between runs and are local
  single-machine observations, not universal performance claims. Raw result
  files are not committed.
- **Async sync rollback coverage:** cancellation observed after awaiting
  `mutex.lock(resource)` or `semaphore.acquire(resource)` is rolled back only
  for direct awaited calls. Complex resource expressions (aliases, call
  results) are captured once before prepare as of `1.095-psi`, but indirect
  wrappers or arbitrary user code that acquires resources internally are not
  rolled back.
- **macOS unsupported:** no native backend or validation; Darwin integration
  is untested.
## Source-aware readonly (Micro-Phase 10) limitations

**Status:** implemented and validated on Windows x64 in `1.029-beta`; see
`docs/language/readonly.md` and `benchmarks/readonly/`.

- **Local plain-value scope only:** `readonly T&` and tracked working values
  are limited to mutable local plain value types (scalars, enums, fixed
  arrays, tuples, recursively plain structs and non-owned `string`). Globals,
  dynamic/owned arrays, ADTs with owning payloads, owned/shared/borrowed
  pointers, tasks, channels, functions and owned `Drop` resources are
  unsupported and rejected with diagnostics.
- **No working method dispatch:** user methods on a working struct value are
  not exposed through the working binding in this phase; fields, fixed arrays
  and tuples work directly. Use `detach()` for a plain value when other
  operations are needed.
- **No concurrency synchronization:** working handles and source version slots
  are not synchronized against data races. Sharing a working value or its
  source across threads requires external synchronization; this feature is
  independent of the concurrency runtime.
- **No nested structural sharing:** a working value holds at most one full
  private copy, allocated lazily on first write. Nested subobjects are not
  individually reference-counted or shared, and every first write copies the
  full value.
- **Restricted references and aliases:** readonly references cannot be
  returned or stored in struct fields, the source address cannot be taken
  while a working value shares its storage or if a pointer alias was taken
  before tracking began, a working value cannot be captured by a closure or
  used as another readonly source, and `detach()` is rejected inside a loop
  for a working binding declared outside that loop.
- **Read overhead:** clean working reads go through the runtime read-pointer
  call per access; the compiler does not cache the resolved pointer across a
  loop. The benchmark measured `2.3340x` direct read cycles on the recorded
  host.
- **Platform validation:** only Windows x64 was validated for this phase. The
  runtime source is portable C++ listed for both Windows and Linux builds, but
  no Linux-specific compiler/runtime validation was performed and no Altair
  integration exists.

## Pattern matching and destructuring (Micro-Phase 11) limitations

**Status:** implemented and validated on Windows x64 in `1.035-beta`; see
`docs/language/patterns.md` and `benchmarks/patterns/`. Linux and concurrency work was
not modified, no Linux validation is claimed, and macOS remains unsupported.

- **Range bounds:** range patterns accept only integer or char constant
  bounds. Float, string, enum-label, and non-constant range bounds are
  rejected; use OR-separated literals or guards instead.
- **Restricted `is` patterns:** `is` tests require an ADT subject and a
  top-level variant, literal, or binding pattern. Variant payloads nest full
  patterns, but standalone struct, tuple, array, range, and OR patterns are
  only available in `switch`, `match`, and destructuring.
- **Non-consuming destructuring only:** `let`/`var` destructuring is
  irrefutable and copies/projects plain values. Resource-bearing aggregates,
  owned element types, and borrowed array views cannot be destructured; match
  the whole value or access fields explicitly instead.
- **No `@` on owning aggregates:** an at-binding cannot bind a whole
  resource-owning aggregate while also destructuring its fields, because that
  would create two owners. Bind either the whole value or its fields.
- **Structural lowering:** patterns lower to ordered branch tests and
  projections, leaving dense switch optimization to the backend; there is no
  dedicated jump-table pattern strategy in this phase.
- **Fixed-array rest:** an array pattern must match the exact fixed length of
  its subject. One `..` absorbs unnamed positions; dynamic arrays are not
  pattern-matched.
- **Platform validation:** only Windows x64 was validated for this phase; no
  Linux or macOS pattern-matching validation is claimed.

## Compile-time programming and evaluation (Micro-Phase 12) limitations

**Status:** implemented and validated on Windows x64 in `1.039-beta`; see
`docs/language/comptime.md` and `benchmarks/comptime/`. Linux and concurrency work was
not modified, no Linux validation is claimed, and macOS remains unsupported.

- **Restricted compile-time statements:** `comptime` functions support
  `match` expressions and statements, `switch` statements, destructuring
  declarations and `is` tests over compile-time value types, but do not yet
  support `goto`, `defer`, `async`, `attempt`, method/indirect calls, or
  resource-managing constructs. Use the supported `if`/loop/direct-call
  subset.
- **Generic comptime scope:** generic `comptime` free functions now support type
  parameters and non-negative `int` compile-time value parameters (including
  `T[N]`/`int[N]` symbolic array lengths), but value parameters are not
  supported on methods, structs, classes, enums or type aliases, generic
  comptime methods are not supported yet, and calls to a template with value
  parameters must spell every generic argument. Generic value recursion in
  ordinary runtime functions is monomorphized eagerly, so base-case branches
  can still instantiate negative value arguments; direct comptime evaluation
  interprets branches and avoids this.
- **String ownership edge:** Sema string concatenation yields `string_owned`,
  so a `comptime` function cannot assign or return a concatenated string as
  static `string`; module-level static string constants can still fold string
  concatenation expressions.
- **Static assertion scope:** a statement-level `static_assert` inside a
  runtime function cannot inspect runtime locals; conditions and messages must
  be compile-time constants. Runtime aggregate equality remains rejected by
  MLIR lowering, while compile-time structural equality works.
- **Value-type boundary:** compile-time values exclude `string_owned`,
  pointers, borrowed views, tasks, channels and resource-owning aggregates.
  Folded values create no runtime ownership obligations; runtime-owned values
  beside them keep ordinary HMMM/CDMM lifetimes.
- **Length folding limits:** fixed-array fields have no runtime `.length`
  member, and runtime `.length` on a folded string constant is not folded to a
  literal in TIR. Assign the length to a module-level `const int` when a
  compile-time constant is needed.
- **Bounded evaluation:** infinite loops normally hit the 100,000-expression
  limit before the 200,000-step limit; both limits, the 64-call depth limit and
  the 1,024-element aggregate limit are enforced per evaluation to prevent
  compiler hangs or exhaustion. No host I/O, time, randomness, process,
  filesystem or network access is available at compile time.
- **Platform validation:** only Windows x64 was validated for this phase; no
  Linux or macOS compile-time-programming validation is claimed.

## Generic programming (Micro-Phase 13) limitations

**Status:** implemented and validated on Windows x64 in `1.047-beta`; see
`docs/language/generics.md`. Unit suite `846/846` passed and the full Windows integration
and memory-model suite passed `1,338/1,340` (`0` failed, `2` pre-existing PGO
skips). The `1.103-beta` extension adds associated types, interface composition,
default interface methods and associated-type equality bounds; its focused
Windows x64 run passed `31/31` selected fixtures (`27` new and `4` existing
regression fixtures). Native Linux x86_64 validation was not rerun for the
`1.103-beta` extension because no native Linux toolchain/WSL environment was
available, and Linux/concurrency work was left untouched.

- **Overload ranking is bound-count based:** among runtime generic templates
  whose argument shape matches, the template with the most `where` constraints
  wins. Two viable candidates with the same constraint count are reported as
  ambiguous rather than partially ordered by bound specificity.
- **No generic/comptime overload mixing:** generic `comptime` functions cannot
  be overloaded, and a generic function cannot share a name with an ordinary
  function in the same scope.
- **Impl selection is by expected return type and sorted interface name:** if
  multiple impls provide a method with the same matching return type, the call
  is rejected as ambiguous; there is no user-written disambiguation syntax yet.
- **No value parameters outside free functions:** compile-time value parameters
  (`const N: int`) are accepted on generic free functions only, not on methods,
  structs, classes, enums, interfaces or type aliases; runtime value-generic
  calls must spell all generic arguments, and runtime value-generic recursion is
  monomorphized eagerly.
- **Generic method restrictions:** generic methods cannot be `async`, cannot
  declare compile-time value parameters, and cannot shadow their owner's type
  parameters. Generic `comptime` methods are not supported.
- **No general specialization attributes:** generic type aliases are transparent
  only; specialization beyond deterministic overload sets and conditional `impl`
  bounds is not available. Associated types, interface composition and default
  methods are implemented in `1.103-beta` (see above).
- **Dynamic interface projection erasure:** calling a method whose parameter or
  return type is an associated-type projection through a dynamic interface value
  is rejected. Use a generic bound (`where T: Interface<Item = ...>`) or call on
  the concrete type; non-projection methods, composition upcasts and defaults
  remain callable dynamically.
- **Subinterface impl contract:** an `impl Sub for T` supplies the flattened
  contract, so inherited methods must be implemented unless a default fills
  them, inherited associated types must be re-bound, and a binding must agree
  with a direct superinterface `impl` for the same target.
- **Generic overload names are exclusive:** a runtime generic function cannot
  share a name with an ordinary function in the same scope, and alpha-equivalent
  generic templates are rejected as duplicates rather than treated as overloads.
- **Platform validation:** Windows x64 was validated for the `1.103-beta`
  extension with a focused `31/31` fixture run; native Linux x86_64 was not
  rerun for that extension, and no macOS generic-programming validation is
  claimed.

## Advanced pattern matching (Micro-Phase 14) limitations

**Status:** implemented and validated on Windows x64 in `1.051-beta`; see
`docs/language/patterns.md`. Unit suite `851/851` passed and the full Windows integration
and memory-model suite passed `1,354/1,356` (`0` failed, `2` pre-existing PGO
skips). Linux and macOS were not validated for this phase, and Linux/concurrency
work was left untouched.

- **Match statement arm shape:** statement-form `match` arms must all be
  `{ ... }` blocks and produce no value; mixing block arms with expression arms
  is a parse error. A `match` expression used as a statement is still accepted
  through the expression-statement form.
- **Range bounds:** ranges remain limited to integer and char constant bounds;
  float, string, enum-label and non-constant range bounds are rejected. Ordered
  scalar coverage uses interval analysis for integer and char patterns, but
  every open-domain `match` still needs a final `_`, binding or covering range
  set.
- **Restricted `is` patterns:** `is` still requires an ADT subject and a
  top-level variant, literal or binding pattern. Full nested payloads work,
  but standalone struct, tuple, array and OR patterns remain available only in
  `switch`, `match` and destructuring.
- **Readonly reference scope:** reference-aware patterns borrow only trackable
  plain value types (scalars, enums, fixed arrays, tuples, structs and ADTs with
  trackable payloads). References to resource-owning values such as
  `string_owned`, dynamic arrays or owning aggregates are rejected; pattern
  bindings from references are non-owning and do not register cleanups.
- **Non-consuming destructuring:** `let`/`var` destructuring remains
  irrefutable and non-consuming; resource-bearing aggregates, owned element
  types and borrowed array views cannot be destructured. `@` cannot bind a
  whole resource-owning aggregate while also destructuring its fields.
- **Compile-time value boundary:** compile-time pattern matching works on
  compile-time-supported scalars, static strings and aggregates; owned text,
  pointers, views, tasks, channels and resource-owning aggregates cannot cross
  the compile-time boundary.
- **Cross-module visibility:** public structs and enums may be matched across
  modules with qualified names, but naming a private struct field in a pattern
  is rejected. Enum variants have no per-variant visibility control.
- **Structural lowering:** patterns lower to ordered branch tests and
  projections, leaving dense switch optimization to the backend; no dedicated
  jump-table pattern strategy is added in this phase.
- **Platform validation:** only Windows x64 was validated for this phase; no
  Linux or macOS advanced-pattern validation is claimed.

## Explicit error propagation (Micro-Phase 14) limitations

**Status:** implemented and validated on Windows x64 in `1.055-beta`; see
`docs/language/propagation.md`. Unit suite `853/853` passed and the full Windows
integration and memory-model suite passed `1,373/1,375` (`0` failed, `2`
pre-existing PGO skips). Linux and macOS were not validated for this phase, and
Linux/concurrency work was left untouched.

- **Reserved keyword:** `propagate` is now a reserved keyword. Source that used
  `propagate` as a variable, parameter, field or function name must rename it.
  No repository source, standard-library file or fixture used that identifier.
- **Operand shape and consumption:** `propagate` accepts a `Result` or `Option`
  from a call or a binding. A field or element must first be assigned to a
  binding. A propagated binding is consumed and a later use is rejected.
- **Error conversion:** conversion runs only for a unique non-generic
  `impl Into<Target> for Source` whose `function into()` returns `Target` and
  takes no explicit parameters. Generic conversion impl templates and implicit
  conversions are not selected. A missing or ambiguous conversion is a focused
  diagnostic.
- **Channel separation:** a Result propagates only from a Result-returning
  function and an Option only from an Option-returning function. Cross-channel
  propagation is rejected.
- **Run-time only:** `propagate` is rejected inside `comptime` functions and
  constant initializers; no compile-time early-return evaluator exists.
- **Postfix `?` unchanged:** `?` remains Result-only, call/binding-only and
  exact-error-type-only. It performs no `Into<T>` conversion and no Option
  propagation.
- **Attempt boundary:** `propagate` inside an `attempt` group or `fetch_error`
  block returns from the enclosing function, not from the attempt handler. Use
  `attempt`, `fallback` and `resolve` for local recovery.
- **Validation scope:** only Windows x64 was validated. Linux, concurrency and
  macOS behavior was not changed or validated for this phase.

## Closures, captures and environment lifetimes (Micro-Phase 16) limitations

**Status:** implemented and validated on Windows x64 in `1.064-beta`; see
`docs/language/closure.md`. The full Windows fixture suite passed `1,382/1,384` (`0`
failed, `2` pre-existing PGO skips). Unit suite ran `857` tests with `856`
passing; the remaining `ProcessRuntimeTest.RunsExecutableCapturesOutputAndWorkingDirectory`
failure is an existing environment-specific cwd/`pwd` test unrelated to
closures. Linux/concurrency work and macOS were left untouched.

- **Conservative escape rejection:** a closure with any borrowed reference,
  `manual` allocation or arena-bound capture is non-escaping and is rejected
  when returned, stored in a field/element/cell, or passed across a call
  boundary. Local binding and local invocation remain allowed, but later
  bounded invocation is not proven.
- **Non-capturable bindings:** `register` bindings and tracked `readonly`
  working values cannot be captured. Mutating a captured `let` remains
  rejected; mutable capture is selected for `var` bindings or existing boxed
  captures.
- **Mutable capture cells:** mutable captures share one closure cell. Thread
  safety and cross-thread sharing of closure cells were not part of this phase;
  Linux and concurrency code paths were not modified or validated.
- **GC teardown timing:** environments and cells allocated by the collector
  release owned/shared captures through the existing GC finalizer timing, not
  at an immediate lexical point. Deterministic CDMM stack/arena/pool cleanup
  paths release them once at scope exit.
- **No per-closure runtime checks:** escape safety is enforced during Sema;
  moving an owned or shared capture out of a closure environment requires the
  extra `__nrq_alive_<i>` liveness word, but no runtime reference count or
  per-invocation ownership check is added.
- **Platform validation:** only Windows x64 was validated for this phase; no
  Linux or macOS closure-lifetime validation is claimed.

## Dotted package imports and submodule mappings

**Status:** compiler and project-graph support is implemented and validated on
Windows x64 for library packages and path dependencies. `1.175-beta` closed
reproducible nested-package, missing-module and path-stem gaps; see the
limitations at the end of this section.

- **Syntax:** a dotted package import resolves to a whole-module import when
  the full dotted spelling has an exact module mapping (for example
  `import nirqoba_graphics.render as ngr;` or `import nirqoba_graphics.render;`).
  A two-segment dotted import without an exact mapping keeps the legacy
  selective-import meaning (`import module.item;`). A three-or-more-segment
  dotted import without an exact mapping is treated as the full dotted module
  path and reports `NRQ3028` for that full path rather than falling back to a
  selective import or an unrelated module.
- **Canonical identity:** a mapped submodule file receives the dotted mapping
  key as its canonical module identity even though a `module` declaration
  cannot contain dots; the declaration's leaf name must match the mapping's
  final segment.
- **Project graph:** sibling `.nrqba` files beside a project's library entry
  point are registered as `<lib-name>.<stem>` mappings for the project itself
  and for each path dependency, deterministically sorted. Nested package
  directories are mapped recursively (for example
  `lib/pkg/sub/leaf.nrqba` becomes `pkg.sub.leaf`) up to a nesting depth of
  8, with deterministic ordering and the library entry point excluded. Only
  imported submodules are loaded, so unrelated siblings are never parsed or
  compiled.
- **Library-only projects:** a project with `[lib]` and no `src/` directory
  now loads without the former missing-`src` error.
- **Path imports with dotted filenames:** a string-literal path such as
  `import "sub/file.v1";` is not treated as a dotted package import; its
  default stem keeps the full filename stem (`file.v1`) so qualified access
  through that alias still works.
- **Visibility and ambiguity:** private declarations in a dotted submodule
  remain inaccessible to importers. When two packages export the same
  unqualified name, unqualified access reports `NRQ3042` with both candidate
  modules in sorted order and a qualified-access suggestion; qualified access
  through the imported package name resolves deterministically.
- **Validation scope (`1.175-beta`):** covered by the `dotted_package_imports`
  fixture, ten additional `dotted_package_*`/`path_import_dotted_stem`
  fixtures, and existing `import_*`/`module_*` fixtures (50 fixtures total in
  the import selection on Windows x64), plus manual scratch projects. Linux
  and macOS parity was not re-run for this change.
- **Remaining limits:** a two-segment dotted import without an exact mapping
  still means the legacy `module.item` selective import, so it cannot be used
  to name a missing two-segment submodule; nested mapping is capped at depth 8;
  ambiguity is diagnosed for unqualified use rather than automatically
  resolved by picking a package.

## GPU execution and presentation (`1.125-beta`) status and limitations

**Status:** `1.125-beta` builds on the `1.117-beta` GPU foundation (backend-independent
vocabulary, descriptors, lifetime, synchronization, render graph, assets, shader
tooling and a headless-capable Vulkan compute backend) with command recording and
playback, graphics pipelines, offscreen rendering, swapchain presentation,
Win32 surface bridge and multi-frame orchestration. It was validated on Windows
x64 only; see `docs/gpu-validation-matrix.md` for the exact fixtures and results,
`docs/gpu-limitations.md` for the full limitation list, and
`docs/gpu-execution-and-presentation.md`, `docs/gpu-backends.md`,
`docs/gpu-diagnostics.md` and `docs/gpu-examples.md` for the guides.

Delivered and hardware-tested on Windows x64 (Intel Iris Xe): `CommandList`
record/state validation/reset/submit tracking and playback with failure cleanup,
cached graphics pipelines with dynamic viewport/scissor/depth/blend/vertex input
and up to 2 offscreen MRT attachments, offscreen color/depth rendering, D32 depth
test/write, indexed draws, descriptor-set image sampling, multipass barriers,
swapchain acquire/present in FIFO with resize/recreation, native Win32 surface
creation (`gpu_win32`), and frame orchestration with configurable frames in
flight (1..4), per-slot resource binding and slot reuse. CPU-only policy tests
cover `gpu_command`, `gpu_pipeline`, `gpu_presentation` and `gpu_frame`.

Remaining limitations and deferred work (not delivered, or not validated):

- **Platform scope:** validated on Windows x64 with an Intel Iris Xe only;
  presentation uses `VK_KHR_win32_surface` and `gpu_win32` (which requires the
  consuming project to depend on `win32`). X11/Wayland/macOS surfaces and native
  Linux x86_64 builds/runs were not performed and are not claimed.
- **Validation layers and software ICD:** no Vulkan SDK or validation layers were
  installed, and no software Vulkan ICD was run. Correctness relies on explicit
  CPU-side validation and the fixtures, not `VK_LAYER_KHRONOS_validation` passes.
  A software ICD/validation-layer CI run remains open.
- **Fault injection:** device loss, swapchain loss and out-of-memory paths were
  not forced on hardware; the backend flags `VK_ERROR_DEVICE_LOST`
  (`GPU_ERR_BACKEND`) and transitions presentation to `GPU_SWAPCHAIN_LOST`, with
  no device recreation/recovery.
- **Unsupported rendering features (rejected explicitly):** multisampling/MSAA
  resolve, stencil formats and combined depth-stencil attachments, dynamic
  rendering, secondary command buffers, geometry/tessellation/mesh shaders,
  descriptor set index > 0 binding, more than 2 MRT attachments through the
  command API, per-attachment MRT clear colors, swapchain depth attachments,
  multi-mip/array/cube image creation and upload helpers, and sub-rect copies.
- **Command/playback scope:** fixed command-list capacity (`1..4096` ops, payload
  `capacity * 128` bytes); viewport/scissor must be recorded after the pipeline
  bind; failed playback leaves the frame `RECORDING` until `abort_frame()`; the
  caller owns `list.mark_complete()` after `wait_slot`.
- **Pipeline validation depth:** `create_graphics_pipeline` checks live handles
  of the right kinds but does not validate shader reflection metadata (stage,
  bindings, push-constant size) against the layout; entry point is fixed to
  `main`, push constants to 128 bytes, and one descriptor-set layout is always
  created. A descriptor-layout handle is required even without descriptors.
- **Backend resource limits/strategy:** straightforward device allocations and
  host-visible staging paths; no allocator suballocation or memory-budget manager
  is claimed. Transient aliasing is planned by the render graph but not applied
  by the backend allocator. Render-pass cache 64 (no eviction,
  `GPU_ERR_CAPACITY` when full), pipeline cache 128 (round-robin eviction, not
  LRU), 16 temp framebuffers per slot, 32 frame resources/framelocals per slot,
  128 touched handles per slot, 16 swapchain images max, single active swapchain.
- **Presentation/frame scope:** manual resize/recreation via `request_resize` +
  `swapchain_resize`/`swapchain_recreate` at a quiescent point (no automatic
  recreation); one pending acquisition at a time; `begin_frame` blocks/minimized
  or returns out-of-date errors; headless frames skip acquisition.
- **Shader compilation:** no GLSL/HLSL compiler or shader toolchain is bundled;
  callers supply SPIR-V, and fixtures generate SPIR-V with pure-Python builders
  (representative shaders were additionally checked with a local `spirv-val`).
- **Layer boundaries:** no scene engine, editor, renderer/game framework, material
  graph or asset hot-reload pipeline; the render graph remains a planner and
  callers execute/record passes themselves.

## GPU compute, materials and advanced rendering (`1.129-beta`) status and limitations

**Status:** `1.129-beta` builds additively on `1.125-beta` (which remains the
baseline for the items above). Validated on Windows x64 with an Intel Iris Xe
only; see `docs/gpu-validation-matrix.md` for the exact fixtures and results,
`docs/gpu-limitations.md` for the full limitation list, and
`docs/gpu-compute.md`, `docs/gpu-materials.md`, `docs/gpu-advanced-rendering.md`,
`docs/gpu-memory-and-transfers.md`, `docs/gpu-shader-pipelines.md`,
`docs/gpu-execution-and-presentation.md`, `docs/gpu-diagnostics.md`,
`docs/gpu-examples.md` for the guides.

Delivered and hardware-tested on Windows x64 (Intel Iris Xe): capability/limit
discovery (`capabilities()`, `device_limits()`, `format_support()` with blit
flags, `push_constant_limit` from real device limits), compute pipelines with
specialization overrides and `ComputePipelineCache`, async/indirect compute
dispatch with device-limit validation, instanced and indirect draws, 4-target
MRT offscreen passes, D24S8 depth/stencil attachments and clears, per-target
blend and stencil pipeline state, primitive restart, subresource/cubemap/array
views, blit-based mipmap generation, `readback_image_mip`, 4× MSAA color+depth
with single-target resolve, extended transfer ops (fill/clear/copy/blit),
per-frame-slot timestamp pairs and `read_timestamps`, optional debug labels
(`VK_EXT_debug_utils`) and device memory statistics/budget
(`VK_EXT_memory_budget`). CPU-only tested: `gpu_util`, `gpu_memory`,
`gpu_material` (material library and variant cache), shader dependency
tracking, interface validation, hot-reload status paths, compute pipeline
policy, and cache invalidation on shader release. Examples live under
`examples/gpu_*` (9 standalone projects).

Remaining limitations and deferred work (not delivered, or not validated):

- **MSAA scope:** multisampling is single-color + resolve only. MSAA pipelines
  require `color_count == 1` (`GPU_ERR_PIPELINE_TARGET` otherwise); resolve is
  exposed only through `begin_offscreen_pass_resolve(color, resolve, depth, ...)`
  with matching single-sample resolve format/extents and single mip/layer/depth;
  swapchain passes, `begin_offscreen_pass` and `begin_offscreen_pass_mrt` do
  not support samples > 1; legacy `create_image(ImageDesc)` and
  `pipeline_desc_set_samples` still reject `samples != 1` (`GPU_ERR_UNSUPPORTED`).
  No multi-target MSAA resolve, depth resolve, per-sample shading controls or
  sample-position control.
- **Depth/stencil scope:** `D32_SFLOAT` and `D24_UNORM_S8_UINT` are the
  supported depth formats; the stencil aspect is cleared/sampled/copied via the
  combined aspect but buffer/image copies and readbacks use the depth-only
  aspect; there is no stencil-only readback API. `clear_depth_image` requires
  `GPU_IMAGE_USAGE_DEPTH_ATTACHMENT` and `GPU_IMAGE_USAGE_TRANSFER_DST`;
  render-pass depth clears always clear stencil to 0.
- **Rendering scope:** no dynamic rendering (`has_dynamic_rendering: false`),
  no secondary command buffers, descriptor set index > 0 is not bound, MRT is
  capped at 4 color attachments with a shared clear color, and swapchain
  passes stay color-only. Offscreen attachment layout after a pass remains
  `COLOR_ATTACHMENT`/`DEPTH_ATTACHMENT`; callers add explicit barriers to
  sample/copy. The render-pass cache remains fixed at 64 with no eviction;
  pipeline caches are fixed at 128 with round-robin eviction (not LRU).
- **Subresources and copies:** `create_image_view_ex`, `generate_mipmaps` and
  `readback_image_mip` cover subresource/cube/array mip work; `generate_mipmaps`
  is blit-based, requires `TRANSFER_SRC`/`TRANSFER_DST` and format blit support
  (`blit_src`/`blit_dst`, else `GPU_ERR_UNSUPPORTED`), and rejects depth and 3D
  images; `readback_image_mip` rejects depth != 1 (and 3D) as unsupported and
  requires an exact byte count. Sub-rect and per-layer upload/copy helpers
  beyond these remain unimplemented.
- **Graphics pipeline validation depth:** `create_graphics_pipeline` still does
  not compare shader reflection metadata (bindings, push-constant size) against
  the layout; `validate_shader_interface` is a CPU-side vertex→fragment
  interface check only. Compute pipeline creation does check reflected
  bindings against the descriptor layout.
- **Compute scope:** `validate_compute_pipeline_shader` evaluates `LocalSize`
  but not `LocalSizeId`; indirect dispatch counts are not CPU-validated;
  legacy `create_compute_pipeline` does not take overrides or use the cache
  (`create_compute_pipeline_with_desc` does both).
- **Material system is CPU-only:** `gpu_material` provides descriptions,
  parameters, variant keys, `MaterialLibrary` and `MaterialVariantCache`; there
  is no backend material creation/binding/draw API. Variants expand to
  graphics pipeline descriptions created by the caller; the library does not
  evict when full and the variant cache replaces entries round-robin.
- **Memory architecture:** the backend allocates one native allocation per
  resource plus staging buffers and tracks `memory_stats()`; `MemoryPool`,
  `RetirementQueue`, `MemoryBudgetPlan` and `gpu_util` planners are pure
  modules not wired into the backend allocator. `GPU_ERR_MEMORY_BUDGET` is
  defined but not returned by the backend. `has_driver_budget` depends on
  optional `VK_EXT_memory_budget`; without it driver budget/usage fields are
  zero. Backend transient resource memory aliasing is still not implemented.
- **Shader dependencies and hot reload:** `ShaderDependencySet` does not read
  files at registration; `poll()` re-reads all files and keeps the committed
  baseline on failure. `ShaderHotReloader` is a caller-side tracker/parser
  wrapper; rebuilding pipelines from a reloaded module is left to the caller.
  Pipeline caches are not persisted to disk.
- **Command/timestamp/debug limits:** fixed command-list capacity (`1..4096`
  ops, payload `capacity * 128` bytes); at most 4 timestamp pairs per frame
  slot; timestamps are raw ticks with no nanosecond conversion; debug labels
  limited to 64 bytes and depth 8 and replay as no-ops without
  `VK_EXT_debug_utils`; record-time failures leave the list `RECORDING` until
  `invalidate()`/`reset()`; recorded `CMD_OP_BARRIER` playback rejects queue
  ownership transfers and differing queues with `GPU_ERR_UNSUPPORTED`.
- **Validation and environment:** no Vulkan validation layers or SDK, no
  GPU-assisted validation, no software Vulkan ICD, no hardware fault injection
  for device/swapchain loss or OOM, and no native Linux x86_64 run; only the
  Windows x64 Intel Iris Xe device with Vulkan Loader 1.4.313.0 was tested.
  `glslc`/`glslangValidator` are unavailable; shaders remain SPIR-V inputs.
- **Platform/deferred:** Windows-only presentation via `VK_KHR_win32_surface`
  and `gpu_win32` (requires `win32`); single active swapchain; no automatic
  swapchain recreation or device-loss recovery; no non-Windows surface paths,
  software backend, geometry/tessellation/mesh shaders, timestamp calibration,
  or performance benchmark suite.

## Platform model, conditional compilation and cross-compilation (`1.134-beta`) status and limitations

**Status:** implemented and validated on Windows x64 only. Native Linux
x86_64 validation for `1.134-beta` is deferred and its checklist lives in
`TODO_FOR_LINUX.md`; no Linux validation is claimed here. The `1.134-beta`
work is language/compiler/platform only; the separate Nirqoba-Graphics
repository and the GPU subsystem were not expanded, duplicated or modified.

Implemented scope (Windows x64 validated):

- Target model: target profiles (`portable`/`native`/`explicit`), resolved
  target and host triples, `TargetPlatform` with OS/arch/ABI/endian/vendor/
  environment/pointer width, host/target split, `target_is_host`/
  `target_is_cross`, `nirqoba target` report.
- Platform builtins: `target_os`, `target_arch`, `target_abi`,
  `target_triple`, `target_vendor`, `target_environment`, `target_endian`,
  `target_pointer_bits`, `target_is_host`, `target_is_cross`, `host_os`,
  `host_arch`, `host_triple`, `has_capability("name")`, folded in Sema,
  comptime evaluation and TIR lowering.
- `@cfg(...)`: parse-time predicates `os`, `arch`, `abi`, `endian`,
  `capability`, `host_os`, `host_arch`, `triple`; combinators `all`, `any`,
  `not`; multiple `@cfg` combine AND; allowed on imports and top-level
  declarations in any order with visibility/`@repr(C)`.
- Capability catalog (14 names), OS-based default sets (Windows 14 incl.
  `terminal`; Linux 13; other targets `core` only), `--capability=+name`/
  `-name` overrides in three CLI spellings.
- Stdlib: `lib/std/platform.nrqba` comptime query wrappers;
  `lib/std/terminal.nrqba` all declarations gated with
  `@cfg(capability("terminal"))`.
- Cross-compilation from Windows x64 to `x86_64-unknown-linux-gnu`:
  resolution, `check`, IR/LLVM triple/data layout, ELF object emission and
  capability overrides. Cross-target executable linking is rejected with
  `NRQ5015` exit 2.

Limitations and deferred work:

- **Linux native validation deferred:** no Linux-host build, unit run,
  integration run, ELF executable run or runtime benchmark was performed for
  `1.134-beta`. Historical `1.1-stable` Linux results in
  `TODO_FOR_LINUX.md` do not validate this milestone. See the `1.134-beta`
  section of `TODO_FOR_LINUX.md` for the full checklist and future VM
  commands.
- **Targets:** Windows x64 is the only validated executable target. Linux
  targets are supported for compile-time queries/cross object emission as
  described above, but native Linux linking/execution is unvalidated for
  `1.134-beta`. macOS, FreeBSD, 32-bit and non-x64 architectures are not
  supported release targets and are unvalidated.
- **Cross linking:** the packaged Nirqoba runtime archive is host-built, so
  cross-target executable builds and `nirqoba run` with a cross target fail
  with `NRQ5015` (exit 2). Use `--emit=obj`/IR or `check`. There is no cross
  sysroot, cross linker configuration, execution emulator or Linux runtime
  archive from Windows; the emitted object keeps the name `main.obj` even
  when the format is ELF.
- **`@cfg` scope:** top-level imports and declarations only; no `@cfg` on
  struct fields, statements, expressions or annotations (`cfg_attr`), and no
  configuration symbols beyond the target/host/capability predicates.
  Excluded declarations are still parsed for syntax errors; imports
  (including conditional ones) must precede the first declaration or
  `static_assert` (`NRQ2001`).
- **Capabilities:** the catalog is fixed in the compiler; there are no
  user-declared capabilities or manifest integration. Default sets are
  OS-based presets, not per-module audits. Overrides are compile-time
  contracts only and do not change runtime or linker availability.
  `terminal` is not claimed on Linux because no POSIX terminal backend is
  implemented; `lib/std/terminal.nrqba` is currently the only
  capability-gated stdlib module.
- **`platform` module and comptime:** `lib/std/platform.nrqba` wrappers are
  `comptime` functions and cannot be called from runtime code (`NRQ3015`);
  `has_capability("name")` is not wrapped (except `supports_terminal()`)
  because it requires a string literal. `path_separator()` and
  `line_ending()` are compile-time text helpers, not a runtime filesystem
  abstraction layer.
- **Builtin diagnostics:** `has_capability` requires a string literal
  (`NRQ3015` for non-literal, `NRQ3018` for wrong arity, `NRQ3047` for an
  unknown name). Inside `static_assert`, an unknown capability reports
  `NRQ3015` ("not a compile-time boolean") instead of `NRQ3047`. Zero-arg
  platform builtins reject arguments with `NRQ3018`.
- **CLI:** `nirqoba target` takes no source files; target/capability errors
  exit 2 with `NRQ5002`; `--target`/`--target-cpu`/`--target-features`
  require `--target-profile=explicit`, and `portable` rejects them.
- **Validation scope:** the `1.134-beta` validation is a targeted platform
  run (platform unit tests, CLI tests, WORA/target-profile fixtures and
  cross-target IR/object/check fixtures on Windows x64), not a full-suite
  rerun; see `docs/releases/VERSION_LOG_v2.md` for exact numbers. The pre-existing
  uncommitted GPU documentation changes in the workspace were left
  untouched.

## Fine-grained conditional compilation and portable module architecture (`1.138-beta`) status and limitations

**Status:** implemented and validated on Windows x64 only. Native Linux
validation for `1.138-beta` is deferred and its checklist lives in
`TODO_FOR_LINUX.md`; no Linux validation is claimed here. Historical native
Linux results for `1.1-stable` and the `1.134-beta` deferred section do not
validate this milestone. The work is language/compiler/platform only; the
separate `Nirqoba-Graphics` repository and GPU subsystem were not expanded,
duplicated or modified, and the pre-existing uncommitted GPU documentation
changes in the workspace were preserved.

Implemented scope (Windows x64 validated):

- Nested `@cfg`: conditional struct fields, class fields/methods, enum
  variants, interface methods and associated types, impl members, trait
  members and nested declarations where the grammar permits. Member
  annotations combine with visibility in any order; declaration order is
  preserved. Excluded members are parsed for syntax but omitted from the AST,
  layout, overload resolution, interface conformance, enum representation
  and code generation.
- New `@cfg` predicates: `vendor("...")`, `environment("...")`,
  `pointer_bits(32|64)` (integer literal), `host_abi("...")` and
  `config("...")`, composing with existing `os`, `arch`, `abi`, `endian`,
  `capability`, `host_os`, `host_arch`, `triple` and `all`/`any`/`not`.
- Configuration symbols: repeatable `--cfg-symbol=<name>` / `--cfg-symbol
  <name>` for `check`, `build`, `run` and `target`, validated with `NRQ5002`
  exit 2 on invalid/missing values; `nirqoba target` prints `cfg-symbols: ...`
  after `capabilities:` only when symbols are present. Symbols never change
  the target triple, OS, architecture, ABI or capability set.
- Excluded-member diagnostics: `NRQ2017` for uses of declarations/members
  excluded for the selected target, naming the qualified name (`Owner.member`),
  target triple and excluding predicate, deduped per declaration and line.
- Conflict diagnostics: `NRQ2018` when more than one arm with the same
  declaration/member name (or method signature key) is active after filtering,
  naming both predicates and the target triple. Mutually exclusive arms and
  distinct-shape generic overloads remain valid.
- Conditional layout/ABI: `@repr(C)` structs with conditional fields get
  target-specific size/alignment/padding/offsets from only the active fields;
  conditional enum variants get deterministic representation; layout/lowering
  uses the selected target's ABI, including cross targets.
- Portable module overlays: `lib/platform/<selector>/<module>.nrqba`
  discovered alongside project/search roots; selector components are matched
  case-insensitively and order-free against target OS/arch/ABI/environment;
  highest specificity wins, `common` is 0; equal top specificity across
  distinct files is `NRQ2019`; overlay candidates with no applicable file is
  `NRQ2020`; overlay cycles use ordinary cycle diagnostics; only the winning
  file is opened and existing unqualified imports/visibility are preserved.
- Stdlib: `lib/std/platform.nrqba` adds `current_abi()`, `current_vendor()`,
  `current_environment()` and `current_endian()` wrappers.
- Examples: `examples/portable/` is one source tree demonstrating all eight
  required scenarios (conditional fields, conditional interface/impl,
  conditional imports, Windows isolation, capability selection, ABI layout,
  cross-target checking and conflict/missing implementation diagnostics),
  with `examples/portable/README.md` and runnable diagnostic sources.
- Tests: extended `tests/unit/cfg_test.cpp`, new
  `tests/unit/cfg_semantics_test.cpp`, extended `tests/unit/cli_test.cpp`, and
  new positive/negative integration fixtures listed in
  `docs/releases/VERSION_LOG_v2.md`.

Missing capabilities and limitations:

- **No statement-level or expression-level `@cfg` and no `cfg_attr`:** the
  language has no conditional statements, expressions, expressions inside
  `static_assert`, or conditional annotations on individual attributes or
  types. Function bodies must parse and type-check as ordinary code once the
  enclosing function is active. A condition based on a compile-time constant
  can still fold through ordinary boolean lowering.
- **No `@cfg` on imports inside functions / nested modules:** imports remain
  top-level and must precede declarations (`NRQ2001`); conditional imports are
  top-level only.
- **Grammar limits on nested constructs:** structs declare fields only (no
  methods), and struct bodies cannot declare nested types. Conditional
  methods/associated declarations apply to classes, interfaces, impls and
  traits; conditional nested types apply at module scope and as interface
  associated types. Do not force `@cfg` onto unsupported constructs.
- **`@repr(C)` is top-level-only:** it can combine with `@cfg` on the
  declaration but cannot be applied conditionally to individual fields or
  members; field-level `@repr` is not a feature.
- **Excluded branches are still parsed:** syntax errors in an inactive arm
  are reported, and unsupported/invalid predicates in an inactive member are
  still diagnosed. Runtime platform queries do not replace `@cfg` for
  OS-only declarations because both arms must type-check.
- **Configuration symbols are presence-only and CLI-only:** `config("...")`
  tests membership in the invocation's symbol set; there are no typed/string
  configuration values, no `cfg_attr`, no project manifest configuration, no
  environment-variable configuration source and no build-script generation.
  Invalid names are `NRQ2015` in source and `NRQ5002` on the CLI; an unknown
  valid name is simply false.
- **Overlay selector limits:** directory selectors match OS, architecture,
  ABI and environment components only; vendor and pointer width require
  in-source `@cfg`. Selector matching folds property casing but overlay
  lookup is not a cross-module interface signature check — a winning overlay
  is type-checked normally through its import, so contract mismatches surface
  as ordinary type/member errors in consumers rather than an overlay-specific
  diagnostic.
- **Overlay precedence:** named project-module mappings take precedence over
  `lib/platform` overlays; overlay lookup preempts ordinary referencing-dir and
  search-path lookup for that module name. Only files under applicable
  selectors are opened; non-matching target files are not syntax-checked.
- **No user-defined capabilities:** the 14-name catalog remains compiler-fixed;
  capability defaults are OS presets and overrides are compile-time contracts
  only (they do not add/remove linker symbols or probe runtime hardware).
- **Targets and cross-linking:** Windows x64 is the only validated executable
  target. Linux x64 cross-target resolution, checking, IR and object emission
  are validated from Windows x64 only; native Linux validation is deferred.
  Cross-target executable linking (`NRQ5015`) and execution remain unsupported
  because the runtime archive is host-built and no cross-linker/sysroot exists.
  macOS, FreeBSD, 32-bit and non-x64 targets remain unsupported release targets.
- **Linux gaps:** no native Linux build/test run for `1.138-beta`; no validated
  POSIX terminal backend (`terminal` remains absent from Linux defaults and
  `lib/std/terminal.nrqba` stays empty there); no Linux-specific overlay or
  ABI validation beyond Windows-hosted cross checks.
- **Graphics boundary:** no graphics-library implementation was added or
  duplicated; `Nirqoba-Graphics` remains a separate repository.
- **Validation scope:** targeted unit and integration suites for `1.138-beta`
  on Windows x64 plus cross-target checks recorded in
  `docs/releases/VERSION_LOG_v2.md`; not a full-suite rerun. Any native Linux run must
  use the checklist and future VM commands in `TODO_FOR_LINUX.md`.
## Legacy `1.1-stable` terminal layer gaps

The full `1.1-stable` exploratory NirqoTUI audit is superseded by the
`1.143-beta` foundations section below. Fixed or now-covered gaps removed from
this file: output ordering between CRT helpers and direct writes (H1),
sub-millisecond sleep/deadline support via `monotonic_ns`/`sleep_us`/deadline
helpers (H3), Unicode width and grapheme support via the `unicode` module (H5),
raw-mode partial rollback and idempotent `Drop` restore (C4, partially), and
validated `ReadConsoleInputW`/`WriteConsoleW`/`WaitForSingleObject` FFI probes.

Still open in the legacy `lib/std/terminal.nrqba`: lossy `ReadConsoleInputA`
input with broken surrogate handling (C1), resize events discarded and
key-up/repeat mishandling with no blocking wait or timeout (C2/C3), legacy
`Terminal` never setting output code page CP65001 (C5), truecolor-only SGR with
no downgrade or capability detection (H2), Windows-only terminal backend (H4),
no mouse/focus/bracketed-paste/escape parsing (M1), and source/path-only
package distribution (M2). Remaining framework-side responsibilities are
recorded under `1.143-beta` below.


---

## `1.143-beta` status, guarantees, missing capabilities and deferred work

**Milestone:** Terminal, Unicode & System Programming Foundations.
**Validated target:** Windows x64 only. Linux validation remains deferred in
`TODO_FOR_LINUX.md`; no POSIX terminal backend was added and Linux terminal
capability remains unavailable by default.

### Implemented foundations

- **Unicode 15.1.0:** `lib/std/unicode.nrqba`, `runtime/src/unicode.cpp`,
  generated `runtime/src/unicode_tables.inc`; strict UTF-8/UTF-16,
  surrogate pairs, UAX #29 extended grapheme clusters (GB3–GB13 incl. GB9c),
  display width, safe slicing. Official `GraphemeBreakTest-15.1.0.txt` (1187
  test lines) passes in `UnicodeTest`.
- **Windows FFI/ABI:** validated real calls to `ReadConsoleInputW`,
  `WriteConsoleInputW`, `WriteConsoleW`, `GetConsoleScreenBufferInfo`,
  `WaitForSingleObject`, `SetConsoleCtrlHandler`,
  `GenerateConsoleCtrlEvent`, `CreateEventW`, `CloseHandle`,
  `GetProcessHandleCount` and `GetLastError` through compiled Windows x64
  probes (`examples/nirqotui/05`, `06`, `07`, `09`, `10`, plus
  `ffi_win32_error_propagation`).
- **Timing:** `time.monotonic_ns`, high-resolution `sleep_us`,
  overflow-saturating deadline helpers, `remaining_*`/`elapsed_*`,
  `sleep_until`, and timeout-aware `wait_handle_ms/us/until` backed by Win32
  waitable timers and `WaitForSingleObject`.
- **Terminal/I/O:** legacy `lib/std/terminal.nrqba` helper output now uses
  `io.write_stdout` (CRT ordering defect fixed); raw-mode partial rollback and
  idempotent `Drop` restore; `flush()` is a documented no-op.
- **Cleanup:** existing deterministic `Drop`/`defer`/ownership semantics
  audited and validated with native-handle leak checks; no competing memory
  model added.
- **Examples:** ten minimal probes in `examples/nirqotui/` with matching
  integration fixtures and guidance in `docs/runtime/nirqotui-integration.md`.
  NirqoTUI framework/rendering/event-loop/POSIX backend was not implemented;
  no Nirqoba-Graphics functionality was duplicated.

### Missing Nirqoba capabilities identified and recorded

1. **C `union` type declarations** — required to model Win32 structures such
   as `INPUT_RECORD` (all arms: key/window/mouse/focus/menu) and other C
   headers without manual offset mirroring. Current workaround: `@repr(C)`
   layout-compatible struct for the KEY_EVENT arm only; documented in
   `docs/runtime/ffi-abi.md`. A real language union is future work.
2. **C bitfields** — no bitfield declaration syntax; FFI code uses explicit
   integer fields and masks.
3. **Pointer-to-integer / integer-to-pointer casts** — handles remain opaque
   `ptr void`/`ptr byte` handles and the timing wait API accepts `ptr void`.
   APIs that require integer handle values would need an explicit native
   helper or future cast support.
4. **Mutable module-level state / callback context** — C callbacks are
   capture-free function pointers; there is no mutable module-level global
   for callback state. The stateless `SetConsoleCtrlHandler` callback works;
   stateful session handlers must use OS-provided context slots or future
   language/runtime support. Recorded in `docs/runtime/ffi-abi.md` and
   `docs/runtime/cleanup.md`.
5. **POSIX terminal backend and POSIX handle waiting** — intentionally
   deferred to `TODO_FOR_LINUX.md`; Linux terminal capability stays off by
   default and handle-wait Linux stubs return failure.
6. **Unicode scope limits** — no normalization, case folding, bidi, line/word
   segmentation, locale tailoring, or per-terminal ambiguous-width/font
   configuration; Unicode tables are fixed at 15.1.0 and require regeneration
   for newer releases.

### Remaining framework responsibilities (NirqoTUI, not core Nirqoba)

- Terminal backend(s), including the future POSIX `termios`/`ioctl` backend.
- Input record filtering/queueing (key-up/repeat expansion, resize, mouse,
  focus, bracketed paste, escape-sequence parser), UTF-16 surrogate queue
  handling and key mapping.
- Style model, SGR serialization, color-depth fallback, alternate screen,
  cursor visibility/title, synchronized output and single-frame batching.
- Frame pacing/optional spin compensation/cancellation policy and complete
  session guard (cursor, SGR, alternate screen, code page, control handler).
- Legacy `std/terminal.poll_key` remains `ReadConsoleInputA`/single-`char` for
  backward compatibility and is not a Unicode input path; legacy `Terminal`
  does not set output code page CP65001. NirqoTUI should use `ReadConsoleInputW`
  and `WriteConsoleW`/its own session handling; see
  `docs/runtime/terminal-contracts.md`.

### Validation and deferred record

- Windows x64 targeted validation recorded in `docs/releases/VERSION_LOG_v2.md`
  (`UnicodeTest 4/4`, `TimeWallClockTest 4/4`, `IoTest 7/7`, focused
  terminal/time/IO/FFI/platform fixtures, cleanup memory-model fixtures, and
  all ten probes).
- Linux: every required POSIX terminal, timing, Unicode, ABI/FFI, cleanup and
  signal item is listed in the dedicated `1.143-beta` section of
  `TODO_FOR_LINUX.md`; no Linux validation is claimed here.

---

## `1.147-beta` status, missing capabilities and deferred work

**Milestone:** Event-Driven Programming & Callback Safety.
**Validated target:** Windows x64 only. Linux native validation is deferred in
the `1.147-beta` section of `TODO_FOR_LINUX.md`; no Linux event/timer/callback
validation is claimed. This milestone improves the language/runtime/stdlib
themselves; it adds no TUI framework, application event loop, renderer, second
scheduler or competing concurrency/ownership model, and does not duplicate
Nirqoba-Graphics.

### Implemented

- **Callback contexts and lifetime control:** capture-free native callbacks for
  runtime registrations now accept an explicit opaque `ptr void` context.
  `future.then_ctx`/`future.then_owned` and
  `cancel.on_cancel_ctx`/`cancel.on_cancel_owned` provide borrowed and
  ownership-transferring registrations; owned contexts carry a capture-free
  `release(context)` callback that runs exactly once. `future.clear_then` and
  `cancel.clear_on_cancel` remove pending registrations (returning `true`/
  `false`), wait for callbacks already running on other threads and return
  `false` from inside their own callback without deadlocking. Replaced owned
  contexts are released before replacement installation and runtime state is
  re-checked after release for reentrancy.
- **Events (`event.*`):** portable builtin API for manual-reset and auto-reset
  event handles, `set`/`reset`, tri-state `is_set`, timed and
  monotonic-deadline waits, wait-any (zero-based index; max 64 events) and
  wait-all, cancellation-aware forms (wait-any max 63), borrowed
  `native_handle`, `destroy` and `live_count`. Windows backend uses Win32
  kernel events and `WaitForMultipleObjects`; cancellation has priority and
  does not consume an auto-reset notification. Linux is an explicit
  unsupported stub (`UNSUPPORTED`).
- **Cooperative cancellation:** cancellation tokens expose an internal native
  manual-reset wait signal (leased for cancellation-aware event waits) and
  remain distinct from success/failure in wait results (`event` `-2`, timer
  `2`). Cancellation-aware timer waits poll in slices of at most 10 ms.
- **Monotonic timers (`timer.*`):** lazily started single portable C++20
  service thread with one-shot, repeating and absolute-deadline timers,
  `create`/`create_at`/`arm`/`cancel`/`is_active`/`deadline`/waits/destroy/
  `live_count`, drift-aware repeating deadlines, missed-period coalescing to
  one pending notification, overflow-safe saturation and cancellation-aware
  waits. OS wakeups are at-least notifications.
- **Shutdown and cleanup:** runtime shutdown retires timer waiters, then event
  waiters (signaling events with waiters until all drain so wait-all cannot
  deadlock), then cancellation tokens, futures, mutexes, scheduler, threads,
  GC finalizers and file/mapping resources. Destroying an event/timer with a
  blocked/active waiter is fatal. Timer service thread is joined at shutdown
  and by a process-exit guard.
- **Compiler exposure and shadowing:** builtin `event.*`/`timer.*` checking,
  callback-context typing and runtime attributes; local variables named
  `event`/`timer` keep method-call precedence (legacy `event.signal()`/
  `timer.tick_seconds()` continue to work).
- **Examples, tests and docs:** nine independently runnable Nirqoba-only
  examples under `examples/events_callbacks/`, positive/negative/shadow/
  regression/stress fixtures, unit suites `EventTest`/`TimerTest` plus
  extended `CancelTest`/`FutureTest`, and new/updated docs
  (`docs/runtime/event-driven.md`, closure, FFI/ABI, concurrency, timing, cleanup,
  platform, portable programming, NirqoTUI guidance).

### Missing capabilities and open limits identified

1. **POSIX event backend and Linux native validation:** `event_linux.cpp` is
   an explicit unsupported stub, the Linux cancellation wait signal is absent,
   and timers are portable source but not natively validated for this
   milestone. Required work and VM commands are recorded in
   `TODO_FOR_LINUX.md`.
2. **General FFI callback context/mutable module state:** explicit contexts
   are implemented only for runtime-owned `future.*`/`cancel.*` registrations.
   Arbitrary raw Win32/FFI callbacks (for example `SetConsoleCtrlHandler`) still
   have no general context mechanism; OS-provided context slots remain the
   pattern. Capture-free native callbacks and no mutable module-level callback
   globals remain language limits (see `docs/runtime/ffi-abi.md`).
3. **Event wait-all cancellation:** `event.wait_all` has no cancellation-token
   parameter. Code needing cancellation must use a cancel-aware wait-any set or
   bounded wait-all slices and re-check the token. Wait arrays are capped at 64
   events (63 for cancel-aware wait-any) and must remain valid for the call.
4. **Blocking OS-thread waits, not async task suspension:** event and timer
   waits block the calling thread. They cooperate with cancellation tokens via
   `*_cancel` forms, but are not coroutine/await suspension points and are not
   tied to `task.cancel` automatically. Task cancellation remains the
   structured-coroutine mechanism; do not destroy a handle while another
   thread is blocked in a wait.
5. **Timer precision/cancellation granularity:** no exact interval or
   real-time guarantee; scheduler/OS wakeup can be late. Repeating timers are
   drift-aware and coalesce missed periods into one pending notification. Timer
   cancellation-aware waits poll at up to 10 ms slices (latency bounded by
   slice plus scheduling delay), unlike the native signal used by event waits.
6. **Typed callback context and lifetime checking:** contexts are untyped
   `ptr void`; the runtime does not trace or validate a borrowed context's
   lifetime. Callers must keep borrowed contexts alive until completion/clear
   (clear waits for already-running callbacks on other threads). Callback and
   release failures have no error channel (`void` callbacks).
7. **No framework/application event loop:** `event.*`/`timer.*` are runtime
   primitives only. Application dispatch loops, terminal/input queues, frame
   pacing policies and session guards remain NirqoTUI/framework or user
   responsibilities.
8. **Earlier recorded gaps still open:** C `union` declarations, C bitfields,
   pointer-to-integer casts, Unicode normalization/case folding/bidi/locale
   tailoring, legacy `std/terminal` limits and the missing POSIX terminal
   backend remain as recorded under `1.143-beta` above; none were changed by
   this milestone.

### Validation and deferred record

- Windows x64 results are recorded in `docs/releases/VERSION_LOG_v2.md` under
  `Version 1.147-beta` (unit suites `EventTest` 14/14, `TimerTest` 11/11,
  `CancelTest` 23/23, `FutureTest` 24/24; targeted integration including the
  five negative compile diagnostics, shadowing regression, 100-round stress
  fixture and existing cancellation/future/task fixtures).
- Linux: all event/cancellation-signal/timer validation items and the required
  POSIX backend work are listed in the dedicated `1.147-beta` section of
  `TODO_FOR_LINUX.md`; no Linux validation is claimed here.

---

## `1.151-beta` runtime hardening and HMMM/CDMM audit

**Milestone:** Runtime Hardening & Peak Performance Model.
**Validated target:** Windows x64 only. Native Linux validation for this
milestone is deferred in the `1.151-beta` section of `TODO_FOR_LINUX.md`; macOS
remains unsupported and unvalidated. The classification below is the current
status of every TODO entry relevant to this milestone. Earlier sections remain
as historical records and are not deleted.

### Classification summary

| Entry / area | Classification | Evidence or remaining action |
|---|---|---|
| GZIP same-path identity-check/open TOCTOU (existing destination) | **Fixed** | `gzip_compress_file_with_buffer` opens destination without `open_truncate`, compares the opened handles with `File.same_file` (`nrq_fs_file_same`), and only then calls `File.truncate(0)` (`nrq_fs_file_truncate`). Unit tests `HandleIdentityDetectsHardLinksAndDistinctFiles` / `HandleTruncateResizesAndPreservesOffset`, plus `std_fs_handle_identity_truncate` and `std_compression_gzip_truncate_existing`; see `docs/stdlib/compression.md`. |
| GZIP residual alias/missing-path behavior | **Accepted** | The lexical precheck still conservatively rejects ASCII case variants on case-sensitive filesystems; missing files still produce the normal open error; only Windows handle identity/truncation was run natively. No atomic compare-and-open primitive is claimed. |
| JSON object index capacity after removals | **Fixed (large tables), Accepted (small-table floor)** | `index_rehash` moves only occupied slots and `index_shrink` rehashes tables above 1024 slots down to the larger of 1024 and the half-load power of two when live entries are at most `capacity / 64`. Tables at or below 1024 slots are deliberately retained. `std_json_index_invariants` removes 2490 of 2500 keys and checks order/lookups/serialization; see `docs/stdlib/serialization.md`. |
| JSON `alloc_node` parallel-list append overhead | **Accepted** | No data-layout change was made; the node pool remains flat parallel lists. Paired `json_wide_parse_us` and small-parse medians were flat/slightly slower on this host, so no speedup or regression-independent win is claimed. |
| JSON checked-serialization full validation pass | **Improved (clean parsed documents), Accepted (flagged documents)** | Parsed documents leave `may_be_unserializable` clear and `try_stringify` uses one strict encode/validate traversal (`write_node_strict`). Public builders/mutators set the conservative hint without scanning text; a flagged document validates first so a late invalid value fails before formatting the prefix. `std_json_serialization_checked` has `expect.json` and passes; the paired checked-serialization timings were flat/noisy, so no speedup claim is made. |
| JSON escaped-string per-segment slice allocation | **Fixed** | New `string_builder.append_range` runtime builtin copies `(text, start, length)` directly into the builder; `append_escaped_valid` and parser plain segments use it. Fixture `string_builder_append_range`; paired `json_escaped_stringify_us` improved `10.8%` with `5/6` session wins. |
| JSON positional-access regression (`json_at_us`) | **Unresolved (observed regression, follow-up)** | Paired median worsened `13.6%` with `0/6` wins; timed `at`/`as_int` methods were unchanged, pointing at module code-layout/inlining changes from the added JSON paths. No correctness issue; recorded as a follow-up optimization limit rather than hidden or claimed as noise. |
| JSON mutation regression (`json_mutation_us`) | **Unresolved (observed tradeoff, follow-up)** | Paired median worsened `5.8%` with `1/6` wins. The 512-entry benchmark object stays at the 1024-slot floor (no shrink/regrow); added hint updates and the shrink check are not free. Revisit together with module-size/inlining tuning rather than adding per-element runtime guards. |
| SHA partial-block and per-byte incremental copies | **Accepted** | No SHA implementation change in this milestone. Paired SHA-256/SHA-512 block and incremental timings were mixed/flat; no incremental or one-shot speedup is claimed. |
| SHA-NI/hardware-accelerated hashing | **Deferred** | Existing runtime exposes no SHA-NI detection or crypto dispatch dependency; no hardware path was implemented or verified, so none is claimed. |
| TIR cleanup limits (generic owning-element `owned_array` teardown; foreign-returned nested aggregates; borrowed/deferred temporary pointee lifetime) | **Accepted** | Re-audited in `docs/runtime/cleanup.md` §5a; no TIR cleanup change was made. Compiler-proven cleanup remains the rule; no expensive per-element runtime guard was added. Existing early-return, propagated-error, partial-init, reassignment, aliasing, ADT/attempt and owned-array overwrite fixtures are rerun as regression evidence. |
| QA2-03 dynamic-index fixed-array element moves | **Unresolved** | Remains rejected rather than tracked; no compiler change or new closure is claimed. |
| QA2-03 dynamic/owned array element teardown loops and ADT nested-drop guards | **Accepted** | Automatic teardown stays with container `Drop`/`OwnedSlab<T>` and proven ownership; no per-element runtime guard was added. |
| QA2-03 `owned_array` element overwrite auto-destruction | **Accepted** | Existing explicit/`Drop` behavior retained; overwrite auto-destroy is not newly implemented or claimed closed. |
| QA2-03 closure environment nested moves | **Unresolved** | Still only partly supported; no closure/TIR code changed in this milestone. |
| SC-02 / SC-03 borrow-flow candidates | **Unresolved** | Still source-only candidates without a concrete failing regression fixture; no speculative compiler change was made. |
| Archive rollback/restore, backup cleanup, duplicate detection, hard-link targets, concurrent modification | **Unresolved** | Audited against `docs/stdlib/archive.md` and existing tests only; no archive runtime change or new deterministic failure-injection test was added in this milestone. Existing limits (rollback reports only `ERR_IO`, leftover `backup_<n>.tmp` possible, restore/backup races with destination writers, hard-link targets overwritten through the link, no process-kill/power-loss recovery, non-ASCII duplicates caught at exclusive-create recheck) remain documented above. Extract untrusted archives into a fresh destination with `overwrite=false`. |
| Archive secure-open extraction cost | **Accepted** | Measured ~1.57x slower for ZIP/TAR and ~2.81x for directory ZIP as the retained security cost of pinned-handle validation; no optimization was attempted. |
| Archive untrusted extraction security | **Accepted** | Secure-open path validation and destination-local rollback backups are unchanged; no regression was claimed. Deterministic failure-injection coverage remains part of the unresolved archive item above. |
| F-09 DNS worker exhaustion by permanently stuck lookups | **Accepted** | Resolver cannot be cancelled; a stuck lookup can occupy one bounded worker after caller timeout. Windows worker-pool mirror remains unvalidated in this milestone; no DNS code was changed. |
| Async-sync cancellation rollback for indirect resource acquisition | **Accepted** | Rollback covers only direct awaited `mutex.lock`/`semaphore.acquire`; aliases/call results are captured once, but indirect wrappers or arbitrary user code acquiring resources internally are not rolled back. No async/runtime change was made. |
| Process cancellation integration, blocking stdin writes, child termination/reaping/shutdown, captured-pipe inheritance and reader-thread lifetime, timeout/cancellation races/leaks/deadlocks | **Accepted / Unresolved** | Audited from `docs/stdlib/io.md`, `docs/TODO.md` and runtime source. No process code was changed and no new failure-injection or race test was added. Process operations remain synchronous with no process-level cancel token; `write_stdin` can block until close/terminate/reap; inherited capture-pipe handles keep reader threads alive after direct child exit; mode-1 capture remains capped at 16 MiB per stream; no child-process-tree timeout/kill guarantee is claimed (Altair item 7 remains blocked). |
| Process output text embedded NUL truncation | **Accepted** | Existing documented limit; exact binary capture uses `stdout_bytes`/`stderr_bytes` or mode-3 stream reads; no API change was made. |
| Multi-thread allocator / fragmentation / peak-memory benchmark dimensions for HMMM/CDMM | **Deferred** | No new synthetic harness or allocator algorithm was added. HMMM/CDMM documentation uses the existing `benchmarks/phase5_arena/`, `benchmarks/aor/phase7/` and new paired stdlib results; no unsupported multithread-allocator claim is made. |
| Windows installer executable rebuild | **Unresolved** | Packaging payload remains stale relative to source as recorded earlier; installer was not rebuilt in this milestone. |
| Native Linux validation for `1.151-beta` | **Deferred** | Details and commands are appended to `TODO_FOR_LINUX.md`; no Linux compilation, unit, integration, stress or benchmark result is claimed for this milestone. |
| macOS backend and validation | **Deferred / unsupported** | No Darwin backend exists; macOS remains unsupported and unvalidated. |

### Implemented and verified in `1.151-beta`

- **Opened-handle filesystem identity and truncation:** runtime APIs
  `nrq_fs_file_same` and `nrq_fs_file_truncate` plus std `File.same_file` and
  `File.truncate`; Windows uses `GetFileInformationByHandle` and
  `SetEndOfFile` while preserving the current offset, POSIX has `fstat`/
  `ftruncate` source (not natively validated in this milestone). GZIP file
  compression uses the handle flow described above.
- **Direct builder range copy:** compiler/Sema/lowering builtin
  `string_builder.append_range(builder, text, start, length)` and runtime
  `nrq_string_builder_append_range` on Windows and Linux source; caller
  guarantees the range is within the source bytes. Used by JSON escaped/plain
  segment output.
- **JSON hot paths and checked serialization:** slot-table `index_rehash` and
  large-index shrink-to-floor, conservative `may_be_unserializable` hint,
  fused strict serializer for clean documents, validate-first fallback for
  flagged documents, and parser-internal helpers that bypass redundant hint
  updates after full-input validation.
- **HMMM + CDMM architecture record:** new
  `docs/memory-model/hmmm-performance.md` defines HMMM as the system lifetime
  policy implemented by CDMM, records allocation/lifetime policies,
  strategy-selection rules, compiler/runtime responsibilities, ownership/
  cleanup/GC interaction, existing benchmark evidence and acceptance
  thresholds. HMMM is not a second memory model, allocator or collector; no
  per-element runtime guards, hidden copies, headers or refcounts were added
  where static ownership suffices.
- **Configuration is not CLI-only:** version/release metadata, docs, fixtures
  and the paired benchmark record are updated in the same milestone.

### Validation and deferred record

- Windows x64 validation counts are recorded in `docs/releases/VERSION_LOG_v2.md` under
  `Version 1.151-beta` and in `benchmarks/stdlib_perf/README.md`.
- Linux: the `1.151-beta` deferred checklist in `TODO_FOR_LINUX.md` lists the
  handle identity/truncate, `append_range`, JSON/compression and paired
  benchmark validation required on a native Linux host. Do not reuse the
  historical `1.1-stable` Linux run as validation for these changes.
- The HMMM/CDMM regression thresholds and all observed benchmark deltas
  (including the `json_at_us` and `json_mutation_us` regressions above) are
  recorded in `docs/memory-model/hmmm-performance.md` and
  `benchmarks/stdlib_perf/README.md`; no unsupported performance claim is made.

---

## `1.155-beta` reliability, memory safety and limitation mitigation

**Milestone:** Reliability, Memory Safety & Limitation Mitigation.
**Validated target:** Windows x64 only. Native Linux validation for this
milestone is deferred in the `1.155-beta` section of `TODO_FOR_LINUX.md`; macOS
remains unsupported and unvalidated. The classification below is the current
status of every TODO entry relevant to this milestone. Earlier sections remain
as historical records and are not deleted.

### Classification summary

| Entry / area | Disposition in `1.155-beta` | Evidence or remaining action |
|---|---|---|
| JSON positional-access regression (`json_at_us`) | **Closed as a confirmed regression (no speedup claimed)** | Paired 6-session run against `fae67d81` (`1.151-beta`): median `0.0%` (`2/6` wins), previously `-13.6%` (`0/6`). `at`/`as_int` retain their original bodies; an exploratory inline-accessor variant was rejected after it worsened `json_array_at_us` to `-15.4%` (`0/6`). Raw result: `benchmarks/stdlib_perf/results-1.155-beta-windows-x64.json`. |
| JSON mutation regression (`json_mutation_us`) | **Closed as a confirmed regression (no speedup claimed)** | Paired median `-3.2%` (`3/6` wins), previously `-5.8%` (`1/6`); below the 5%/3-of-6 regression threshold. Only the inline shrink precondition in `index_remove` remained after isolation; `json_mutation_us` itself is within noise, so this is maintenance rather than a claimed win. `INDEX_SHRINK_MIN_CAPACITY = 1024` floor retained. |
| JSON array access (`json_array_at_us`) | **Kept flat; exploratory regression caught** | Final paired median `0.0%` (`2/6`); the rejected inline-accessor variant had regressed it `-15.4%` (`0/6`), so `at`/`as_int` were reverted. |
| Archive extraction rollback failure injection, recovery and cleanup ordering | **Mitigated (cooperative journal + explicit recovery); residual limits accepted** | `lib/std/archive.nrqba` writes and flushes the complete plan to `<destination>/nrqba_archive_backup/journal.txt` before changing targets (`R`/`D`/`F` records, `K` size/CRC backup confirmation before truncating a target). A pending journal blocks new extraction with `ERR_RECOVERY_REQUIRED = 12`. `archive.recover_extraction(destination)` returns `RecoveryReport` and strictly validates canonical/duplicate/tab-shape records without touching targets on malformed input. Success removes the journal first (commit point); recovery deletes backups before the journal commit and tolerates a missing confirmed backup only when the target already matches the recorded size/CRC, making cleanup retry-safe. Fixtures: `std_archive_recovery` (72 checks + `archive_recovery_ok`), malformed/tampered journal cases, retry after backup removal, and all archive fixtures pass. Residual: cooperative recovery only (callers must quiesce concurrent writers; no process-kill/power-loss guarantee), journal is flushed but not atomically renamed and directory fsync is not used, a writer that tampers with journal and backups consistently can pass the CRC check, leftover reserved-directory files can prevent removal, cleanup failure after the journal commit reports `complete=false` with no retry journal, and success-cleanup backup failure may leave orphan backups without a journal. See `docs/stdlib/archive.md`. |
| Archive hard-link overwrite targets | **Fixed at preflight; post-preflight race accepted** | New runtime `nrq_fs_link_count` + std `fs.link_count`; archive refuses overwriting an existing target whose link count is greater than one with `ERR_UNSAFE_PATH` before output changes. Fixtures `std_archive_hardlink_overwrite` and `FsStreamRuntimeTest.HandleIdentityDetectsHardLinksAndDistinctFiles` pass. Residual: a hard link created after preflight by another actor is still a documented race. |
| Archive duplicates, concurrent destination modification and secure-open cost | **Accepted** | Non-ASCII duplicate detection stays at the exclusive-create recheck; concurrent destination writers are outside the rollback guarantee; secure-open validation cost is retained unchanged. No new claims. |
| Process cancellation-independent operations and `write_stdin` blocking | **Fixed / mitigated with explicit APIs** | Windows stdin is overlapped with stop/io events, so `write_stdin` can be interrupted by `close_stdin` or process teardown; new `write_stdin_timeout`/`write_stdin_text_timeout` return `StdinWrite {written, timed_out}` where `written` is a lower bound on timeout. Wait/reap/shutdown no longer hold the state lock; process handle stays open until free. Process-level cancellation tokens are still not integrated: callers use `wait_timeout` (`Ok(true)` exited/reaped, `Ok(false)` timeout) plus `terminate_tree`/`terminate`. Fixtures `std_process_reliability` and `ProcessRuntimeTest` (`17/17`) pass; see `docs/stdlib/io.md`. |
| Process kill/wait/reap/shutdown races and child-tree containment | **Fixed on Windows; POSIX mirror unvalidated** | Each Windows child gets a Job Object with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`; children are created suspended, assigned to the job, then resumed. Reap/close terminates descendants before joining reader threads; reader joins are bounded and use `CancelSynchronousIo`; pipe-close is normalized to `ERROR_BROKEN_PIPE`. `terminate_tree` kills the tree on Windows; the POSIX source mirror delegates to direct-child termination only and was not compiled or tested on Linux. |
| Captured-pipe inheritance, reader lifetime and mode-1 truncation | **Mitigated with explicit truncation reporting** | Mode-1 capture and mode-3 unread spool are capped at 16 MiB per stream. Mode-1 drains/discards beyond the cap and exposes `stream_truncated`/`stdout_truncated`/`stderr_truncated`; `run()` has no truncation flag yet. Captured handles are no longer inherited into unrelated children (per-child job + handle setup in the runtime); reader threads are bounded as above. See `docs/stdlib/io.md`. |
| Mode-3 unread spool failures | **Mitigated (explicit read error + debug fault hook)** | A spool write failure is surfaced as an error from `read_stream_bytes` rather than silent truncation. Debug-only `nrq_debug_process_set_fail_spool(mode)` supports failure-injection tests registered in `ProcessRuntimeTest`; the hook is test-only and not a production API. |
| Process output embedded NUL truncation | **Accepted** | Existing documented limit retained; exact binary capture uses `stdout_bytes`/`stderr_bytes` or mode-3 stream reads. No API change. |
| DNS worker exhaustion and Windows pool mirror | **Mitigated (bounded queue + explicit `Busy`)** | Resolver admission is bounded: four workers with `kMaxQueuedWideDnsRequests = 32` / `kMaxQueuedDnsRequests = 32`; queue saturation immediately returns `NRQ_NET_ERR_BUSY = 14` with detail `0`, surfaced as `NetError.Busy`/`TlsError.Busy`/`HttpError.Busy` (`error_name` `busy`). Debug `nrq_debug_dns_queue_capacity` and persistent debug hook support tests. `DeadlineLookupsCoverBlockedDnsResolution` and `DnsPoolBoundsQueueAndRecoversAfterSaturation` pass in `NetTest` (`12/12`); networking/TLS/HTTP fixtures pass. Residual: a permanently stuck in-flight lookup still occupies one of four workers (resolver is not cancellable); Linux resolver-pool source mirrors were not natively validated. See `docs/stdlib/networking.md`. |
| Async-sync cancellation rollback for indirect resource acquisition | **Accepted architectural limit (re-audited)** | Rollback covers only direct awaited `mutex.lock`/`semaphore.acquire`; one-argument resource expressions including aliases and call results are captured once before prepare. Arbitrary indirect wrappers/helper ownership cannot be inferred soundly, so no compiler/runtime change was made. Workaround documented in `docs/stdlib/concurrency.md`: await directly in the task that will release the resource and unlock on every normal and error path. `async_sync_cancel_*` fixtures `3/3` pass. |
| TIR cleanup limits (generic owning-element `owned_array` teardown; foreign-returned nested aggregates; borrowed/deferred temporary pointee lifetime) | **Accepted** | Re-audited in `docs/runtime/cleanup.md`; no TIR cleanup change. Generic owning-element teardown stays with container `Drop`/`OwnedSlab<T>` and compile-time ownership; no per-element runtime guards were added. Existing cleanup memory-model selection `28/28` passes as regression evidence only. |
| QA2-03 dynamic-index fixed-array element moves | **Unresolved** | Still rejected rather than tracked; no compiler change. |
| QA2-03 dynamic/owned array element teardown loops and ADT nested-drop guards | **Accepted** | Automatic teardown stays with container `Drop` and proven ownership; no per-element runtime guard. |
| QA2-03 `owned_array` element overwrite auto-destruction | **Accepted** | Existing explicit/`Drop` behavior retained. |
| QA2-03 closure environment nested moves | **Unresolved** | Still only partly supported; no closure/TIR code changed. |
| SC-02 / SC-03 borrow-flow candidates | **Unresolved (source-only candidates)** | Re-inspected `BorrowFlow::collect_aliases` and loop-span derivation; still no concrete failing repro. Loop spans remain conservative (a wider/unscoped answer only declines promotion and never accepts escaping storage as bounded). `BorrowFlowTest` `14/14` and `OwnershipTest` `46/46` pass. No speculative compiler change. |
| SHA partial-block/incremental and hardware-accelerated hashing | **Accepted / Deferred** | No SHA implementation change in this milestone; paired SHA timings are flat/noisy and no speedup is claimed. SHA-NI/hardware dispatch remains deferred; unsupported claims are not made. |
| Multi-thread allocator, fragmentation and peak-memory harness dimensions | **Deferred** | No new synthetic harness or allocator algorithm; HMMM/CDMM evidence uses existing `benchmarks/phase5_arena/`, `benchmarks/aor/phase7/` and paired stdlib results. No multithread-allocator claim. |
| Windows installer executable rebuild | **Unresolved** | Package payload remains stale relative to source; installer was not rebuilt in this milestone. |
| Native Linux validation for `1.155-beta` | **Deferred** | Details and commands are appended to `TODO_FOR_LINUX.md`; no Linux compilation, unit, integration, stress or benchmark result is claimed. macOS remains unsupported. |

### Implemented and verified in `1.155-beta`

- **JSON removal hot path:** `index_remove` checks the capacity floor and live
  count inline before calling `index_shrink(capacity)`; `at` and `as_int` keep
  their previous bodies after paired testing rejected inline accessor bodies.
  The `INDEX_SHRINK_MIN_CAPACITY = 1024` floor is unchanged. Paired six-session
  results are recorded in `benchmarks/stdlib_perf/README.md` and
  `results-1.155-beta-windows-x64.json`.
- **Process runtime hardening:** per-child Job Objects with
  `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`, `CREATE_SUSPENDED` create /
  `AssignProcessToJobObject` / `ResumeThread` ordering, descendants terminated
  before reader joins, bounded `join_reader_thread` with
  `CancelSynchronousIo`, process handle kept open until free, waits not holding
  the state lock, overlapped named-pipe stdin with stop/io events,
  `close_stdin` stop signal before taking the mutex, and pipe-close
  normalization to `ERROR_BROKEN_PIPE`. Mode-1 capture and mode-3 unread spool
  are capped at 16 MiB per stream, with explicit truncation flags and spool
  failure errors; debug-only `nrq_debug_process_set_fail_spool(mode)` injects
  spool faults in tests.
- **Process ABI and std APIs:** runtime `nrq_process_wait_timeout`,
  `nrq_process_terminate_tree`, `nrq_process_write_stdin_timeout` and
  `nrq_process_stream_truncated`; std `wait_timeout`, `terminate_tree`,
  `write_stdin_timeout`/`write_stdin_text_timeout` returning `StdinWrite`, and
  `stream_truncated`/`stdout_truncated`/`stderr_truncated`. Linux source
  mirrors were updated but not compiled or validated natively.
- **Filesystem hard-link count:** `nrq_fs_link_count` runtime entry with
  Windows and Linux source implementations, exposed as `fs.link_count`.
- **Archive safety and recovery:** archive preflight refuses overwriting an
  existing hard-linked target with `ERR_UNSAFE_PATH`; extraction journals the
  complete plan before output, confirms backups with size/CRC before
  truncating targets, blocks extraction while a journal is pending with
  `ERR_RECOVERY_REQUIRED`, exposes `archive.recover_extraction` and
  `RecoveryReport`, removes the success journal before backup cleanup, and
  makes recovery backup cleanup retry-safe as described in `docs/stdlib/archive.md`.
- **DNS admission control:** bounded waiting queue (32 wide/narrow requests)
  over four workers, immediate `NRQ_NET_ERR_BUSY = 14` detail `0` on
  saturation, `NetError.Busy`/`TlsError.Busy`/`HttpError.Busy` with
  `error_name` `busy`, debug queue-capacity query and persistent debug hook.
- **Documentation and deferred records:** `docs/stdlib/archive.md`, `docs/stdlib/io.md`,
  `docs/stdlib/networking.md`, `docs/stdlib/concurrency.md`, `docs/runtime/cleanup.md`,
  `TODO_FOR_LINUX.md`, `benchmarks/stdlib_perf/README.md`,
  `docs/releases/VERSION_LOG_v2.md`, `README.md` and this section.

### Validation and deferred record

- **Windows x64 build/version:** native MSVC/Ninja build of
  `nirqoba,nirqoba_unit_tests` succeeded; `nirqoba --version` prints
  `Nirqoba version 1.155-beta`, LLVM/MLIR `23.1.4`, variant target
  `x86_64-pc-windows-msvc`.
- **Windows x64 targeted unit filters:** `172/172` passed, `0` failed:
  `ProcessRuntimeTest` `17/17`, `FsStreamRuntimeTest` `8/8`, `BorrowFlowTest`
  `14/14`, `OwnershipTest` `46/46`, `NetTest` `12/12`, `SyncTest` `59/59` and
  `AsyncSyncTest` `16/16`.
- **Windows x64 targeted integration run:** filter
  `std_process_reliability|std_process_api|std_process_io|std_process_run|std_process_errors|std_archive_|std_url_api|std_net_api|std_tls_api|std_http_api|std_http_security|std_http_streaming|std_http_https|std_networking_cleanup|std_json_|async_sync_cancel_`
  selected **33**, passed **33**, failed **0**, skipped **0**, including
  `std_process_reliability`, `std_archive_recovery`,
  `std_archive_hardlink_overwrite`, `std_archive_negative`,
  `std_json_index_invariants`, `std_json_serialization_checked` and the three
  `async_sync_cancel_*` fixtures.
- **Windows x64 cleanup/archive/process/networking memory-model selection:**
  **28 selected, 28 passed, 0 failed, 0 skipped** (the fixture set described in
  `docs/releases/VERSION_LOG_v2.md` under `Version 1.155-beta`).
- **Paired stdlib benchmark:** baseline `fae67d81` (`1.151-beta`) vs this
  worktree, six timed sessions after one warmup, alternating order, same
  candidate compiler (`-O2`, `--warnings=none`) with differing module path;
  every checksum matched. All metric medians were between `-3.2%` and `+3.3%`
  with no confirmed win or confirmed regression under the recorded thresholds.
  `json_at_us` `0.0%` (`2/6`), `json_array_at_us` `0.0%` (`2/6`),
  `json_mutation_us` `-3.2%` (`3/6`); no speedup is claimed.
- **Not run / not claimed:** full Windows unit suite (1,118 registered),
  full integration/memory-model suite, repeated stress, PGO, examples,
  installer rebuild, new synthetic allocation/fragmentation/peak-memory or
  multithread-allocator harness, native Linux build/unit/integration/stress/
  benchmark, macOS/FreeBSD/32-bit/non-x64 validation. Historical Linux results
  from `1.1-stable` are not reused as validation for this milestone.
- **Blockers:** none newly confirmed as a critical correctness blocker in the
  audited scope; the accepted/deferred limits in the table above remain
  explicitly open rather than claimed fixed. Native Linux validation and the
  stale Windows installer remain the principal deferred work.

## Standalone Nirqoba Graphics (`lib/nirqoba_graphics`) requirements

- **Vulkan bindings: dynamic rendering — shared bindings addressed in
  `1.175-beta`.** The standalone graphics library's `0.3.0-beta` and
  `0.4.0-beta` milestones record a missing shared-binding capability:
  `lib/vulkan` does not expose `vkCmdBeginRendering`, `vkCmdEndRendering`,
  `VkRenderingInfo`, or `VkRenderingAttachmentInfo` (and no dynamic-rendering
  feature/core-version query). Render passes in that library therefore remain
  on `VkRenderPass`/`VkFramebuffer` objects; expose the dynamic-rendering
  commands and structures here so the pass implementation can move to them
  without a public API change.
  **Addressed:** `lib/vulkan/types.nrqba` declares the five core
  `VK_KHR_dynamic_rendering`/`Vulkan 1.3` structures, aliases, sTypes,
  rendering flags, resolve modes, layouts and constants;
  `lib/vulkan/loader.nrqba` loads `vkCmdBeginRendering`/
  `vkCmdEndRendering` with `KHR`-alias fallback and exposes
  `has_dynamic_rendering()`, null-safe `begin_rendering()`/`end_rendering()`
  wrappers and optional PFN fields excluded from `is_complete()`. Compile-time
  x64 ABI checks live in `vulkan_dynamic_rendering_bindings`; installed-driver
  dispatch probing lives in `vulkan_dynamic_rendering_runtime` (skipped when no
  ICD is present). **Remaining boundary:** `has_dynamic_rendering()` reports
  entry-point availability only; enabling `VkPhysicalDeviceDynamicRenderingFeatures`
  or the extension and querying API version/device feature support remain
  caller-owned, and no dedicated feature/core-version query helper was added.
  The swapchain wrapper and render-pass convenience API are unchanged; the
  standalone Graphics pass implementation can now migrate separately.
- **Vulkan bindings: swapchain wrapper.** `lib/vulkan/swapchain.nrqba` is
  FIFO-only, calls `vkDeviceWaitIdle` on recreation, and offers no
  present-mode, image-count, composite-alpha, usage, or `oldSwapchain`
  selection. The raw `VkSwapchainCreateInfoKHR`/`VkPresentInfoKHR` structs
  and swapchain PFNs are already exported, so the `0.4.0-beta` graphics
  library owns its swapchain implementation; extend or retire the wrapper
  so other consumers do not duplicate it.
- **Win32 bindings: window management.** `lib/win32` covers class
  registration, `CreateWindowExA`, `ShowWindow`, `DestroyWindow`, the
  message pump, mouse state, and `win32_vulkan` surface creation, but not
  DPI awareness/query (`SetProcessDpiAwarenessContext`, `GetDpiForWindow`,
  `GetDpiForSystem`), geometry/title/state calls (`SetWindowPos`,
  `GetWindowRect`, `SetWindowTextA`, `AdjustWindowRectEx`, `IsIconic`,
  `IsWindowVisible`), the message constants needed for resize, focus,
  visibility, DPI change, keyboard, right mouse, and mouse wheel events, or
  a per-window `WndProc` user-data registry for multi-window applications.
  The `0.4.0-beta` graphics library declares these imports inside its single
  platform boundary (`internal/platform.nrqba`) so its backend-independent
  `Window` API stays free of native types; expose them here so the boundary
  can shrink to wrappers.

## Nirqoba Verified Execution (`1.159-beta`) limitations and deferred work

`1.159-beta` implements strict static verification only: `verify { require ...;
assert ...; }`, four proof states, verification IR through TIR/MLIR/LLVM with
integrity checks, and compile-time failure for any obligation that is not
`Proven`. See `docs/nve/ARCHITECTURE.md`, `SEMANTICS.md`,
`IMPLEMENTATION_STATUS.md`, `VERIFICATION_MATRIX.md` and `THREAT_MODEL.md`.

Deferred capabilities and conservative limits (intentional, not silently
approximated):

- **Later-phase NVE features:** `verify runtime`, `verify hybrid`, contracts,
  `assume`, `ensure`, `invariant`, `reject`, runtime rejection, provenance/taint
  tracking, security policies and machine-checkable proof certificates are not
  implemented. They are rejected with `NRQ2022`/`NRQ3049` syntax/sema errors.
- **Static analysis precision:** parameters and globals without proven guards,
  dynamic-bound loops, loop invariants, loop-derived equalities, narrowing casts
  that may truncate, `@Nullable` refinement, fixed-array `.length` (also a type
  error `NRQ3015`), `length(arr)` builtin calls, and variable string/owned-array
  `.length` are unproven or unsupported. These fail compilation with `NRQ3050`/
  `NRQ3052`; they are not weakened.
- **Unsupported in obligations:** pointer/index/memory/aggregate expressions,
  external/FFI or body-less calls, impure function summaries and builtins
  outside the integer/boolean/string-literal-length model.
- **Platform validation:** native Linux validation for `1.159-beta` is deferred
  in `TODO_FOR_LINUX.md`; macOS and non-Windows-x64 targets remain unvalidated.
  Windows x64 is the validated target.

## Nirqoba Verified Execution (`1.163-beta`) contract and invariant limits

`1.163-beta` completes NVE Phase 4 for the supported static subset:
`require`/`assert`/`ensure`/`invariant` clauses, `old()` and `result`, scoped,
loop and object-state invariants, mutation-aware postconditions,
mutable-reference/aliasing handling, call-site precondition discharge and
compositional summaries with fingerprint validation and dependent invalidation.
See `docs/nve/ARCHITECTURE.md`, `SEMANTICS.md`, `IMPLEMENTATION_STATUS.md`,
`VERIFICATION_MATRIX.md`, `THREAT_MODEL.md` and `reports/nve-1.163-beta.md`.

Deferred capabilities and conservative limits (intentional, not silently
approximated):

- **Later-phase NVE features:** `verify runtime`, `verify hybrid`, `assume`,
  `reject` and the Phase 5 rejection engine, runtime enforcement,
  provenance/taint tracking, security policies/capabilities/effects, proof
  certificates, verified lowering, advanced concurrency/termination/liveness
  reasoning, SMT/theorem proving and cross-module summary persistence are not
  implemented. Unsupported modes/clauses are rejected with
  `NRQ2022`/`NRQ3049`.
- **Contracts and invariants (conservative precision):** unproven preconditions
  at function entry are recorded as trust `Assumed` and must be discharged at
  direct call sites; method/receiver and indirect calls do not discharge
  preconditions at call sites and their callee clauses remain `Assumed`;
  preconditions referencing callee-local bindings are internal, not call-site
  contracts. Postconditions/invariants must be proven on every applicable
  return/exit; unprovable loop/scoped/object invariants fail compilation.
- **`old()` limits:** only trackable state paths (variable, field access,
  fixed-array constant index) at function entry; the snapshot is abstract and
  shallow (no runtime object copies). Nested `old()`, `result` inside `old()`
  and arbitrary expression operands are rejected.
- **Unsupported in obligations/contracts:** pointer dereference, dynamic
  indexing, mutable-reference field access, external/FFI/body-less calls,
  impure calls/summaries and builtins outside the integer/boolean/
  string-literal-length/state-path model. Pointer writes invalidate
  address-taken facts (`mutation_invalidated`) rather than being modelled.
- **Static analysis precision:** dynamic-bound loops, narrowing casts that may
  truncate, `@Nullable` refinement, fixed-array `.length` (also `NRQ3015`),
  `length(arr)` builtin, variable string/owned-array `.length`, recursive
  summaries and per-compilation-unit summary persistence.
- **Platform validation:** native Linux validation for `1.163-beta` is deferred
  in `TODO_FOR_LINUX.md`; macOS and non-Windows-x64 targets remain unvalidated.
  Windows x64 is the validated target.

## Native input and I/O foundations (`1.167-beta`) status and limitations

`1.167-beta` adds `lib/std/input.nrqba` and the runtime input ABI in
`runtime/include/nirqoba/runtime/input.h` (see `docs/stdlib/input.md`). Windows x64 is
the validated target; the remaining limits are intentional or deferred:

- **Platform validation:** native Linux build, unit, integration and benchmark
  validation for `1.167-beta` is deferred in `TODO_FOR_LINUX.md`; the POSIX
  backend (`runtime/src/input_linux.cpp`) is source-level only and was not
  built in this milestone. macOS has no backend and is out of scope. Windows
  x64 is the only validated target.
- **Feed-driven sources:** `TERMINAL` and `WINDOW` sources never read the OS
  themselves and never block; `wait`/`read_into` with any timeout return
  immediately when no events are queued. A caller must run its own byte or
  message read loop and feed input (`feed`/`feed_bytes`, `window_feed`). Only
  `CONSOLE` sources block, bounded by `timeout_ms`, on Windows.
- **Bracketed paste:** `EVENT_PASTE` (12) is reserved in the ABI and stdlib but
  no backend emits it. Bracketed-paste markers (`CSI 200~`/`CSI 201~`) are
  ignored as unknown CSI sequences and pasted text arrives as ordinary events.
- **Terminal parser coverage:** documented sequence families only (UTF-8 text
  with U+FFFD recovery, arrows/editing keys, F1-F20, xterm modifiers, SS3
  F1-F4, Kitty CSI-u press/repeat/release, focus reports,
  `CSI 8;rows;cols t` resize, SGR and legacy X10 mouse). Unknown well-formed
  and private-prefix CSI sequences and OSC/DCS strings are ignored. Plain
  terminal text emits `EVENT_TEXT` without key events, and key-up requires a
  protocol that reports releases (Kitty CSI-u, console records or window
  messages). Terminal mouse coordinates are normalized to 0-based cells (SGR
  parameters minus 1; legacy X10 bytes offset by 32 then minus 1); mouse/focus
  reporting modes must be enabled by the framework through output sequences. No alternate-screen,
  synchronized-output, color or terminal-mode negotiation parsing is provided.
- **Window decoder scope:** Win32 messages only, forwarded by the
  application's own `WndProc` and message pump. Core does not create windows,
  capture the mouse, synthesize enter/leave or render. No X11, Wayland or
  macOS event source exists; `WINDOW` returns `ERR_UNSUPPORTED` on Linux.
- **Console raw mode:** changes input buffering only; output code page, cursor,
  alternate screen, title and ANSI enabling remain the framework session
  guard's responsibility. Raw mode is available on `CONSOLE` sources only and
  returns `ERR_INVALID` on other kinds. Destroying a source while another
  thread is blocked in a read on that same source is unsupported.
- **Queue and error limits:** each source has a fixed 1024-event queue that
  drops the newest event when full and counts drops (`overflow_count`) while
  `sequence` still advances; the oldest queued events are never overwritten.
  `last_error()` is one thread-local value shared by all input calls on a
  thread, and `overflow_count()`/`malformed_count()` return -1 for invalid
  sources. Calls on one source are serialized by an internal mutex.
- **Language surface:** status constants (`OK`, `TIMEOUT`, `ERR_*`) and
  status-returning members use `int`; `kind()` returns `int32` matching
  `SOURCE_*`, and `Source.create` takes `int32`, so integer-literal arguments
  need an explicit cast.
- **Not changed:** legacy `std/terminal` (`poll_key` remains
  `ReadConsoleInputA` and lossy for non-ASCII) and the rest of the compiler and
  runtime outside the added input module/ABI, shutdown hook and `user32` link.
  No NirqoTUI architecture (input queues, routing, widgets, focus management,
  layout, rendering, frame processing) is implemented in core, and NVE Phase 5
  is not started.

## NVE Phase 5 rejection engine (`1.171-beta`) status and limitations

`1.171-beta` completes NVE Phase 5 with a deterministic, explainable, fail-closed static rejection engine (`docs/nve/ARCHITECTURE.md`, `SEMANTICS.md`, `THREAT_MODEL.md`, `reports/nve-1.171-beta.md`). Windows x64 is the validated target; remaining limits are intentional or deferred:

- **Supported surface:** `verify { reject <bool-expr>; }` and standalone
  `reject { forbid <bool-expr>; ... }` only. Conditions must be `bool`;
  placement follows local `require`/`assert` (`FunctionScope`, `Loop`,
  `ScopedBlock`). `old()` and `result` are invalid in reject clauses
  (`NRQ3049`).
- **Negative-proof semantics:** a rejection predicate must be provably false.
  False -> `Proven`, state refined with `P=false`, zero runtime code. True ->
  `Contradicted`, category `forbidden_state`, `NRQ3051`. Unknown -> `NRQ3050`;
  unmodelable/impure/external -> `NRQ3052`. Reject clauses are never added to
  assumed-precondition facts; accepted proofs depending on assumed
  preconditions inherit trust `Assumed`; summaries are usable only when reject
  clauses are `Proven`; unreachable reject clauses are vacuous `Proven`
  (`reachable=false`).
- **Unsupported forms are explicit `NRQ2022`:** `verify runtime/hybrid`,
  `reject runtime/hybrid`, `forbid runtime/hybrid`, conditional
  `reject/forbid ... if|when`, operation-form `reject <expr> ...`, `forbid`
  inside `verify`, and `assume`. Static conditionality uses ordinary `if`/loop
  control flow. There is no runtime policy engine, hybrid mode, counterexample
  witness, proof certificate or Phase 6 provenance/taint.
- **Manifest version:** obligation records now include kind `reject`, so the
  canonical manifest is `NVE-MANIFEST-V3` (24-field layout unchanged) and is
  checked across TIR/MLIR/LLVM with the existing `NRQ3053` integrity checks.
- **Scope boundary:** Phase 6 provenance/taint is not started. Native Linux
  validation for `1.171-beta` is deferred in `TODO_FOR_LINUX.md`; macOS remains
  out of scope; Windows x64 is the only validated target.

## Compiler correctness and Vulkan dependency closure (`1.175-beta`) status and limitations

`1.175-beta` closes the reproducible compiler-correctness and shared Vulkan
dependency gaps tracked for the standalone Graphics consumer. The numeric
project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` changed.
Windows x64 is the only validated target; see
`reports/dependency-closure-1.175-beta.md` for full evidence.

- **NVE `NRQ3053` after terminators (fixed):** static verification records
  vacuous obligations for verify clauses in unreachable code, but TIR lowering
  skipped statements after `return`/`break`/`continue` without emitting their
  `VerifyObligation` marker, so TIR table/marker pairing failed with
  `NRQ3053`. Metadata-only markers are now emitted before the block
  terminator, preserving the terminator requirement (`NRQ4003`). A related
  non-root-module closure bug double-qualified generated closure link symbols
  and failed the same integrity check; closure declarations now retain their
  generated module-prefixed link symbol.
- **Repeated receiver-call stale reads (fixed):** lowering classified
  accesses through pointers loaded from argument memory as
  `AddressOrigin::Argument`, so callee `argmem` effects on pointers reached
  through other memory were not propagated to `reads_other`/`writes_other`.
  Pointer-loaded accesses are now `AddressOrigin::Other`, with
  `loaded_pointer_origin` propagating callee `argmem` effects for non-argument
  origins. Same-receiver repeat calls now reload state at `-O0`, `-O2` and
  `-O2 --ipo=minimal`, including large-function stress fixtures. This is a
  memory-effect correctness fix, not a general optimizer audit.
- **Dotted package imports (fixed gaps):** nested package directories map
  recursively to dotted submodule keys (depth 8), unknown three-or-more-segment
  dotted imports report `NRQ3028` for the full path, and string-literal path
  imports keep dotted filename stems. Ambiguous unqualified access reports
  `NRQ3042` with sorted candidates; private declarations remain hidden. See
  the dotted-import section above for remaining syntax limits.
- **Shared Vulkan dynamic rendering (addressed for bindings only):**
  `lib/vulkan` now declares the five core/KHR structures, aliases, sTypes,
  flags, resolve modes and layouts, and loads the two commands with core-then-
  KHR fallback as optional dispatch entries. Compile-time x64 ABI checks and an
  installed-driver dispatch probe cover the bindings. This does not claim
  device support, enable the feature/extension automatically, provide a
  physical-device feature/core-version query helper, migrate the swapchain
  wrapper, or migrate the standalone Graphics render-pass implementation.
- **Validation (`1.175-beta`, Windows x64, fresh RelWithDebInfo rebuild):**
  NVE unit 91/91; NVE integration 143/143 (51 positive, 92 negative); stale
  receiver-call fixtures 5/5; import selection 50/50; Vulkan selection 27/27
  (ABI fixture always, runtime dispatch fixture against the installed Intel
  Iris Xe Vulkan 1.4 ICD); Graphics integration 47/47 in a temporary copy using
  the updated shared `lib/` junctions. The runtime dispatch fixture skips when
  no ICD is present. No Vulkan SDK/headers or validation layers were
  installed, so validation-layer-clean execution is not claimed.
- **Unresolved/deferred:** native Linux validation for `1.175-beta` is deferred
  in `TODO_FOR_LINUX.md`; macOS and non-Windows-x64 targets remain
  unvalidated. NVE Phase 6 provenance/taint is not started. The Graphics
  repository itself was not modified; its pre-existing dirty `README.md` and
  `scratch/` were preserved. Windows installer work and unrelated pre-existing
  compiler/CLI changes remain outside this milestone.

## NVE Phase 6.1 standard-library sink coverage closure (`1.181-beta`) status and limitations

`1.181-beta` closes the deferred Phase 6 standard-library source, sink and
sanitizer wiring. It keeps the engine compile-time-only, adds no runtime
metadata, and preserves Phase 5 proofs/rejections and `NVE-MANIFEST-V3`
integrity. Full evidence is in `reports/nve-1.181-beta.md`.

- **Implemented real API coverage:** URL destination/path/query components via
  `url.from_parts` and the new `sanitize.url_query_value`/`url_path_segment`
  sanitizers; HTTP/TLS/socket destination host and port sinks plus
  pointer/borrow request-target mutation checks; JSON/TOML/archive/compression
  decoders as untrusted `SerializedData` sources; GPU shader compilation as a
  `DynamicCode` sink; process argv as ordinary data while `Command_new` stays
  the executable-program sink and `Command_run` is a `ProcessOutput` source;
  `fs.File_read_chunk`/`File_open_existing`; archive/compression/hash/GPU file
  paths; and reviewed `lib/` path recognition.
- **Explicit unsupported families (no fake APIs or sinks):** the standard
  library has no HTML/template/script-rendering API, no eval or
  executable-object deserialization API, and no authentication/credential/
  permission API. `HtmlText`, `HtmlAttribute`, `JavaScript`, `Deserialization`
  and `AuthBoundary` therefore have no invented standard-library sinks; parsing
  is tracked as untrusted `SerializedData` propagation to concrete sinks.
  TLS custom-CA trust configuration is not modeled as an authentication
  decision. No runtime taint/enforcement or Phase 7 feature is introduced.
- **Validation:** 61/61 `nve_prov_*` fixtures, 91/91 NVE unit tests, targeted
  standard-library batch 63/63, and the full repository regression suite were
  run on Windows x64 for `1.181-beta` (see the report for exact totals). Native
  Linux validation remains deferred in `TODO_FOR_LINUX.md`; macOS is out of
  scope. Pre-existing local edits in this file were preserved.
