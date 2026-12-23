// Runtime concurrency benchmark for Project Nirqoba's C ABI.
//
// Exercises the synchronization, atomic, future, cancellation and thread
// primitives through the public runtime library only. Every metric is reported
// in nanoseconds per operation (or per round trip / rendezvous where noted) so
// two runtime library builds can be compared directly.
//
// Output format: one `name value` pair per line, followed by `checksum` and
// `benchmark_done`. The runner requires identical checksums on both sides.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>

#include "nirqoba/runtime/atomic.h"
#include "nirqoba/runtime/cancel.h"
#include "nirqoba/runtime/future.h"
#include "nirqoba/runtime/io.h"
#include "nirqoba/runtime/sync.h"
#include "nirqoba/runtime/thread.h"

namespace {

using Clock = std::chrono::steady_clock;

uint64_t g_checksum = 0;

void record(const char* name, double ns_per_op, uint64_t check) {
  g_checksum = (g_checksum * 1099511628211ull) ^ check;
  std::printf("%s %.4f\n", name, ns_per_op);
}

double elapsed_ns(Clock::time_point start) {
  return static_cast<double>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start)
          .count());
}

void wait_ready(const std::atomic<bool>& ready) {
  while (!ready.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

// ---- Synchronization primitives -----------------------------------------

void bench_mutex_lifecycle() {
  constexpr int64_t kOps = 50000;
  uint64_t sink = 0;
  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    void* mutex = nrq_mutex_create();
    sink += static_cast<uint64_t>(reinterpret_cast<uintptr_t>(mutex) != 0) + static_cast<uint64_t>(i);
    nrq_mutex_destroy(mutex);
  }
  double ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("mutex.create_destroy", ns, sink);
}

void bench_mutex_uncontended() {
  constexpr int64_t kOps = 1000000;
  void* mutex = nrq_mutex_create();
  uint64_t sink = 0;
  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    nrq_mutex_lock(mutex);
    sink += static_cast<uint64_t>(nrq_mutex_is_locked(mutex));
    nrq_mutex_unlock(mutex);
  }
  double ns = elapsed_ns(start) / static_cast<double>(kOps);
  nrq_mutex_destroy(mutex);
  record("mutex.lock_unlock", ns, sink);
}

void bench_mutex_contended() {
  constexpr int64_t kPerThread = 20000;
  void* mutex = nrq_mutex_create();
  std::atomic<bool> ready{false};
  std::atomic<bool> go{false};
  std::atomic<uint64_t> sink{0};
  std::thread worker([&] {
    ready.store(true, std::memory_order_release);
    while (!go.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    uint64_t local = 0;
    for (int64_t i = 0; i < kPerThread; ++i) {
      nrq_mutex_lock(mutex);
      local += 1;
      nrq_mutex_unlock(mutex);
    }
    sink.fetch_add(local, std::memory_order_relaxed);
  });
  wait_ready(ready);
  auto start = Clock::now();
  go.store(true, std::memory_order_release);
  uint64_t local = 0;
  for (int64_t i = 0; i < kPerThread; ++i) {
    nrq_mutex_lock(mutex);
    local += 1;
    nrq_mutex_unlock(mutex);
  }
  sink.fetch_add(local, std::memory_order_relaxed);
  worker.join();
  double ns = elapsed_ns(start) / static_cast<double>(kPerThread * 2);
  nrq_mutex_destroy(mutex);
  record("mutex.contended_two_threads", ns, sink.load(std::memory_order_relaxed));
}

void bench_rwlock_uncontended() {
  constexpr int64_t kOps = 1000000;
  void* rwlock = nrq_rwlock_create();
  uint64_t sink = 0;
  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    nrq_rwlock_read_lock(rwlock);
    nrq_rwlock_read_unlock(rwlock);
    sink += static_cast<uint64_t>(i);
  }
  double read_ns = elapsed_ns(start) / static_cast<double>(kOps);
  nrq_rwlock_destroy(rwlock);
  record("rwlock.read_lock_unlock", read_ns, sink);

  rwlock = nrq_rwlock_create();
  sink = 0;
  start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    nrq_rwlock_write_lock(rwlock);
    nrq_rwlock_write_unlock(rwlock);
    sink += static_cast<uint64_t>(i);
  }
  double write_ns = elapsed_ns(start) / static_cast<double>(kOps);
  nrq_rwlock_destroy(rwlock);
  record("rwlock.write_lock_unlock", write_ns, sink);
}

