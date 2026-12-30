// Internal scheduler helpers shared with runtime subsystems. These are not part
// of the public runtime API; only runtime sources include this header.
#pragma once

#include <cstdint>

extern "C" {

// S9 resilience integration. These hooks are internal to runtime sources and
// let the resilience layer observe and extend existing scheduler tasks without
// creating a second task abstraction.
typedef struct NrqTaskInternalSnapshot {
  int32_t scheduler_status;
  int32_t cancel_reason;
  int32_t cancel_requested;
  int32_t deadline_expired;
  int32_t failure_propagated;
  int64_t error_code;
  int64_t result_bits;
  int64_t deadline_ns;
  uint64_t transitions;
} NrqTaskInternalSnapshot;

uint64_t nrq_task_internal_id(const void* task);
int32_t nrq_task_internal_snapshot(const void* task,
                                   NrqTaskInternalSnapshot* out);
int32_t nrq_task_internal_cancel_reasoned(void* task, int32_t reason);
int32_t nrq_task_internal_narrow_deadline_ns(void* task,
                                             int64_t absolute_deadline_ns);
void nrq_task_internal_retain(void* task);
void nrq_task_internal_release(void* task);

// Atomically commits a channel rendezvous between a pending sender token and a
// pending receiver token: writes `value` into `out` (at most 8 low bytes when
// `out_size` is smaller) and marks both completed only when both are still
// pending. On success both resolver references are consumed; on failure neither
// is consumed and the caller prunes terminal queue entries.
int32_t nrq_task_try_rendezvous(void* send_handle, int64_t value,
                                void* recv_handle, void* out, int64_t out_size);

// Internal terminal-token observer for queued async mutex/semaphore waiters.
// Called from terminal publication while a temporary task reference is held.
// Removes a queued waiter immediately and consumes the queue's resolver
// reference when the token was still registered there.
void nrq_async_sync_token_terminal(void* token);

}
