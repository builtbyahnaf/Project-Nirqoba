// Monotonic one-shot and repeating timers.
//
// A timer is a deadline notification source independent of any application
// event loop. The runtime owns one lazily started service thread that watches
// armed timers on the monotonic clock and marks them signaled at their next
// deadline. Waiters block on a condition variable until a notification arrives,
// the timeout/deadline expires, the token is cancelled (cancel-aware waits), or
// the timer is retired.
//
// One-shot timers signal once and become inactive. Repeating timers use
// drift-aware scheduling: the next deadline is computed from the previous
// deadline plus the interval (not from wake time plus the interval), and
// missed periods are skipped to the phase-preserving next future deadline while
// coalescing into a single pending notification. A wait consumes one pending
// notification.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRQ_TIMER_SIGNALED     0
#define NRQ_TIMER_TIMEOUT      1
#define NRQ_TIMER_CANCELLED    2
#define NRQ_TIMER_ERROR       -1
#define NRQ_TIMER_INVALID     -2
#define NRQ_TIMER_UNSUPPORTED -3

// Creates a timer whose first deadline is `now + interval_ns`. `interval_ns`
// must be positive; a deadline past the int64 nanosecond range saturates at
// INT64_MAX. `repeating` selects periodic signaling. Answers null on an invalid
// interval or allocation failure.
void* nrq_timer_create(int64_t interval_ns, int32_t repeating);
// Creates a timer at an absolute monotonic deadline. A zero `interval_ns`
// makes a one-shot timer; a positive interval makes a repeating timer whose
// first deadline is `deadline_ns`. A negative interval is invalid. A deadline
// at or before the current monotonic time notifies immediately.
void* nrq_timer_create_at(int64_t deadline_ns, int64_t interval_ns);

// Rearms an existing timer relative to now. Answers 1 on success, 0 for an
// invalid/destroyed handle or an invalid interval. Rearming clears any pending
// notification and replaces the previous schedule.
int32_t nrq_timer_arm(void* handle, int64_t interval_ns, int32_t repeating);
// Disarms the timer and discards a pending notification. Answers 1 when the
// timer was armed or signaled, 0 when already inactive, -1 for an invalid
// handle. Does not wake current waiters.
int32_t nrq_timer_cancel(void* handle);
// 1 armed, 0 inactive, -1 invalid/destroyed.
int32_t nrq_timer_is_active(void* handle);
// Next monotonic deadline in nanoseconds; -1 when inactive, -2 when invalid.
int64_t nrq_timer_deadline(void* handle);

// `timeout_ms` is -1 for no deadline or a finite wait in [0, 0xFFFFFFFE].
// Returns SIGNALED (one notification consumed), TIMEOUT, CANCELLED for the
// token-aware form, or INVALID for a stale/destroyed timer or malformed
// timeout. For a cancel-aware wait, an already-cancelled token reports
// CANCELLED even when a notification is pending, without consuming it. Such
// waits observe cancellation by polling at most every 10 ms, so cooperative
// cancellation latency is bounded by that slice plus OS scheduling delay.
// While any wait is active the timer cannot be destroyed (fatal) and runtime
// shutdown waits for the wait to leave before retiring cancellation tokens.
int32_t nrq_timer_wait(void* handle, int64_t timeout_ms);
int32_t nrq_timer_wait_cancel(void* handle, void* cancel_token,
                              int64_t timeout_ms);
// Monotonic-deadline waits using the same clock as `nrq_monotonic_ns`.
int32_t nrq_timer_wait_until(void* handle, int64_t deadline_ns);
int32_t nrq_timer_wait_cancel_until(void* handle, void* cancel_token,
                                    int64_t deadline_ns);

// Null is a no-op. Destroying a timer with a blocked waiter is a runtime fatal.
void nrq_timer_destroy(void* handle);
int64_t nrq_timer_live_count(void);

#ifdef __cplusplus
}
#endif
