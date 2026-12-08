// runtime/src/time.cpp
// Wall-clock UTC epoch timestamps, QPC monotonic clocks, and thread sleep.

#include "nirqoba/runtime/time_ops.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <cstdint>

namespace {

#ifdef _WIN32
// Difference between Windows FILETIME epoch (1601-01-01) and Unix epoch
// (1970-01-01) in 100-nanosecond ticks.
constexpr uint64_t kWinToUnixEpoch100ns = 116444736000000000ULL;

uint64_t read_utc_filetime_100ns() {
  using PreciseFn = void(WINAPI*)(LPFILETIME);
  static const PreciseFn precise_fn = []() -> PreciseFn {
    HMODULE k32 = GetModuleHandleA("kernel32.dll");
    if (k32 == nullptr) return nullptr;
    return reinterpret_cast<PreciseFn>(
        GetProcAddress(k32, "GetSystemTimePreciseAsFileTime"));
  }();
  FILETIME ft{};
  if (precise_fn != nullptr) {
    precise_fn(&ft);
  } else {
    GetSystemTimeAsFileTime(&ft);
  }
  ULARGE_INTEGER uli{};
  uli.LowPart = ft.dwLowDateTime;
  uli.HighPart = ft.dwHighDateTime;
  return static_cast<uint64_t>(uli.QuadPart);
}

int64_t qpc_scaled(uint64_t scale) {
  static const uint64_t freq = []() -> uint64_t {
    LARGE_INTEGER f{};
    if (!QueryPerformanceFrequency(&f) || f.QuadPart <= 0) return 1;
    return static_cast<uint64_t>(f.QuadPart);
  }();
  LARGE_INTEGER counter{};
  if (!QueryPerformanceCounter(&counter) || counter.QuadPart < 0) return 0;
  const uint64_t ticks = static_cast<uint64_t>(counter.QuadPart);
  const uint64_t whole = ticks / freq;
  const uint64_t rem = ticks % freq;
  return static_cast<int64_t>(whole * scale + (rem * scale) / freq);
}
#endif

}  // namespace

extern "C" {

int64_t nrq_wall_unix_us(void) {
#ifdef _WIN32
  const uint64_t ft = read_utc_filetime_100ns();
  if (ft >= kWinToUnixEpoch100ns) {
    return static_cast<int64_t>((ft - kWinToUnixEpoch100ns) / 10ULL);
  }
  return -static_cast<int64_t>((kWinToUnixEpoch100ns - ft) / 10ULL);
#else
  return 0;
#endif
}

int64_t nrq_wall_unix_ms(void) {
#ifdef _WIN32
  const uint64_t ft = read_utc_filetime_100ns();
  if (ft >= kWinToUnixEpoch100ns) {
    return static_cast<int64_t>((ft - kWinToUnixEpoch100ns) / 10000ULL);
  }
  return -static_cast<int64_t>((kWinToUnixEpoch100ns - ft) / 10000ULL);
#else
  return 0;
#endif
}

int64_t nrq_wall_unix_sec(void) {
#ifdef _WIN32
  const uint64_t ft = read_utc_filetime_100ns();
  if (ft >= kWinToUnixEpoch100ns) {
    return static_cast<int64_t>((ft - kWinToUnixEpoch100ns) / 10000000ULL);
  }
  return -static_cast<int64_t>((kWinToUnixEpoch100ns - ft) / 10000000ULL);
#else
  return 0;
#endif
}

int64_t nrq_monotonic_ms(void) {
#ifdef _WIN32
  return qpc_scaled(1000ULL);
#else
  return 0;
#endif
}

int64_t nrq_monotonic_us(void) {
#ifdef _WIN32
  return qpc_scaled(1000000ULL);
#else
  return 0;
#endif
}

void nrq_time_sleep_ms(uint32_t ms) {
#ifdef _WIN32
  if (ms > 0) Sleep(ms);
#else
  (void)ms;
#endif
}

}  // extern "C"
