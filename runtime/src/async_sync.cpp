// Coroutine-safe mutex and semaphore.
//
// Waiting is expressed as a pending completion token rather than a thread block,
// so a coroutine queued for a lock releases its worker immediately and is woken
// by the holder. The lock itself is passed straight from the releasing task to
// the longest waiter, which keeps acquisition in arrival order without a
// thundering herd of retries.
//
// A queued token is tracked in a shared queue state and in a process-wide
// token map. When a token reaches a terminal state (cancellation, shutdown, or
// a race with an immediate acquisition) the scheduler's terminal observer
// claims the map entry, removes the waiter from the queue, and consumes the
// queue's resolver reference. Public queue operations also claim entries while
// holding the queue lock before resolving popped or released waiters, so
// exactly one side consumes each resolver reference.
#include "nirqoba/runtime/async_sync.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "nirqoba/runtime/scheduler.h"
#include "scheduler_internal.h"

namespace {

// Queue state is shared between the resource handle and the token map, so an
// observer racing resource release still observes a live state while it
// removes its waiter and consumes the resolver reference.
struct AsyncQueueState {
  std::mutex mutex;
  std::deque<void*> waiters;
  // Mutex state.
  bool locked = false;
  // Semaphore state.
  int64_t permits = 0;
};

std::mutex token_map_mutex;
std::unordered_map<void*, std::shared_ptr<AsyncQueueState>> token_map;
std::atomic<int64_t> token_map_entries{0};

// Registers a waiter in both the queue and the token map. Caller holds
// `state->mutex`; the queue lock serializes registration against terminal
// publication removing the waiter.
void register_waiter_locked(const std::shared_ptr<AsyncQueueState>& state,
                            void* token) {
  state->waiters.push_back(token);
  {
    std::lock_guard<std::mutex> lock(token_map_mutex);
    token_map[token] = state;
    token_map_entries.fetch_add(1, std::memory_order_relaxed);
  }
}

// Claims a token's map entry. Caller holds `state->mutex`, so the returned
// ownership bit is stable with respect to terminal observers (which erase the
// map entry before waiting for the queue lock). True means this side now owns
// the queue's resolver reference and must resolve the token outside the queue
// lock; false means an observer already claimed it and will consume the
// reference.
bool claim_token_locked(const std::shared_ptr<AsyncQueueState>& state,
                        void* token) {
  std::lock_guard<std::mutex> lock(token_map_mutex);
  auto found = token_map.find(token);
  if (found == token_map.end()) return false;
  if (found->second.get() != state.get()) return false;
  token_map.erase(found);
  token_map_entries.fetch_sub(1, std::memory_order_relaxed);
  return true;
}

void erase_waiter_locked(std::deque<void*>& waiters, void* token) {
  auto found = std::find(waiters.begin(), waiters.end(), token);
  if (found != waiters.end()) waiters.erase(found);
}

// Drops a newly registered waiter whose token was already cancelled before
// registration (for example during scheduler shutdown). Returns true when this
// side claimed the resolver reference and must consume it.
bool discard_if_terminal_locked(const std::shared_ptr<AsyncQueueState>& state,
                                void* token) {
  if (nrq_task_status(token) == NRQ_TASK_STATUS_ACTIVE) return false;
  const bool claimed = claim_token_locked(state, token);
  erase_waiter_locked(state->waiters, token);
  return claimed;
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
// Test seam: runs after an immediate acquisition takes the resource and
// before the acquiring token is resolved, so a test can cancel that token in
// the window a shutdown or scope cancellation would.
void (*debug_acquire_hook)(void* token, void* resource, int64_t kind) = nullptr;

void run_acquire_hook(void* token, void* resource, int64_t kind) {
  if (debug_acquire_hook != nullptr) {
    auto hook = debug_acquire_hook;
    debug_acquire_hook = nullptr;
    hook(token, resource, kind);
  }
}
#else
void run_acquire_hook(void*, void*, int64_t) {}
#endif

}  // namespace

struct nrq_amutex {
  std::shared_ptr<AsyncQueueState> state = std::make_shared<AsyncQueueState>();
};

struct nrq_asem {
  std::shared_ptr<AsyncQueueState> state = std::make_shared<AsyncQueueState>();
};

extern "C" {

void nrq_async_sync_token_terminal(void* token) {
  if (token == nullptr) return;
  std::shared_ptr<AsyncQueueState> state;
  {
    std::lock_guard<std::mutex> lock(token_map_mutex);
    auto found = token_map.find(token);
    if (found == token_map.end()) return;
    state = found->second;
    token_map.erase(found);
    token_map_entries.fetch_sub(1, std::memory_order_relaxed);
  }
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    erase_waiter_locked(state->waiters, token);
  }
  // The token is already terminal; this consumes the queue's resolver
  // reference without altering its terminal state or waking it again.
  nrq_task_try_resolve(token, 0);
}

nrq_amutex* nrq_amutex_create(void) { return new nrq_amutex(); }

void* nrq_amutex_lock(nrq_amutex* mutex) {
  if (mutex == nullptr) return nullptr;
  const std::shared_ptr<AsyncQueueState> state = mutex->state;
  void* token = nrq_task_pending();
  bool acquired = false;
  bool queued = false;
  bool consume_ref = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->locked) {
      state->locked = true;
      acquired = true;
    } else {
      register_waiter_locked(state, token);
      queued = true;
      consume_ref = discard_if_terminal_locked(state, token);
    }
  }
  if (acquired) {
    run_acquire_hook(token, mutex, 0);
    // The acquiring token can be cancelled between taking the lock and being
    // woken (a scope or shutdown cancellation racing this call). In that case
    // the lock has no owner left to unlock it, so hand it back immediately.
    if (nrq_task_try_resolve(token, 1) == 0) nrq_amutex_unlock(mutex);
  } else if (queued && consume_ref) {
    nrq_task_try_resolve(token, 0);
  }
  return token;
}