void bench_condvar_pingpong() {
  constexpr int64_t kRounds = 10000;
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  int turn = 0;
  std::atomic<bool> ready{false};
  std::atomic<uint64_t> sink{0};
  std::thread worker([&] {
    ready.store(true, std::memory_order_release);
    uint64_t local = 0;
    for (int64_t i = 0; i < kRounds; ++i) {
      nrq_mutex_lock(mutex);
      while (turn == 0) {
        nrq_condvar_wait(condvar, mutex);
      }
      turn = 0;
      nrq_condvar_notify_all(condvar);
      nrq_mutex_unlock(mutex);
      local += 1;
    }
    sink.fetch_add(local, std::memory_order_relaxed);
  });
  wait_ready(ready);
  auto start = Clock::now();
  uint64_t local = 0;
  for (int64_t i = 0; i < kRounds; ++i) {
    nrq_mutex_lock(mutex);
    turn = 1;
    nrq_condvar_notify_all(condvar);
    while (turn != 0) {
      nrq_condvar_wait(condvar, mutex);
    }
    nrq_mutex_unlock(mutex);
    local += 1;
  }
  worker.join();
  double ns = elapsed_ns(start) / static_cast<double>(kRounds);
  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
  record("condvar.pingpong_round_trip", ns,
         sink.load(std::memory_order_relaxed) + local);
}

void bench_condvar_notify_variants() {
  // Notification cost with no waiters, plus a single-waiter ping-pong that
  // uses notify_one instead of notify_all.
  constexpr int64_t kOps = 200000;
  void* condvar = nrq_condvar_create();
  uint64_t sink = 0;
  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    nrq_condvar_notify_one(condvar);
    sink += static_cast<uint64_t>(i);
  }
  double notify_one_ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("condvar.notify_one_no_waiters", notify_one_ns, sink);

  sink = 0;
  start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    nrq_condvar_notify_all(condvar);
    sink += static_cast<uint64_t>(i);
  }
  double notify_all_ns = elapsed_ns(start) / static_cast<double>(kOps);
  nrq_condvar_destroy(condvar);
  record("condvar.notify_all_no_waiters", notify_all_ns, sink);

  constexpr int64_t kRounds = 10000;
  void* mutex = nrq_mutex_create();
  void* ping = nrq_condvar_create();
  int turn = 0;
  std::atomic<bool> ready{false};
  std::atomic<uint64_t> worker_sink{0};
  std::thread worker([&] {
    ready.store(true, std::memory_order_release);
    uint64_t local = 0;
    for (int64_t i = 0; i < kRounds; ++i) {
      nrq_mutex_lock(mutex);
      while (turn == 0) {
        nrq_condvar_wait(ping, mutex);
      }
      turn = 0;
      nrq_condvar_notify_one(ping);
      nrq_mutex_unlock(mutex);
      local += 1;
    }
    worker_sink.fetch_add(local, std::memory_order_relaxed);
  });
  wait_ready(ready);
  start = Clock::now();
  uint64_t local = 0;
  for (int64_t i = 0; i < kRounds; ++i) {
    nrq_mutex_lock(mutex);
    turn = 1;
    nrq_condvar_notify_one(ping);
    while (turn != 0) {
      nrq_condvar_wait(ping, mutex);
    }
    nrq_mutex_unlock(mutex);
    local += 1;
  }
  worker.join();
  double pingpong_ns = elapsed_ns(start) / static_cast<double>(kRounds);
  nrq_condvar_destroy(ping);
  nrq_mutex_destroy(mutex);
  record("condvar.notify_one_pingpong_round_trip", pingpong_ns,
         worker_sink.load(std::memory_order_relaxed) + local);
}

