#include "test_harness.h"

#include <thread>
#include <chrono>

#include "nirqoba/runtime/args.h"
#include "nirqoba/runtime/system.h"

using namespace nirq;
using namespace std;

TEST(RuntimeArgsTest, EmptyArgumentsUseTheProcessDescriptor) {
  NrqStringArray* array = nrq_args_build(0, nullptr);
  ASSERT_NE(array, nullptr);
  ASSERT_EQ(nrq_args_length(array), int64_t{0});
  ASSERT_TRUE(nrq_args_get(array, 0) != nullptr);
  ASSERT_EQ(string(nrq_args_get(array, 0)), string(""));
  ASSERT_EQ(string(nrq_args_get(array, -1)), string(""));
}

TEST(RuntimeArgsTest, ArgumentsExcludeTheExecutablePath) {
  const char* argv[] = {"program.exe", "alpha", "beta"};
  NrqStringArray* array = nrq_args_build(3, argv);
  ASSERT_NE(array, nullptr);
  ASSERT_EQ(nrq_args_length(array), int64_t{2});
  ASSERT_EQ(string(nrq_args_get(array, 0)), string("alpha"));
  ASSERT_EQ(string(nrq_args_get(array, 1)), string("beta"));
  ASSERT_EQ(string(nrq_args_get(array, 2)), string(""));
}

TEST(RuntimeArgsTest, RebuildingRefreshesTheSameDescriptor) {
  const char* first[] = {"program.exe", "one"};
  const char* second[] = {"program.exe", "two", "three"};
  NrqStringArray* first_array = nrq_args_build(2, first);
  NrqStringArray* second_array = nrq_args_build(3, second);

  // One process has one argument array; a rebuild must not allocate a second
  // descriptor or retain the previous argv.
  ASSERT_EQ(first_array, second_array);
  ASSERT_EQ(nrq_args_length(second_array), int64_t{2});
  ASSERT_EQ(string(nrq_args_get(second_array, 0)), string("two"));
  ASSERT_EQ(string(nrq_args_get(second_array, 1)), string("three"));
}

TEST(RuntimeArgsTest, StringLengthHandlesNullAndText) {
  ASSERT_EQ(nrq_strlen(nullptr), int64_t{0});
  ASSERT_EQ(nrq_strlen(""), int64_t{0});
  ASSERT_EQ(nrq_strlen("phase 7"), int64_t{7});
}

TEST(RuntimeTimeTest, MonotonicSubMillisecondTimersAreNonDecreasingAndAdvance) {
  const int64_t us0 = nrq_time_now_us();
  const int64_t ns0 = nrq_time_now_ns();
  ASSERT_TRUE(us0 >= 0);
  ASSERT_TRUE(ns0 >= 0);

  int64_t prev_us = us0;
  int64_t prev_ns = ns0;
  for (int i = 0; i < 200; ++i) {
    const int64_t cur_us = nrq_time_now_us();
    const int64_t cur_ns = nrq_time_now_ns();
    ASSERT_TRUE(cur_us >= prev_us);
    ASSERT_TRUE(cur_ns >= prev_ns);
    prev_us = cur_us;
    prev_ns = cur_ns;
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  const int64_t us1 = nrq_time_now_us();
  const int64_t ns1 = nrq_time_now_ns();
  ASSERT_TRUE(us1 - us0 >= 1000);
  ASSERT_TRUE(ns1 - ns0 >= 1000000);
}
