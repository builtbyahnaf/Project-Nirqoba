// runtime/src/time.cpp
// Wall-clock UTC epoch timestamps, QPC monotonic clocks, high-resolution
// sleep, and timeout-aware native handle waiting for Windows.

#include "nirqoba/runtime/time_ops.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002u
#endif
#endif

#include <cstdint>
#include <limits>

namespace {

#ifdef _WIN32
// Difference between Windows FILETIME epoch (1601-01-01) and Unix epoch
// (1970-01-01) in 100-nanosecond ticks.
constexpr uint64_t kWinToUnixEpoch100ns = 116444736000000000ULL;
constexpr int64_t kMaxFiniteWaitMs = 0xFFFFFFFELL;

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

// Reusable per-thread high-resolution waitable timer. If the OS supports the
// high-resolution flag (Windows 10 1803+) the kernel timer has finer
// resolution than the default scheduler tick; otherwise it falls back to a
// regular waitable timer. The handle is closed when the thread exits.
struct SleepTimer {
  HANDLE handle = nullptr;
  bool high_resolution = false;

  SleepTimer() {
    handle = CreateWaitableTimerExW(
        nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
        TIMER_ALL_ACCESS);
    if (handle != nullptr) {
      high_resolution = true;
      return;
    }
    handle = CreateWaitableTimerW(nullptr, FALSE, nullptr);
  }

  ~SleepTimer() {
    if (handle != nullptr) CloseHandle(handle);
  }

  SleepTimer(const SleepTimer&) = delete;
  SleepTimer& operator=(const SleepTimer&) = delete;
};

SleepTimer& thread_sleep_timer() {
  thread_local SleepTimer timer;
  return timer;
}

int32_t wait_result_to_code(DWORD result) {
  if (result == WAIT_OBJECT_0) return 0;
  if (result == WAIT_TIMEOUT) return 1;
  if (result == WAIT_ABANDONED) return 2;
  return -1;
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

int64_t nrq_monotonic_ns(void) {
#ifdef _WIN32
  return qpc_scaled(1000000000ULL);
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

void nrq_time_sleep_us(uint64_t us) {
  if (us == 0) return;
#ifdef _WIN32
  // Waitable timer due times are in 100 ns units and are relative when
  // negative. Clamp so the conversion cannot overflow.
  const uint64_t max_hundred_ns =
      static_cast<uint64_t>((std::numeric_limits<int64_t>::max)());
  const uint64_t hundred_ns =
      us > max_hundred_ns / 10ULL ? max_hundred_ns : us * 10ULL;
  LARGE_INTEGER due{};
  due.QuadPart = -static_cast<LONGLONG>(hundred_ns);
  SleepTimer& timer = thread_sleep_timer();
  if (timer.handle != nullptr &&
      SetWaitableTimer(timer.handle, &due, 0, nullptr, nullptr, FALSE)) {
    WaitForSingleObject(timer.handle, INFINITE);
    return;
  }
  // Conservative fallback if a waitable timer cannot be created or armed.
  const uint64_t ms = (us + 999ULL) / 1000ULL;
  Sleep(static_cast<DWORD>(ms > 0xFFFFFFFFULL ? 0xFFFFFFFFULL : ms));
#else
  (void)us;
#endif
}

int32_t nrq_time_wait_handle_ms(void* handle, int64_t timeout_ms) {
  if (timeout_ms < -1 || timeout_ms > kMaxFiniteWaitMs) return -2;
  if (handle == nullptr) return -1;
#ifdef _WIN32
  const DWORD timeout = timeout_ms == -1
                            ? INFINITE
                            : static_cast<DWORD>(timeout_ms);
  const DWORD result =
      WaitForSingleObject(reinterpret_cast<HANDLE>(handle), timeout);
  return wait_result_to_code(result);
#else
  (void)timeout_ms;
  return -1;
#endif
}

int32_t nrq_time_wait_handle_us(void* handle, int64_t timeout_us) {
  if (timeout_us < -1) return -2;
  if (timeout_us == -1) return nrq_time_wait_handle_ms(handle, -1);
  if (handle == nullptr) return -1;
  // Round up so a finite wait never returns before the requested duration
  // because of sub-millisecond truncation.
  const uint64_t us = static_cast<uint64_t>(timeout_us);
  const uint64_t max_us =
      static_cast<uint64_t>(kMaxFiniteWaitMs) * 1000ULL;
  if (us > max_us) return -2;
  const int64_t ms = static_cast<int64_t>((us + 999ULL) / 1000ULL);
  return nrq_time_wait_handle_ms(handle, ms);
}

}  // extern "C"
