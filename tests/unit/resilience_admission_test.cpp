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

NrqAdmissionStatus admission_status(void* admission) {
  NrqAdmissionStatus status{};
  status.struct_size = sizeof(status);
  EXPECT_EQ(nrq_admission_status(admission, &status), int32_t{0});
  return status;
}

bool wait_pending(void* admission, uint32_t expected, int timeout_ms = 2000) {
  const auto limit =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  for (;;) {
    NrqAdmissionStatus status{};
    status.struct_size = sizeof(status);
    if (nrq_admission_status(admission, &status) == 0 &&
        status.pending == expected) {
      return true;
    }
    if (std::chrono::steady_clock::now() >= limit) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}

struct AuditScratch {
  std::string dir;
  AuditScratch() {
    dir = (std::filesystem::temp_directory_path() /
           ("nrq_res_admission_" +
            std::to_string(std::rand()) + "_" +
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
    key[i] = static_cast<uint8_t>(0x41 + i * 3);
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

TEST(ResilienceAdmissionTest, ValidatesInputsAndLifecycle) {
  void* out = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_admission_create(0, 0, &out),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(nrq_admission_create(65537, 0, &out),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_create(1, 65537, &out),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_create(1, 0, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  void* admission = nullptr;
  ASSERT_EQ(nrq_admission_create(2, 2, &admission), int32_t{0});
  ASSERT_NE(admission, nullptr);
  ASSERT_EQ(nrq_admission_acquire(nullptr, 0, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_acquire(admission, -1, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_release(nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_release(admission),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_admission_set_state(nullptr, 0),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_set_state(admission, 99),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_get_state(nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_get_state(admission),
            int32_t{NRQ_RESILIENCE_ADMISSION_NORMAL});
  ASSERT_EQ(nrq_admission_status(nullptr, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  NrqAdmissionStatus wrong{};
  wrong.struct_size = sizeof(wrong) - 1;
  ASSERT_EQ(nrq_admission_status(admission, &wrong),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_acquire(admission, 10, nullptr), int32_t{0});
  ASSERT_EQ(nrq_admission_destroy(admission),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});
  ASSERT_EQ(nrq_admission_destroy(nullptr), int32_t{0});
}

TEST(ResilienceAdmissionTest, EnforcesCapacityAndPendingBounds) {
  void* admission = nullptr;
  ASSERT_EQ(nrq_admission_create(1, 0, &admission), int32_t{0});
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr), int32_t{0});
  NrqAdmissionStatus full = admission_status(admission);
  ASSERT_EQ(full.inflight, uint32_t{1});
  ASSERT_EQ(full.pending, uint32_t{0});
  ASSERT_TRUE((full.flags & NRQ_RESILIENCE_ADMISSION_FLAG_PRESSURE) != 0);
  ASSERT_EQ(nrq_admission_acquire(admission, 100, nullptr),
            -NRQ_RESILIENCE_ERR_EXHAUSTED);
  full = admission_status(admission);
  ASSERT_EQ(full.rejected_exhausted, uint64_t{1});
  ASSERT_EQ(full.last_error, -NRQ_RESILIENCE_ERR_EXHAUSTED);
  ASSERT_EQ(full.granted, uint64_t{1});
  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  full = admission_status(admission);
  ASSERT_EQ(full.inflight, uint32_t{0});
  ASSERT_EQ(full.completed, uint64_t{1});
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});

  ASSERT_EQ(nrq_admission_create(1, 1, &admission), int32_t{0});
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr), int32_t{0});
  // A zero timeout on a full controller with a free pending slot still ends
  // as a deadline rejection rather than spending the slot indefinitely.
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr),
            -NRQ_RESILIENCE_ERR_DEADLINE);
  NrqAdmissionStatus timed = admission_status(admission);
  ASSERT_EQ(timed.rejected_deadline, uint64_t{1});
  ASSERT_EQ(timed.pending, uint32_t{0});
  ASSERT_EQ(timed.last_error, -NRQ_RESILIENCE_ERR_DEADLINE);
  const auto start = std::chrono::steady_clock::now();
  ASSERT_EQ(nrq_admission_acquire(admission, 30, nullptr),
            -NRQ_RESILIENCE_ERR_DEADLINE);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  ASSERT_TRUE(elapsed >= 20);
  timed = admission_status(admission);
  ASSERT_EQ(timed.rejected_deadline, uint64_t{2});
  ASSERT_EQ(timed.pending, uint32_t{0});
  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});
}

TEST(ResilienceAdmissionTest, PendingWaiterGrantsAndPendingLimitRejects) {
  void* admission = nullptr;
  ASSERT_EQ(nrq_admission_create(1, 1, &admission), int32_t{0});
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr), int32_t{0});
  std::atomic<int32_t> waiter_rc{-99};
  std::thread waiter([&] {
    waiter_rc.store(nrq_admission_acquire(admission, 2000, nullptr),
                    std::memory_order_release);
    if (waiter_rc.load(std::memory_order_acquire) == 0) {
      (void)nrq_admission_release(admission);
    }
  });
  ASSERT_TRUE(wait_pending(admission, 1));
  // The single pending slot is occupied; another caller is rejected without
  // waiting even though a deadline was supplied.
  ASSERT_EQ(nrq_admission_acquire(admission, 500, nullptr),
            -NRQ_RESILIENCE_ERR_EXHAUSTED);
  NrqAdmissionStatus pressure = admission_status(admission);
  ASSERT_EQ(pressure.inflight, uint32_t{1});
  ASSERT_EQ(pressure.pending, uint32_t{1});
  ASSERT_EQ(pressure.rejected_exhausted, uint64_t{1});
  ASSERT_TRUE((pressure.flags & NRQ_RESILIENCE_ADMISSION_FLAG_PRESSURE) != 0);
  ASSERT_EQ(nrq_admission_destroy(admission),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  waiter.join();
  ASSERT_EQ(waiter_rc.load(std::memory_order_acquire), int32_t{0});
  NrqAdmissionStatus done = admission_status(admission);
  ASSERT_EQ(done.inflight, uint32_t{0});
  ASSERT_EQ(done.pending, uint32_t{0});
  ASSERT_EQ(done.granted, uint64_t{2});
  ASSERT_EQ(done.completed, uint64_t{2});
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});
}

