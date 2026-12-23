#include "test_harness.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include "win32_errors_linux.h"
#include <unistd.h>
#endif

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/env.h"

using namespace std;

namespace {

long current_process_id() {
#if defined(_WIN32)
  return static_cast<long>(GetCurrentProcessId());
#else
  return static_cast<long>(::getpid());
#endif
}

string unique_name(const char* suffix) {
  return string("NRQ_UNIT_ENV_") + suffix + "_" +
         std::to_string(current_process_id());
}

}  // namespace

TEST(EnvRuntimeTest, MissingVariablesReturnError203) {
  const string name = unique_name("MISSING");
  ASSERT_EQ(nrq_env_has(name.c_str()), int32_t{0});
  void* value = nullptr;
  ASSERT_EQ(nrq_env_read(name.c_str(), &value),
            static_cast<int32_t>(ERROR_ENVVAR_NOT_FOUND));
  ASSERT_EQ(value, nullptr);
  ASSERT_EQ(nrq_env_remove(name.c_str()),
            static_cast<int32_t>(ERROR_ENVVAR_NOT_FOUND));
}

TEST(EnvRuntimeTest, SetReadAndRemoveRoundTrip) {
  const string name = unique_name("ROUNDTRIP");
  ASSERT_EQ(nrq_env_set(name.c_str(), "hello-env"), int32_t{0});
  ASSERT_EQ(nrq_env_has(name.c_str()), int32_t{1});

  void* raw = nullptr;
  ASSERT_EQ(nrq_env_read(name.c_str(), &raw), int32_t{0});
  ASSERT_NE(raw, nullptr);
  ASSERT_EQ(string(nrq_env_cstr_view(raw)), string("hello-env"));
  nrq_env_free(raw);

  ASSERT_EQ(nrq_env_remove(name.c_str()), int32_t{0});
  ASSERT_EQ(nrq_env_has(name.c_str()), int32_t{0});
  ASSERT_EQ(nrq_env_remove(name.c_str()),
            static_cast<int32_t>(ERROR_ENVVAR_NOT_FOUND));
}

TEST(EnvRuntimeTest, EmptyValueIsDefinedAndDistinctFromMissing) {
  const string name = unique_name("EMPTY");
  ASSERT_EQ(nrq_env_set(name.c_str(), ""), int32_t{0});
  ASSERT_EQ(nrq_env_has(name.c_str()), int32_t{1});
  void* raw = nullptr;
  ASSERT_EQ(nrq_env_read(name.c_str(), &raw), int32_t{0});
  ASSERT_NE(raw, nullptr);
  ASSERT_EQ(string(nrq_env_cstr_view(raw)), string(""));
  nrq_env_free(raw);
  ASSERT_EQ(nrq_env_remove(name.c_str()), int32_t{0});
}

TEST(EnvRuntimeTest, UnicodeValuesRoundTripLosslessly) {
  const string name = unique_name("UNICODE");
  const string value = "caf\xC3\xA9-\xE6\x97\xA5\xE6\x9C\xAC-\xF0\x9F\x9A\x80";
  ASSERT_EQ(nrq_env_set(name.c_str(), value.c_str()), int32_t{0});
  void* raw = nullptr;
  ASSERT_EQ(nrq_env_read(name.c_str(), &raw), int32_t{0});
  ASSERT_NE(raw, nullptr);
  ASSERT_EQ(string(nrq_env_cstr_view(raw)), value);
  nrq_env_free(raw);
  ASSERT_EQ(nrq_env_remove(name.c_str()), int32_t{0});
}

TEST(EnvRuntimeTest, InvalidNamesAreRejected) {
  ASSERT_EQ(nrq_env_set("", "v"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_env_set("BAD=NAME", "v"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  void* raw = nullptr;
  ASSERT_EQ(nrq_env_read(nullptr, &raw),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_env_read("BAD=NAME", &raw),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
}

TEST(EnvRuntimeTest, EnumerationIncludesSetVariablesInSortedOrder) {
  const string name = unique_name("LISTED");
  ASSERT_EQ(nrq_env_set(name.c_str(), "listed-value"), int32_t{0});

  void* list = nrq_env_list_open();
  ASSERT_NE(list, nullptr);
  const int64_t count = nrq_env_list_count(list);
  ASSERT_TRUE(count > 0);

  bool found = false;
  string previous;
  for (int64_t i = 0; i < count; ++i) {
    const string entry_name = nrq_env_list_name(list, i);
    ASSERT_TRUE(!entry_name.empty());
    ASSERT_TRUE(entry_name[0] != '=');
    ASSERT_TRUE(previous <= entry_name);
    previous = entry_name;
    if (entry_name == name) {
      ASSERT_EQ(string(nrq_env_list_value(list, i)), string("listed-value"));
      found = true;
    }
  }
  ASSERT_TRUE(found);
  ASSERT_EQ(string(nrq_env_list_name(list, count)), string(""));
  ASSERT_EQ(string(nrq_env_list_value(list, -1)), string(""));
  nrq_env_list_free(list);

  ASSERT_EQ(nrq_env_remove(name.c_str()), int32_t{0});
}

#if !defined(_WIN32)
TEST(EnvRuntimeTest, ConcurrentEnvironmentOperationsRemainConsistent) {
  constexpr int kThreads = 4;
  constexpr int kIterations = 100;
  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  for (int thread_index = 0; thread_index < kThreads; ++thread_index) {
    workers.emplace_back([thread_index, &failures] {
      for (int iteration = 0; iteration < kIterations; ++iteration) {
        const string name = "NRQ_UNIT_ENV_CONC_" +
                            std::to_string(thread_index) + "_" +
                            std::to_string(iteration);
        const string value = name + "_value";
        if (nrq_env_set(name.c_str(), value.c_str()) != 0) {
          ++failures;
          continue;
        }
        void* raw = nullptr;
        if (nrq_env_read(name.c_str(), &raw) != 0 || raw == nullptr) {
          ++failures;
          if (raw != nullptr) nrq_env_free(raw);
          continue;
        }
        const string observed(nrq_env_cstr_view(raw));
        nrq_env_free(raw);
        if (observed != value) ++failures;

        if (iteration % 10 == 0) {
          void* list = nrq_env_list_open();
          if (list == nullptr) ++failures;
          else nrq_env_list_free(list);
        }

        if (nrq_env_remove(name.c_str()) != 0) ++failures;
        raw = nullptr;
        const int32_t after_remove = nrq_env_read(name.c_str(), &raw);
        if (after_remove != static_cast<int32_t>(ERROR_ENVVAR_NOT_FOUND)) {
          ++failures;
        }
        if (raw != nullptr) nrq_env_free(raw);
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(failures.load(), 0);
}
#endif
