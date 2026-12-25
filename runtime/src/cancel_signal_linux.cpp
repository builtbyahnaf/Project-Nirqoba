// runtime/src/cancel_signal_linux.cpp
// Linux has no native cancellation wait signal until the POSIX wait backend is
// implemented; cancellation still works through the portable condition
// variable in cancel.cpp.

#include "cancel_signal.h"

namespace nirq::runtime {

void* cancel_signal_create() noexcept { return nullptr; }
void cancel_signal_set(void* signal) noexcept { (void)signal; }
void cancel_signal_destroy(void* signal) noexcept { (void)signal; }

}  // namespace nirq::runtime
