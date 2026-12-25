// Native manual-reset and auto-reset events for blocking coordination between
// threads and tasks.
//
// Handles are opaque generation tokens validated on every call. A stale or
// malformed handle is an explicit result code (`NRQ_EVENT_INVALID`) for waits
// and queries. Destroying an event that still has a blocked waiter is a runtime
// fatal, matching the synchronization primitives: unblock the waiter first.
//
// Wait result codes are shared by every wait form. Single-handle waits return
// `SIGNALED` or a negative code. Wait-any returns the zero-based index of the
// first signaled event on success, or a negative code. Wait-all returns
// `SIGNALED` only when every event is signaled at once.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRQ_EVENT_SIGNALED     0
#define NRQ_EVENT_TIMEOUT     -1
#define NRQ_EVENT_CANCELLED   -2
#define NRQ_EVENT_ERROR       -3
#define NRQ_EVENT_INVALID     -4
#define NRQ_EVENT_UNSUPPORTED -5
#define NRQ_EVENT_TOO_MANY    -6

#define NRQ_EVENT_AUTO_RESET   0
#define NRQ_EVENT_MANUAL_RESET 1

// Win32 WaitForMultipleObjects accepts at most 64 objects. A cancel-aware
// wait-any includes the cancellation signal, so it accepts at most 63 events.
#define NRQ_EVENT_WAIT_MAX 64

// `manual_reset` selects manual-reset (stays signaled until reset) when
// nonzero, auto-reset (one wait consumes the signal) when zero. `initial_state`
// nonzero creates the event already signaled. Answers null on failure.
void* nrq_event_create(int32_t manual_reset, int32_t initial_state);

// Explicit signal/reset. Answer 1 on success, 0 for an invalid or destroyed
// handle. Setting an already-set manual-reset event is a no-op.
int32_t nrq_event_set(void* handle);
int32_t nrq_event_reset(void* handle);

// Current state for a manual-reset event: 1 signaled, 0 not signaled, -1 when
// the handle is invalid or the event is auto-reset (an auto-reset event cannot
// be observed without consuming its signal; use wait with timeout 0).
int32_t nrq_event_is_set(void* handle);

// `timeout_ms` is -1 to wait without a deadline, or a finite millisecond wait
// in [0, 0xFFFFFFFE]; other values answer `NRQ_EVENT_INVALID`.
int32_t nrq_event_wait(void* handle, int64_t timeout_ms);
// Acquires the cancellation token's native wait signal for the duration of the
// wait. Answers `NRQ_EVENT_CANCELLED` when the token is cancelled. The
// cancellation signal has priority over the event slots, so an already
// cancelled token reports `NRQ_EVENT_CANCELLED` even when the event is also
// signaled (the event signal is not consumed in that case). A token that is
// closing during shutdown answers `NRQ_EVENT_INVALID` without waiting.
int32_t nrq_event_wait_cancel(void* handle, void* cancel_token,
                              int64_t timeout_ms);

// Array forms take `count` opaque event handles. The array must stay valid for
// the duration of the call. `nrq_event_wait_any` returns the first signaled
// index. Wait-all does not offer a cancellation parameter: cancellation-aware
// waiting is a wait-any concern, so combine the cancel token with the events or
// use bounded wait-all slices.
int32_t nrq_event_wait_any(const void* const* handles, int64_t count,
                           int64_t timeout_ms);
int32_t nrq_event_wait_any_cancel(const void* const* handles, int64_t count,
                                  void* cancel_token, int64_t timeout_ms);
int32_t nrq_event_wait_all(const void* const* handles, int64_t count,
                           int64_t timeout_ms);

// Monotonic-deadline variants. `deadline_ns` uses the same monotonic clock as
// `nrq_monotonic_ns`. A deadline at or before the current time performs one
// immediate state check and reports timeout if it is not satisfied. Finite
// Win32 waits are chunked at 0xFFFFFFFE ms, so deadlines farther away still
// wait until the deadline.
int32_t nrq_event_wait_until(void* handle, int64_t deadline_ns);
int32_t nrq_event_wait_cancel_until(void* handle, void* cancel_token,
                                    int64_t deadline_ns);
int32_t nrq_event_wait_any_until(const void* const* handles, int64_t count,
                                 int64_t deadline_ns);
int32_t nrq_event_wait_any_cancel_until(const void* const* handles,
                                        int64_t count, void* cancel_token,
                                        int64_t deadline_ns);
int32_t nrq_event_wait_all_until(const void* const* handles, int64_t count,
                                 int64_t deadline_ns);

// Underlying Win32 kernel event HANDLE on Windows, or null when the platform
// backend has no native handle representation. The value is borrowed and stays
// valid until the event is destroyed.
void* nrq_event_native_handle(void* handle);

// Null is a no-op. A destroyed or malformed handle, or an event with a blocked
// waiter, is a runtime fatal.
void nrq_event_destroy(void* handle);
int64_t nrq_event_live_count(void);

#ifdef __cplusplus
}
#endif
