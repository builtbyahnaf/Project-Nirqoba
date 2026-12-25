# Nirqoba TODOs and Known Limitations

This file records capabilities that are intentionally not complete in the
current checkout. It was created in V2 Micro-Phase 6 (`1.014-beta`) to record
the exact portability and validation gaps instead of claiming platform support
that has not been implemented or tested. It also includes the Nirqoba
language and toolchain limitations verified by Altair's Phase 7
release-candidate integration (see the Altair Phase 7 section below).

## Compiler and stdlib follow-ups (closed in `1.1-stable`)

**Status:** `1.1-stable` is the stable release consolidating the audited
`1.0-stable` language/toolchain with V2 work and the `1.089-psi`–`1.098-psi`
hardening passes (see `docs/VERSION_LOG_v2.md`). `1.098-psi` closed the
verified correctness and security gaps carried from `1.097-psi` on Windows x64;
the merged tree including the post-1.098 follow-ups was also validated natively
on Linux x86_64 (unit `1010/1010`, integration/memory-model `1504/1520` with
`0` failed and `16` platform/Vulkan skips, stress `3/3`, PGO `2/2`; see
`TODO_FOR_LINUX.md`). `1.1-stable` adds
speculative parser state/diagnostic restoration, TIR `dynamic_array` indexed
lvalue and dereferenced aggregate overwrite release, secure handle-anchored
archive extraction and filesystem traversal, the GZIP file-helper write-count
check and empty-member fix, an automated genuine >4 GiB sparse read probe, a
vendored compiler-rt Windows PGO profile runtime, and the post-1.098 follow-ups
below that close the remaining confirmed leak, same-path and archive
backup-path limits on Windows x64 (full build with `452` runtime-parity checks,
integration/memory-model `1520/1520`, unit `992/992`, `0` failures). No
confirmed critical or high-severity blocker remains in the audited scope. The
remaining items are the documented residual limits below and open performance
follow-ups:

- **TIR dereference/temporary leaks (fixed):**
  call-returned aggregate assignment (`*p = make_box(1)`), owned-pointer
  binding/temporary pointee teardown and direct `owned_array<string_owned>`
  element teardown are registered in `compiler/lib/TIR/Builder.cpp` and
  `compiler/lib/Lowering/TirToMlir.cpp`. The null-arena arm of
  `emit_release_unless_arena` now runs the same typed pointee teardown as an
  explicit release (user `Drop`, aggregate field walk, collector-root removal,
  then deallocation), and aggregate/payload walks destroy owned-string elements
  in `owned_array` (capacity) and `dynamic_array` (length) before freeing their
  buffers. Regression fixtures include `ownership_deref_aggregate_overwrite`,
  `owned_pointer_return_cleanup`, `owned_pointer_user_drop_cleanup`,
  `owned_array_string_elements_direct`,
  `ownership_deref_nested_call_aggregate`,
  `owned_pointer_nested_array_field_teardown` and
  `arena_null_payload_early_release`. Remaining deliberate limits: generic
  owning-element teardown for an `owned_array` stays with container
  `Drop`/`OwnedSlab<T>` (the automatic scan covers `string_owned` slots);
  foreign-returned nested managed aggregates skip cleanup to avoid invalid free
  across allocator provenance; borrowed/deferred temporary pointee cleanup
  stays live to scope exit instead of expression exit.
