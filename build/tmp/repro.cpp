#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

#include "nirqoba/runtime/gc.h"

static void minor_sequence() {
  std::printf("minor: start live=%llu\n",
              (unsigned long long)nrq_gc_get_live_objects());
  std::fflush(stdout);
  nrq_gc_disable();
  nrq_gc_set_generational(1);
  nrq_gc_collect();
  const uint64_t baseline = nrq_gc_get_live_objects();

  void* old_garbage = nrq_gc_allocate(64, nullptr);
  void* old_root = nrq_gc_allocate(64, nullptr);
  nrq_gc_root_register(&old_root);
  nrq_gc_root_register(&old_garbage);
  nrq_gc_collect();
  std::printf("minor: promoted live=%llu\n",
              (unsigned long long)nrq_gc_get_live_objects());
  std::fflush(stdout);
  nrq_gc_root_unregister(&old_garbage);
  old_garbage = nullptr;

  void* young_root = nrq_gc_allocate(64, nullptr);
  void* young_garbage = nrq_gc_allocate(64, nullptr);
  nrq_gc_root_register(&young_root);
  nrq_gc_collect_minor();
  std::printf("minor: after minor live=%llu\n",
              (unsigned long long)nrq_gc_get_live_objects());
  std::fflush(stdout);
  nrq_gc_collect();
  std::printf("minor: after major live=%llu\n",
              (unsigned long long)nrq_gc_get_live_objects());
  std::fflush(stdout);
  nrq_gc_root_unregister(&old_root);
  nrq_gc_root_unregister(&young_root);
  old_root = nullptr;
  young_root = nullptr;
  nrq_gc_collect();
  nrq_gc_set_generational(0);
  std::printf("minor: done live=%llu baseline=%llu\n",
              (unsigned long long)nrq_gc_get_live_objects(),
              (unsigned long long)baseline);
  std::fflush(stdout);
}

static void concurrent_sequence() {
  std::printf("concurrent: start\n");
  std::fflush(stdout);
  nrq_gc_disable();
  nrq_gc_collect();
  nrq_gc_mutator_enter();
  std::atomic<int> progress{0};
  std::vector<std::thread> workers;
  for (int t = 0; t < 3; ++t) {
    workers.emplace_back([&, t] {
      nrq_gc_mutator_enter();
      for (int i = 0; i < 20; ++i) {
        (void)nrq_gc_allocate(64, nullptr);
        nrq_gc_collect();
        progress.fetch_add(1, std::memory_order_relaxed);
        std::printf("w%d i%d\n", t, i);
        std::fflush(stdout);
      }
      nrq_gc_mutator_leave();
    });
  }
  for (int i = 0; i < 20; ++i) {
    (void)nrq_gc_allocate(64, nullptr);
    nrq_gc_collect();
    progress.fetch_add(1, std::memory_order_relaxed);
    std::printf("main i%d\n", i);
    std::fflush(stdout);
  }
  nrq_gc_mutator_leave();
  for (auto& w : workers) w.join();
  std::printf("concurrent: joined progress=%d\n",
              progress.load(std::memory_order_relaxed));
  std::fflush(stdout);
  nrq_gc_collect();
}

int main() {
  std::printf("repro begin\n");
  std::fflush(stdout);
  minor_sequence();
  concurrent_sequence();
  std::printf("repro end\n");
  return 0;
}
