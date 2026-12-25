// runtime/src/time_linux.cpp
// Wall-clock UTC epoch timestamps, monotonic clocks, and thread sleep for Linux.
// Mirrors the contract of time.cpp (Windows): all timestamps are Unix epoch
// based and the monotonic clock never goes backwards.

#include "nirqoba/runtime/time_ops.h"

#include <cerrno>
#include <cstdint>
#include <ctime>

namespace {

int64_t clock_scaled(clockid_t clock_id, uint64_t scale) {
    struct timespec ts {};
    if (::clock_gettime(clock_id, &ts) != 0) return 0;
    const uint64_t seconds = static_cast<uint64_t>(ts.tv_sec);
    const uint64_t nanos = static_cast<uint64_t>(ts.tv_nsec);
    if (scale == 1000000000ULL) {
        return static_cast<int64_t>(seconds * 1000000000ULL + nanos);
    }
    const uint64_t whole = seconds * scale;
    const uint64_t fraction =
        (nanos * scale) / 1000000000ULL;
    return static_cast<int64_t>(whole + fraction);
}

}  // namespace

extern "C" {

int64_t nrq_wall_unix_us(void) {
    return clock_scaled(CLOCK_REALTIME, 1000000ULL);
}

int64_t nrq_wall_unix_ms(void) {
    return clock_scaled(CLOCK_REALTIME, 1000ULL);
}

int64_t nrq_wall_unix_sec(void) {
    struct timespec ts {};
    if (::clock_gettime(CLOCK_REALTIME, &ts) != 0) return 0;
    return static_cast<int64_t>(ts.tv_sec);
}

int64_t nrq_monotonic_ms(void) {
    return clock_scaled(CLOCK_MONOTONIC, 1000ULL);
}

int64_t nrq_monotonic_us(void) {
    return clock_scaled(CLOCK_MONOTONIC, 1000000ULL);
}

int64_t nrq_monotonic_ns(void) {
    return clock_scaled(CLOCK_MONOTONIC, 1000000000ULL);
}

void nrq_time_sleep_ms(uint32_t ms) {
    if (ms == 0) return;
    struct timespec remaining {};
    remaining.tv_sec = static_cast<time_t>(ms / 1000u);
    remaining.tv_nsec =
        static_cast<long>((ms % 1000u) * 1000000ULL);
    while (::nanosleep(&remaining, &remaining) != 0 && errno == EINTR) {
        // Continue sleeping for the unelapsed remainder.
    }
}

void nrq_time_sleep_us(uint64_t us) {
    if (us == 0) return;
    struct timespec remaining {};
    remaining.tv_sec = static_cast<time_t>(us / 1000000ULL);
    remaining.tv_nsec = static_cast<long>((us % 1000000ULL) * 1000ULL);
    while (::nanosleep(&remaining, &remaining) != 0 && errno == EINTR) {
        // Continue sleeping for the unelapsed remainder.
    }
}

// Handle waiting is Windows-only in 1.143-beta; the POSIX backend remains on
// hold (see TODO_FOR_LINUX.md). The argument checks keep the contract explicit.
int32_t nrq_time_wait_handle_ms(void* handle, int64_t timeout_ms) {
    if (timeout_ms < -1 || timeout_ms > 0xFFFFFFFELL) return -2;
    if (handle == nullptr) return -1;
    return -1;
}

int32_t nrq_time_wait_handle_us(void* handle, int64_t timeout_us) {
    if (timeout_us < -1) return -2;
    if (handle == nullptr) return -1;
    if (timeout_us > 0xFFFFFFFEULL * 1000ULL) return -2;
    return -1;
}

}  // extern "C"
