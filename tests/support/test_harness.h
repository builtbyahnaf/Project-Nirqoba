#pragma once

#include <iostream>
#include <string>
#include <vector>
#include <functional>
#include <sstream>
#include <type_traits>

namespace nirq::test {

// Runs `action` in a child process and requires the runtime to terminate it
// with the fatal exit code (70). The child executes only the calling test and
// jumps straight to the EXPECT_FATAL site identified by `line`.
void expect_fatal(const std::function<void()>& action, int line);

template <typename T>
void format_value(std::ostream& os, const T& val) {
  if constexpr (std::is_enum_v<T>) {
    os << static_cast<std::underlying_type_t<T>>(val);
  } else {
    os << val;
  }
}

struct TestCase {
  std::string suite;
  std::string name;
  std::function<void()> func;
};

class TestRegistry {
 public:
  static TestRegistry& instance() {
    static TestRegistry reg;
    return reg;
  }

  void add(std::string suite, std::string name, std::function<void()> func) {
    tests_.push_back({std::move(suite), std::move(name), std::move(func)});
  }

  const std::vector<TestCase>& tests() const { return tests_; }

 private:
  std::vector<TestCase> tests_;
};

struct TestRegistrar {
  TestRegistrar(std::string suite, std::string name, std::function<void()> func) {
    TestRegistry::instance().add(std::move(suite), std::move(name), std::move(func));
  }
};

class TestFailure : public std::exception {
 public:
  TestFailure(std::string msg) : msg_(std::move(msg)) {}
  const char* what() const noexcept override { return msg_.c_str(); }
 private:
  std::string msg_;
};

#define TEST(suite, name) \
  static void test_##suite##_##name(); \
  static ::nirq::test::TestRegistrar registrar_##suite##_##name(#suite, #name, test_##suite##_##name); \
  static void test_##suite##_##name()

#define ASSERT_TRUE(cond) \
  do { \
    if (!(cond)) { \
      std::ostringstream ss; \
      ss << __FILE__ << ":" << __LINE__ << ": ASSERT_TRUE failed: " #cond; \
      throw ::nirq::test::TestFailure(ss.str()); \
    } \
  } while (0)

#define ASSERT_FALSE(cond) \
  do { \
    if (cond) { \
      std::ostringstream ss; \
      ss << __FILE__ << ":" << __LINE__ << ": ASSERT_FALSE failed: " #cond; \
      throw ::nirq::test::TestFailure(ss.str()); \
    } \
  } while (0)

#define ASSERT_EQ(a, b) \
  do { \
    const auto& nirq_lhs = (a); \
    const auto& nirq_rhs = (b); \
    if (!(nirq_lhs == nirq_rhs)) { \
      std::ostringstream ss; \
      ss << __FILE__ << ":" << __LINE__ << ": ASSERT_EQ failed: " #a " == " #b " ("; \
      ::nirq::test::format_value(ss, nirq_lhs); \
      ss << " != "; \
      ::nirq::test::format_value(ss, nirq_rhs); \
      ss << ")"; \
      throw ::nirq::test::TestFailure(ss.str()); \
    } \
  } while (0)

#define ASSERT_NE(a, b) \
  do { \
    const auto& nirq_lhs = (a); \
    const auto& nirq_rhs = (b); \
    if (nirq_lhs == nirq_rhs) { \
      std::ostringstream ss; \
      ss << __FILE__ << ":" << __LINE__ << ": ASSERT_NE failed: " #a " != " #b " ("; \
      ::nirq::test::format_value(ss, nirq_lhs); \
      ss << " == "; \
      ::nirq::test::format_value(ss, nirq_rhs); \
      ss << ")"; \
      throw ::nirq::test::TestFailure(ss.str()); \
    } \
  } while (0)

#define EXPECT_TRUE ASSERT_TRUE
#define EXPECT_FALSE ASSERT_FALSE
#define EXPECT_EQ ASSERT_EQ
#define EXPECT_NE ASSERT_NE

#define EXPECT_FATAL(...)                                                   \
  do {                                                                      \
    ::nirq::test::expect_fatal([&]() { __VA_ARGS__; }, __LINE__);           \
  } while (0)

}  // namespace nirq::test
