// runtime/src/thread.cpp
// Portable OS thread runtime: handle registry, GC mutator wrapping, join and
// detach semantics, and deterministic shutdown.
//
// The implementation uses the C++ standard thread facilities directly instead
// of platform-specific Win32/pthread calls, so Windows and Linux share one
// code path. Nothing here starts a thread until nrq_thread_spawn is called.

#include "nirqoba/runtime/thread.h"
#include "nirqoba/runtime/fatal.h"
#include "nirqoba/runtime/gc.h"

#include "runtime_shutdown.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

namespace {

struct ThreadResource {
  std::mutex mutex;
  std::condition_variable done_cv;
  std::thread thread;
  uint64_t id = 0;
  bool joinable = true;
  bool finished = false;
};

struct ThreadSlot {
  std::shared_ptr<ThreadResource> resource;
  uint32_t generation = 0;
};

std::mutex registry_mutex;
std::vector<ThreadSlot> thread_slots;
uint32_t next_generation = 1;
std::atomic<uint64_t> next_thread_id{1};
std::atomic<int64_t> live_threads{0};

thread_local uint64_t tls_thread_id = 0;

bool decode_token(void* handle, uint32_t& index, uint32_t& generation) {
  const uintptr_t raw = reinterpret_cast<uintptr_t>(handle);
  const uint32_t encoded_index = static_cast<uint32_t>(raw & 0xffffffffu);
  generation = static_cast<uint32_t>(raw >> 32);
  if (encoded_index == 0 || generation == 0) return false;
  index = encoded_index - 1;
  return true;
}

std::shared_ptr<ThreadResource> find_thread(void* handle) {
  uint32_t index = 0;
  uint32_t generation = 0;
  if (!decode_token(handle, index, generation)) return nullptr;
  std::lock_guard<std::mutex> lock(registry_mutex);
  if (index >= thread_slots.size()) return nullptr;
  ThreadSlot& slot = thread_slots[index];
  if (slot.generation != generation || !slot.resource) return nullptr;
  return slot.resource;
}

// Removes the handle from the registry and returns the resource it named. A
// handle is retired by join or detach; any other call naming it is fatal.
std::shared_ptr<ThreadResource> take_thread(void* handle, const char* who) {
  uint32_t index = 0;
  uint32_t generation = 0;
  std::shared_ptr<ThreadResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    if (!decode_token(handle, index, generation) ||
        index >= thread_slots.size() ||
        thread_slots[index].generation != generation ||
        !thread_slots[index].resource)
      nrq_runtime_fatal(who);
    resource = std::move(thread_slots[index].resource);
  }
  {
    std::lock_guard<std::mutex> lock(resource->mutex);
    if (!resource->joinable) nrq_runtime_fatal(who);
    resource->joinable = false;
  }
  live_threads.fetch_sub(1, std::memory_order_relaxed);
  return resource;
}

void run_thread_body(std::shared_ptr<ThreadResource> resource,
                     nrq_thread_entry_fn entry, void* arg) {
  tls_thread_id = resource->id;
  // The GC mutator region makes this OS thread visible to the collector, so
  // managed allocations and root slots created by the body are traced.
  nrq_gc_mutator_enter();
  entry(arg);
  nrq_gc_mutator_leave();
  {
    std::lock_guard<std::mutex> lock(resource->mutex);
    resource->finished = true;
  }
  resource->done_cv.notify_all();
}

void* register_thread(const std::shared_ptr<ThreadResource>& resource) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  size_t index = 0;
  while (index < thread_slots.size() && thread_slots[index].resource) ++index;
  if (index == thread_slots.size()) thread_slots.emplace_back();
  if (next_generation == 0) next_generation = 1;
  ThreadSlot& slot = thread_slots[index];
  slot.generation = next_generation++;
  slot.resource = resource;
  const uint64_t raw = (static_cast<uint64_t>(slot.generation) << 32) |
                       (static_cast<uint64_t>(index) + 1);
  return reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
}

void* spawn_impl(nrq_thread_entry_fn entry, void* arg, const char* bad_entry,
                 bool* started) {
  if (started) *started = false;
  if (entry == nullptr) nrq_runtime_fatal(bad_entry);
  std::shared_ptr<ThreadResource> resource;
  try {
    resource = std::make_shared<ThreadResource>();
    resource->id = next_thread_id.fetch_add(1, std::memory_order_relaxed);
    resource->thread = std::thread([resource, entry, arg] {
      run_thread_body(resource, entry, arg);
    });
    if (started) *started = true;
  } catch (...) {
    return nullptr;
  }
  void* handle = nullptr;
  try {
    handle = register_thread(resource);
  } catch (...) {
    // Registration failed after the OS thread started. Join it before returning
    // failure: the entry owns its argument (and, for the no-argument form, the
    // launch record), so returning while it still runs would let the caller
    // free memory the thread is about to use. Joining also makes the failure
    // path deterministic for the launch record cleanup in spawn_noarg.
    if (resource->thread.joinable()) resource->thread.join();
    return nullptr;
  }
  live_threads.fetch_add(1, std::memory_order_relaxed);
  return handle;
}

