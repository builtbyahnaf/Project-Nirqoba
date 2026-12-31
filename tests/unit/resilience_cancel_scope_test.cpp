#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

#include "nirqoba/runtime/cancel.h"
#include "nirqoba/runtime/resilience.h"
#include "nirqoba/runtime/scheduler.h"

namespace {

int64_t pending_state(void* handle) {
  return nrq_task_status(handle);
}

}  // namespace

TEST(ResilienceCancelScopeTest, RejectsInvalidInputs) {
  ASSERT_EQ(nrq_cancel_scope_request(nullptr, NRQ_CANCEL_REASON_EXPLICIT),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_cancel_scope_is_requested(nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_cancel_scope_reason(nullptr), -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_cancel_scope_token(nullptr), nullptr);
  ASSERT_EQ(nrq_cancel_scope_child_count(nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_cancel_scope_bind_task(nullptr, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_cancel_scope_unbind_task(nullptr, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_cancel_scope_destroy(nullptr), int32_t{0});

  void* scope = nrq_cancel_scope_create(nullptr);
  ASSERT_NE(scope, nullptr);
  ASSERT_EQ(nrq_cancel_scope_request(scope, NRQ_CANCEL_REASON_NONE),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_cancel_scope_request(scope, 99),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_cancel_scope_is_requested(scope), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_reason(scope), NRQ_CANCEL_REASON_NONE);
  ASSERT_EQ(nrq_cancel_scope_child_count(scope), int32_t{0});
  ASSERT_TRUE(nrq_cancel_scope_token(scope) != nullptr);
  ASSERT_EQ(nrq_cancel_scope_unbind_task(scope, reinterpret_cast<void*>(1)),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_cancel_scope_destroy(scope), int32_t{0});
}

TEST(ResilienceCancelScopeTest, RequestPropagatesWithStickyFirstReason) {
  void* root = nrq_cancel_scope_create(nullptr);
  ASSERT_NE(root, nullptr);
  void* child = nrq_cancel_scope_create(root);
  ASSERT_NE(child, nullptr);
  void* grandchild = nrq_cancel_scope_create(child);
  ASSERT_NE(grandchild, nullptr);
  ASSERT_EQ(nrq_cancel_scope_child_count(root), int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_child_count(child), int32_t{1});

  void* root_token = nrq_cancel_scope_token(root);
  void* child_token = nrq_cancel_scope_token(child);
  void* grand_token = nrq_cancel_scope_token(grandchild);
  ASSERT_NE(root_token, nullptr);
  ASSERT_NE(child_token, nullptr);
  ASSERT_NE(grand_token, nullptr);
  ASSERT_NE(root_token, child_token);
  ASSERT_EQ(nrq_cancel_token_is_cancelled(root_token), int32_t{0});

  ASSERT_EQ(nrq_cancel_scope_request(grandchild, NRQ_CANCEL_REASON_DEADLINE),
            int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_is_requested(grandchild), int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_reason(grandchild), NRQ_CANCEL_REASON_DEADLINE);
  ASSERT_EQ(nrq_cancel_token_is_cancelled(grand_token), int32_t{1});
  ASSERT_EQ(nrq_cancel_token_is_cancelled(root_token), int32_t{0});
  ASSERT_EQ(nrq_cancel_token_is_cancelled(child_token), int32_t{0});

  // A second request on the same scope is idempotent and never replaces reason.
  ASSERT_EQ(nrq_cancel_scope_request(grandchild, NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_reason(grandchild), NRQ_CANCEL_REASON_DEADLINE);

  // Requesting an ancestor propagates downwards, preserving an existing first
  // reason on the already-cancelled descendant.
  ASSERT_EQ(nrq_cancel_scope_request(root, NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_reason(root), NRQ_CANCEL_REASON_EXPLICIT);
  ASSERT_EQ(nrq_cancel_scope_reason(child), NRQ_CANCEL_REASON_PARENT);
  ASSERT_EQ(nrq_cancel_scope_reason(grandchild), NRQ_CANCEL_REASON_DEADLINE);
  ASSERT_EQ(nrq_cancel_token_is_cancelled(root_token), int32_t{1});
  ASSERT_EQ(nrq_cancel_token_is_cancelled(child_token), int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_request(root, NRQ_CANCEL_REASON_SHUTDOWN),
            int32_t{0});

  ASSERT_EQ(nrq_cancel_scope_destroy(grandchild), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_child_count(child), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_destroy(child), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_child_count(root), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_destroy(root), int32_t{0});
}

TEST(ResilienceCancelScopeTest, ChildOfRequestedParentStartsRequested) {
  void* root = nrq_cancel_scope_create(nullptr);
  ASSERT_NE(root, nullptr);
  ASSERT_EQ(nrq_cancel_scope_request(root, NRQ_CANCEL_REASON_FAILURE),
            int32_t{1});
  void* child = nrq_cancel_scope_create(root);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_cancel_scope_is_requested(child), int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_reason(child), NRQ_CANCEL_REASON_PARENT);
  ASSERT_EQ(nrq_cancel_token_is_cancelled(nrq_cancel_scope_token(child)),
            int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_destroy(child), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_destroy(root), int32_t{0});
}

TEST(ResilienceCancelScopeTest, DestroyingParentDetachesChildAsRoot) {
  void* parent = nrq_cancel_scope_create(nullptr);
  ASSERT_NE(parent, nullptr);
  void* child = nrq_cancel_scope_create(parent);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_cancel_scope_destroy(parent), int32_t{0});

  // The detached child is now a root scope with a live token.
  ASSERT_EQ(nrq_cancel_scope_is_requested(child), int32_t{0});
  void* token = nrq_cancel_scope_token(child);
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_cancel_token_is_cancelled(token), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_request(child, NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{1});
  ASSERT_EQ(nrq_cancel_token_is_cancelled(token), int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_destroy(child), int32_t{0});
}

TEST(ResilienceCancelScopeTest, BoundTasksCancelAndUnbindReleases) {
  void* scope = nrq_cancel_scope_create(nullptr);
  ASSERT_NE(scope, nullptr);
  void* first = nrq_task_pending();
  void* second = nrq_task_pending();
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  ASSERT_EQ(pending_state(first), int64_t{NRQ_TASK_STATUS_ACTIVE});

  ASSERT_EQ(nrq_cancel_scope_bind_task(scope, first), int32_t{0});
  // Duplicate binding is idempotent.
  ASSERT_EQ(nrq_cancel_scope_bind_task(scope, first), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_bind_task(scope, second), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_unbind_task(scope, first), int32_t{0});
  ASSERT_EQ(nrq_cancel_scope_unbind_task(scope, first),
            -NRQ_RESILIENCE_ERR_STATE);

  ASSERT_EQ(nrq_cancel_scope_request(scope, NRQ_CANCEL_REASON_DEADLINE),
            int32_t{1});
  ASSERT_EQ(pending_state(first), int64_t{NRQ_TASK_STATUS_ACTIVE});
  ASSERT_EQ(pending_state(second), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(nrq_task_is_cancelled_current(), int32_t{0});
  NrqTaskResilienceStatus status{};
  status.struct_size = sizeof(status);
  ASSERT_EQ(nrq_resilience_task_status(second, &status), int32_t{0});
  ASSERT_EQ(status.state, NRQ_RESILIENCE_TASK_TIMED_OUT);
  ASSERT_EQ(status.cancel_reason, NRQ_CANCEL_REASON_DEADLINE);
  ASSERT_EQ(status.category, NRQ_RESILIENCE_CATEGORY_DEADLINE);

  // Binding to an already-requested scope cancels the new task immediately.
  void* third = nrq_task_pending();
  ASSERT_NE(third, nullptr);
  ASSERT_EQ(nrq_cancel_scope_bind_task(scope, third), int32_t{0});
  ASSERT_EQ(pending_state(third), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(nrq_resilience_task_status(third, &status), int32_t{0});
  ASSERT_EQ(status.cancel_reason, NRQ_CANCEL_REASON_DEADLINE);

  ASSERT_EQ(nrq_cancel_scope_destroy(scope), int32_t{0});
  // Destroying the scope released its references; caller handles remain valid.
  ASSERT_EQ(pending_state(first), int64_t{NRQ_TASK_STATUS_ACTIVE});
  ASSERT_EQ(pending_state(third), int64_t{NRQ_TASK_STATUS_CANCELLED});
  nrq_task_cancel(first);
  nrq_task_resolve_cancelled(first);
  nrq_task_resolve_cancelled(second);
  nrq_task_resolve_cancelled(third);
  nrq_task_release(first);
  nrq_task_release(second);
  nrq_task_release(third);
  nrq_scheduler_shutdown();
}

TEST(ResilienceCancelScopeTest, BindLimitIsBoundedAndReleasedOnDestroy) {
  void* scope = nrq_cancel_scope_create(nullptr);
  ASSERT_NE(scope, nullptr);
  std::vector<void*> tasks;
  for (int i = 0; i < 64; ++i) {
    void* task = nrq_task_pending();
    ASSERT_NE(task, nullptr);
    ASSERT_EQ(nrq_cancel_scope_bind_task(scope, task), int32_t{0});
    tasks.push_back(task);
  }
  void* overflow = nrq_task_pending();
  ASSERT_NE(overflow, nullptr);
  ASSERT_EQ(nrq_cancel_scope_bind_task(scope, overflow),
            -NRQ_RESILIENCE_ERR_LIMIT);
  ASSERT_EQ(nrq_cancel_scope_destroy(scope), int32_t{0});
  // Scope destruction released every bound task reference; these caller
  // references are still live and can be cancelled independently.
  ASSERT_EQ(nrq_resilience_task_cancel(tasks[0], NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{1});
  for (void* task : tasks) {
    nrq_task_cancel(task);
    nrq_task_resolve_cancelled(task);
    nrq_task_release(task);
  }
  nrq_task_cancel(overflow);
  nrq_task_resolve_cancelled(overflow);
  nrq_task_release(overflow);
  nrq_scheduler_shutdown();
}

TEST(ResilienceCancelScopeTest, DestroyRejectsActiveTokenWaiter) {
  void* scope = nrq_cancel_scope_create(nullptr);
  ASSERT_NE(scope, nullptr);
  void* token = nrq_cancel_scope_token(scope);
  ASSERT_NE(token, nullptr);
  std::atomic<int32_t> wait_result{-99};
  std::thread waiter([&] {
    wait_result.store(nrq_cancel_token_wait(token, 10000),
                      std::memory_order_release);
  });
  // Wait until the waiter is parked, then destroy must report -STATE without
  // consuming the scope.
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  ASSERT_EQ(nrq_cancel_scope_destroy(scope), -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_cancel_scope_request(scope, NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{1});
  waiter.join();
  ASSERT_EQ(wait_result.load(std::memory_order_acquire), int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_destroy(scope), int32_t{0});
}

TEST(ResilienceCancelScopeTest, ConcurrentParentChildDestroyIsMemorySafe) {
  for (int round = 0; round < 20; ++round) {
    void* parent = nrq_cancel_scope_create(nullptr);
    ASSERT_NE(parent, nullptr);
    void* child = nrq_cancel_scope_create(parent);
    ASSERT_NE(child, nullptr);
    void* grandchild = nrq_cancel_scope_create(child);
    ASSERT_NE(grandchild, nullptr);
    std::thread a([&] { (void)nrq_cancel_scope_destroy(parent); });
    std::thread b([&] { (void)nrq_cancel_scope_destroy(child); });
    std::thread c([&] { (void)nrq_cancel_scope_destroy(grandchild); });
    a.join();
    b.join();
    c.join();
  }
}

struct BlockingCancel {
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
};

void blocking_cancel_callback(void* raw) {
  auto* state = static_cast<BlockingCancel*>(raw);
  state->entered.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

TEST(ResilienceCancelScopeTest, DestroyRejectsInFlightPropagation) {
  void* scope = nrq_cancel_scope_create(nullptr);
  ASSERT_NE(scope, nullptr);
  void* token = nrq_cancel_scope_token(scope);
  ASSERT_NE(token, nullptr);
  BlockingCancel block;
  nrq_cancel_token_on_cancel(token, &blocking_cancel_callback, &block);
  std::atomic<int32_t> request_rc{-99};
  std::thread requester([&] {
    request_rc.store(
        nrq_cancel_scope_request(scope, NRQ_CANCEL_REASON_EXPLICIT),
        std::memory_order_release);
  });
  while (!block.entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  // A propagation is in flight through the token callback: destroy must fail
  // with -STATE and leave the scope intact until propagation returns.
  ASSERT_EQ(nrq_cancel_scope_destroy(scope), -NRQ_RESILIENCE_ERR_STATE);
  block.release.store(true, std::memory_order_release);
  requester.join();
  ASSERT_EQ(request_rc.load(std::memory_order_acquire), int32_t{1});
  ASSERT_EQ(nrq_cancel_scope_destroy(scope), int32_t{0});
}
