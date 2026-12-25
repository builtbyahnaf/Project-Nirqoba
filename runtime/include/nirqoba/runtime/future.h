// One-shot future values and continuation callbacks.
//
// A future starts pending and is settled exactly once: with a 64-bit result
// (`complete`), a failure code (`fail`), or cancellation (`cancel`). Settlement
// is idempotent from the caller's point of view: the first settle wins and
// answers 1, later ones answer 0 and change nothing. `wait`/`wait_for` block on
// a condition variable, never spin.
//
// Handles are opaque generation tokens validated on every call. Destroying a
// pending future, or one with blocked waiters, is a runtime fatal: a future is
// the hand-off point between two threads and has to be settled or cancelled
// before it goes away. Runtime shutdown retires every remaining future.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Lifecycle states; the same numbers are returned by `wait` and `status`.
#define NRQ_FUTURE_PENDING   0
#define NRQ_FUTURE_COMPLETED 1
#define NRQ_FUTURE_FAILED    2
#define NRQ_FUTURE_CANCELLED 3

void* nrq_future_create(void);

// Settle the future. Answers 1 when this call settled it, 0 when it was already
// settled (or, for `cancel`, when it could not be cancelled any more).
int32_t nrq_future_complete(void* future, int64_t value);
int32_t nrq_future_fail(void* future, int64_t error_code);
int32_t nrq_future_cancel(void* future);

int32_t nrq_future_is_ready(void* future);
int64_t nrq_future_status(void* future);
int64_t nrq_future_error(void* future);

// Block until settled or the timeout expires (negative waits without a
// deadline). Answers the state observed when the wait ended: PENDING means the
// timeout expired.
int64_t nrq_future_wait(void* future, int64_t timeout_ms);
// Block until settled and answer the result (0 for a failed or cancelled
// future; check `status` to tell those apart).
int64_t nrq_future_get(void* future);

// Register a continuation invoked exactly once when the future settles. The
// callback receives the result value for a completed future and 0 otherwise,
// and runs on whichever thread settled the future, or on the calling thread
// when the future was already settled. It must not destroy the future from
// inside the callback. Only the most recently registered callback is kept:
// registering replaces the previous pending one. Answers 1 on success.
typedef void (*nrq_future_continuation_fn)(int64_t value);
int32_t nrq_future_then(void* future, nrq_future_continuation_fn continuation);

// Explicit-context continuation variants. The callback receives the same value
// as `nrq_future_then` plus an opaque context pointer. `then_ctx` borrows the
// context: the caller keeps it alive until the continuation has run or
// `clear_then` has returned. `then_owned` transfers ownership: the future
// releases the context exactly once with `release(context)` after the callback
// returns, after `clear_then` removes a pending registration, or immediately
// after the callback when registering on an already-settled future. A replaced
// registration's owned context is released before the replacement is
// installed. `clear_then` answers 1 when a pending continuation was removed
// and 0 otherwise; it waits for a continuation running on another thread before
// returning, and returns 0 without deadlocking when called from inside its own
// continuation. A continuation remains non-destructive to its own future.
typedef void (*nrq_future_continuation_ctx_fn)(int64_t value, void* context);
typedef void (*nrq_future_release_fn)(void* context);
int32_t nrq_future_then_ctx(void* future,
                            nrq_future_continuation_ctx_fn continuation,
                            void* context);
int32_t nrq_future_then_owned(void* future,
                              nrq_future_continuation_ctx_fn continuation,
                              void* context, nrq_future_release_fn release);
int32_t nrq_future_clear_then(void* future);

// Destroying requires the future to be settled and idle.
void nrq_future_destroy(void* future);
int64_t nrq_future_live_count(void);

#ifdef __cplusplus
}
#endif