int32_t nrq_amutex_try_lock(nrq_amutex* mutex) {
  if (mutex == nullptr) return 0;
  const std::shared_ptr<AsyncQueueState> state = mutex->state;
  std::lock_guard<std::mutex> lock(state->mutex);
  if (state->locked) return 0;
  state->locked = true;
  return 1;
}

void nrq_amutex_unlock(nrq_amutex* mutex) {
  if (mutex == nullptr) return;
  const std::shared_ptr<AsyncQueueState> state = mutex->state;
  for (;;) {
    void* next = nullptr;
    bool claimed = false;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (!state->locked) return;
      if (state->waiters.empty()) {
        state->locked = false;
        return;
      }
      next = state->waiters.front();
      state->waiters.pop_front();
      claimed = claim_token_locked(state, next);
      // The lock stays held: it simply changes hands.
    }
    if (!claimed) {
      // An observer already erased the map entry because the token reached a
      // terminal state; that observer owns the resolver reference and this
      // waiter can never take the lock. Try the next waiter.
      continue;
    }
    // A waiter that was cancelled before it could be handed the lock never
    // runs, so resolving it does nothing and the lock would be stranded. Skip
    // to the next waiter instead, and only drop the lock once the queue is
    // empty.
    if (nrq_task_try_resolve(next, 1) != 0) return;
  }
}

int32_t nrq_amutex_is_locked(nrq_amutex* mutex) {
  if (mutex == nullptr) return 0;
  const std::shared_ptr<AsyncQueueState> state = mutex->state;
  std::lock_guard<std::mutex> lock(state->mutex);
  return state->locked ? 1 : 0;
}

void nrq_amutex_release(nrq_amutex* mutex) {
  if (mutex == nullptr) return;
  const std::shared_ptr<AsyncQueueState> state = mutex->state;
  std::vector<void*> owned;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    while (!state->waiters.empty()) {
      void* waiter = state->waiters.front();
      state->waiters.pop_front();
      if (claim_token_locked(state, waiter)) owned.push_back(waiter);
    }
    state->locked = false;
  }
  for (void* waiter : owned) nrq_task_resolve_cancelled(waiter);
  delete mutex;
}

nrq_asem* nrq_asem_create(int64_t permits) {
  auto* semaphore = new nrq_asem();
  semaphore->state->permits = permits > 0 ? permits : 0;
  return semaphore;
}

void* nrq_asem_acquire(nrq_asem* semaphore) {
  if (semaphore == nullptr) return nullptr;
  const std::shared_ptr<AsyncQueueState> state = semaphore->state;
  void* token = nrq_task_pending();
  bool acquired = false;
  bool queued = false;
  bool consume_ref = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->permits > 0) {
      --state->permits;
      acquired = true;
    } else {
      register_waiter_locked(state, token);
      queued = true;
      consume_ref = discard_if_terminal_locked(state, token);
    }
  }
  if (acquired) {
    run_acquire_hook(token, semaphore, 1);
    // As with the mutex, a cancelled acquiring token must not swallow a permit:
    // return it to the count or to the next live waiter.
    if (nrq_task_try_resolve(token, 1) == 0) nrq_asem_release(semaphore);
  } else if (queued && consume_ref) {
    nrq_task_try_resolve(token, 0);
  }
  return token;
}