TEST(ResilienceAdmissionTest, CancellationRejectsWaitingAndImmediateAcquires) {
  void* admission = nullptr;
  ASSERT_EQ(nrq_admission_create(1, 1, &admission), int32_t{0});
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr), int32_t{0});
  std::atomic<int32_t> waiter_rc{-99};
  std::thread waiter([&] {
    waiter_rc.store(nrq_admission_acquire(admission, 3000, token),
                    std::memory_order_release);
  });
  ASSERT_TRUE(wait_pending(admission, 1));
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  waiter.join();
  ASSERT_EQ(waiter_rc.load(std::memory_order_acquire),
            -NRQ_RESILIENCE_ERR_CANCELLED);
  NrqAdmissionStatus cancelled = admission_status(admission);
  ASSERT_EQ(cancelled.pending, uint32_t{0});
  ASSERT_EQ(cancelled.rejected_cancelled, uint64_t{1});
  ASSERT_EQ(cancelled.last_error, -NRQ_RESILIENCE_ERR_CANCELLED);
  // An already cancelled token is rejected before waiting and increments the
  // same counter.
  ASSERT_EQ(nrq_admission_acquire(admission, 100, token),
            -NRQ_RESILIENCE_ERR_CANCELLED);
  cancelled = admission_status(admission);
  ASSERT_EQ(cancelled.rejected_cancelled, uint64_t{2});
  ASSERT_EQ(cancelled.inflight, uint32_t{1});
  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});
  nrq_cancel_token_destroy(token);
}

TEST(ResilienceAdmissionTest, StateMachineDegradesAndRecovers) {
  void* admission = nullptr;
  ASSERT_EQ(nrq_admission_create(2, 1, &admission), int32_t{0});
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr), int32_t{0});
  // NORMAL -> RECOVERING is not a legal transition.
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_RECOVERING),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_NORMAL),
            int32_t{0});
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_DEGRADED),
            int32_t{0});
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_DEGRADED),
            int32_t{0});
  ASSERT_EQ(nrq_admission_get_state(admission),
            int32_t{NRQ_RESILIENCE_ADMISSION_DEGRADED});
  // Degraded rejects new work without consuming capacity.
  ASSERT_EQ(nrq_admission_acquire(admission, 100, nullptr),
            -NRQ_RESILIENCE_ERR_DEGRADED);
  NrqAdmissionStatus degraded = admission_status(admission);
  ASSERT_EQ(degraded.state, uint32_t{NRQ_RESILIENCE_ADMISSION_DEGRADED});
  ASSERT_EQ(degraded.rejected_degraded, uint64_t{1});
  ASSERT_EQ(degraded.last_error, -NRQ_RESILIENCE_ERR_DEGRADED);
  ASSERT_EQ(degraded.inflight, uint32_t{1});
  // DEGRADED -> NORMAL skips recovery and is rejected.
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_NORMAL),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_RECOVERING),
            int32_t{0});
  ASSERT_EQ(nrq_admission_get_state(admission),
            int32_t{NRQ_RESILIENCE_ADMISSION_RECOVERING});
  // Recovery permits explicit probes/acquires.
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr), int32_t{0});
  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_NORMAL),
            int32_t{0});
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_DEGRADED),
            int32_t{0});
  // A recovering controller cannot jump back to degraded.
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_RECOVERING),
            int32_t{0});
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_DEGRADED),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_admission_status(admission, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});
}