struct NoArgCall {
  void (*entry)(void);
};

void noarg_entry(void* raw) {
  NoArgCall* call = static_cast<NoArgCall*>(raw);
  // Copy the function pointer before releasing the launch record: the new
  // thread solely owns this allocation.
  void (*entry)(void) = call->entry;
  delete call;
  entry();
}

}  // namespace

namespace nirq::runtime {

void release_thread_resources(bool wait) noexcept {
  std::vector<std::shared_ptr<ThreadResource>> doomed;
  {
    std::unique_lock<std::mutex> lock(registry_mutex, std::defer_lock);
    if (wait) lock.lock();
    else if (!lock.try_lock()) return;
    doomed.reserve(thread_slots.size());
    for (ThreadSlot& slot : thread_slots)
      if (slot.resource) doomed.push_back(std::move(slot.resource));
    thread_slots.clear();
  }
  for (auto& resource : doomed) {
    bool was_joinable = false;
    {
      std::lock_guard<std::mutex> state_lock(resource->mutex);
      was_joinable = resource->joinable;
      resource->joinable = false;
    }
    if (!was_joinable) continue;
    live_threads.fetch_sub(1, std::memory_order_relaxed);
    if (!resource->thread.joinable()) continue;
    const bool self = resource->thread.get_id() == std::this_thread::get_id();
    // Shutdown joins joinable handles so no worker outlives the runtime it may
    // still allocate from. A thread that is shutting the runtime down itself is
    // detached instead: joining itself could never make progress.
    if (wait && !self) resource->thread.join();
    else resource->thread.detach();
  }
}

}  // namespace nirq::runtime

extern "C" {

void* nrq_thread_spawn(nrq_thread_entry_fn entry, void* arg) {
  return spawn_impl(entry, arg, "thread.spawn received a null entry function", nullptr);
}

void* nrq_thread_spawn_noarg(void (*entry)(void)) {
  if (entry == nullptr) nrq_runtime_fatal("thread.spawn received a null entry function");
  NoArgCall* call = new (std::nothrow) NoArgCall{entry};
  if (call == nullptr) return nullptr;
  bool started = false;
  void* handle = spawn_impl(&noarg_entry, call,
                            "thread.spawn received a null entry function", &started);
  // Once the OS thread has started it owns the launch record, even when
  // registration fails and spawn_impl joins it before returning null.
  if (handle == nullptr && !started) delete call;
  return handle;
}

int32_t nrq_thread_join(void* handle) {
  auto resource = take_thread(handle, "thread.join received an invalid, joined or detached handle");
  if (resource->thread.get_id() == std::this_thread::get_id())
    nrq_runtime_fatal("thread.join cannot join the current thread");
  if (resource->thread.joinable()) resource->thread.join();
  return 0;
}

int32_t nrq_thread_detach(void* handle) {
  auto resource = take_thread(handle, "thread.detach received an invalid, joined or detached handle");
  if (resource->thread.joinable()) resource->thread.detach();
  return 0;
}

int32_t nrq_thread_is_finished(void* handle) {
  auto resource = find_thread(handle);
  if (!resource) nrq_runtime_fatal("thread.is_finished received an invalid handle");
  std::lock_guard<std::mutex> lock(resource->mutex);
  return resource->finished ? 1 : 0;
}

uint64_t nrq_thread_current_id(void) {
  if (tls_thread_id == 0)
    tls_thread_id = next_thread_id.fetch_add(1, std::memory_order_relaxed);
  return tls_thread_id;
}

uint64_t nrq_thread_id(void* handle) {
  auto resource = find_thread(handle);
  if (!resource) nrq_runtime_fatal("thread.id received an invalid handle");
  return resource->id;
}

void nrq_thread_sleep_ms(int64_t milliseconds) {
  if (milliseconds < 0) milliseconds = 0;
  std::mutex m;
  std::unique_lock<std::mutex> lock(m);
  std::condition_variable cv;
  cv.wait_for(lock, std::chrono::milliseconds(milliseconds), [] { return false; });
}

void nrq_thread_yield(void) {
  std::this_thread::yield();
}

int64_t nrq_thread_hardware_concurrency(void) {
  const unsigned count = std::thread::hardware_concurrency();
  return count == 0 ? 1 : static_cast<int64_t>(count);
}

int64_t nrq_thread_live_count(void) {
  return live_threads.load(std::memory_order_relaxed);
}

}  // extern "C"
