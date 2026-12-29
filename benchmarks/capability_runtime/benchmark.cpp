// Reproducible Windows x64 benchmark for NVE S2 runtime capability mediation.
// Build target: nirqoba_capability_runtime_bench
// Run from a writable working directory; the benchmark creates and removes one
// small temporary file and restores no process environment state afterwards
// (it runs in its own process).

#include <windows.h>
#include <malloc.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <thread>
#include <vector>

#include "nirqoba/runtime/capability.h"
#include "nirqoba/runtime/env.h"
#include "nirqoba/runtime/fs_ops.h"

namespace {

std::atomic<unsigned long long> g_cpp_new_calls{0};

struct CapabilityEnvironment {
  CapabilityEnvironment() {
    _putenv_s("NIRQOBA_NVE_CAPABILITIES", "env.read,env.write,fs.read,fs.write");
    _putenv_s("NRQ_CAP_BENCH_VAR", "bench-value");
  }
};

CapabilityEnvironment g_capability_environment;

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point start, Clock::time_point end) {
  return std::chrono::duration<double, std::milli>(end - start).count();
}

struct Sample {
  double ms = 0.0;
  double cycles_per_op = 0.0;
  double cpp_new_per_op = 0.0;
  double io_read_per_op = 0.0;
  double io_write_per_op = 0.0;
  double io_other_per_op = 0.0;
};

template <typename Fn>
Sample measure(Fn operation, int iterations, int runs) {
  volatile long long sink = 0;
  for (int i = 0; i < 1000; ++i) sink += operation();

  std::vector<Sample> samples;
  samples.reserve(static_cast<std::size_t>(runs));
  for (int run = 0; run < runs; ++run) {
    IO_COUNTERS before{};
    IO_COUNTERS after{};
    GetProcessIoCounters(GetCurrentProcess(), &before);
    const unsigned long long new_before = g_cpp_new_calls.load();
    ULONG64 cycles_before = 0;
    ULONG64 cycles_after = 0;
    QueryThreadCycleTime(GetCurrentThread(), &cycles_before);
    const Clock::time_point start = Clock::now();
    for (int i = 0; i < iterations; ++i) sink += operation();
    const Clock::time_point end = Clock::now();
    QueryThreadCycleTime(GetCurrentThread(), &cycles_after);
    const unsigned long long new_after = g_cpp_new_calls.load();
    GetProcessIoCounters(GetCurrentProcess(), &after);

    Sample sample;
    sample.ms = elapsed_ms(start, end);
    sample.cycles_per_op =
        static_cast<double>(cycles_after - cycles_before) / iterations;
    sample.cpp_new_per_op =
        static_cast<double>(new_after - new_before) / iterations;
    sample.io_read_per_op =
        static_cast<double>(after.ReadOperationCount - before.ReadOperationCount) /
        iterations;
    sample.io_write_per_op =
        static_cast<double>(after.WriteOperationCount - before.WriteOperationCount) /
        iterations;
    sample.io_other_per_op =
        static_cast<double>(after.OtherOperationCount - before.OtherOperationCount) /
        iterations;
    samples.push_back(sample);
  }
  (void)sink;

  std::vector<double> times;
  times.reserve(samples.size());
  for (const Sample& sample : samples) times.push_back(sample.ms);
  std::sort(times.begin(), times.end());
  const std::size_t middle = times.size() / 2;
  Sample result = samples[samples.size() / 2];
  result.ms = times.size() % 2 == 0
                  ? (times[middle - 1] + times[middle]) / 2.0
                  : times[middle];
  return result;
}

void report(const char* name, const Sample& sample, int iterations) {
  const double ns_per_op = sample.ms * 1000000.0 / iterations;
  printf(
      "%-28s median_ms=%8.3f ns_per_op=%9.1f cycles_per_op=%9.1f "
      "cpp_new_per_op=%6.3f io_read_per_op=%6.3f io_write_per_op=%6.3f "
      "io_other_per_op=%6.3f\n",
      name, sample.ms, ns_per_op, sample.cycles_per_op, sample.cpp_new_per_op,
      sample.io_read_per_op, sample.io_write_per_op, sample.io_other_per_op);
}

