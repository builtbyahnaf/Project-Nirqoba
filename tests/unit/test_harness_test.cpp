// Self-tests for the C++ test harness macros: a failing comparison must
// evaluate each operand exactly once, and the formatted failure must report
// the values that were compared.
#include "test_harness.h"

#include <string>

#include "nirqoba/runtime/fatal.h"

TEST(TestHarness, AssertEqEvaluatesOperandsOnce) {
  int lhs_calls = 0;
  int rhs_calls = 0;
  auto lhs = [&]() -> int { ++lhs_calls; return 1; };
  auto rhs = [&]() -> int { ++rhs_calls; return 2; };
  std::string message;
  bool threw = false;
  try {
    ASSERT_EQ(lhs(), rhs());
  } catch (const nirq::test::TestFailure& failure) {
    threw = true;
    message = failure.what();
  }
  ASSERT_TRUE(threw);
  ASSERT_EQ(lhs_calls, 1);
  ASSERT_EQ(rhs_calls, 1);
  ASSERT_TRUE(message.find("(1 != 2)") != std::string::npos);
}

TEST(TestHarness, AssertNeEvaluatesOperandsOnce) {
  int lhs_calls = 0;
  int rhs_calls = 0;
  auto lhs = [&]() -> int { ++lhs_calls; return 7; };
  auto rhs = [&]() -> int { ++rhs_calls; return 7; };
  std::string message;
  bool threw = false;
  try {
    ASSERT_NE(lhs(), rhs());
  } catch (const nirq::test::TestFailure& failure) {
    threw = true;
    message = failure.what();
  }
  ASSERT_TRUE(threw);
  ASSERT_EQ(lhs_calls, 1);
  ASSERT_EQ(rhs_calls, 1);
  ASSERT_TRUE(message.find("(7 == 7)") != std::string::npos);
}

TEST(TestHarness, ExpectFatalRequiresFatalChildExit) {
  EXPECT_FATAL(nrq_runtime_fatal("expected death test"));
}

TEST(TestHarness, ExpectFatalSelectsMatchingSiteInChild) {
  EXPECT_FATAL(nrq_runtime_fatal("first expected death"));
  EXPECT_FATAL(nrq_runtime_fatal("second expected death"));
}

TEST(TestHarness, AssertEqPassesAndComparesOnce) {
  int lhs_calls = 0;
  int rhs_calls = 0;
  auto lhs = [&]() -> int { ++lhs_calls; return 3; };
  auto rhs = [&]() -> int { ++rhs_calls; return 3; };
  ASSERT_EQ(lhs(), rhs());
  ASSERT_EQ(lhs_calls, 1);
  ASSERT_EQ(rhs_calls, 1);
  ASSERT_NE(3, 4);
}
