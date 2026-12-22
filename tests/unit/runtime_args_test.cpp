#include "test_harness.h"

#include <thread>
#include <chrono>

#include "nirqoba/runtime/args.h"
#include "nirqoba/runtime/system.h"

using namespace nirq;
using namespace std;

#if defined(_WIN32)
// Windows-only test hook implemented in runtime/src/args_windows.cpp:
// parses an explicit UTF-16 command line with the same rules as startup.
extern "C" NrqStringArray* nrq_args_build_wide(const wchar_t* command_line);
#endif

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

#if defined(_WIN32)
TEST(RuntimeArgsTest, UnicodeCommandLinePreservesQuotingAndText) {
  const wchar_t* line =
      L"\"C:\\Program Files\\app.exe\" \"two words\" \"quote\\\"inside\" "
      L"\"back\\\\slash\" \"caf\u00E9 \u65E5\u672C\u8A9E \U0001F680\" \"\" "
      L"\"tail\\\\\"";
  NrqStringArray* array = nrq_args_build_wide(line);
  ASSERT_NE(array, nullptr);
  ASSERT_EQ(nrq_args_length(array), int64_t{6});
  ASSERT_EQ(string(nrq_args_get(array, 0)), string("two words"));
  ASSERT_EQ(string(nrq_args_get(array, 1)), string("quote\"inside"));
  ASSERT_EQ(string(nrq_args_get(array, 2)), string("back\\\\slash"));
  ASSERT_EQ(string(nrq_args_get(array, 3)),
            string("caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E \xF0\x9F\x9A\x80"));
  ASSERT_EQ(string(nrq_args_get(array, 4)), string(""));
  ASSERT_EQ(string(nrq_args_get(array, 5)), string("tail\\"));
  ASSERT_EQ(string(nrq_args_get(array, 6)), string(""));
}

TEST(RuntimeArgsTest, CommandLineWithoutArgumentsReportsEmptyArray) {
  NrqStringArray* array = nrq_args_build_wide(L"\"C:\\tool.exe\"");
  ASSERT_NE(array, nullptr);
  ASSERT_EQ(nrq_args_length(array), int64_t{0});
  ASSERT_EQ(string(nrq_args_get(array, 0)), string(""));

  NrqStringArray* empty = nrq_args_build_wide(L"");
  ASSERT_EQ(nrq_args_length(empty), int64_t{0});
}
#endif  // defined(_WIN32)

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
