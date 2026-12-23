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
// registered callback that did not run yet.
void nrq_cancel_token_on_cancel(void* token, void (*callback)(void* context),
                                void* context);
// Waits for callbacks running on other threads before returning. A callback may
// destroy the token on its own thread without deadlocking.
void nrq_cancel_token_destroy(void* token);
int64_t nrq_cancel_token_live_count(void);

#ifdef __cplusplus
}
#endif
