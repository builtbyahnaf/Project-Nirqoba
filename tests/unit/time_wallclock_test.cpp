#include "test_harness.h"

#include "nirqoba/runtime/time_ops.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <thread>
#endif

TEST(TimeWallClockTest, UnixEpochTimestampsAreConsistent) {
  const int64_t sec = nrq_wall_unix_sec();
  const int64_t ms = nrq_wall_unix_ms();
  const int64_t us = nrq_wall_unix_us();

  // Sanity: year >= 2020 (1577836800s).
  ASSERT_TRUE(sec > 1577836800LL);
  ASSERT_TRUE(ms >= (sec - 1) * 1000LL);
  ASSERT_TRUE(ms <= (sec + 2) * 1000LL);
  ASSERT_TRUE(us >= (ms - 5) * 1000LL);
}

TEST(TimeWallClockTest, MonotonicClockAdvancesAcrossSleep) {
  const int64_t m0 = nrq_monotonic_ms();
  const int64_t u0 = nrq_monotonic_us();
  nrq_time_sleep_ms(5);
  const int64_t m1 = nrq_monotonic_ms();
  const int64_t u1 = nrq_monotonic_us();

  ASSERT_TRUE(m1 >= m0);
  ASSERT_TRUE(u1 > u0);
}

TEST(TimeWallClockTest, NanosecondClockAndMicrosecondSleep) {
  const int64_t n0 = nrq_monotonic_ns();
  nrq_time_sleep_us(2000);
  const int64_t n1 = nrq_monotonic_ns();
  ASSERT_TRUE(n1 > n0);
  ASSERT_TRUE(n1 - n0 >= 500000LL);  // at least 0.5 ms, never exact guarantee
  ASSERT_TRUE(n1 - n0 < 2000000000LL);
}

TEST(TimeWallClockTest, WaitHandleTimeoutSignalAndArguments) {
#ifdef _WIN32
  HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  ASSERT_TRUE(event != nullptr);
  ASSERT_EQ(nrq_time_wait_handle_ms(event, 0), int32_t{1});
  ASSERT_EQ(nrq_time_wait_handle_us(event, 0), int32_t{1});
  ASSERT_TRUE(SetEvent(event) != 0);
  ASSERT_EQ(nrq_time_wait_handle_ms(event, 0), int32_t{0});
  ASSERT_TRUE(ResetEvent(event) != 0);

  const int64_t start = nrq_monotonic_us();
  const int32_t code = nrq_time_wait_handle_us(event, 15000);
  const int64_t elapsed = nrq_monotonic_us() - start;
  ASSERT_EQ(code, int32_t{1});
  ASSERT_TRUE(elapsed >= 10000LL);

  std::thread setter([event]() {
    nrq_time_sleep_ms(10);
    SetEvent(event);
  });
  const int64_t wait_start = nrq_monotonic_us();
  const int32_t signaled = nrq_time_wait_handle_ms(event, 2000);
  const int64_t wait_elapsed = nrq_monotonic_us() - wait_start;
  setter.join();
  ASSERT_EQ(signaled, int32_t{0});
  ASSERT_TRUE(wait_elapsed >= 5000LL);
  ASSERT_TRUE(wait_elapsed < 1500000LL);

  ASSERT_EQ(nrq_time_wait_handle_ms(nullptr, 0), int32_t{-1});
  ASSERT_EQ(nrq_time_wait_handle_ms(event, -2), int32_t{-2});
  ASSERT_EQ(nrq_time_wait_handle_ms(event, 0xFFFFFFFFLL), int32_t{-2});
  ASSERT_EQ(nrq_time_wait_handle_us(event, 4294967294LL * 1000LL + 1),
            int32_t{-2});
  CloseHandle(event);
  // A closed handle is rejected by the OS wait as a failure.
  ASSERT_EQ(nrq_time_wait_handle_ms(event, 0), int32_t{-1});
#endif
}
