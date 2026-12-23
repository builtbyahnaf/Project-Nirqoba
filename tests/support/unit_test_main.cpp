#include "test_harness.h"

#include <cstdlib>
#include <iostream>
#include <string>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace std;

namespace {
constexpr int kFatalExitCode = 70;
string g_current_test;
bool g_death_child = false;
string g_death_target_test;
int g_death_target_line = 0;
string g_executable_path;

string executable_path(const char* argv0) {
#if defined(_WIN32)
  char buffer[MAX_PATH];
  const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
  if (length > 0 && length < MAX_PATH) return string(buffer, length);
#else
  char buffer[4096];
  const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
  if (length > 0) {
    buffer[length] = '\0';
    return string(buffer);
  }
#endif
  return argv0 != nullptr ? string(argv0) : string();
}

void fail_expect_fatal(const string& message) {
  throw ::nirq::test::TestFailure(message);
}

int run_death_child(const string& test_name, int line) {
  const string line_text = to_string(line);
#if defined(_WIN32)
  string command_line = "\"" + g_executable_path + "\" --death-child \"" +
                        test_name + "\" " + line_text;
  STARTUPINFOA startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!CreateProcessA(g_executable_path.c_str(), command_line.data(), nullptr,
                      nullptr, TRUE, 0, nullptr, nullptr, &startup,
                      &process)) {
    fail_expect_fatal("EXPECT_FATAL could not spawn child process for " +
                      test_name);
  }
  WaitForSingleObject(process.hProcess, INFINITE);
  DWORD exit_code = 0;
  GetExitCodeProcess(process.hProcess, &exit_code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return static_cast<int>(exit_code);
#else
  const string command = "\"" + g_executable_path + "\" --death-child \"" +
                         test_name + "\" " + line_text;
  const int status = std::system(command.c_str());
  if (status < 0 || !WIFEXITED(status)) return -1;
  return WEXITSTATUS(status);
#endif
}
}  // namespace

namespace nirq::test {

void expect_fatal(const function<void()>& action, int line) {
  if (g_death_child) {
    if (g_death_target_line != line) return;
    action();
    // A child that reaches the end of the fatal statement without terminating
    // fails the parent's exit-code check below.
    std::_Exit(0);
  }
  if (g_current_test.empty()) {
    fail_expect_fatal("EXPECT_FATAL used outside a running test");
  }
  const int rc = run_death_child(g_current_test, line);
  if (rc != kFatalExitCode) {
    fail_expect_fatal("EXPECT_FATAL expected exit code 70 from a child running " +
                      g_current_test + " at line " + to_string(line) +
                      ", got " + to_string(rc));
  }
}

}  // namespace nirq::test

int main(int argc, char* argv[]) {
  g_executable_path = executable_path(argc > 0 ? argv[0] : nullptr);
  std::string filter;
  if (argc >= 4 && std::string(argv[1]) == "--death-child") {
    g_death_child = true;
    g_death_target_test = argv[2];
    g_death_target_line = std::atoi(argv[3]);
    filter = g_death_target_test;
  } else if (argc > 1) {
    filter = argv[1];
  }

  const auto& tests = nirq::test::TestRegistry::instance().tests();
  int selected = 0;
  int passed = 0;
  int failed = 0;

  if (!g_death_child) {
    std::cout << "[==========] Running " << tests.size() << " unit tests.\n";
  }

  for (const auto& t : tests) {
    std::string full_name = t.suite + "." + t.name;
    if (g_death_child) {
      if (full_name != g_death_target_test) continue;
    } else if (!filter.empty() &&
               full_name.find(filter) == std::string::npos &&
               t.name.find(filter) == std::string::npos) {
      continue;
    }
    ++selected;
    g_current_test = full_name;
    if (!g_death_child) {
      std::cout << "[ RUN      ] " << t.suite << "." << t.name << std::endl;
    }
    try {
      t.func();
      if (!g_death_child) {
        std::cout << "[       OK ] " << t.suite << "." << t.name << std::endl;
      }
      ++passed;
    } catch (const nirq::test::TestFailure& ex) {
      std::cerr << "[  FAILED  ] " << t.suite << "." << t.name << std::endl
                << "  " << ex.what() << std::endl;
      ++failed;
    } catch (const std::exception& ex) {
      std::cerr << "[  FAILED  ] " << t.suite << "." << t.name << std::endl
                << "  Unexpected exception: " << ex.what() << std::endl;
      ++failed;
    } catch (...) {
      std::cerr << "[  FAILED  ] " << t.suite << "." << t.name << std::endl
                << "  Unknown exception thrown" << std::endl;
      ++failed;
    }
    g_current_test.clear();
  }

  if (g_death_child) return failed == 0 ? 0 : 1;

  std::cout << "[==========] " << selected << " tests ran.\n";
  if (selected == 0) {
    std::cerr << "[  ERROR   ] no unit tests matched";
    if (!filter.empty()) {
      std::cerr << " filter '" << filter << "'";
    }
    std::cerr << ".\n";
    return 1;
  }
  std::cout << "[  PASSED  ] " << passed << " tests.\n";
  if (failed > 0) {
    std::cerr << "[  FAILED  ] " << failed << " tests.\n";
    return 1;
  }
  return 0;
}
