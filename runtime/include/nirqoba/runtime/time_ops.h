#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// UTC wall-clock timestamps relative to the Unix epoch (1970-01-01T00:00:00Z).
// Wall time can jump (NTP/manual clock changes) and must not be used to
// measure elapsed durations or deadlines.
int64_t nrq_wall_unix_sec(void);
int64_t nrq_wall_unix_ms(void);
int64_t nrq_wall_unix_us(void);

// High-resolution monotonic timestamps backed by Win32 QPC/QPF on Windows
// (CLOCK_MONOTONIC on Linux). They never move backward for the process and
// are the correct base for elapsed time, timeouts and deadlines.
int64_t nrq_monotonic_ms(void);
int64_t nrq_monotonic_us(void);
int64_t nrq_monotonic_ns(void);

// Blocking thread sleep. `ms` is millisecond granularity; `us` asks for
// microseconds and uses a high-resolution waitable timer on Windows when
// available. Sleeps are at-least requests: the OS scheduler can wake later,
// and wakeups are not guaranteed to be exact.
void nrq_time_sleep_ms(uint32_t ms);
void nrq_time_sleep_us(uint64_t us);

// Timeout-aware wait on a native handle (Win32 HANDLE on Windows). A handle
// value of 0 is rejected. `timeout_ms < -1` and finite timeouts above
// 0xFFFFFFFE ms are rejected as overflow/invalid. `timeout_us == -1` waits
// indefinitely; other microseconds are rounded up to whole milliseconds.
//
// Return codes:
//   0  object signaled
//   1  timed out
//   2  abandoned mutex (signaled with abandonment)
//  -1  OS wait failure or invalid/native handle
//  -2  invalid timeout or timeout overflow
//
// Waits are non-alertable and cannot be cancelled by another thread except by
// signaling the handle or process termination. A negative timeout of -1 is the
// only infinite value; callers with deadlines should call with remaining time
// and loop.
int32_t nrq_time_wait_handle_ms(void* handle, int64_t timeout_ms);
int32_t nrq_time_wait_handle_us(void* handle, int64_t timeout_us);

#ifdef __cplusplus
}
#endif
