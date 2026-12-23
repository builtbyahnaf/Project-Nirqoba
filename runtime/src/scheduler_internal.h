// Internal scheduler helpers shared with runtime subsystems. These are not part
// of the public runtime API; only runtime sources include this header.
#pragma once

#include <cstdint>

extern "C" {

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
