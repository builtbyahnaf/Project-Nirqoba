# Monotonic Timing, Sleep, and Timeout-Aware Waiting (`import time;`)

**Status:** implemented and validated on Windows x64 in `1.143-beta`. Native
Linux validation is deferred in `TODO_FOR_LINUX.md`.

## 1. Wall clock vs monotonic time

- **Wall clock** (`now_unix_sec`, `now_unix_ms`, `now_unix_us`) is UTC since
  1970-01-01. It can jump backward/forward because of NTP, manual clock changes
  or system resume. Use it for timestamps and calendar formatting only.
- **Monotonic time** (`monotonic_ms`, `monotonic_us`, `monotonic_ns`) is backed
  by Win32 `QueryPerformanceCounter`/`QueryPerformanceFrequency` on Windows
  (and `CLOCK_MONOTONIC` in the Linux source mirror). It is the base for
  elapsed time, timeouts and deadlines; it never moves backward for the
  process.

`monotonic_ns` was added in `1.143-beta` so deadline arithmetic can be done in
nanoseconds without converting through wall clock. All durations are signed
`int64` nanoseconds internally; saturated values are documented below.

## 2. Sleep primitives

| Function | Behavior |
|---|---|
| `sleep_ms(int32 ms)` | Backward-compatible millisecond sleep; non-positive returns immediately. |
| `sleep_ms_u32(uint32 ms)` | Unsigned millisecond sleep; zero returns immediately. |
| `sleep_us(int64 us)` | High-resolution microsecond sleep; non-positive returns immediately. Windows uses a reusable per-thread waitable timer created with `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` when supported, falling back to a regular waitable timer or `Sleep`. |
| `sleep_until(int64 deadline_ns)` | Loops on the monotonic clock, sleeping the remaining microseconds (rounded up) until the deadline. Re-checks after early wakeups. A past deadline returns immediately. |

**No exact sleep guarantee:** these are at-least requests. The Windows
scheduler, timer resolution, power management and system load can wake a thread
later than requested. Unit tests use generous margins and never require exact
wake times. `sleep_us` is a foundation for a framework's frame loop; it is not
a promise of 60 FPS.

## 3. Deadline helpers

`MAX_DURATION_NS = 9223372036854775807` (`INT64_MAX`). All helpers are pure
Nirqoba integer arithmetic over the monotonic clock, with saturation rather
than signed overflow.

| Function | Result |
|---|---|
| `deadline_after_us(int64 us)` | Current monotonic timestamp + `us * 1000`; non-positive returns now; overflow saturates at `MAX_DURATION_NS`. |
| `deadline_after_ms(int64 ms)` | Current monotonic timestamp + `ms * 1_000_000`, saturating at `MAX_DURATION_NS`. |
| `deadline_expired(int64 deadline_ns)` | True when `monotonic_ns() >= deadline_ns`. |
| `remaining_us(int64 deadline_ns)` | Remaining microseconds rounded up, or `0` if expired. |
| `remaining_ms(int64 deadline_ns)` | Remaining milliseconds rounded up, or `0` if expired. |
| `elapsed_us(int64 start_ns)` | Microseconds since a monotonic start timestamp, `0` if the clock has not advanced. |
| `elapsed_ms(int64 start_ns)` | `elapsed_us / 1000`. |

Rounding remaining time up avoids returning before the requested duration due
to truncation. Callers should still loop or re-check `deadline_expired` after a
wait because the OS may wake early or late.

## 4. Timeout-aware native waiting

Native handles are opaque pointers (`ptr void`). The runtime calls Win32
`WaitForSingleObject` on Windows.

| Function | Behavior |
|---|---|
| `wait_handle_ms(ptr void handle, int64 timeout_ms)` | `timeout_ms == -1` waits forever; finite `0..4294967294` ms; values outside that range return `WAIT_INVALID (-2)`. Null handle returns `WAIT_ERROR (-1)`. |
| `wait_handle_us(ptr void handle, int64 timeout_us)` | `-1` waits forever; positive microseconds round up to whole milliseconds; values above `4294967294 * 1000` us return `WAIT_INVALID`. |
| `wait_handle_until(ptr void handle, int64 deadline_ns)` | Recomputes remaining milliseconds from the monotonic deadline before each wait and loops after `WAIT_TIMEOUT` until the deadline expires, returning `WAIT_TIMEOUT` when expired. Finite waits are capped at `MAX_FINITE_WAIT_MS` per call and loop. |

