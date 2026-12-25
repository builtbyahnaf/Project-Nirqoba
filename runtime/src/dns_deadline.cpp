// Deadline-aware hostname resolution for the Linux network runtime.
#include "dns_deadline.h"

#include <netdb.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "runtime_config.h"

namespace {

using Clock = std::chrono::steady_clock;

// A fixed, process-lifetime worker set keeps blocked platform lookups from
// spawning an unbounded number of threads. Lookups cannot be cancelled; a
// worker that is stuck inside getaddrinfo stays occupied until the platform
// returns, but every finite-deadline caller still returns on time.
constexpr int kResolverWorkers = 4;
// Upper bound on requests waiting behind the worker set. A blocked platform
// lookup cannot be cancelled, so when workers are exhausted an unbounded queue
// would only accumulate callers that are guaranteed to time out. Admission
// fails immediately with NRQ_NET_ERR_BUSY once this many requests are queued.
constexpr size_t kMaxQueuedDnsRequests = 32;

struct DnsRequest {
  std::string host;
  std::string service;
  addrinfo hints{};
  std::mutex mutex;
  std::condition_variable changed;
  bool done = false;
  bool abandoned = false;
  int lookup_error = 0;
  addrinfo* results = nullptr;
};

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
std::atomic<void (*)()> debug_dns_hook{nullptr};
std::atomic<int64_t> debug_dns_pending{0};

void run_dns_hook() {
  // Persistent until the test clears it, so saturation tests can hold every
  // worker in the pool rather than only the first request.
  auto hook = debug_dns_hook.load(std::memory_order_acquire);
  if (hook != nullptr) hook();
}

void note_dns_queued() {
  debug_dns_pending.fetch_add(1, std::memory_order_relaxed);
}

void note_dns_finished() {
  debug_dns_pending.fetch_sub(1, std::memory_order_relaxed);
}
#else
inline void run_dns_hook() {}
inline void note_dns_queued() {}
inline void note_dns_finished() {}
#endif

bool request_abandoned(const std::shared_ptr<DnsRequest>& request) {
  std::lock_guard<std::mutex> lock(request->mutex);
  return request->abandoned;
}

void complete_request(const std::shared_ptr<DnsRequest>& request,
                      int lookup_error, addrinfo* results) {
  bool abandoned = false;
  {
    std::lock_guard<std::mutex> lock(request->mutex);
    abandoned = request->abandoned;
    if (!abandoned) {
      request->lookup_error = lookup_error;
      request->results = results;
      request->done = true;
    }
  }
  if (abandoned) {
    if (results != nullptr) ::freeaddrinfo(results);
  } else {
    request->changed.notify_all();
  }
  note_dns_finished();
}

class DnsPool {
 public:
  static DnsPool& instance() {
    // Intentionally process-lifetime: detached workers must never observe a
    // destroyed pool while a platform lookup is still running.
    static DnsPool* pool = new DnsPool();
    return *pool;
  }

  bool try_enqueue(const std::shared_ptr<DnsRequest>& request) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (queue_.size() >= kMaxQueuedDnsRequests) return false;
      queue_.push_back(request);
    }
    changed_.notify_one();
    return true;
  }

  // Removes a request that timed out before a worker picked it up. Returns true
  // when the caller now owns the pending-counter decrement; false means a
  // worker already took it and will decrement after the lookup completes.
  bool remove_queued(const DnsRequest* request) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = queue_.begin(); it != queue_.end(); ++it) {
      if (it->get() == request) {
        queue_.erase(it);
        return true;
      }
    }
    return false;
  }

 private:
  DnsPool() {
    for (int i = 0; i < kResolverWorkers; ++i) {
      std::thread([this] { worker_loop(); }).detach();
    }
  }

  void worker_loop() {
    for (;;) {
      std::shared_ptr<DnsRequest> request;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait(lock, [this] { return !queue_.empty(); });
        request = std::move(queue_.front());
        queue_.pop_front();
      }
      if (request_abandoned(request)) {
        note_dns_finished();
        continue;
      }
      run_dns_hook();
      if (request_abandoned(request)) {
        note_dns_finished();
        continue;
      }
      addrinfo* results = nullptr;
      const int lookup = ::getaddrinfo(request->host.c_str(),
                                       request->service.empty()
                                           ? nullptr
                                           : request->service.c_str(),
                                       &request->hints, &results);
      complete_request(request, lookup, results);
    }
  }

  std::mutex mutex_;
  std::condition_variable changed_;
  std::deque<std::shared_ptr<DnsRequest>> queue_;
};

int64_t steady_now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             Clock::now().time_since_epoch())
      .count();
}

}  // namespace

namespace nirq::net_internal {

DnsLookupResult resolve_with_deadline(const char* host, const char* service,
                                      const addrinfo& hints,
                                      int64_t deadline_at_ms) {
  DnsLookupResult result;
  if (deadline_at_ms < 0) {
    // Infinite deadlines retain the direct synchronous path. No finite bound
    // can be enforced for a caller that did not ask for one.
    addrinfo* results = nullptr;
    result.lookup_error = ::getaddrinfo(host, service, &hints, &results);
    if (result.lookup_error != 0 || results == nullptr) {
      if (results != nullptr) ::freeaddrinfo(results);
      return result;
    }
    result.results = results;
    return result;
  }

  if (deadline_at_ms <= steady_now_ms()) {
    result.timed_out = true;
    return result;
  }

  auto request = std::make_shared<DnsRequest>();
  request->host = host;
  request->service = service ? service : "";
  request->hints = hints;
  note_dns_queued();
  DnsPool& pool = DnsPool::instance();
  if (!pool.try_enqueue(request)) {
    note_dns_finished();
    result.busy = true;
    return result;
  }

  {
    std::unique_lock<std::mutex> lock(request->mutex);
    const Clock::time_point deadline{
        Clock::duration(std::chrono::milliseconds(deadline_at_ms))};
    request->changed.wait_until(lock, deadline,
                                [&] { return request->done; });
    if (!request->done) {
      request->abandoned = true;
      lock.unlock();
      if (pool.remove_queued(request.get())) note_dns_finished();
      result.timed_out = true;
      return result;
    }
    if (request->lookup_error != 0 || request->results == nullptr) {
      result.lookup_error = request->lookup_error;
      if (request->results != nullptr) {
        ::freeaddrinfo(request->results);
        request->results = nullptr;
      }
      return result;
    }
    result.results = request->results;
    request->results = nullptr;
    return result;
  }
}

}  // namespace nirq::net_internal

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" {

void nrq_debug_set_dns_resolve_hook(void (*hook)(void)) {
  debug_dns_hook.store(hook, std::memory_order_release);
}

int64_t nrq_debug_dns_pending_count(void) {
  return debug_dns_pending.load(std::memory_order_relaxed);
}

int64_t nrq_debug_dns_queue_capacity(void) {
  return static_cast<int64_t>(kMaxQueuedDnsRequests);
}

}  // extern "C"
#endif
