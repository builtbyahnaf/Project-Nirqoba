// runtime/src/cancel_signal_windows.cpp
// Win32 manual-reset kernel event used to wake native waits on cancellation.

#include "cancel_signal.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace nirq::runtime {

void* cancel_signal_create() noexcept {
#ifdef _WIN32
  return CreateEventW(nullptr, TRUE, FALSE, nullptr);
#else
  return nullptr;
#endif
}

void cancel_signal_set(void* signal) noexcept {
#ifdef _WIN32
  if (signal != nullptr) SetEvent(static_cast<HANDLE>(signal));
#else
  (void)signal;
#endif
}

void cancel_signal_destroy(void* signal) noexcept {
#ifdef _WIN32
  if (signal != nullptr) CloseHandle(static_cast<HANDLE>(signal));
#else
  (void)signal;
#endif
}

}  // namespace nirq::runtime
