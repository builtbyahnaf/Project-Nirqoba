#include "test_harness.h"

#include "nirqoba/runtime/time_ops.h"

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
