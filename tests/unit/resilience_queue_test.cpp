#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/audit.h"
#include "nirqoba/runtime/cancel.h"
#include "nirqoba/runtime/resilience.h"

namespace {

struct QueueStats {
  uint32_t size = 0;
  uint32_t capacity = 0;
  uint64_t pushed = 0;
  uint64_t popped = 0;
  uint64_t rejected = 0;
};

QueueStats queue_stats(void* queue) {
  QueueStats stats;
  EXPECT_EQ(nrq_resilience_queue_status(
                queue, &stats.size, &stats.capacity, &stats.pushed,
                &stats.popped, &stats.rejected),
            int32_t{0});
  return stats;
}

struct AuditScratch {
  std::string dir;
  AuditScratch() {
    dir = (std::filesystem::temp_directory_path() /
           ("nrq_res_queue_" + std::to_string(std::rand()) + "_" +
            std::to_string(std::chrono::steady_clock::now()
                               .time_since_epoch()
                               .count())))
              .string();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
  }
  ~AuditScratch() {
    nrq_audit_shutdown();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
  }
  std::string log() const {
    return (std::filesystem::path(dir) / "audit.log").string();
  }
};

int32_t configure_audit(const AuditScratch& scratch, int32_t required) {
  std::vector<uint8_t> key(32);
  for (std::size_t i = 0; i < key.size(); ++i) {
    key[i] = static_cast<uint8_t>(0x73 + i * 5);
  }
  return nrq_audit_configure(scratch.log().c_str(), key.data(), key.size(),
                             nullptr, 0, nullptr, 0, 0,
                             NRQ_AUDIT_SYNC_DURABLE, required);
}

void reset_audit(const AuditScratch& scratch) {
  EXPECT_EQ(configure_audit(scratch, 0), int32_t{0});
  EXPECT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  EXPECT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

}  // namespace

TEST(ResilienceQueueTest, ValidatesInputsAndLifecycle) {
  void* out = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_resilience_queue_create(0, &out),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(nrq_resilience_queue_create(65537, &out),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_queue_create(1, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  void* queue = nullptr;
  ASSERT_EQ(nrq_resilience_queue_create(2, &queue), int32_t{0});
  ASSERT_NE(queue, nullptr);
  ASSERT_EQ(nrq_resilience_queue_push(nullptr, 1, 0, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_queue_push(queue, 1, -1, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  uint64_t item = 0;
  ASSERT_EQ(nrq_resilience_queue_pop(nullptr, &item, 0, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_queue_pop(queue, nullptr, 0, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_queue_pop(queue, &item, -1, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_queue_status(nullptr, nullptr, nullptr, nullptr,
                                        nullptr, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  // Optional status outputs may be null.
  ASSERT_EQ(nrq_resilience_queue_status(queue, nullptr, nullptr, nullptr,
                                        nullptr, nullptr),
            int32_t{0});
  ASSERT_EQ(nrq_resilience_queue_destroy(queue), int32_t{0});
  ASSERT_EQ(nrq_resilience_queue_destroy(nullptr), int32_t{0});
}

TEST(ResilienceQueueTest, BoundedFifoAndDeadlineRejection) {
  void* queue = nullptr;
  ASSERT_EQ(nrq_resilience_queue_create(2, &queue), int32_t{0});
  ASSERT_EQ(nrq_resilience_queue_push(queue, 10, 0, nullptr), int32_t{0});
  ASSERT_EQ(nrq_resilience_queue_push(queue, 20, 0, nullptr), int32_t{0});
  QueueStats stats = queue_stats(queue);
  ASSERT_EQ(stats.size, uint32_t{2});
  ASSERT_EQ(stats.capacity, uint32_t{2});
  ASSERT_EQ(stats.pushed, uint64_t{2});
  ASSERT_EQ(stats.popped, uint64_t{0});
  const auto start = std::chrono::steady_clock::now();
  ASSERT_EQ(nrq_resilience_queue_push(queue, 30, 25, nullptr),
            -NRQ_RESILIENCE_ERR_DEADLINE);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  ASSERT_TRUE(elapsed >= 15);
  stats = queue_stats(queue);
  ASSERT_EQ(stats.size, uint32_t{2});
  ASSERT_EQ(stats.pushed, uint64_t{2});
  ASSERT_EQ(stats.rejected, uint64_t{1});
  uint64_t item = 0;
  ASSERT_EQ(nrq_resilience_queue_pop(queue, &item, 0, nullptr), int32_t{0});
  ASSERT_EQ(item, uint64_t{10});
  ASSERT_EQ(nrq_resilience_queue_pop(queue, &item, 0, nullptr), int32_t{0});
  ASSERT_EQ(item, uint64_t{20});
  ASSERT_EQ(nrq_resilience_queue_pop(queue, &item, 20, nullptr),
            -NRQ_RESILIENCE_ERR_DEADLINE);
  stats = queue_stats(queue);
  ASSERT_EQ(stats.size, uint32_t{0});
  ASSERT_EQ(stats.popped, uint64_t{2});
  ASSERT_EQ(stats.rejected, uint64_t{1});  // pop deadlines are not push rejections
  ASSERT_EQ(nrq_resilience_queue_destroy(queue), int32_t{0});
}

TEST(ResilienceQueueTest, BlockedPushResumesWhenSpaceFrees) {
  void* queue = nullptr;
  ASSERT_EQ(nrq_resilience_queue_create(1, &queue), int32_t{0});
  ASSERT_EQ(nrq_resilience_queue_push(queue, 1, 0, nullptr), int32_t{0});
  std::atomic<int32_t> push_rc{-99};
  std::atomic<bool> producer_started{false};
  std::thread producer([&] {
    producer_started.store(true, std::memory_order_release);
    push_rc.store(nrq_resilience_queue_push(queue, 2, 3000, nullptr),
                  std::memory_order_release);
  });
  while (!producer_started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  // Destroying while the producer waits for space is refused.
  ASSERT_EQ(nrq_resilience_queue_destroy(queue),
            -NRQ_RESILIENCE_ERR_STATE);
  uint64_t item = 0;
  ASSERT_EQ(nrq_resilience_queue_pop(queue, &item, 0, nullptr), int32_t{0});
  ASSERT_EQ(item, uint64_t{1});
  producer.join();
  ASSERT_EQ(push_rc.load(std::memory_order_acquire), int32_t{0});
  ASSERT_EQ(nrq_resilience_queue_pop(queue, &item, 0, nullptr), int32_t{0});
  ASSERT_EQ(item, uint64_t{2});
  QueueStats stats = queue_stats(queue);
  ASSERT_EQ(stats.pushed, uint64_t{2});
  ASSERT_EQ(stats.popped, uint64_t{2});
  ASSERT_EQ(stats.rejected, uint64_t{0});
  ASSERT_EQ(nrq_resilience_queue_destroy(queue), int32_t{0});
}

TEST(ResilienceQueueTest, CancellationRejectsWaitsAndImmediateOperations) {
  void* queue = nullptr;
  ASSERT_EQ(nrq_resilience_queue_create(1, &queue), int32_t{0});
  ASSERT_EQ(nrq_resilience_queue_push(queue, 1, 0, nullptr), int32_t{0});
  void* push_token = nrq_cancel_token_create();
  ASSERT_NE(push_token, nullptr);
  std::atomic<int32_t> push_rc{-99};
  std::atomic<bool> push_started{false};
  std::thread blocked_push([&] {
    push_started.store(true, std::memory_order_release);
    push_rc.store(
        nrq_resilience_queue_push(queue, 2, 3000, push_token),
        std::memory_order_release);
  });
  while (!push_started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  ASSERT_EQ(nrq_resilience_queue_destroy(queue),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_cancel_token_cancel(push_token), int32_t{1});
  blocked_push.join();
  ASSERT_EQ(push_rc.load(std::memory_order_acquire),
            -NRQ_RESILIENCE_ERR_CANCELLED);
  QueueStats stats = queue_stats(queue);
  ASSERT_EQ(stats.size, uint32_t{1});
  ASSERT_EQ(stats.rejected, uint64_t{1});
  // A cancelled token on a full queue is rejected immediately and counted.
  ASSERT_EQ(nrq_resilience_queue_push(queue, 3, 100, push_token),
            -NRQ_RESILIENCE_ERR_CANCELLED);
  stats = queue_stats(queue);
  ASSERT_EQ(stats.rejected, uint64_t{2});
  uint64_t item = 0;
  ASSERT_EQ(nrq_resilience_queue_pop(queue, &item, 0, nullptr), int32_t{0});
  ASSERT_EQ(item, uint64_t{1});
  // Waiting pop cancellation.
  void* pop_token = nrq_cancel_token_create();
  ASSERT_NE(pop_token, nullptr);
  std::atomic<int32_t> pop_rc{-99};
  std::atomic<bool> pop_started{false};
  std::thread blocked_pop([&] {
    pop_started.store(true, std::memory_order_release);
    uint64_t out = 0;
    pop_rc.store(nrq_resilience_queue_pop(queue, &out, 3000, pop_token),
                 std::memory_order_release);
  });
  while (!pop_started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  ASSERT_EQ(nrq_resilience_queue_destroy(queue),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_cancel_token_cancel(pop_token), int32_t{1});
  blocked_pop.join();
  ASSERT_EQ(pop_rc.load(std::memory_order_acquire),
            -NRQ_RESILIENCE_ERR_CANCELLED);
  ASSERT_EQ(nrq_resilience_queue_destroy(queue), int32_t{0});
  nrq_cancel_token_destroy(push_token);
  nrq_cancel_token_destroy(pop_token);
}

TEST(ResilienceQueueTest, RequiredAuditFailureReportsAuditOnPushTimeout) {
  AuditScratch scratch;
  ASSERT_EQ(configure_audit(scratch, 1), int32_t{0});
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  void* queue = nullptr;
  ASSERT_EQ(nrq_resilience_queue_create(1, &queue), int32_t{0});
  ASSERT_EQ(nrq_resilience_queue_push(queue, 1, 0, nullptr), int32_t{0});
  ASSERT_EQ(nrq_resilience_queue_push(queue, 2, 20, nullptr),
            -NRQ_RESILIENCE_ERR_AUDIT);
  QueueStats stats = queue_stats(queue);
  ASSERT_EQ(stats.size, uint32_t{1});
  ASSERT_EQ(stats.rejected, uint64_t{1});
  uint64_t item = 0;
  ASSERT_EQ(nrq_resilience_queue_pop(queue, &item, 0, nullptr), int32_t{0});
  ASSERT_EQ(item, uint64_t{1});
  ASSERT_EQ(nrq_resilience_queue_destroy(queue), int32_t{0});
  reset_audit(scratch);
}

TEST(ResilienceQueueTest, ConcurrentProducersAndConsumersPreserveAllItems) {
  constexpr uint64_t kPerProducer = 100;
  constexpr uint64_t kTotal = 2 * kPerProducer;
  void* queue = nullptr;
  ASSERT_EQ(nrq_resilience_queue_create(8, &queue), int32_t{0});
  std::atomic<int> push_failures{0};
  std::atomic<int> pop_failures{0};
  std::atomic<uint64_t> consumed{0};
  std::vector<std::atomic<int>> seen(kTotal);
  for (auto& flag : seen) flag.store(0, std::memory_order_relaxed);
  std::vector<std::thread> producers;
  for (uint64_t p = 0; p < 2; ++p) {
    producers.emplace_back([&, p] {
      for (uint64_t i = 0; i < kPerProducer; ++i) {
        const uint64_t item = p * kPerProducer + i;
        if (nrq_resilience_queue_push(queue, item, 3000, nullptr) != 0) {
          push_failures.fetch_add(1, std::memory_order_relaxed);
        }
      }
    });
  }
  std::vector<std::thread> consumers;
  for (int c = 0; c < 2; ++c) {
    consumers.emplace_back([&] {
      for (;;) {
        if (consumed.load(std::memory_order_acquire) >= kTotal) return;
        uint64_t item = 0;
        const int32_t rc =
            nrq_resilience_queue_pop(queue, &item, 200, nullptr);
        if (rc == 0) {
          if (item >= kTotal) {
            pop_failures.fetch_add(1, std::memory_order_relaxed);
          } else {
            seen[static_cast<std::size_t>(item)].fetch_add(
                1, std::memory_order_relaxed);
          }
          consumed.fetch_add(1, std::memory_order_release);
        } else if (rc == -NRQ_RESILIENCE_ERR_DEADLINE) {
          if (consumed.load(std::memory_order_acquire) >= kTotal) return;
        } else {
          pop_failures.fetch_add(1, std::memory_order_relaxed);
          return;
        }
      }
    });
  }
  for (auto& producer : producers) producer.join();
  for (auto& consumer : consumers) consumer.join();
  ASSERT_EQ(push_failures.load(std::memory_order_acquire), int32_t{0});
  ASSERT_EQ(pop_failures.load(std::memory_order_acquire), int32_t{0});
  ASSERT_EQ(consumed.load(std::memory_order_acquire), kTotal);
  for (uint64_t i = 0; i < kTotal; ++i) {
    ASSERT_EQ(seen[static_cast<std::size_t>(i)].load(
                  std::memory_order_relaxed),
              int32_t{1});
  }
  QueueStats stats = queue_stats(queue);
  ASSERT_EQ(stats.size, uint32_t{0});
  ASSERT_EQ(stats.pushed, kTotal);
  ASSERT_EQ(stats.popped, kTotal);
  ASSERT_EQ(stats.rejected, uint64_t{0});
  ASSERT_EQ(nrq_resilience_queue_destroy(queue), int32_t{0});
}