int32_t nrq_asem_try_acquire(nrq_asem* semaphore) {
  if (semaphore == nullptr) return 0;
  const std::shared_ptr<AsyncQueueState> state = semaphore->state;
  std::lock_guard<std::mutex> lock(state->mutex);
  if (state->permits <= 0) return 0;
  --state->permits;
  return 1;
}

void nrq_asem_release(nrq_asem* semaphore) {
  if (semaphore == nullptr) return;
  const std::shared_ptr<AsyncQueueState> state = semaphore->state;
  for (;;) {
    void* next = nullptr;
    bool claimed = false;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (state->waiters.empty()) {
        ++state->permits;
        return;
      }
      next = state->waiters.front();
      state->waiters.pop_front();
      claimed = claim_token_locked(state, next);
      // The permit goes straight to the waiter instead of being counted first.
    }
    if (!claimed) continue;
    // A cancelled waiter cannot take the permit, and the count must not lose it:
    // keep looking for one that can, then fall back to a counted permit.
    if (nrq_task_try_resolve(next, 1) != 0) return;
  }
}

int64_t nrq_asem_count(nrq_asem* semaphore) {
  if (semaphore == nullptr) return 0;
  const std::shared_ptr<AsyncQueueState> state = semaphore->state;
  std::lock_guard<std::mutex> lock(state->mutex);
  return state->permits;
}

void nrq_asem_destroy(nrq_asem* semaphore) {
  if (semaphore == nullptr) return;
  const std::shared_ptr<AsyncQueueState> state = semaphore->state;
  std::vector<void*> owned;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    while (!state->waiters.empty()) {
      void* waiter = state->waiters.front();
      state->waiters.pop_front();
      if (claim_token_locked(state, waiter)) owned.push_back(waiter);
    }
    state->permits = 0;
  }
  for (void* waiter : owned) nrq_task_resolve_cancelled(waiter);
  delete semaphore;
}

void nrq_task_rollback_handoff(void* token, void* resource, int64_t kind) {
  if (token == nullptr || resource == nullptr) return;
  // Resolve the race with a concurrent hand-off before reading the outcome: a
  // still-pending token is cancelled first so a queued hand-off observes a
  // non-active waiter and skips it instead of stranding the resource with an
  // owner that will never run. Cancelling a token that already completed is a
  // no-op; its hand-off must then be returned.
  nrq_task_cancel(token);
  if (nrq_task_status(token) != NRQ_TASK_STATUS_COMPLETED) return;
  if (kind == 0) {
    nrq_amutex_unlock(static_cast<nrq_amutex*>(resource));
  } else if (kind == 1) {
    nrq_asem_release(static_cast<nrq_asem*>(resource));
  }
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
void nrq_debug_set_async_sync_acquire_hook(
    void (*hook)(void* token, void* resource, int64_t kind)) {
  debug_acquire_hook = hook;
}

int64_t nrq_debug_amutex_raw_waiter_count(nrq_amutex* mutex) {
  if (mutex == nullptr) return 0;
  const std::shared_ptr<AsyncQueueState> state = mutex->state;
  std::lock_guard<std::mutex> lock(state->mutex);
  return static_cast<int64_t>(state->waiters.size());
}

int64_t nrq_debug_asem_raw_waiter_count(nrq_asem* semaphore) {
  if (semaphore == nullptr) return 0;
  const std::shared_ptr<AsyncQueueState> state = semaphore->state;
  std::lock_guard<std::mutex> lock(state->mutex);
  return static_cast<int64_t>(state->waiters.size());
}

int64_t nrq_debug_amutex_waiter_count(nrq_amutex* mutex) {
  return nrq_debug_amutex_raw_waiter_count(mutex);
}

int64_t nrq_debug_asem_waiter_count(nrq_asem* semaphore) {
  return nrq_debug_asem_raw_waiter_count(semaphore);
}

int64_t nrq_debug_async_sync_token_count(void) {
  return token_map_entries.load(std::memory_order_relaxed);
}
#endif

}  // extern "C"
