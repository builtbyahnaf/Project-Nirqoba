#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

#include "nirqoba/runtime/gc.h"
#include "nirqoba/runtime/io.h"
#include "nirqoba/runtime/thread.h"

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" void nrq_debug_set_thread_construction_hook(void (*hook)(void));
#endif

namespace {

struct ThreadJob {
  std::atomic<int64_t> value;
  std::atomic<int64_t> observed_id;
  std::atomic<int64_t> allocated_bytes;
};

void record_job(void* raw) {
  auto* job = static_cast<ThreadJob*>(raw);
  job->observed_id.store(static_cast<int64_t>(nrq_thread_current_id()),
                         std::memory_order_relaxed);
  void* object = nrq_gc_allocate(64, nullptr);
  job->allocated_bytes.store(object != nullptr ? 64 : 0,
                             std::memory_order_relaxed);
  job->value.fetch_add(1, std::memory_order_relaxed);
}

std::atomic<int64_t> g_noarg_runs{0};

void noarg_entry() {
  g_noarg_runs.fetch_add(1, std::memory_order_relaxed);
  nrq_thread_yield();
  g_noarg_runs.fetch_add(1, std::memory_order_relaxed);
}

bool wait_until_finished(void* handle) {
  for (int attempt = 0; attempt < 2000; ++attempt) {
    if (nrq_thread_is_finished(handle) != 0) return true;
    nrq_thread_sleep_ms(1);
  }
  return false;
}

}  // namespace

TEST(ThreadTest, SpawnJoinRunsEntryAndRetiresHandle) {
  const int64_t baseline = nrq_thread_live_count();
  ThreadJob job{};
  job.value.store(0);
  job.observed_id.store(0);
  job.allocated_bytes.store(0);

  void* handle = nrq_thread_spawn(&record_job, &job);
  ASSERT_NE(handle, nullptr);
  ASSERT_EQ(nrq_thread_live_count(), baseline + 1);
  ASSERT_NE(nrq_thread_id(handle), uint64_t{0});
  ASSERT_EQ(nrq_thread_join(handle), int32_t{0});
  ASSERT_EQ(job.value.load(std::memory_order_relaxed), int64_t{1});
  ASSERT_EQ(job.allocated_bytes.load(std::memory_order_relaxed), int64_t{64});
  ASSERT_NE(job.observed_id.load(std::memory_order_relaxed), int64_t{0});
  ASSERT_EQ(nrq_thread_live_count(), baseline);
}

TEST(ThreadTest, NoArgumentEntryRunsAndIsFinishedReportsState) {
  g_noarg_runs.store(0, std::memory_order_relaxed);
  void* handle = nrq_thread_spawn_noarg(&noarg_entry);
  ASSERT_NE(handle, nullptr);
  ASSERT_TRUE(wait_until_finished(handle));
  ASSERT_EQ(nrq_thread_join(handle), int32_t{0});
  ASSERT_EQ(g_noarg_runs.load(std::memory_order_relaxed), int64_t{2});
}

TEST(ThreadTest, DetachedThreadKeepsRunningAndReleasesSlot) {
  const int64_t baseline = nrq_thread_live_count();
  ThreadJob job{};
  job.value.store(0);
  job.observed_id.store(0);
  job.allocated_bytes.store(0);

  void* handle = nrq_thread_spawn(&record_job, &job);
  ASSERT_NE(handle, nullptr);
  ASSERT_EQ(nrq_thread_detach(handle), int32_t{0});
  ASSERT_EQ(nrq_thread_live_count(), baseline);

  for (int attempt = 0; attempt < 2000; ++attempt) {
    if (job.value.load(std::memory_order_relaxed) == 1) break;
    nrq_thread_sleep_ms(1);
  }
  ASSERT_EQ(job.value.load(std::memory_order_relaxed), int64_t{1});
}

TEST(ThreadTest, ThreadIdsAndCurrentIdAreUniqueAndPositive) {
  const uint64_t main_id = nrq_thread_current_id();
  ASSERT_NE(main_id, uint64_t{0});
  ASSERT_EQ(nrq_thread_current_id(), main_id);

  std::vector<void*> handles;
  std::vector<uint64_t> ids;
  for (int i = 0; i < 16; ++i) {
    void* handle = nrq_thread_spawn_noarg(&noarg_entry);
    ASSERT_NE(handle, nullptr);
    ids.push_back(nrq_thread_id(handle));
    handles.push_back(handle);
  }
  for (std::size_t i = 0; i < ids.size(); ++i) {
    ASSERT_NE(ids[i], uint64_t{0});
    ASSERT_NE(ids[i], main_id);
    for (std::size_t j = i + 1; j < ids.size(); ++j) {
      ASSERT_NE(ids[i], ids[j]);
    }
  }
  for (void* handle : handles) ASSERT_EQ(nrq_thread_join(handle), int32_t{0});
}

