// Cooperative cancellation tokens.
//
// A token carries one bit: not cancelled, then cancelled forever. It is the
// shared signal a group of threads or tasks can observe; `wait` parks on a
// condition variable until the token is cancelled or the timeout expires.
//
// The C API also offers `nrq_cancel_token_on_cancel`: a runtime or native
// subsystem registers a callback that runs once, on the cancelling thread (or
// immediately when the token is already cancelled), so a blocked operation can
// be woken without polling.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void* nrq_cancel_token_create(void);
// Idempotent. Answers 1 when this call performed the cancellation, 0 when the
// token was already cancelled.
int32_t nrq_cancel_token_cancel(void* token);
int32_t nrq_cancel_token_is_cancelled(void* token);
// 1 when the token is cancelled, 0 when the timeout expired (negative waits
// without a deadline).
int32_t nrq_cancel_token_wait(void* token, int64_t timeout_ms);
// Invoked once with `context` when the token is cancelled; immediately on the
// calling thread when the token is already cancelled. Replaces any previously
// registered callback that did not run yet. The context pointer is borrowed:
// the caller keeps it alive until the callback has run or
// `nrq_cancel_token_clear_on_cancel` has returned.
void nrq_cancel_token_on_cancel(void* token, void (*callback)(void* context),
                                void* context);
// Explicit registration surface. `on_cancel_ctx` is the same borrowed-context
// registration as `on_cancel`; `clear_on_cancel` deregisters a pending callback
// and answers 1 when one was removed, 0 when none was pending. A callback that
// is already executing elsewhere is not interrupted, but `clear_on_cancel`
// waits for it to finish before returning, so the caller may release its
// context immediately afterwards. Clearing from inside the callback itself
// returns 0 without deadlocking.
int32_t nrq_cancel_token_clear_on_cancel(void* token);
void nrq_cancel_token_on_cancel_ctx(void* token, void (*callback)(void* context),
                                    void* context);
// Ownership-transferring registration: the token takes ownership of `context`
// and releases it exactly once with `release(context)` after the callback
// returns, on clear/destroy while still pending, or immediately after the
// callback when registering on an already-cancelled token. `release` runs
// outside the callback's tracked region, so it may destroy the token. A
// replaced registration's context is released before the replacement is
// installed. Callback or release failures are the caller's responsibility:
// both are void C callbacks with no error channel.
void nrq_cancel_token_on_cancel_owned(void* token, void (*callback)(void* context),
                                      void* context,
                                      void (*release)(void* context));
// Waits for callbacks running on other threads before returning. A callback may
// destroy the token on its own thread without deadlocking. A still-pending
// owned context is released by destroy.
void nrq_cancel_token_destroy(void* token);
int64_t nrq_cancel_token_live_count(void);

// Native wait integration (used by the event runtime). `acquire_wait_signal`
// counts the caller as a blocked waiter and returns the platform's manual-reset
// cancellation signal, or null when the token is closing or the platform has
// no native signal. The signal and waiter count stay valid until the matching
// `release_wait_signal` call; destroy rejects a token with blocked waiters.
void* nrq_cancel_token_acquire_wait_signal(void* token);
void nrq_cancel_token_release_wait_signal(void* token);

#ifdef __cplusplus
}
#endif