TEST(ResilienceAdmissionTest, DegradationWakesPendingWaiter) {
  void* admission = nullptr;
  ASSERT_EQ(nrq_admission_create(1, 1, &admission), int32_t{0});
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr), int32_t{0});
  std::atomic<int32_t> waiter_rc{-99};
  std::thread waiter([&] {
    waiter_rc.store(nrq_admission_acquire(admission, 3000, nullptr),
                    std::memory_order_release);
  });
  ASSERT_TRUE(wait_pending(admission, 1));
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_DEGRADED),
            int32_t{0});
  waiter.join();
  ASSERT_EQ(waiter_rc.load(std::memory_order_acquire),
            -NRQ_RESILIENCE_ERR_DEGRADED);
  NrqAdmissionStatus status = admission_status(admission);
  ASSERT_EQ(status.pending, uint32_t{0});
  ASSERT_EQ(status.rejected_degraded, uint64_t{1});
  ASSERT_EQ(status.inflight, uint32_t{1});
  ASSERT_EQ(status.last_error, -NRQ_RESILIENCE_ERR_DEGRADED);
  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});
}

TEST(ResilienceAdmissionTest, RequiredAuditFailureBlocksTransitionsAndRejections) {
  AuditScratch scratch;
  ASSERT_EQ(configure_audit(scratch, 1), int32_t{0});
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  void* admission = nullptr;
  ASSERT_EQ(nrq_admission_create(1, 0, &admission), int32_t{0});
  // State transition audit delivery fails closed and leaves state unchanged.
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_DEGRADED),
            -NRQ_RESILIENCE_ERR_AUDIT);
  ASSERT_EQ(nrq_admission_get_state(admission),
            int32_t{NRQ_RESILIENCE_ADMISSION_NORMAL});
  NrqAdmissionStatus status = admission_status(admission);
  ASSERT_EQ(status.last_error, -NRQ_RESILIENCE_ERR_AUDIT);
  // A rejection that must emit an audit event reports the audit failure.
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr), int32_t{0});
  ASSERT_EQ(nrq_admission_acquire(admission, 100, nullptr),
            -NRQ_RESILIENCE_ERR_AUDIT);
  status = admission_status(admission);
  ASSERT_EQ(status.rejected_exhausted, uint64_t{1});
  ASSERT_EQ(status.inflight, uint32_t{1});
  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});
  reset_audit(scratch);
}

TEST(ResilienceAdmissionTest, ConcurrentAcquireReleaseBalancesCounters) {
  void* admission = nullptr;
  ASSERT_EQ(nrq_admission_create(2, 2, &admission), int32_t{0});
  constexpr int kThreads = 4;
  constexpr int kIterations = 50;
  std::atomic<int> failures{0};
  std::vector<std::thread> threads;
  for (int t = 0; t < kThreads; ++t) {
    threads.emplace_back([&] {
      for (int i = 0; i < kIterations; ++i) {
        const int32_t rc = nrq_admission_acquire(admission, 5000, nullptr);
        if (rc != 0) {
          failures.fetch_add(1, std::memory_order_relaxed);
          continue;
        }
        if (nrq_admission_release(admission) != 0) {
          failures.fetch_add(1, std::memory_order_relaxed);
        }
      }
    });
  }
  for (auto& thread : threads) thread.join();
  ASSERT_EQ(failures.load(std::memory_order_acquire), int32_t{0});
  NrqAdmissionStatus status = admission_status(admission);
  ASSERT_EQ(status.inflight, uint32_t{0});
  ASSERT_EQ(status.pending, uint32_t{0});
  ASSERT_EQ(status.granted, uint64_t{kThreads * kIterations});
  ASSERT_EQ(status.completed, uint64_t{kThreads * kIterations});
  ASSERT_EQ(status.rejected_exhausted, uint64_t{0});
  ASSERT_EQ(status.rejected_deadline, uint64_t{0});
  ASSERT_EQ(status.rejected_cancelled, uint64_t{0});
  ASSERT_EQ(status.rejected_degraded, uint64_t{0});
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});
}
