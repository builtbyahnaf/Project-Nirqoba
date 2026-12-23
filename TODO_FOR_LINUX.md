# TODO_FOR_LINUX.md

## Status

The `1.093-psi` runtime/concurrency fixes and validation were performed on
Windows x64. No Linux configure, build, unit test, integration test, stress
test, or benchmark was executed for this release. Linux source was inspected,
but inspection is not evidence of Linux parity. For reference, the Windows x64
results for `1.093-psi` were build parity `452`, unit `971/971`, and
integration/memory-model `1,488/1,490`
(`0` failed, `2` PGO skips).

New Linux-relevant source changes in `1.093-psi` that need a real Linux build
and test run: `runtime/src/io_linux.cpp` mirrors the Windows print-helper
serialization, chunked writes, null-length guard and per-stream lock changes
(not compiled or tested on Linux); shared runtime sources
(`runtime/src/sync.cpp`, `future.cpp`, `cancel.cpp`, `scheduler.cpp`,
`channel.cpp`, `async_sync.cpp`, `thread.cpp`, `io_windows.cpp` shared logic)
contain the concurrency fixes and must be exercised by the Linux unit,
integration, stress and runtime-concurrency benchmark runs. The new
`benchmarks/runtime_concurrency/run_benchmark.py` has a best-effort Linux
branch using `$CXX` (default `c++`) that has also not been run.

## Required Linux validation

Run these on a real Linux host or VM from the repository root, recording distro,
kernel, compiler and Linker versions, and exact results before claiming parity:

```sh
cmake --preset linux-dev
cmake --build --preset linux-dev
ctest --preset linux-dev --output-on-failure
python3 tests/run_tests.py --compiler build/linux-dev/bin/nirqoba \
  --configuration Debug --timeout 180
python3 tests/stress/run_linux_stress.py \
  --binary build/linux-dev/tests/nirqoba_unit_tests --repeat 3
```

Adjust built binary paths to the actual preset/generator layout. Also rerun the
serialization, system-foundations and networking benchmarks relevant to the
runtime changes below.

## Deferred defect: LNX-01

- **Component:** `runtime/src/process_linux.cpp` executable lookups and launch.
- **Issue:** A bare command is resolved with `stat()`/`access(X_OK)` and later
  executed with `execve()`. An actor able to modify a `PATH` directory can swap
  the candidate between validation and execution.
- **Status:** Confirmed by source inspection; **not fixed** in `1.089-psi`,
  `1.091-psi` or `1.093-psi`.
- **Why deferred:** The fix needs an opened-file or `execveat`/`fexecve`
  strategy and a deterministic Linux race regression test. It could not be
  compiled or validated on the Windows-only audit host, and no Linux runtime was
  available.
- **Suggested direction:** Open the candidate once without following a swapped
  final path, validate it with `fstat`, execute that same object with
  `execveat`/`fexecve` (with close-on-exec handling), or reject untrusted `PATH`
  directories before launch.

## Linux runtime changes to verify

- `runtime/src/string_linux.cpp`: `nrq_string_from_int` now formats decimal
  digits directly instead of calling `snprintf`. It was mirrored with
  `runtime/src/string_windows.cpp`, where the 64-bit boundary fixture and
  checksum passed; the Linux build and tests have not been run.
- `runtime/src/array.cpp`: the array allocator atomic fast path was evaluated
  on Windows and reverted because it showed no measurable gain; no Linux
  change is pending for it.

## Remaining platform gaps

- Vulkan and other Linux-specific runtime paths were not exercised.
- PGO fixture tests skip on Windows because the pinned LLVM SDK has no profile
  runtime; the same may apply to the Linux toolchain and must be recorded
  honestly.
- Windows x64 build parity, unit, integration, memory-model, stress and
  benchmark results from this release do not establish Linux parity.