void bench_semaphore() {
  constexpr int64_t kOps = 1000000;
  void* sem = nrq_sem_create(1);
  uint64_t sink = 0;
  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    nrq_sem_acquire(sem);
    // A held semaphore with zero remaining permits reports 0 here; this keeps
    // a read-only query inside the timed section without changing state.
    sink += static_cast<uint64_t>(nrq_sem_try_acquire(sem));
    nrq_sem_release(sem);
  }
  double ns = elapsed_ns(start) / static_cast<double>(kOps);
  nrq_sem_destroy(sem);
  record("semaphore.acquire_release", ns, sink);

  constexpr int64_t kRounds = 10000;
  void* to_worker = nrq_sem_create(0);
  void* to_main = nrq_sem_create(0);
  std::atomic<bool> ready{false};
  std::atomic<uint64_t> counter{0};
  std::thread worker([&] {
    ready.store(true, std::memory_order_release);
    uint64_t local = 0;
    for (int64_t i = 0; i < kRounds; ++i) {
      nrq_sem_acquire(to_worker);
      local += 1;
      nrq_sem_release(to_main);
    }
    counter.fetch_add(local, std::memory_order_relaxed);
  });
  wait_ready(ready);
  start = Clock::now();
  uint64_t local = 0;
  for (int64_t i = 0; i < kRounds; ++i) {
    nrq_sem_release(to_worker);
    nrq_sem_acquire(to_main);
    local += 1;
  }
  worker.join();
  ns = elapsed_ns(start) / static_cast<double>(kRounds);
  nrq_sem_destroy(to_worker);
  nrq_sem_destroy(to_main);
  record("semaphore.pingpong_round_trip", ns,
         counter.load(std::memory_order_relaxed) + local);
}

void bench_barrier() {
  constexpr int64_t kRounds = 10000;
  void* barrier = nrq_barrier_create(2);
  std::atomic<bool> ready{false};
  std::atomic<uint64_t> sink{0};
  std::thread worker([&] {
    ready.store(true, std::memory_order_release);
    uint64_t local = 0;
    for (int64_t i = 0; i < kRounds; ++i) {
      local += static_cast<uint64_t>(nrq_barrier_wait(barrier));
    }
    sink.fetch_add(local, std::memory_order_relaxed);
  });
  wait_ready(ready);
  auto start = Clock::now();
  uint64_t local = 0;
  for (int64_t i = 0; i < kRounds; ++i) {
    local += static_cast<uint64_t>(nrq_barrier_wait(barrier));
  }
  worker.join();
  double ns = elapsed_ns(start) / static_cast<double>(kRounds);
  nrq_barrier_destroy(barrier);
  record("barrier.two_threads_rendezvous", ns,
         sink.load(std::memory_order_relaxed) + local);
}

void bench_once() {
  constexpr int64_t kOps = 50000;
  uint64_t sink = 0;
  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    void* once = nrq_once_create();
    sink += static_cast<uint64_t>(nrq_once_enter(once));
    nrq_once_finish(once);
    sink += static_cast<uint64_t>(nrq_once_is_done(once));
    nrq_once_destroy(once);
  }
  double ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("once.enter_finish_destroy", ns, sink);
}

// ---- Atomics -------------------------------------------------------------