TEST(ThreadTest, StressManyThreadsIncrementSharedCounter) {
  const int64_t baseline = nrq_thread_live_count();
  std::atomic<int64_t> counter{0};
  struct CountJob {
    std::atomic<int64_t>* counter;
    std::atomic<int64_t> runs;
  };
  std::vector<CountJob> jobs(8);
  for (CountJob& job : jobs) {
    job.counter = &counter;
    job.runs.store(0);
  }
  auto entry = [](void* raw) {
    auto* job = static_cast<CountJob*>(raw);
    for (int i = 0; i < 250; ++i) {
      job->counter->fetch_add(1, std::memory_order_relaxed);
      if ((i % 50) == 0) nrq_thread_yield();
    }
    job->runs.fetch_add(1, std::memory_order_relaxed);
  };
  std::vector<void*> handles;
  for (CountJob& job : jobs) {
    void* handle = nrq_thread_spawn(entry, &job);
    ASSERT_NE(handle, nullptr);
    handles.push_back(handle);
  }
  for (void* handle : handles) ASSERT_EQ(nrq_thread_join(handle), int32_t{0});
  ASSERT_EQ(counter.load(std::memory_order_relaxed), int64_t{8 * 250});
  for (CountJob& job : jobs) {
    ASSERT_EQ(job.runs.load(std::memory_order_relaxed), int64_t{1});
  }
  ASSERT_EQ(nrq_thread_live_count(), baseline);
}