- **Same-path GZIP compression (fixed):**
  `lib/std/compression.nrqba` rejects both a lexically normalized absolute-path
  match and a physical file-identity match with `ERR_INVALID_ARGUMENT` before
  opening or truncating either file. The runtime `nrq_fs_same_file` /
  `fs.same_file` check opens both paths and compares volume serial plus file
  index on Windows (or `st_dev`/`st_ino` on POSIX), catching hard links,
  junctions, symlinks, 8.3 short names, `\\?\` prefixes, trailing dot/space
  aliases and non-ASCII case variants. Covered by
  `std_compression_gzip_same_path_alias` and the unit test
  `FsStreamRuntimeTest.SameFileComparesPhysicalIdentity`. Residual limits: the
  inherent TOCTOU window between the identity check and open; the lexical
  check still conservatively treats ASCII case variants as the same on
  case-sensitive filesystems; the identity check returns `Err` when either
  path is missing and leaves the normal open error to report it.
- **`read_owned_text` OOM contract (fixed):** returns a
  process-lifetime static empty sentinel instead of `nullptr` on allocation
  failure; release accepts the sentinel and `nullptr` without deallocation or
  live-count change. Unit test added and passing in the Windows x64 full
  validation run above.
- **Full >4 GiB text destination allocation (verified):** temporary Windows x64
  probes ran the real `file.read_text_owned`, `file.read_text`,
  `nrq_fs_read_text_copy` (the runtime allocation behind `fs.read_text`) and
  `fs.read_text` paths in separate processes against a genuine
  `4,294,975,488`-byte sparse file on a host with ~15.7 GiB RAM (~6.0 GiB
  physical and ~12.0 GiB commit free). Each path exited 0 in 3.9-4.5 s and
  verified `HEAD` at `0`, `BOUND2GB` at `2,147,483,644`, `BOUND4GB` at
  `4,294,967,292`, `TAIL` at `file_size - 4` and a NUL terminator at
  `file_size`; the owned-text live count was `1` during the read and `0` before
  and after scope exit, and the sparse file was deleted on close. The probes
  were temporary and are not committed suite fixtures; the memory-light
  `qa_large_file_text_read_windows` fixture remains unchanged.
- **Archive non-ASCII collision/rollback (fixed):** non-ASCII case aliases of
  existing overwrite targets are rejected in preflight with `ERR_EXISTS`;
  overwrite targets are backed up under the reserved destination-local
  directory `<destination>/nrqba_archive_backup/` in exclusive `backup_<n>.tmp`
  files copied through one secure source handle and one secure backup handle in
  64 KiB chunks, then restored on rollback. Preflight rejects archive entries
  named `nrqba_archive_backup` or under it with `ERR_UNSAFE_PATH`; cleanup
  removes backup files and the directory, and any removal, restore or
  backup-cleanup failure returns `ERR_IO`. Remaining limits: rollback reports
  only `ERR_IO` with no failed path; failed restore or backup cleanup may leave
  `backup_<n>.tmp` in the known `<destination>/nrqba_archive_backup/` path;
  backup-cleanup failure leaves extracted files; backups require read access to
  the target, create/write access inside the destination root and
  directory-listing permission (`fs.list_dir`) on the destination and existing
  parent directories; non-existing non-ASCII duplicate targets are caught only
  at exclusive-create recheck/rollback; there is no process-kill, power-loss or
  concurrent-modification recovery; restore reads the backup through a secure
  path copy, so another actor with destination write access could change backup
  bytes before restore; hard-link targets are still overwritten through the
  link. Extract untrusted archives into a fresh destination with
  `overwrite=false`.
- **Archive secure-open extraction cost:** paired sessions show extraction
  about 1.57x slower for ZIP/TAR and 2.81x for directory ZIP because every
  target and ancestor is validated through pinned handles. This is the measured
  cost of the security requirement and is retained; no optimization was
  attempted. See `docs/VERSION_LOG_v2.md` for all benchmark numbers.
- **Performance follow-ups (JSON/SHA fixed in `1.102-beta`):** JSON object
  lookup uses a lazy key index (empty until the first object entry, starting at
  16 slots) that updates replaced slots in place and uses backward-shift
  deletion instead of accumulating stale slots. JSON containers store ordered
  children in slices of a shared `child_order` list, so `at`/`key_at`/
  `value_at` and `first_child_of`/`next_sibling_of` are direct indexed reads and
  child updates avoid re-walking links; object entry order and all JSON APIs
  and output remain unchanged. Parser fast paths cover plain unescaped strings,
  one-step literal matching, number scanning without per-character line/column
  tracking, tight whitespace skipping, and ownership transfer of parsed
  strings/keys; finite-number checks use a direct `double` test rather than
  float text formatting; UTF-8 validation skips ASCII runs; control-character
  escapes format through a static two-digit hex table. SHA-256 and SHA-512 use
  native-width state/schedules/rounds, static `SHA256_K`/`SHA512_K` tables and
  inline rotations, compress consecutive full blocks directly from caller list
  storage with one length addition, and format digests/hex with static
  two-digit pairs. Regression fixtures added: `std_json_mutation_positions`,
  `std_json_serialization_checked` and `std_hash_digest_batching`. Paired
  Windows x64 results (3 recorded sessions, 1 warmup, baseline commit
  `5d0b6a38`) are in
  `benchmarks/stdlib_perf/results-1.102-beta-windows-x64.json` and summarized
  in `benchmarks/stdlib_perf/README.md`: positional JSON access, checked
  serialization and digest-hex formatting show large 3/3-session gains;
  wide/small-object parsing and one-shot SHA-256/SHA-512 show smaller 3/3
  gains; no universal speedup is claimed. Accepted tradeoff: removing an object
  entry shifts later children in that container's slice, so `json_mutation_us`
  measured 5.0% slower (1/3 sessions won) in exchange for direct positional and
  sibling access; this is documented in `docs/serialization.md`. Remaining
  limits: object index capacity does not shrink after removals; `alloc_node`
  still appends across many parallel lists per node; checked serialization
  validates nodes and UTF-8 in a full pass before serializing; escaped strings
  still copy per plain segment; SHA partial blocks and `update_string`/
  `update_byte` still copy byte-by-byte, incremental SHA timings were mixed
  (`+2.1%` SHA-256, `-4.0%` SHA-512, 1/3 wins) so no incremental speedup is
  claimed, and there is no SHA-NI or other hardware-accelerated path. Native
  Linux x86_64 was not rerun for this pass in this environment (WSL is not
  installed), so no Linux validation or performance claim is made for
  `1.102-beta`. Table-driven CRC-32 variants remained slower or neutral and
  were reverted in `1.097-psi`.
- **Linux validated natively (in `1.1-stable`):** Linux x86_64 (Zorin OS 18.2,
  Linux `7.0.0-44-generic`, GCC 13.3.0, LLVM/MLIR 23.1.4) was configured,
  built serially and tested on the merged tree including the post-1.098
  follow-ups: unit `1010/1010`; integration/memory-model `1520` total,
  `1504` passed, `0` failed, `16` skipped (`15` `win32`-target fixtures and `1`
  Vulkan ICD fixture, not counted as passes); stress `3/3` (`3030` test passes,
  zero failures/timeouts); both PGO fixtures `2/2` with the vendored
  compiler-rt runtime `build/linux-1098/lib/libclang_rt.profile-x86_64.a`;
  native Linux archive/compression and paired runtime-concurrency results
  recorded under `benchmarks/`. Secure-open remains a Windows handle-anchored
  traversal guarantee and is a hint on POSIX; the POSIX physical same-file
  check (`st_dev`/`st_ino`) and owned-text OOM sentinel are compiled and
  unit-tested on Linux. Windows-only secure-open/archive-rollback/adversarial/
  same-path-alias/>4 GiB-probe fixtures skipped on Linux are not passes.
  Historical Windows x64 results recorded in the snapshot (post-follow-up
  build parity `452`, unit `992/992`, integration/memory-model `1520/1520`,
  stress `3/3` on the original `1.098-psi` tree) were not reproduced on this
  Linux host. macOS remains unsupported/unvalidated.

## Runtime and concurrency follow-ups (`1.095-psi`)

**Status:** `1.095-psi` closed the Linux validation/process gaps from
`1.093-psi` and the confirmed findings in
`docs/audits/1.095-psi-security-audit.md`, plus the deferred deadline-DNS,
async-sync cancellation and sync-token hardening items. Linux x86_64 was
configured, built, unit-tested (`1008/1008`), integration/memory-model-tested
(`1492` total, `1481` passed, `0` failed, `11` platform/Vulkan skips),
stress-run (`3/3`, `3024` test passes, zero failures/timeouts), PGO-checked
(`2/2`) and benchmarked natively (see `docs/VERSION_LOG_v2.md`); `LNX-01` is
fixed with an opened-file `execveat` launch path. The condvar keeps the
per-thread waiter path for exact `notify_one` semantics and classifies
timed-wait success by notification publication time. The following closures
and remaining limits are recorded for the release:

- **F-09 deadline-aware DNS (`bd6b8420`):** deadline-bearing TCP connect, UDP
  send-to and TLS connect on Linux resolve through a fixed 4-worker
  process-lifetime resolver pool; a finite deadline covers DNS plus
  connect/send/handshake, and timeout returns `NRQ_NET_ERR_TIMEOUT` with
  `ETIMEDOUT`. Queued timed-out requests are removed; abandoned in-flight
  lookups free their results when the worker returns. The platform resolver
  itself cannot be cancelled, so a permanently stuck lookup can occupy one
  bounded worker after the caller times out. `nrq_net_resolve`, `tcp_listen`,
  `udp_bind` and `timeout_ms < 0` connect/send/TLS remain synchronous and
  documented. Windows source mirrors the worker pool (untested here).
- **Windows x64 validation for `1.095-psi`:** no Windows build/test/benchmark
  was run on this Linux host. Windows source was updated for F-02 (capture/spool
  caps), F-05 (read to EOF and read-error rejection), F-08 (print validation),
  F-10 (atomic append, read-line invalid-handle error), F-09 deadline DNS and
  the portable async/sync runtime changes, but those edits are uncompiled and
  untested here. The last recorded Windows baseline is `1.093-psi` (parity
  `452`, unit `971/971`, integration/memory-model `1,488/1,490`, 2 PGO skips);
  it is not a `1.095-psi` result.
- **F-11 sync token generations (`6d4de954`):** fixed. Tokens encode a
  resource type tag (bits 29..31), a 29-bit slot index, and a nonzero
  process-wide generation; wrong-type, out-of-range-slot, stale and forged
  tokens are rejected. Generation exhaustion refuses creation with `nullptr`
  instead of wrapping to 1. The separate cancel/future/thread registries retain
  their own generation handling and were outside this sync-token fix.
- **F-10 Linux `NUL` mapping:** the intentional Linux `NUL` → `/dev/null`
  mapping is retained for Windows-compatible standard-library behavior and
  documented in the audit report.
- **Process stream cap policy (F-02):** mode-1 captured output and mode-3
  unread spool backlog are capped at 16 MiB per stream; the reader keeps
  draining and discarding excess bytes so children cannot block on a full pipe.
  `nrq_process_stream_truncated(process, stream, out)` reports truncation. Callers
  needing larger output must drain incrementally or use another mechanism.
- **LNX-01 script limitation:** shebang scripts are retried with
  `FD_CLOEXEC` cleared so the kernel can reopen `/dev/fd/N` (or `/proc/self/fd/N`);
  the interpreter itself is resolved by normal kernel shebang rules. Explicit
  relative program paths retain parent-CWD meaning; relative `PATH` entries
  resolve against the child working directory. Documented in
  `TODO_FOR_LINUX.md`.
- **Async sync cancellation (`64d4f1b2`, `cb9fe5c1`):** cancelled waiters are
  now pruned eagerly when a task becomes terminal (scheduler terminal observer
  plus shared token map/ownership); queue paths also prune cancelled waiters
  when they pop or release them. Rollback captures the direct one-argument
  `mutex.lock`/`semaphore.acquire` resource expression once before prepare into
  a state-machine field, so aliases, call results and other complex resource
  expressions are rolled back correctly; the integration fixture
  `async_sync_cancel_rollback_complex_resource` covers mutex and semaphore
  aliases/call results. Remaining limit: rollback still covers only direct
  awaited `mutex.lock`/`semaphore.acquire` calls, not indirect wrappers or
  arbitrary user code that acquires resources internally. Existing pending
  token cancellation ordering in rollback handoff and scheduler shutdown/first-init
  lifecycle serialization remain in place.
- **Condvar lower-cost wake design:** candidate shared-resource waiter designs
  were evaluated and rejected because they were slower and less fair on Linux;
  the per-thread `CondvarWaiter` path is retained. It remains slower than the
  `1.091-psi` condvar ping-pong baseline where present; see the `1.095-psi`
  runtime-concurrency benchmark notes and `docs/VERSION_LOG_v2.md`.
- **Benchmark limits:** the 21-metric paired harness now records warmup, raw
  sessions, dispersion, pinning and library digests. Results are still
  host-dependent; treat deltas as evidence only when paired sessions,
  dispersion and win counts agree.
- **PGO fixtures:** both PGO fixtures pass on Linux in `1.095-psi` using the
  vendored `compiler-rt` profile runtime and `bin/llvm-profdata`; Windows PGO
  still skips on the pinned toolchain without `clang_rt.profile-x86_64.lib`.
- **macOS:** still unsupported and unvalidated.


## Runtime and concurrency follow-ups (`1.093-psi`)

**Status:** `1.093-psi` fixed the confirmed runtime/concurrency findings
recorded in `docs/VERSION_LOG_v2.md`: destroy races and use-after-free in sync
primitives, futures and cancellation; lost wakeups and shutdown deadlocks;
scheduler/timer/channel/async-sync races and residue; thread spawn/shutdown
races; I/O stream serialization and `nrq_read_line` error reporting; plus the
hot-path overhead introduced by the new debug seams and waiter tracking. No
language features or public API expansion were added. The following items
remain open or deferred:

- **Condvar ping-pong cost:** `condvar.wait`/`notify` uses a per-waiter wake
  path so `notify_one` selects one waiter. This is consistently slower than
  the `1.091-psi` baseline in the 8-session paired benchmark (median ratios
  1.195, 1.253 and 1.078; fewer session wins in all three runs). A lower-cost
  waiter wake design is deferred to `1.095-psi`.
- **No Linux validation for `1.093-psi`:** source inspection is not parity.
  `runtime/src/io_linux.cpp` was updated to mirror the Windows print-path
  changes but was not compiled or tested. Linux configure, build, unit,
  integration, memory-model, stress and runtime-concurrency benchmark runs
  remain required as listed in [`TODO_FOR_LINUX.md`](../TODO_FOR_LINUX.md).
  macOS is unsupported and unvalidated.
- **LNX-01 (Linux process launch race):** `runtime/src/process_linux.cpp`
  still validates an executable with `stat()`/`access(X_OK)` before
  `execve()`; confirmed by source inspection, not fixed in `1.093-psi`.
- **Async sync cancellation limits:** rollback after a cancelled await covers
  only direct awaited `mutex.lock`/`semaphore.acquire` calls with a simple
  cloneable resource expression. Cancelled async waiters are pruned lazily on
  the next public operation on that resource, not eagerly at cancellation
  time.
- **PGO fixtures skipped:** `pgo/profile_consumption_branch` and
  `pgo/profile_consumption_loop` skip on Windows because the pinned LLVM
  toolchain lacks `clang_rt.profile-x86_64.lib`; they were not counted as
  passes.
- **Benchmark noise:** the `benchmarks/runtime_concurrency/` 8-session run
  showed wide per-session ranges on the shared desktop host; deltas without
  aligned session wins (e.g. mutex contended, once, thread spawn/join) were
  not treated as confirmed regressions. The benchmark runner's Linux branch
  was not run.

## Audit and hardening follow-ups (`1.091-psi`)

**Status:** `1.091-psi` fixed the confirmed frontend/diagnostic, Sema/TIR
ownership, Drop/uninit liveness, borrow-flow, URL/list/archive and
regression-fixture findings recorded in `docs/VERSION_LOG_v2.md`. The
`1.089-psi` compiler lifetime, backend target, stdlib, QA, condvar and
performance fixes remain in place. The following items remain open or
deferred:

- **LNX-01 (Linux process launch race):** `runtime/src/process_linux.cpp`
  validates a bare executable with `stat()`/`access(X_OK)` and later executes the
  resolved path with `execve()`, leaving a check/exec race when a `PATH`
  directory is writable by another actor. It is confirmed but **not fixed** in
  `1.091-psi`; see [`TODO_FOR_LINUX.md`](../TODO_FOR_LINUX.md).
- **No Linux validation for `1.091-psi`:** source inspection is not parity.
  Linux configure, build, unit, integration, memory-model, stress and benchmark
  runs remain required as listed in `TODO_FOR_LINUX.md`. macOS is unsupported
  and unvalidated.
- **STD-07 (documented `text_codec` behavior):** `lib/std/text_codec.nrqba`
  drops NUL and out-of-range code points by documented contract; TOML and JSON
  reject U+0000. No change was made in `1.091-psi`.
- **Source-only borrow-flow candidates:** SC-01 (path-aware invalidation) was
  promoted by concrete repro and fixed in `1.091-psi`. SC-02
  (flow-insensitive alias collection) and SC-03 (backward-branch loop spans)
  remain source-only candidates without a concrete failing regression fixture.
- **PGO fixtures skipped:** `pgo/profile_consumption_branch` and
  `pgo/profile_consumption_loop` skip on Windows because the pinned LLVM
  toolchain lacks `clang_rt.profile-x86_64.lib`; they were not counted as
  passes.
- **API change from `1.089-psi`:** `Image.from_rgba` returns
  `Result<Image, string_owned>` for invalid dimensions or a short RGBA buffer;
  callers must handle the result.
- **Evaluated and reverted in `1.089-psi`:** the array allocator mutex fast path
  (C5) showed no measurable gain and was reverted; no allocator mutex change is
  included.
- **Known QA2-03 limits:** dynamic-index fixed-array element moves are rejected
  rather than tracked; dynamic/owned array element teardown loops and ADT
  payload nested-drop guards are not per-element guarded; `owned_array` element
  overwrite is not auto-destroyed; closure environment nested moves are only
  partly supported. These remain documented limitations, not `1.091-psi`
  regressions.

## Linux and macOS runtime backends (Micro-Phase 6 portability gap)

**Status:** Linux POSIX backends exist for the runtime (`*_linux.cpp`,
including networking in Micro-Phase 8 and the I/O, process, environment,
filesystem, glob, allocator, mapping and shutdown backends recorded in
`1.061-beta`) and the compiler/runtime build and link on Linux x86_64 with the
official LLVM/MLIR 23.1.4 SDK. Micro-Phase 17 (`1.071-beta`) validated Linux
natively on Zorin OS 18.2 (Ubuntu 24.04 noble base, kernel 7.0.0-44, GCC
13.3.0, OpenSSL 3.0.13): full unit suite `877/877`, full integration and
memory-model suite `1,386` total (`1,375` passed, `0` failed, `11` skipped:
ten `win32`-target fixtures and one Vulkan ICD fixture), focused
networking/TLS/HTTP `9/9`, repeated stress runs with zero failures/timeouts,
and both benchmark runners. An earlier Micro-Phase 8 networking/TLS validation
ran in an external Ubuntu 24.04 QEMU VM; no reproducible QEMU harness is
stored in the repository. The six non-networking Linux unit failures recorded
during Micro-Phases 6 and 8 were addressed by the Linux compatibility work in
`1.061-beta` (portable unit test registration, shared 8-byte GC span alignment
and platform-specific test expectations) and are no longer tracked. macOS
remains unimplemented: no Darwin runtime backend or validation exists.

The checklist below is retained as the historical Windows-only baseline. Its
Linux items are implemented by the POSIX backends and Phase 17 validation, while
the equivalent macOS items remain open. Micro-Phase 9 concurrency and its Phase
17 fixes are validated on Linux x86_64; see the concurrency limitations section
below.

**Original missing implementation record (Windows-only baseline; Linux
implemented, macOS open):**

For Micro-Phase 18, the POSIX mode-3 spooled-stream
and mode-4 output-file additions in `runtime/src/process_linux.cpp` were
mirrored from the Windows backend but were not built or validated on Linux as
part of the Windows-only phase; `runtime/src/io_linux.cpp` likewise exists but
is outside the Phase 18 validation scope.

- **Standard streams (`runtime/include/nirqoba/runtime/io.h`)**:
  - Implement `nrq_io_write_stdout` and `nrq_io_write_stderr` for POSIX using
    `write(2)` on `STDOUT_FILENO`/`STDERR_FILENO`.
  - Loop until all bytes are written, handling partial writes and `EINTR`;
    report failures (including `EPIPE`) as non-zero status without terminating
    the process.
  - Preserve empty-string success as a no-op and define closed/invalid
    descriptor failure behavior consistent with Windows.
  - Serialize each stream with its own mutex so one call's bytes are contiguous
    and stdout/stderr do not block each other.
- **Process runtime (`runtime/include/nirqoba/runtime/process.h`,
  `runtime/src/process_windows.cpp` reference)**:
  - Implement command builder, argument vector storage, environment
    inherit/replace/overrides, working directory, stdio inherit/null/pipe
    modes, and direct execution without a shell (`fork`+`execvp`/`execve` or
    `posix_spawn` with explicit argv; never a shell command string).
  - Create independent stdout/stderr pipes and drain both concurrently without
    deadlock for large simultaneous output (reader threads or a proven
    event/poll loop), preserve exact output bytes, and support stdin pipe
    feed/close.
  - Waitpid/reap, map exit codes and abnormal/signal termination to
    `ExitStatus`, support running checks, explicit termination, and
    deterministic cleanup on every path including `Drop`.
  - Map native startup errors to the existing `SpawnError` categories
    (`ProgramNotFound`, `PermissionDenied`, `InvalidWorkingDirectory`,
    `IoError(code)`) with documented errno/status mappings, while keeping the
    existing `Command.spawn()` `Result<Process, int>` codes documented per
    backend.
  - Map `run()`'s NUL stdin behavior, argument/environment UTF-8 handling, and
    Unicode working directory semantics to POSIX equivalents.
- **Other system runtime primitives:** environment (`env_windows.cpp`),
  filesystem/streaming handles (`fs.cpp`, `file_windows.cpp`), globbing
  (`glob_windows.cpp`), entry argument parsing (`args_windows.cpp`), and
  low-level system calls need POSIX backends (or conditional compilation) for
  Linux/macOS builds of the compiler and runtime. `runtime/CMakeLists.txt`
  and `compiler/` build configuration must select those sources on non-Windows
  hosts.
- **Platform validation:** establish reproducible Windows, Linux, and macOS
  build/test procedures; add platform CI or documented local commands; run the
  unit suite, integration suite (including `std_io_api`, `std_io_redirect`,
  `std_process_run`, `std_process_api`), and memory-model suite on each claimed
  platform. As of Micro-Phase 6 none of the Linux/macOS checks had been run;
  Linux networking/TLS was validated later in Micro-Phase 8 as recorded above,
  and macOS remains unvalidated.

**Affected public APIs:** `io.write_stdout`, `io.write_stderr`,
`process.Command` (`new`, `arg`, `args`, `working_directory`,
`inherit_environment`, `set_env`, `remove_env`, `set_stdio`, `spawn`, `run`),
`process.Process` (all methods), `process.Output`, `process.SpawnError`,
`process.run`, `process.current_executable`, `process.error_message`, and the
existing `env`/`fs`/`path`/`glob` system modules through their runtime calls.

**Validation requirements:** Windows validation is recorded in
`docs/io.md` and the Phase 6 report, and Linux validation for the portable
system backends is recorded in `docs/VERSION_LOG_v2.md` (`1.061-beta`). macOS
must not be reported as supported or passed until Darwin backends exist,
compile, and pass the reproducible test procedures.

## Windows installer executable rebuild (packaging validation gap)

**Status:** the staged package, `payload.bin`, and the custom UI installer
(`build_installer_ui.bat` -> `NirqobaSetup.exe` / `NirqobaSetup_x86_64.exe`)
were last regenerated and verified from the `1.014-beta` compiler build; they
have not been rebuilt for the later `1.021-beta`, `1.025-beta`, `1.029-beta` or
`1.032-beta` releases, so the packaged compiler and standard modules are stale
relative to the `1.032-beta` source tree. The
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
text fields only. Documented in `docs/io.md`; a future API addition could
expose owned byte lists in `Output` if callers need exact binary capture
through the one-shot helper.

## Process I/O and child-process control (Micro-Phase 18) limitations

**Status:** implemented and validated on Windows x64 (see `docs/io.md`). The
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
- **Mode 1 and `run()` remain unbounded:** in-memory pipe capture still grows
  with total output by design; use mode 3 or mode 4 for unbounded child output.
- **Blocking stdin writes:** `write_stdin` can block when a child never reads.
  It must be unblocked by closing/terminating/reaping the child from another
  thread; there is no timeout or non-blocking stdin write API.
- **Windows pipe inheritance:** a grandchild that inherits a captured pipe
  handle keeps reader threads alive after the direct child exits until that
  handle closes; children that break away should not inherit capture pipes.
- **Owned-string temporary lifetime quirk (resolved in `1.089-psi`):** the
  inline chained-return leak was fixed by releasing owned temporaries
  (`0301479f`, `5f3100a0`). Memory-model fixtures now cover temporary drops;
  this note is retained only to correct the earlier limitation record.
- **Platform validation:** Windows x64 was the only backend validated in
  Micro-Phase 18. Do not report Linux or macOS process I/O as validated until
  the POSIX backend is built and its suites pass.

## Altair integration

**Status:** intentionally out of scope for this repository phase. The contract
for a separate Altair task is documented in `docs/io.md` section 4; Altair was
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

- **Verified toolchain:** `Nirqoba version 1.1-stable` (LLVM/MLIR `23.1.4`,
  variant target `x86_64-pc-windows-msvc`) on Windows x64.
- **Verified consumer:** Altair `0.1.39-rc` (`scripts/test.ps1`,
  `scripts/acceptance.ps1`, `scripts/package.ps1`, `scripts/test-install.ps1`,
  and `scripts/benchmark.ps1` executed against the installed toolchain).
- **Related records:** Altair records its own consumer-side blockers in its
  own `docs/TODO.md`; `../TODO_FOR_LINUX.md` records the Linux validation
  gaps. Entries below are the language/toolchain blockers that require
  Nirqoba changes, not Altair workarounds.

Status labels follow the Altair missing-capability protocol:
`BLOCKED: Awaiting Nirqoba implementation` means the capability does not exist
in a verified form and must not be claimed or silently substituted.

---

### 1. Library artifact emission and reusable compilation units

- **Status:** BLOCKED: Awaiting Nirqoba implementation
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

- **Status:** BLOCKED: Awaiting Nirqoba implementation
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

- **Status:** BLOCKED: Awaiting Nirqoba fix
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

- **Status:** BLOCKED: Awaiting Nirqoba fix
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

- **Status:** BLOCKED: Awaiting Nirqoba implementation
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

- **Status:** BLOCKED: Awaiting Nirqoba implementation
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

- **Status:** BLOCKED: Awaiting Nirqoba implementation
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
- **Owned-text return cleanup (resolved in `1.089-psi`):** direct `TomlSection`
  returns from `root_section`/`section` and direct `TomlDiagnostic` returns from
  `value_error` previously could leave one owned text slot live per binding.
  The compiler lifetime fixes (`0301479f`, `5f3100a0`) release owned aggregate
  temporaries; the TOML fixtures and example loader pass in the `1.089-psi`
  Windows x64 validation. This note is retained as a historical record only.
- TOML 1.1 extensions, streaming parsing, comment/whitespace preservation on
  serialize, and timezone conversion remain out of scope as documented in
  `docs/serialization.md`.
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
  URL resolve character validation) are recorded in `docs/VERSION_LOG_v2.md`.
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
- **DNS timeout granularity:** resolver calls are synchronous and bounded only
  by OS resolver behavior; connect/read/write timeouts do not cancel an
  in-progress DNS lookup. Add interruptible resolution or document a supported
  timeout strategy if required.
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
  and integration contract in `docs/networking.md` are provided; registry,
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
  in `docs/VERSION_LOG_v2.md` and `docs/networking.md` (`tcp_large_mib_s` median
  `254.388`, range `222.519` to `274.725`; `http_requests_per_s` median
  `1095.902`, range `703.958` to `1404.139`). Use repeated runs or medians and
  validate on other platforms before quoting performance claims.

## Concurrency (Micro-Phase 9) limitations

**Status:** implemented in `1.025-beta` and validated on Windows x64 with
focused unit, integration and memory-model suites plus the full Windows suite;
see `docs/concurrency.md`. Phase 17 fixes negative timed waits, a cancelled
channel sender commit race, rendezvous capacity-0 behavior, atomic ordering
validation, cancel/future/thread teardown edges, scheduler cancellation
frame-drop and wait-any races, task timeout scope handling, and async sync
cancellation handoff rollback, and adds Linux filtered/timeout and stress test
tooling plus `benchmarks/concurrency/`. Linux x86_64 is validated in
`1.071-beta` on native Zorin OS 18.2 (4 CPUs, GCC 13.3.0, OpenSSL 3.0.13):
unit `877/877`, full integration and memory-model `1,375/1,386` (`11`
platform/Vulkan skips), repeated stress with zero failures/timeouts, and
benchmarks; full details are in `docs/VERSION_LOG_v2.md`. Windows x64 was not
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
  `docs/VERSION_LOG_v2.md` and `docs/concurrency.md` (`tcp_small_avg_us` median
  `65.08`, `tcp_bulk_mib_s` median `291.822`, `tasks_per_s` median
  `263643.554`). Results vary widely between runs and are local
  single-machine observations, not universal performance claims. Raw result
  files are not committed.
- **Async sync rollback coverage:** cancellation observed after awaiting
  `mutex.lock(resource)` or `semaphore.acquire(resource)` is rolled back only
  for direct awaited calls with a simple cloneable `Name`/`MemberAccess`
  resource; aliased named task handles and complex non-name resource
  expressions are not rolled back.
- **Suspended-coroutine waiter list:** a cancelled suspended coroutine can
  leave a stale entry on the awaited token's waiter list; the entry is
  reference-safe and non-leaking, and optional cleanup remains.
- **macOS unsupported:** no native backend or validation; Darwin integration
  is untested.

## Source-aware readonly (Micro-Phase 10) limitations

**Status:** implemented and validated on Windows x64 in `1.029-beta`; see
`docs/readonly.md` and `benchmarks/readonly/`.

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
`docs/patterns.md` and `benchmarks/patterns/`. Linux and concurrency work was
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
`docs/comptime.md` and `benchmarks/comptime/`. Linux and concurrency work was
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
`docs/generics.md`. Unit suite `846/846` passed and the full Windows integration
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
`docs/patterns.md`. Unit suite `851/851` passed and the full Windows integration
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
`docs/propagation.md`. Unit suite `853/853` passed and the full Windows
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
`docs/closure.md`. The full Windows fixture suite passed `1,382/1,384` (`0`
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
Windows x64 for library packages and path dependencies.

- **Syntax:** a dotted package import resolves to a whole-module import when
  the full dotted spelling has an exact module mapping (for example
  `import nirqoba_graphics.render as ngr;` or `import nirqoba_graphics.render;`).
  A two-segment dotted import without an exact mapping keeps the legacy
  selective-import meaning (`import module.item;`).
- **Canonical identity:** a mapped submodule file receives the dotted mapping
  key as its canonical module identity even though a `module` declaration
  cannot contain dots; the declaration's leaf name must match the mapping's
  final segment.
- **Project graph:** sibling `.nrqba` files beside a project's library entry
  point are registered as `<lib-name>.<stem>` mappings for the project itself
  and for each path dependency, deterministically sorted. Only imported
  submodules are loaded, so unrelated siblings are never parsed or compiled.
- **Library-only projects:** a project with `[lib]` and no `src/` directory
  now loads without the former missing-`src` error.
- **Validation scope:** covered by the `dotted_package_imports` integration
  fixture and manual scratch projects on Windows x64; Linux/macOS parity was
  not re-run for this change.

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
  rerun; see `docs/VERSION_LOG_v2.md` for exact numbers. The pre-existing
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
  `docs/VERSION_LOG_v2.md`.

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
  `docs/VERSION_LOG_v2.md`; not a full-suite rerun. Any native Linux run must
  use the checklist and future VM commands in `TODO_FOR_LINUX.md`.

## TUI framework (`NirqoTUI`) requirements and `1.1-stable` limitations (2026-12-25)

**Status:** exploratory audit only; no NirqoTUI implementation exists yet
(the `NirqoTUI` workspace holds a placeholder `README.md`). This section
records what the installed `1.1-stable` terminal layer lacks for a smooth,
multi-color, premium TUI framework, and the framework-side workarounds
available through FFI.

- **Verified toolchain:** `Nirqoba version 1.1-stable` (LLVM/MLIR `23.1.4`,
  target `x86_64-pc-windows-msvc`), installed under
  `C:\Program Files\Nirqoba`.
- **Pinned scope:** conclusions describe the installed
  `lib/std/terminal.nrqba` (243 lines). The newer checkout (`1.134-beta`
  capability-gated terminal module and `platform` module) was not treated
  as shipped `1.1-stable` behavior.
- **Method:** source inspection of installed `lib/std/terminal.nrqba`,
  `lib/std/io.nrqba`, `lib/std/time.nrqba` and the installed docs, plus
  compiled probes in
  `C:\Users\USER\AppData\Local\Temp\opencode\nirqotui-audit\` (FFI, text,
  output ordering, throughput, sleep timing, raw-mode and injected-input
  console probes).
- **Verdict:** the language, runtime and FFI are sufficient to build
  NirqoTUI if it ships its own terminal backend; the shipped
  `std/terminal` module is insufficient for a TUI-grade framework.

### Verified foundations (not limitations)

- Native compiler produces working executables; Win32 FFI works with
  `@repr(C)` structs, out-pointers, `__stdcall`, callbacks
  (`SetConsoleCtrlHandler`) and no extra link flags. Probes reached
  `GetConsoleScreenBufferInfo`, `ReadConsoleInputW`, `GetConsoleOutputCP`
  and `SetConsoleOutputCP`, `WaitForSingleObject` and
  `SetConsoleCtrlHandler`.
- `io.write_stdout` writes exact bytes and bypasses CRT buffering;
  `string_builder` (`new`/`append`/`build`) and
  `string.from_int`/`from_float` work.
- UTF-8 literals survive intact (`Aé中😀B`: 11 bytes, 5 code points,
  `text_codec.valid_utf8` true); `text.code_point_count` works.
- Path dependencies with a `[lib]` manifest entry build and run (a
  consumer project imported `tuiprobe` from `../dep-lib`). No registry or
  version-resolution mechanism was found.
- Throughput with stdout redirected to NUL: a 10,000-byte frame cost about
  34 µs via `io.write_stdout` and about 76 µs via one `write_ansi`; a
  small `write_ansi` call cost about 3 µs. These are indicative
  measurements on one machine, not a console benchmark.
- Raw mode entered and restored on a real hidden console: input mode
  `503 -> 1016 -> 503` exactly; `enable_raw_mode` succeeded and
  `disable_raw_mode` restored the saved mode.

### Critical limitations

- **C1. Input is lossy for all non-ASCII text; surrogate pairs
  desynchronize the queue.**
  - Observed on a real hidden console with injected `KEY_EVENT` records:
    `A` returned `char=65`; `é` (U+00E9) returned `char=130` (CP850 byte);
    `中` (U+4E2D) returned `char=63` (`?`); `€` (U+20AC) returned `char=63`;
    lone high surrogate U+D83D produced no event and left the queue empty;
    lone low surrogate U+DE00 returned `char=63` and left 2 pending records,
    after which subsequent normal keys arrived one event late until the
    extra record was drained.
  - Cause: `poll_key` uses `ReadConsoleInputA` and returns `character()`
    truncated to the low byte; the console converts input through the
    active code page instead of delivering UTF-16.
  - Impact: accented, CJK, emoji and IME input is broken in any TUI text
    field, and a surrogate pair can leave a backlog that shifts later
    events.
  - Required fix (framework-side via FFI): read with `ReadConsoleInputW`,
    pair UTF-16 surrogates, and keep an own input queue.

- **C2. Resize events are silently discarded.**
  - Observed: an injected `WINDOW_BUFFER_SIZE_EVENT` was consumed by
    `poll_key` (`pending 1 -> 0`) and returned `is_present = 0`.
  - Impact: no resize notification; responsive layout is impossible from
    the std API.
  - Fix: handle the record in an own input reader or poll
    `GetConsoleScreenBufferInfo` via FFI.

- **C3. Key-up events are returned as presses; `repeat_count` is ignored;
  no blocking wait or timeout.**
  - Observed: a key-up record returned `present=1, down=0`. `poll_key`
    only offers non-blocking polling.
  - Impact: every keystroke yields a phantom event; repeat handling relies
    on the host record stream; the framework must own the event loop
    (`WaitForSingleObject(input, timeout)` via FFI plus
    `time.monotonic_us`).
  - Secondary source finding: `poll_key` only finds the next key event and
    ignores all other record types.

- **C4. No safe terminal restore path.**
  - `Terminal` has no `Drop`, no alternate-screen handling, and no
    documented panic/exit restoration. Source reading also shows
    `enable_raw_mode` does not roll back the stdout VT mode if the stdin
    mode change fails.
  - Impact: a panic, early return or forced kill can leave the shared
    console in raw mode and/or styled state.
  - Fix: an explicit session guard with cleanup on every exit path plus a
    `SetConsoleCtrlHandler` callback (FFI verified working).

- **C5. The output code page is never set.**
  - Observed on the audit machine: `GetConsoleOutputCP()` returned 850
    after creating the terminal; the module never calls
    `SetConsoleOutputCP`.
  - Impact: UTF-8 box drawing, icons and wide characters render as
    mojibake on classic conhost unless the application switches to CP65001
    or writes through `WriteConsoleW`.
  - Fix: set CP 65001 for the session (save and restore the original) or
    use `WriteConsoleW` via FFI.

### High limitations

- **H1. Output ordering breaks when mixing color/move helpers with direct
  writes.**
  - Observed with redirected stdout: after
    `set_fg_rgb(255, 128, 0)` followed by
    `io.write_stdout("DIRECT_TEXT")` and `flush`, the bytes were
    `DIRECT_TEXT` followed by `ESC[38;2;255;128;0mESC[0m`.
  - Cause: `set_fg_rgb`, `set_bg_rgb` and `move_cursor` use CRT-buffered
    `printf` without flushing; `write_ansi`/`flush` use CRT `fflush`;
    `io.write_stdout` writes directly.
  - Impact: the std style helpers cannot safely be combined with batched
    `io.write_stdout` frames.
  - Fix: build own SGR strings and emit one frame write; do not mix the
    two output paths without a flush boundary.

- **H2. Color and style support is truecolor SGR only.**
  - Only `38;2;r;g;b` and `48;2;r;g;b` are emitted. There is no
    16-color or 256-color fallback, no `NO_COLOR` or terminal capability
    detection, no bold/italic/underline/reverse attributes, no hyperlinks,
    no synchronized output (`ESC[?2026h`/`l`), no alternate screen,
    cursor-shape or title API.
  - Impact: "multi-color" exists only as raw truecolor SGR; premium
    styling and graceful downgrade must be built from scratch.
  - Fix: an internal style model with depth tiers and one SGR serializer.

- **H3. `time.sleep_ms` is too coarse for 60 fps pacing.**
  - Observed averages: `sleep_ms(1)` about 15.6 ms (500 iterations),
    `sleep_ms(8)` about 15.7 ms (100 iterations), `sleep_ms(16)` about
    30.1 ms (60 iterations).
  - Impact: a naive `sleep_ms(16)` frame loop runs near 33 fps, and
    `sleep_ms(8)` has roughly 15 ms jitter.
  - Fix: a deadline loop using `monotonic_us` with
    `WaitForSingleObject(input, timeout_ms)` (FFI), optionally with short
    spin compensation.

- **H4. Windows-only backend.**
  - All of `terminal.nrqba` uses the Windows Console API; no POSIX/macOS
    backend exists. The newer `1.134-beta` checkout gates `terminal` on a
    capability and also states that no POSIX terminal backend is
    implemented; installed `1.1-stable` has no POSIX path at all.
  - Impact: cross-platform TUI requires a separate POSIX backend
    (`termios`/`ioctl` plus an ANSI input parser) behind the same
    interface.

- **H5. No display-width or grapheme-cluster support in the installed
  stdlib.**
  - No East Asian width, combining-mark, ZWJ emoji segmentation or
    `wcwidth` equivalent was found in the installed `lib/std` or
    `lib/win32`. `text_codec` provides UTF-8 validity only and
    `code_point_count` counts code points, not columns. Compiler docs
    state that frontend columns count UTF-8 bytes and that full grapheme
    counting is planned for a later phase.
  - Impact: cell-grid layout, cursor movement and diffing must ship their
    own width tables and cluster segmentation rules.

### Medium and low limitations

- **M1. No mouse, focus, bracketed paste or escape-sequence parsing.**
  `poll_key` returns only key events and ignores mouse/window records; no
  mouse input mode is enabled; there is no key-name table. Arrow/function
  keys and VT input sequences need own mapping and parsing.
- **M2. Distribution is source/path dependencies only.** Path
  dependencies with a `[lib]` entry work, but the `1.1-stable` CLI
  (`build`, `run`, `check`, `test`, `new`, `version`) exposes no package
  registry, version resolution or lockfile mechanism.
- **L1. Unverified or out of scope for this audit:** live 60 fps on a
  physical console, physical keyboard/IME and ConPTY/Windows Terminal
  input, and the `nirqoba test` runner semantics were not measured. The
  console probes used synthetic input records on a hidden real console.
- **L2. Language ergonomics friction (non-blocking):** explicit numeric
  casts on literal arguments, `borrow ptr` for non-owning pointer
  parameters, and `T[N] name = [...]` fixed-array type syntax. None of
  these blocks the framework design.

### Requirement checklist

| Requirement | `1.1-stable` state | What NirqoTUI must build |
|---|---|---|
| Smooth 60 fps, no flicker | Bandwidth is fine; pacing is coarse; no diff, alternate screen or sync output | Cell-buffer diff, single frame write, deadline loop, alternate screen, `ESC[?2026h`/`l` |
| Multi-color | Truecolor SGR only; unbuffered helpers; no downgrade | Style model, depth tiers (truecolor/256/16/mono), own SGR serializer |
| Unicode text | Output needs CP65001/`WriteConsoleW`; input is lossy via `ReadConsoleInputA` | `ReadConsoleInputW` plus surrogate handling; width tables and grapheme segmentation |
| Events | No resize, mouse, paste or focus; key-up and repeats mishandled | Own input loop on `ReadConsoleInputW`, `WaitForSingleObject`, mapping/parser |
| Clean lifecycle | No `Drop`/panic/exit restoration; partial raw-mode rollback gap | Session guard, ctrl handler, saved-state restore |
| Cross-platform | None (Windows only) | POSIX backend behind a common interface |
| Packaging | Local `[lib]` path dependencies only; no registry | Git remote and documented path dependency for now |

### Acceptance criteria for closing these limitations

1. A `NirqoTUI` terminal core over `ReadConsoleInputW` and
   `WriteConsoleW`/CP65001 output, verified on a real console: non-ASCII
   input (`é`, `中`, `€`, and an emoji surrogate pair) round-trips as code
   points; no input records remain after a lone surrogate; key-up is
   filtered; `repeat_count` is expanded; resize is delivered to the app.
2. A 60 fps frame loop sustained on a real console using `monotonic_us`
   plus an input wait timeout, with one batched frame write per frame and
   no ordering hazard between style and text.
3. Session cleanup verified across normal exit, panic/error path and
   Ctrl+C: original input mode, cursor, color, code page and (if enabled)
   alternate screen are restored.
4. Color-depth fallback works for truecolor, 256, 16 and monochrome
   output; width handling is verified for wide CJK, combining marks and
   emoji clusters.
5. Cross-platform milestone: a POSIX `termios` plus ANSI backend behind
   the same terminal interface, if cross-platform support is in scope for
   the first release.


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
  integration fixtures and guidance in `docs/nirqotui-integration.md`.
  NirqoTUI framework/rendering/event-loop/POSIX backend was not implemented;
  no Nirqoba-Graphics functionality was duplicated.

### Missing Nirqoba capabilities identified and recorded

1. **C `union` type declarations** — required to model Win32 structures such
   as `INPUT_RECORD` (all arms: key/window/mouse/focus/menu) and other C
   headers without manual offset mirroring. Current workaround: `@repr(C)`
   layout-compatible struct for the KEY_EVENT arm only; documented in
   `docs/ffi-abi.md`. A real language union is future work.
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
   language/runtime support. Recorded in `docs/ffi-abi.md` and
   `docs/cleanup.md`.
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
  `docs/terminal-contracts.md`.

### Validation and deferred record

- Windows x64 targeted validation recorded in `docs/VERSION_LOG_v2.md`
  (`UnicodeTest 4/4`, `TimeWallClockTest 4/4`, `IoTest 7/7`, focused
  terminal/time/IO/FFI/platform fixtures, cleanup memory-model fixtures, and
  all ten probes).
- Linux: every required POSIX terminal, timing, Unicode, ABI/FFI, cleanup and
  signal item is listed in the dedicated `1.143-beta` section of
  `TODO_FOR_LINUX.md`; no Linux validation is claimed here.