void bench_atomics() {
  alignas(8) uint64_t slot = 0;
  constexpr int64_t kOps = 5000000;
  uint64_t sink = 0;

  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    sink += nrq_atomic_load(&slot, 8, NRQ_ATOMIC_RELAXED);
    nrq_atomic_store(&slot, 8, static_cast<uint64_t>(i), NRQ_ATOMIC_RELAXED);
  }
  double load_store_ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("atomic.load_store_relaxed", load_store_ns, sink);

  start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    sink += nrq_atomic_fetch_add(&slot, 8, 1, NRQ_ATOMIC_RELAXED);
  }
  double fetch_add_ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("atomic.fetch_add_relaxed", fetch_add_ns, sink);

  slot = 0;
  start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    uint64_t previous = nrq_atomic_compare_exchange(
        &slot, 8, static_cast<uint64_t>(i), static_cast<uint64_t>(i + 1),
        NRQ_ATOMIC_SEQ_CST, NRQ_ATOMIC_RELAXED);
    sink += static_cast<uint64_t>(previous != static_cast<uint64_t>(i));
  }
  double cas_ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("atomic.compare_exchange_seq_cst", cas_ns, sink);

  start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    nrq_atomic_store(&slot, 8, static_cast<uint64_t>(i), NRQ_ATOMIC_RELEASE);
    sink += nrq_atomic_load(&slot, 8, NRQ_ATOMIC_ACQUIRE);
  }
  double acq_rel_ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("atomic.release_acquire_pair", acq_rel_ns, sink);
}

// ---- Futures and cancellation -------------------------------------------

void count_continuation(int64_t value) {
  static std::atomic<uint64_t> runs{0};
  runs.fetch_add(1, std::memory_order_relaxed);
  (void)value;
}

void bench_futures() {
  constexpr int64_t kOps = 50000;
  uint64_t sink = 0;

  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    void* future = nrq_future_create();
    sink += static_cast<uint64_t>(nrq_future_complete(future, i));
    sink += static_cast<uint64_t>(nrq_future_is_ready(future));
    sink += static_cast<uint64_t>(nrq_future_get(future) == i);
    nrq_future_destroy(future);
  }
  double ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("future.create_complete_destroy", ns, sink);

  start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    void* future = nrq_future_create();
    sink += static_cast<uint64_t>(nrq_future_then(future, count_continuation));
    sink += static_cast<uint64_t>(nrq_future_complete(future, i));
    nrq_future_destroy(future);
  }
  double then_ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("future.create_then_complete_destroy", then_ns, sink);
}

void bench_cancel() {
  constexpr int64_t kOps = 50000;
  uint64_t sink = 0;
  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    void* token = nrq_cancel_token_create();
    sink += static_cast<uint64_t>(nrq_cancel_token_is_cancelled(token));
    sink += static_cast<uint64_t>(nrq_cancel_token_cancel(token));
    sink += static_cast<uint64_t>(nrq_cancel_token_is_cancelled(token));
    nrq_cancel_token_destroy(token);
  }
  double ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("cancel.create_cancel_destroy", ns, sink);
}

// ---- Thread lifecycle ----------------------------------------------------

std::atomic<uint64_t> g_thread_counter{0};

void thread_entry(void*) {
  g_thread_counter.fetch_add(1, std::memory_order_relaxed);
}

void bench_thread_spawn_join() {
  constexpr int64_t kOps = 1000;
  g_thread_counter.store(0, std::memory_order_relaxed);
  auto start = Clock::now();
  for (int64_t i = 0; i < kOps; ++i) {
    void* handle = nrq_thread_spawn(thread_entry, nullptr);
    nrq_thread_join(handle);
  }
  double ns = elapsed_ns(start) / static_cast<double>(kOps);
  record("thread.spawn_join", ns,
         g_thread_counter.load(std::memory_order_relaxed));
}

}  // namespace

int main() {
  nrq_runtime_init();

  bench_mutex_lifecycle();
  bench_mutex_uncontended();
  bench_mutex_contended();
  bench_rwlock_uncontended();
  bench_condvar_pingpong();
  bench_condvar_notify_variants();
  bench_semaphore();
  bench_barrier();
  bench_once();
  bench_atomics();
  bench_futures();
  bench_cancel();
  bench_thread_spawn_join();

  nrq_runtime_shutdown();
  std::printf("checksum %llu\n",
              static_cast<unsigned long long>(g_checksum));
  std::printf("benchmark_done\n");
  return 0;
}