namespace {
struct LiveObservation {
  std::atomic<int64_t> observed{-1};
  std::atomic<bool> done{false};
};

void observe_live_count(void* raw) {
  auto* observation = static_cast<LiveObservation*>(raw);
  // The entry must be counted while its handle is live, before join retires
  // it; the test waits for `done` before calling join.
  observation->observed.store(nrq_thread_live_count(), std::memory_order_release);
  observation->done.store(true, std::memory_order_release);
}

void wait_for_observation(const LiveObservation& observation) {
  while (!observation.done.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

std::atomic<int64_t> g_race_runs{0};

void short_entry(void*) {
  g_race_runs.fetch_add(1, std::memory_order_relaxed);
  nrq_thread_yield();
}
}  // namespace

TEST(ThreadTest, RepeatedSpawnJoinStressRetiresEveryHandle) {
  const int64_t baseline = nrq_thread_live_count();
  constexpr int kRounds = 8;
  constexpr int kThreads = 32;
  g_race_runs.store(0, std::memory_order_relaxed);
  for (int round = 0; round < kRounds; ++round) {
    std::vector<void*> handles;
    handles.reserve(kThreads);
    for (int i = 0; i < kThreads; ++i) {
      void* handle = nrq_thread_spawn(&short_entry, nullptr);
      ASSERT_NE(handle, nullptr);
      handles.push_back(handle);
    }
    for (void* handle : handles) {
      ASSERT_EQ(nrq_thread_join(handle), int32_t{0});
    }
    ASSERT_EQ(g_race_runs.load(std::memory_order_relaxed),
              int64_t{(round + 1) * kThreads});
    ASSERT_EQ(nrq_thread_live_count(), baseline);
  }
}

TEST(ThreadTest, EntryObservesItselfInLiveCount) {
  const int64_t baseline = nrq_thread_live_count();
  for (int round = 0; round < 32; ++round) {
    LiveObservation observation;
    void* handle = nrq_thread_spawn(&observe_live_count, &observation);
    ASSERT_NE(handle, nullptr);
    ASSERT_EQ(nrq_thread_live_count(), baseline + 1);
    wait_for_observation(observation);
    ASSERT_EQ(observation.observed.load(std::memory_order_acquire),
              baseline + 1);
    ASSERT_EQ(nrq_thread_join(handle), int32_t{0});
  }
  ASSERT_EQ(nrq_thread_live_count(), baseline);
}

TEST(ThreadTest, SpawnWorksAfterRuntimeShutdown) {
  const int64_t baseline = nrq_thread_live_count();
  nrq_runtime_shutdown();
  LiveObservation observation;
  void* handle = nrq_thread_spawn(&observe_live_count, &observation);
  ASSERT_NE(handle, nullptr);
  ASSERT_EQ(nrq_thread_live_count(), baseline + 1);
  wait_for_observation(observation);
  ASSERT_EQ(observation.observed.load(std::memory_order_acquire),
            baseline + 1);
  ASSERT_EQ(nrq_thread_join(handle), int32_t{0});
  ASSERT_EQ(nrq_thread_live_count(), baseline);
}

TEST(ThreadTest, ConcurrentSpawnAndShutdownKeepLiveCountBalanced) {
  const int64_t baseline = nrq_thread_live_count();
  g_race_runs.store(0, std::memory_order_relaxed);
  void* warm = nrq_thread_spawn(&short_entry, nullptr);
  ASSERT_NE(warm, nullptr);
  ASSERT_EQ(nrq_thread_join(warm), int32_t{0});
  std::atomic<bool> stop{false};
  std::thread spawner([&] {
    while (!stop.load(std::memory_order_acquire)) {
      // Handles are deliberately not joined: a shutdown may retire a live
      // handle first, and calling join on it afterwards would be fatal.
      (void)nrq_thread_spawn(&short_entry, nullptr);
    }
  });
  for (int cycle = 0; cycle < 40; ++cycle) {
    nrq_runtime_shutdown();
  }
  stop.store(true, std::memory_order_release);
  spawner.join();
  // Retire anything registered after the last in-loop shutdown.
  nrq_runtime_shutdown();
  ASSERT_TRUE(g_race_runs.load(std::memory_order_relaxed) > 0);
  ASSERT_EQ(nrq_thread_live_count(), baseline);
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
namespace {
std::atomic<bool> g_construction_entered{false};
std::atomic<bool> g_construction_release{false};
std::atomic<int64_t> g_construction_runs{0};

void hold_thread_construction() {
  g_construction_entered.store(true, std::memory_order_release);
  while (!g_construction_release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

void count_construction_entry(void*) {
  g_construction_runs.fetch_add(1, std::memory_order_relaxed);
}
}  // namespace
#endif

TEST(ThreadTest, ShutdownWaitsForThreadConstructionInSpawnWindow) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_runtime_shutdown();
  const int64_t baseline = nrq_thread_live_count();
  g_construction_entered.store(false, std::memory_order_relaxed);
  g_construction_release.store(false, std::memory_order_relaxed);
  g_construction_runs.store(0, std::memory_order_relaxed);

  nrq_debug_set_thread_construction_hook(&hold_thread_construction);
  void* handle = nullptr;
  std::thread spawner([&] {
    handle = nrq_thread_spawn(&count_construction_entry, nullptr);
  });
  while (!g_construction_entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }

  std::atomic<bool> shutdown_done{false};
  std::thread shutdown_thread([&] {
    nrq_runtime_shutdown();
    shutdown_done.store(true, std::memory_order_release);
  });
  // Shutdown must wait for the registered slot to finish constructing its OS
  // thread, then join that thread, rather than draining an empty thread object
  // and letting the OS thread start after shutdown has returned.
  for (int i = 0; i < 200 && !shutdown_done.load(std::memory_order_acquire);
       ++i) {
    nrq_thread_sleep_ms(1);
  }
  ASSERT_TRUE(!shutdown_done.load(std::memory_order_acquire));

  g_construction_release.store(true, std::memory_order_release);
  spawner.join();
  shutdown_thread.join();
  ASSERT_TRUE(shutdown_done.load(std::memory_order_acquire));
  ASSERT_NE(handle, nullptr);
  ASSERT_EQ(g_construction_runs.load(std::memory_order_relaxed), int64_t{1});
  ASSERT_EQ(nrq_thread_live_count(), baseline);
#endif
}

TEST(ThreadTest, SleepYieldAndHardwareConcurrencyAreUsable) {
  ASSERT_TRUE(nrq_thread_hardware_concurrency() >= 1);
  nrq_thread_sleep_ms(-5);
  nrq_thread_sleep_ms(0);
  nrq_thread_yield();
  const auto start = std::chrono::steady_clock::now();
  nrq_thread_sleep_ms(15);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  ASSERT_TRUE(elapsed >= 10);
}