double thread_run_ms(int thread_count, int per_thread, void* handle,
                     const char* name) {
  std::atomic<int> ready{0};
  std::atomic<bool> go{false};
  std::vector<std::thread> workers;
  workers.reserve(static_cast<std::size_t>(thread_count));
  for (int t = 0; t < thread_count; ++t) {
    workers.emplace_back([&]() {
      ready.fetch_add(1);
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      volatile int sink = 0;
      for (int i = 0; i < per_thread; ++i) {
        sink += nrq_cap_env_exists(handle, name);
      }
      (void)sink;
    });
  }
  while (ready.load() != thread_count) std::this_thread::yield();
  const Clock::time_point start = Clock::now();
  go.store(true, std::memory_order_release);
  for (std::thread& worker : workers) worker.join();
  return elapsed_ms(start, Clock::now());
}

}  // namespace

void* operator new(std::size_t size) {
  g_cpp_new_calls.fetch_add(1, std::memory_order_relaxed);
  void* pointer = std::malloc(size == 0 ? 1 : size);
  if (pointer == nullptr) throw std::bad_alloc();
  return pointer;
}

void* operator new[](std::size_t size) {
  return ::operator new(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
  g_cpp_new_calls.fetch_add(1, std::memory_order_relaxed);
  return std::malloc(size == 0 ? 1 : size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
  return ::operator new(size, std::nothrow);
}

void* operator new(std::size_t size, std::align_val_t alignment) {
  g_cpp_new_calls.fetch_add(1, std::memory_order_relaxed);
  void* pointer = _aligned_malloc(size == 0 ? 1 : size,
                                  static_cast<std::size_t>(alignment));
  if (pointer == nullptr) throw std::bad_alloc();
  return pointer;
}

void* operator new[](std::size_t size, std::align_val_t alignment) {
  return ::operator new(size, alignment);
}

void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::align_val_t) noexcept {
  _aligned_free(pointer);
}
void operator delete[](void* pointer, std::align_val_t) noexcept {
  _aligned_free(pointer);
}
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
  _aligned_free(pointer);
}
void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept {
  _aligned_free(pointer);
}

