// Local diagnostic (not part of the build): allocation from several mutators into
// an already fragmented heap, where every refill has to take a short reclaimed run.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#include <windows.h>
#include <psapi.h>

#include "nirqoba/runtime/gc.h"

int main(int argc, char** argv) {
  const size_t count = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 200000;
  const int thread_count = argc > 2 ? std::atoi(argv[2]) : 4;
  const size_t bytes = 64;
  nrq_gc_mutator_enter();
  nrq_gc_disable();
  nrq_gc_set_threshold(1024 * 1024 * 1024);
  size_t offset = 0;
  void* slot = nullptr;
  nrq_gc_root_register_typed(&slot, sizeof(void*), &offset, 1);
  nrq_gc_collect();

  std::vector<void*> kept;
  kept.reserve(count / 4);
  for (size_t index = 0; index < count; ++index) {
    void* object = nrq_gc_allocate(bytes, nullptr);
    if (!object) return 1;
    if (index % 4 == 0) {
      nrq_gc_pin(object);
      kept.push_back(object);
    }
  }
  nrq_gc_collect();
  const uint64_t refills_before = nrq_gc_tlab_refill_count();

  std::atomic<int> ready{0};
  std::atomic<bool> go{false};
  std::vector<std::thread> workers;
  workers.reserve(static_cast<size_t>(thread_count));
  const size_t per_thread = count / static_cast<size_t>(thread_count);
  for (int thread = 0; thread < thread_count; ++thread) {
    workers.emplace_back([&, thread] {
      nrq_gc_mutator_enter();
      // Give every thread a root so the allocations are not shaped the same way
      // as an unrooted loop.
      size_t local_offset = 0;
      void* local_slot = nullptr;
      nrq_gc_root_register_typed(&local_slot, sizeof(void*), &local_offset, 1);
      ready.fetch_add(1, std::memory_order_release);
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      for (size_t index = 0; index < per_thread; ++index) {
        void* object = nrq_gc_allocate(bytes, nullptr);
        if (object && index % 1024 == 0) local_slot = object;
      }
      nrq_gc_mutator_leave();
      (void)thread;
    });
  }
  while (ready.load(std::memory_order_acquire) != thread_count)
    std::this_thread::yield();
  const auto start = std::chrono::steady_clock::now();
  go.store(true, std::memory_order_release);
  for (auto& worker : workers) worker.join();
  const auto finish = std::chrono::steady_clock::now();
  PROCESS_MEMORY_COUNTERS_EX pmc{};
  pmc.cb = sizeof(pmc);
  GetProcessMemoryInfo(GetCurrentProcess(),
                       reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));
  std::printf("MT_MS %.3f refills=%llu new_refills=%llu pages=%zu commit=%.1f\n",
              std::chrono::duration<double, std::milli>(finish - start).count(),
              static_cast<unsigned long long>(nrq_gc_tlab_refill_count()),
              static_cast<unsigned long long>(nrq_gc_tlab_refill_count() - refills_before),
              nrq_gc_page_count(), pmc.PrivateUsage / (1024.0 * 1024.0));
  for (void* object : kept) nrq_gc_unpin(object);
  nrq_gc_mutator_leave();
  return 0;
}
