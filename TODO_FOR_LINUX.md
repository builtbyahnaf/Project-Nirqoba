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
of the Windows-only source changed in `1.098-psi` (see `TODO.md`).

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