Return codes (`public const int`):

| Constant | Value | Meaning |
|---|---:|---|
| `WAIT_OBJECT` | `0` | Object signaled |
| `WAIT_TIMEOUT` | `1` | Timeout/deadline expired |
| `WAIT_ABANDONED` | `2` | Abandoned mutex signaled with abandonment |
| `WAIT_ERROR` | `-1` | OS wait failure or null/invalid handle |
| `WAIT_INVALID` | `-2` | Invalid timeout or timeout overflow |

A closed/invalid non-null handle returns `WAIT_ERROR`; null handle and invalid
timeout are rejected before touching the OS.

## 5. Interruption and cancellation behavior

- Windows waits use non-alertable `WaitForSingleObject` calls. A thread waiting
  on a handle is not interrupted by thread APCs; it ends when the handle is
  signaled, the timeout expires, the OS wait fails, or the process terminates.
- Another thread can unblock a wait by signaling the native handle.
- There is no Nirqoba cancel-token parameter on these wait functions. A
  framework that needs cancellation must wait on handle(s) plus an explicit
  cancel/event handle, or use shorter bounded waits and check its own state.
- `sleep_us`/`sleep_until` similarly cannot be cancelled by another thread;
  forced process termination is the only way to stop a sleeping thread early.
- `wait_handle_until` treats `WAIT_TIMEOUT` as "re-check the monotonic
  deadline", not automatically as final expiry; only the deadline check decides.
- `nrq_time_sleep_ms`/`sleep_us` are not async-task suspends; they block the
  calling OS thread.

On Linux, `time_linux.cpp` mirrors `monotonic_ns` and sleep with
`clock_gettime`/`nanosleep`; handle waiting returns failure because the POSIX
backend is deferred and unvalidated. See `TODO_FOR_LINUX.md`.

## 6. Runtime implementation notes

- `runtime/include/nirqoba/runtime/time_ops.h` declares the C ABI.
- `runtime/src/time.cpp` implements Windows QPC monotonic clocks, high-
  resolution sleep timers, and `WaitForSingleObject` timeout waits. The
  high-resolution timer handle is a `thread_local` RAII object closed at thread
  exit; creating it is lazy on the first `nrq_time_sleep_us` call.
- QPC scaling uses quotient/remainder form and the timer due-time conversion
  clamps before multiplying by 100 ns, avoiding duration overflow.
- `runtime/src/time_linux.cpp` is compile-parity source only for this Windows-
  validated milestone.

## 7. Validation

Windows x64:

- `TimeWallClockTest`: **4/4** passed:
  - UTC wall timestamps are consistent (`sec`/`ms`/`us`).
  - Monotonic millisecond/microsecond values advance across `sleep_ms`.
  - Nanosecond clock advances across `sleep_us(2000)` with generous bounds.
  - Real Win32 event handle wait: timeout, signaled, 15 ms timeout lower bound,
    another thread signaling after 10 ms unblocks a 2 s wait, null handle
    `-1`, invalid timeout `-2`, closed handle `-1`.
- `examples/nirqotui/08_deadline_calculations` verifies deadline arithmetic,
  saturation at `INT64_MAX`, expired remaining time `0`, dry elapsed values and
  `sleep_until`/`sleep_us` monotonic advancement.
- `examples/nirqotui/09_timeout_wait` verifies timeout, object, reset timeout,
  deadline wait, closed/null handle and overflow code behavior with a real
  Win32 event.
- Backward compatibility fixtures `std_time_sleep` and `std_time_wallclock`
  still pass.

Limitations:

- No wall-clock-to-monotonic conversion is promised; monotonic timestamps have
  an unspecified epoch.
- Exact elapsed-time resolution is hardware/OS dependent (QPC frequency varies).
- No sub-millisecond `WaitForSingleObject` timeout exists in the Win32 API;
  `wait_handle_us` rounds finite waits up to the next millisecond.
- Linux native validation and POSIX handle waiting are deferred.
