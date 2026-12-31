// runtime/src/cancel_internal.h
// Internal cancel-token observation helpers used by runtime subsystems. These
// are not part of the public cancellation ABI.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Returns the number of threads currently parked in cancel.wait or a native
// wait signal for `handle`. The handle must name a live token; callers that
// already hold an owning subsystem handle (for example a cancellation scope
// holding its token) use this to answer a non-fatal destroy-state check before
// invoking the fatal-on-active-waiter public destroy.
int64_t nrq_cancel_token_internal_waiter_count(void* handle);

#ifdef __cplusplus
}
#endif
