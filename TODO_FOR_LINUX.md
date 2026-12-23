# TODO_FOR_LINUX.md

## Status

Linux x86_64 validation was performed natively for `1.095-psi` (not just
inspected or emulated). Host/toolchain recorded for the run:

- **Distro/kernel:** Zorin OS 18.2, Linux 7.0.0-44-generic x86_64
- **CPU:** 12th Gen Intel(R) Core(TM) i5-1235U, 4 logical CPUs online
- **Compiler/linker toolchain:** GCC/G++ 13.3.0, CMake 3.31.6, Ninja 1.12.1,
  Python 3.12.3, OpenSSL 3.0.13, LLVM/MLIR 23.1.4
- **Build:** Ninja `RelWithDebInfo`, assertions ON, WERROR OFF, serial `-j1`
  (`cmake --build build/linux-1095 --parallel 1`)

Recorded native results (all serial, no parallel build/test/benchmark):

- **Build:** succeeded serially (`/tmp/opencode/build-f11.log` for the final
  runtime/compiler/test rebuild; final check `/tmp/opencode/build-final-1095.log`
  reported no work, exit 0).
- **Unit tests:** `1008/1008` passed (`/tmp/opencode/final-unit-f09.log`, exit
  0), including the new deadline-DNS, eager-pruning and sync-token regressions.
- **Integration and memory-model tests:** `1492` total, `1481` passed, `0`
  failed, `11` skipped (`/tmp/opencode/final-integration-f09.log`, exit 0). The
  skips were 10 `win32`-target fixtures and 1 Vulkan ICD fixture; skips were
  not counted as passes. The new
  `async_sync_cancel_rollback_complex_resource` fixture passed.
- **Repeated stress:** `3/3` runs passed, `3024` test passes, `0` failures,
  `0` timeouts (`/tmp/opencode/final-stress-f09.log`, exit 0).
- **PGO fixtures:** `pgo/profile_consumption_branch` and
  `pgo/profile_consumption_loop` passed on Linux with the vendored
  `compiler-rt` profile runtime and `bin/llvm-profdata`
  (`/tmp/opencode/pgo-final-f09.log`); the profile runtime is built by
  `nirqoba_pgo_profile_runtime` and `LIBRARY_PATH` must include the local
  sysroot/OpenSSL dev libraries for linking.
- **Runtime-concurrency benchmark:** paired Linux runs of the 21-metric C ABI
  harness against the `1.091-psi` and `1.093-psi` baseline libraries, with
  CPU pinning, warmup, raw sessions, dispersion and library SHA-256 digests;
  see `benchmarks/runtime_concurrency/README.md` and the raw JSON paths
  recorded in `docs/VERSION_LOG_v2.md`.

The exact commands used:

```sh
export PATH=/tmp/opencode/tools:$PATH
export LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib
export LD_LIBRARY_PATH=/tmp/opencode/sysroot/usr/lib/x86_64-linux-gnu:/tmp/opencode/sysroot/usr/lib
cmake --build build/linux-1095 --parallel 1
./build/linux-1095/tests/nirqoba_unit_tests
python3 tests/run_tests.py --compiler build/linux-1095/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180
python3 tests/run_tests.py --compiler build/linux-1095/bin/nirqoba \
  --configuration RelWithDebInfo --timeout 180 \
  --filter 'pgo/profile_consumption'
python3 tests/stress/run_linux_stress.py \
  --binary build/linux-1095/tests/nirqoba_unit_tests --repeat 3 --timeout 300
```

`1.093-psi` and earlier had no Linux configure/build/test/run recorded; that
inspection-only history is superseded for the paths exercised above. Linux
validation is not a substitute for Windows x64 validation of the Windows-only
source changed in `1.095-psi` (see `TODO.md`).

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

- **Windows x64:** not built, tested or benchmarked for `1.095-psi` on this
  Linux host. Windows source changes (F-02 stream caps in
  `process_windows.cpp`, F-04 env already used Win32 APIs, F-05/F-10
  `file_windows.cpp`/`io_windows.cpp` read/append/error changes, F-08 print
  validation mirroring, F-09 deadline DNS worker pool, plus the portable
  async-sync/sync-token changes) are uncompiled and untested here. Last
  recorded Windows baseline `1.093-psi`: parity `452`, unit `971/971`,
  integration/memory-model `1,488/1,490` (2 PGO skips); that is not a
  `1.095-psi` result.
- **macOS:** unsupported and unvalidated.
- **Vulkan:** no Vulkan ICD was installed on the Linux host; the Vulkan fixture
  was skipped, not passed.
- **Sync token scope:** F-11 fixed the sync primitive registry; cancel, future
  and thread registries retain their own generation handling and were not part
  of that change.
- **sysroot note:** linking the PGO fixtures/benchmark required the local
  OpenSSL/sysroot library paths above; a missing dev symlink is a setup issue,
  not a skipped fixture.