int main() {
  const int env_exists_iterations = 100000;
  const int env_read_iterations = 10000;
  const int fs_read_iterations = 500;
  const int bind_iterations = 2000;
  const int status_iterations = 100000;
  const int runs = 5;

  printf("runtime_supported=%d\n", nrq_cap_runtime_supported());
  if (!nrq_cap_runtime_supported()) return 1;

  const char* var_name = "NRQ_CAP_BENCH_VAR";
  if (nrq_env_set(var_name, "bench-value") != 0) return 2;

  report("env_exists_direct",
         measure([&]() { return nrq_env_has(var_name); },
                 env_exists_iterations, runs),
         env_exists_iterations);

  void* env_handle = nullptr;
  if (nrq_cap_bind("env.exists", var_name, -1, &env_handle) != 0 ||
      nrq_cap_status(env_handle) != 0) {
    return 3;
  }
  report("env_exists_mediated",
         measure([&]() { return nrq_cap_env_exists(env_handle, var_name); },
                 env_exists_iterations, runs),
         env_exists_iterations);
  report("status_mediated",
         measure([&]() { return nrq_cap_status(env_handle); },
                 status_iterations, runs),
         status_iterations);

  report("env_read_direct",
         measure(
             [&]() {
               void* raw_value = nullptr;
               const int32_t status = nrq_env_read(var_name, &raw_value);
               nrq_env_free(raw_value);
               return status;
             },
             env_read_iterations, runs),
         env_read_iterations);

  void* env_read_handle = nullptr;
  if (nrq_cap_bind("env.var", var_name, -1, &env_read_handle) != 0 ||
      nrq_cap_status(env_read_handle) != 0) {
    return 3;
  }
  report("env_read_mediated",
         measure(
             [&]() {
               void* raw_value = nullptr;
               const int32_t status =
                   nrq_cap_env_read(env_read_handle, var_name, &raw_value);
               nrq_env_free(raw_value);
               return status;
             },
             env_read_iterations, runs),
         env_read_iterations);
  nrq_cap_release(env_read_handle);
  nrq_cap_release(env_handle);

  const char* path = "nve_cap_bench_input.txt";
  const char* payload = "capability runtime benchmark payload 0123456789";
  if (nrq_fs_write_atomic(path, payload, static_cast<int64_t>(std::strlen(payload))) != 0) {
    return 4;
  }

  report("fs_read_text_direct",
         measure(
             [&]() {
               void* raw_text = nullptr;
               const int32_t status = nrq_fs_read_text_copy(path, &raw_text);
               nrq_fs_free_bytes(raw_text);
               return status;
             },
             fs_read_iterations, runs),
         fs_read_iterations);

  void* fs_handle = nullptr;
  if (nrq_cap_bind("fs.read_text", path, -1, &fs_handle) != 0 ||
      nrq_cap_status(fs_handle) != 0) {
    return 5;
  }
  report("fs_read_text_mediated",
         measure(
             [&]() {
               void* raw_text = nullptr;
               const int32_t status = nrq_cap_fs_read_text(fs_handle, path, &raw_text);
               nrq_fs_free_bytes(raw_text);
               return status;
             },
             fs_read_iterations, runs),
         fs_read_iterations);
  nrq_cap_release(fs_handle);
  nrq_fs_remove_file(path);

  report("bind_release",
         measure(
             [&]() {
               void* handle = nullptr;
               const int32_t status =
                   nrq_cap_bind("env.exists", var_name, -1, &handle);
               if (handle != nullptr) nrq_cap_release(handle);
               return status;
             },
             bind_iterations, runs),
         bind_iterations);

  void* contention_handle = nullptr;
  if (nrq_cap_bind("env.exists", var_name, -1, &contention_handle) != 0) {
    return 6;
  }
  for (int run = 0; run < runs; ++run) {
    const double one_thread_ms = thread_run_ms(1, 200000, contention_handle, var_name);
    const double four_thread_ms = thread_run_ms(4, 50000, contention_handle, var_name);
    printf("contention_run=%d one_thread_200k_ms=%.3f one_thread_ops_per_s=%.1f "
           "four_thread_200k_ms=%.3f four_thread_ops_per_s=%.1f\n",
           run, one_thread_ms, 200000.0 * 1000.0 / one_thread_ms,
           four_thread_ms, 200000.0 * 1000.0 / four_thread_ms);
  }
  nrq_cap_release(contention_handle);

  void* revoke_handle = nullptr;
  if (nrq_cap_bind("env.exists", var_name, -1, &revoke_handle) != 0) {
    return 7;
  }
  {
    constexpr int kThreads = 4;
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::atomic<unsigned long long> operations{0};
    std::array<Clock::time_point, kThreads> observed{};
    std::vector<std::thread> workers;
    workers.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
      workers.emplace_back([&, t]() {
        ready.fetch_add(1);
        while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
        for (;;) {
          if (nrq_cap_env_exists(revoke_handle, var_name) != 1) break;
          operations.fetch_add(1, std::memory_order_relaxed);
        }
        observed[static_cast<std::size_t>(t)] = Clock::now();
      });
    }
    while (ready.load() != kThreads) std::this_thread::yield();
    go.store(true, std::memory_order_release);
    Sleep(5);
    const unsigned long long ops_before = operations.load();
    const Clock::time_point revoke_start = Clock::now();
    const int32_t revoke_status = nrq_cap_revoke(revoke_handle);
    const Clock::time_point revoke_end = Clock::now();
    for (std::thread& worker : workers) worker.join();
    double worst_observe_ms = 0.0;
    for (const Clock::time_point seen : observed) {
      worst_observe_ms =
          std::max(worst_observe_ms, elapsed_ms(revoke_start, seen));
    }
    printf("revocation revoke_status=%d revoke_call_us=%.1f "
           "worst_observe_ms=%.3f ops_before_revoke=%llu total_ops=%llu\n",
           revoke_status, elapsed_ms(revoke_start, revoke_end) * 1000.0,
           worst_observe_ms, ops_before, operations.load());
  }
  nrq_cap_release(revoke_handle);
  nrq_env_remove(var_name);
  printf("cpp_new_calls_total=%llu\n", g_cpp_new_calls.load());
  return 0;
}
