// Internal native notification signal for a cancellation token.
//
// cancel.cpp is portable and stores an opaque signal pointer. The platform
// translation unit decides what the signal is: on Windows it is a manual-reset
// kernel event that can be included in a WaitForMultipleObjects call; on Linux
// the signal is absent (null) until a POSIX wait backend exists. The signal is
// only an additive wakeup mechanism; `cancelled` in the token remains the
// authoritative state.
#pragma once

namespace nirq::runtime {

void* cancel_signal_create() noexcept;
void cancel_signal_set(void* signal) noexcept;
void cancel_signal_destroy(void* signal) noexcept;

}  // namespace nirq::runtime
