// runtime/src/event_linux.cpp
// Explicit unsupported backend for the native event wait API on Linux.
//
// The portable interface in event.h is compiled on every target, but the POSIX
// wait backend (file descriptors or a futex/eventfd based implementation, plus
// its cancellation and shutdown semantics) is deferred and unvalidated. These
// entry points fail clearly instead of pretending to offer Win32 semantics.

#include "nirqoba/runtime/event.h"

extern "C" {

void* nrq_event_create(int32_t manual_reset, int32_t initial_state) {
  (void)manual_reset;
  (void)initial_state;
  return nullptr;
}

int32_t nrq_event_set(void* handle) {
  (void)handle;
  return 0;
}

int32_t nrq_event_reset(void* handle) {
  (void)handle;
  return 0;
}

int32_t nrq_event_is_set(void* handle) {
  (void)handle;
  return -1;
}

int32_t nrq_event_wait(void* handle, int64_t timeout_ms) {
  (void)handle;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
}

int32_t nrq_event_wait_cancel(void* handle, void* cancel_token,
                              int64_t timeout_ms) {
  (void)handle;
  (void)cancel_token;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
}

int32_t nrq_event_wait_any(const void* const* handles, int64_t count,
                           int64_t timeout_ms) {
  (void)handles;
  (void)count;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
}

int32_t nrq_event_wait_any_cancel(const void* const* handles, int64_t count,
                                  void* cancel_token, int64_t timeout_ms) {
  (void)handles;
  (void)count;
  (void)cancel_token;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
}

int32_t nrq_event_wait_all(const void* const* handles, int64_t count,
                           int64_t timeout_ms) {
  (void)handles;
  (void)count;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
}

int32_t nrq_event_wait_until(void* handle, int64_t deadline_ns) {
  (void)handle;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
}

int32_t nrq_event_wait_cancel_until(void* handle, void* cancel_token,
                                    int64_t deadline_ns) {
  (void)handle;
  (void)cancel_token;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
}

int32_t nrq_event_wait_any_until(const void* const* handles, int64_t count,
                                 int64_t deadline_ns) {
  (void)handles;
  (void)count;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
}

int32_t nrq_event_wait_any_cancel_until(const void* const* handles,
                                        int64_t count, void* cancel_token,
                                        int64_t deadline_ns) {
  (void)handles;
  (void)count;
  (void)cancel_token;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
}

int32_t nrq_event_wait_all_until(const void* const* handles, int64_t count,
                                 int64_t deadline_ns) {
  (void)handles;
  (void)count;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
}

void* nrq_event_native_handle(void* handle) {
  (void)handle;
  return nullptr;
}

void nrq_event_destroy(void* handle) { (void)handle; }

int64_t nrq_event_live_count(void) { return 0; }

}  // extern "C"
