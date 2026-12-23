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
// Set while release_thread_resources drains the registry. Spawns that acquire
// the registry lock after the latch is set are rejected instead of being
// registered (and counted) after the shutdown drain has already passed them.
bool threads_closing = false;

thread_local uint64_t tls_thread_id = 0;

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
// Test seam: runs with the registry lock held after the slot is registered and
// before the OS thread is constructed, so a test can prove shutdown waits for
// construction instead of draining a slot whose std::thread is still empty.
void (*debug_thread_construction_hook)() = nullptr;

void run_thread_construction_hook() {
  if (debug_thread_construction_hook != nullptr) {
    auto hook = debug_thread_construction_hook;
    debug_thread_construction_hook = nullptr;
    hook();
  }
}
#else
void run_thread_construction_hook() {}
#endif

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

// Registers the handle and a live-count entry before the OS thread is started,
// so the entry body can observe itself in the live count from its first
// instruction. Returns null while a shutdown drain is in progress. Caller
// holds `registry_mutex`, which also stays held across std::thread construction
// so a shutdown drain cannot observe a registered slot whose thread object is
// still empty and return before the OS thread exists.
void* register_thread_locked(const std::shared_ptr<ThreadResource>& resource) {
  if (threads_closing) return nullptr;
  size_t index = 0;
  while (index < thread_slots.size() && thread_slots[index].resource) ++index;
  if (index == thread_slots.size()) thread_slots.emplace_back();
  if (next_generation == 0) next_generation = 1;
  ThreadSlot& slot = thread_slots[index];
  slot.generation = next_generation++;
  slot.resource = resource;
  live_threads.fetch_add(1, std::memory_order_relaxed);
  const uint64_t raw = (static_cast<uint64_t>(slot.generation) << 32) |
                       (static_cast<uint64_t>(index) + 1);
  return reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
}

// Undoes register_thread_locked when the OS thread could not be started.
// Caller holds `registry_mutex`.
void unregister_thread_locked(void* handle) {
  uint32_t index = 0;
  uint32_t generation = 0;
  if (!decode_token(handle, index, generation)) return;
  if (index >= thread_slots.size()) return;
  ThreadSlot& slot = thread_slots[index];
  if (slot.generation != generation || !slot.resource) return;
  slot.resource.reset();
  slot.generation = 0;
  live_threads.fetch_sub(1, std::memory_order_relaxed);
}

void* spawn_impl(nrq_thread_entry_fn entry, void* arg, const char* bad_entry,
                 bool* started) {
  if (started) *started = false;
  if (entry == nullptr) nrq_runtime_fatal(bad_entry);
  std::shared_ptr<ThreadResource> resource;
  try {
    resource = std::make_shared<ThreadResource>();
  } catch (...) {
    return nullptr;
  }
  resource->id = next_thread_id.fetch_add(1, std::memory_order_relaxed);

  std::lock_guard<std::mutex> lock(registry_mutex);
  void* handle = nullptr;
  try {
    handle = register_thread_locked(resource);
  } catch (...) {
    return nullptr;
  }
  if (handle == nullptr) return nullptr;
  run_thread_construction_hook();
  try {
    // Construct the thread while the registry lock is held: a shutdown drain
    // acquires the same lock, so it either rejects this spawn (threads_closing)
    // or sees a joinable thread it can join before returning. It can never
    // take the slot while `resource->thread` has no OS thread yet.
    resource->thread = std::thread([resource, entry, arg] {
      run_thread_body(resource, entry, arg);
    });
    if (started) *started = true;
  } catch (...) {
    // The OS thread never started, so the entry does not own its argument and
    // the registration must be rolled back before reporting failure.
    unregister_thread_locked(handle);
    return nullptr;
  }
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
    // Close the spawn gate while the drain runs so a concurrent spawn cannot
    // register a handle that this drain has already passed.
    threads_closing = true;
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
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    threads_closing = false;
  }
}

}  // namespace nirq::runtime

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" void nrq_debug_set_thread_construction_hook(void (*hook)(void)) {
  debug_thread_construction_hook = hook;
}
#endif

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
