#include "test_harness.h"

#include <cstdint>
#include <algorithm>
#include <array>
#include <chrono>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include "nirqoba/runtime/allocator.h"

using namespace std;

namespace {

uint64_t current_process_id() {
#if defined(_WIN32)
  return static_cast<uint64_t>(_getpid());
#else
  return static_cast<uint64_t>(getpid());
#endif
}

string path_to_utf8(const std::filesystem::path& path) {
  const std::u8string utf8 = path.u8string();
  return string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

std::filesystem::path unique_temp_path(const char* stem) {
  static std::atomic<uint64_t> sequence{0};
  const uint64_t stamp = static_cast<uint64_t>(
      chrono::steady_clock::now().time_since_epoch().count());
  const uint64_t ordinal = sequence.fetch_add(1, memory_order_relaxed);
  return std::filesystem::temp_directory_path() /
         ("nrq_" + string(stem) + "_" + to_string(current_process_id()) + "_" +
          to_string(stamp) + "_" + to_string(ordinal) + ".bin");
}

void* test_aligned_malloc(size_t bytes, size_t alignment) {
  alignment = std::max(alignment, sizeof(void*));
#if defined(_WIN32)
  return _aligned_malloc(bytes, alignment);
#else
  void* pointer = nullptr;
  if (posix_memalign(&pointer, alignment, bytes) != 0) return nullptr;
  return pointer;
#endif
}

void test_aligned_free(void* pointer) {
#if defined(_WIN32)
  _aligned_free(pointer);
#else
  std::free(pointer);
#endif
}

struct CustomAllocatorState {
  size_t last_bytes = 0;
  size_t last_alignment = 0;
  int allocations = 0;
  int deallocations = 0;
  bool destroyed = false;
  bool fail_allocation = false;
};

struct BlockingAllocatorState {
  std::mutex mutex;
  std::condition_variable condition;
  bool entered = false;
  bool release = false;
};

struct BlockingDeallocateState {
  std::mutex mutex;
  std::condition_variable condition;
  bool entered = false;
  bool release = false;
  bool all_zero = true;
};

struct BlockingReallocateState {
  std::mutex mutex;
  std::condition_variable condition;
  bool block = false;
  bool entered = false;
  bool release = false;
};

void* blocking_allocate(void* context, size_t bytes, size_t alignment) {
  auto* state = static_cast<BlockingAllocatorState*>(context);
  {
    std::unique_lock<std::mutex> lock(state->mutex);
    state->entered = true;
    state->condition.notify_all();
    state->condition.wait(lock, [&] { return state->release; });
  }
  return test_aligned_malloc(bytes, std::max(alignment, sizeof(void*)));
}

void blocking_deallocate(void*, void* pointer, size_t, size_t) {
  test_aligned_free(pointer);
}

void* blocking_deallocate_allocate(void*, size_t bytes, size_t alignment) {
  return test_aligned_malloc(bytes, std::max(alignment, sizeof(void*)));
}

void blocking_deallocate_wait(void* context, void* pointer, size_t bytes, size_t) {
  auto* state = static_cast<BlockingDeallocateState*>(context);
  bool all_zero = true;
  const auto* contents = static_cast<const unsigned char*>(pointer);
  for (size_t index = 0; index < bytes; ++index)
    all_zero = all_zero && contents[index] == 0;
  {
    std::unique_lock<std::mutex> lock(state->mutex);
    state->all_zero = all_zero;
    state->entered = true;
    state->condition.notify_all();
    state->condition.wait(lock, [&] { return state->release; });
  }
  test_aligned_free(pointer);
}

void* blocking_reallocate_allocate(void* context, size_t bytes,
                                   size_t alignment) {
  auto* state = static_cast<BlockingReallocateState*>(context);
  {
    std::unique_lock<std::mutex> lock(state->mutex);
    if (state->block) {
      state->entered = true;
      state->condition.notify_all();
      state->condition.wait(lock, [&] { return state->release; });
    }
  }
  return test_aligned_malloc(bytes, std::max(alignment, sizeof(void*)));
}

void blocking_reallocate_deallocate(void*, void* pointer, size_t, size_t) {
  test_aligned_free(pointer);
}

void* custom_allocate(void* context, size_t bytes, size_t alignment) {
  auto* state = static_cast<CustomAllocatorState*>(context);
  if (state->fail_allocation) return nullptr;
  state->last_bytes = bytes;
  state->last_alignment = alignment;
  ++state->allocations;
  return test_aligned_malloc(bytes, std::max(alignment, sizeof(void*)));
}

void custom_deallocate(void* context, void* pointer, size_t bytes,
                       size_t alignment) {
  auto* state = static_cast<CustomAllocatorState*>(context);
  state->last_bytes = bytes;
  state->last_alignment = alignment;
  ++state->deallocations;
  test_aligned_free(pointer);
}

void custom_destroy(void* context) {
  static_cast<CustomAllocatorState*>(context)->destroyed = true;
}

// Hands out one fixed buffer for two request sizes, so a reallocation and a
// concurrent release can name the same address without a real heap reusing it.
struct RecycledAddressState {
  std::mutex mutex;
  std::condition_variable condition;
  void* shared = nullptr;
  bool retire_entered = false;
  bool retire_release = false;
  bool grow_deallocated = false;
};

void* recycled_address_allocate(void* context, size_t bytes,
                                size_t alignment) {
  auto* state = static_cast<RecycledAddressState*>(context);
  if (bytes == 64 || bytes == 256) return state->shared;
  return test_aligned_malloc(bytes, std::max(alignment, sizeof(void*)));
}

void recycled_address_deallocate(void* context, void* pointer, size_t,
                                 size_t) {
  auto* state = static_cast<RecycledAddressState*>(context);
  if (pointer != state->shared) {
    test_aligned_free(pointer);
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->grow_deallocated = true;
    }
    state->condition.notify_all();
    return;
  }
  std::unique_lock<std::mutex> lock(state->mutex);
  if (!state->retire_entered) {
    state->retire_entered = true;
    state->condition.notify_all();
    state->condition.wait(lock, [&] { return state->retire_release; });
  }
}

void fatal_secure_zero_interior() {
  auto* secret = static_cast<unsigned char*>(nrq_memory_secure_allocate(32, 16));
  nrq_memory_secure_zero(secret + 1, 1);
}

void fatal_secure_zero_oversized() {
  void* secret = nrq_memory_secure_allocate(32, 16);
  nrq_memory_secure_zero(secret, 33);
}

void fatal_secure_zero_overflow() {
  void* secret = nrq_memory_secure_allocate(32, 16);
  nrq_memory_secure_zero(secret, SIZE_MAX);
}

void fatal_secure_zero_non_secure() {
  void* plain = nrq_memory_allocate(32, 16);
  nrq_memory_secure_zero(plain, 32);
}

void fatal_secure_zero_shared() {
  void* shared = nrq_memory_shared_allocate(32, 16);
  nrq_memory_secure_zero(shared, 32);
}

void fatal_deallocate_secure() {
  void* secret = nrq_memory_secure_allocate(32, 16);
  nrq_memory_deallocate_checked(secret);
}

void fatal_reallocate_secure() {
  void* secret = nrq_memory_secure_allocate(32, 16);
  (void)nrq_memory_reallocate(secret, 64);
}

void fatal_reallocate_secure_zero_bytes() {
  void* secret = nrq_memory_secure_allocate(32, 16);
  (void)nrq_memory_reallocate(secret, 0);
}

void fatal_secure_release_non_secure() {
  void* plain = nrq_memory_allocate(32, 16);
  nrq_memory_secure_release(plain);
}

void fatal_secure_release_shared() {
  void* shared = nrq_memory_shared_allocate(32, 16);
  nrq_memory_secure_release(shared);
}

void fatal_secure_release_double() {
  void* secret = nrq_memory_secure_allocate(32, 16);
  nrq_memory_secure_release(secret);
  nrq_memory_secure_release(secret);
}

void fatal_secure_duplicate_oversized() {
  void* source = nrq_memory_secure_allocate(32, 16);
  (void)nrq_memory_secure_duplicate(source, 33, 16);
}

void fatal_secure_duplicate_interior() {
  auto* source = static_cast<unsigned char*>(
      nrq_memory_secure_allocate(32, 16));
  (void)nrq_memory_secure_duplicate(source + 1, 1, 1);
}

void fatal_secure_duplicate_non_secure() {
  void* plain = nrq_memory_allocate(32, 16);
  (void)nrq_memory_secure_duplicate(plain, 16, 16);
}

void fatal_secure_duplicate_shared() {
  void* shared = nrq_memory_shared_allocate(32, 16);
  (void)nrq_memory_secure_duplicate(shared, 16, 16);
}

void fatal_secure_duplicate_released() {
  void* source = nrq_memory_secure_allocate(32, 16);
  nrq_memory_secure_release(source);
  (void)nrq_memory_secure_duplicate(source, 16, 16);
}

struct RejectingSecureAllocatorState {
  bool reject = true;
  int allocation_calls = 0;
};

void* rejecting_secure_allocate(void* context, size_t bytes,
                                size_t alignment) {
  auto* state = static_cast<RejectingSecureAllocatorState*>(context);
  ++state->allocation_calls;
  if (state->reject) return nullptr;
  return test_aligned_malloc(bytes, std::max(alignment, sizeof(void*)));
}

void rejecting_secure_deallocate(void*, void* pointer, size_t, size_t) {
  test_aligned_free(pointer);
}

struct ZeroCheckingDeallocateState {
  bool all_zero = false;
  size_t observed_bytes = 0;
};

void* zero_checking_allocate(void*, size_t bytes, size_t alignment) {
  return test_aligned_malloc(bytes, std::max(alignment, sizeof(void*)));
}

void zero_checking_deallocate(void* context, void* pointer, size_t bytes,
                              size_t) {
  auto* state = static_cast<ZeroCheckingDeallocateState*>(context);
  bool all_zero = true;
  const auto* contents = static_cast<const unsigned char*>(pointer);
  for (size_t index = 0; index < bytes; ++index)
    all_zero = all_zero && contents[index] == 0;
  state->all_zero = all_zero;
  state->observed_bytes = bytes;
  test_aligned_free(pointer);
}

}  // namespace

TEST(AllocatorTest, StrategiesHonorAlignmentAndLifecycle) {
  const NrqAllocatorKind kinds[] = {
      NRQ_ALLOCATOR_GENERAL, NRQ_ALLOCATOR_POOL, NRQ_ALLOCATOR_ARENA,
      NRQ_ALLOCATOR_STACK, NRQ_ALLOCATOR_SLAB, NRQ_ALLOCATOR_BUDDY,
      NRQ_ALLOCATOR_FREE_LIST, NRQ_ALLOCATOR_TLSF};
  for (NrqAllocatorKind kind : kinds) {
    void* allocator = nrq_allocator_create(kind, 64 * 1024);
    ASSERT_NE(allocator, nullptr);
    ASSERT_EQ(nrq_memory_allocator_kind(
                  static_cast<uint64_t>(reinterpret_cast<uintptr_t>(allocator))),
              static_cast<int32_t>(kind));
    void* previous = nrq_memory_use_allocator(allocator);
    void* pointer = nrq_memory_allocate(37, 4096);
    ASSERT_NE(pointer, nullptr);
    ASSERT_EQ(reinterpret_cast<uintptr_t>(pointer) % 4096, uintptr_t{0});
    nrq_memory_deallocate_checked(pointer);
    ASSERT_EQ(nrq_memory_use_allocator(previous), allocator);
    ASSERT_EQ(nrq_allocator_reset(allocator), int32_t{1});
    ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
  }
  ASSERT_EQ(nrq_memory_allocator_kind(uint64_t{0}),
            static_cast<int32_t>(NRQ_ALLOCATOR_GENERAL));
  ASSERT_EQ(nrq_memory_allocator_kind(uint64_t{1}), int32_t{-1});
}

TEST(AllocatorTest, CustomCallbacksReceiveOriginalSizeAndAlignment) {
  CustomAllocatorState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, custom_allocate, custom_deallocate, custom_destroy};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  ASSERT_EQ(nrq_memory_allocator_kind(static_cast<uint64_t>(
                reinterpret_cast<uintptr_t>(allocator))),
            static_cast<int32_t>(NRQ_ALLOCATOR_CUSTOM));
  void* previous = nrq_memory_use_allocator(allocator);
  state.fail_allocation = true;
  ASSERT_EQ(nrq_memory_allocate(31, 64), nullptr);
  state.fail_allocation = false;
  void* pointer = nrq_memory_allocate(31, 64);
  ASSERT_NE(pointer, nullptr);
  ASSERT_EQ(reinterpret_cast<uintptr_t>(pointer) % 64, uintptr_t{0});
  ASSERT_EQ(state.allocations, 1);
  nrq_memory_deallocate_checked(pointer);
  ASSERT_EQ(state.deallocations, 1);
  ASSERT_EQ(state.last_bytes, size_t{31});
  ASSERT_EQ(state.last_alignment, size_t{64});
  ASSERT_EQ(nrq_memory_use_allocator(previous), allocator);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
  ASSERT_TRUE(state.destroyed);
}

TEST(AllocatorTest, InFlightExplicitAllocationPreventsAllocatorDestruction) {
  BlockingAllocatorState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, blocking_allocate, blocking_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  std::atomic<void*> result = nullptr;
  std::thread worker([&] {
    result = nrq_memory_allocate_from(allocator, 128, 64);
  });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.entered; });
  }
  const int32_t destroy_while_allocating = nrq_allocator_destroy(allocator);
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.release = true;
  }
  state.condition.notify_all();
  worker.join();
  ASSERT_EQ(destroy_while_allocating, int32_t{0});
  void* pointer = result.load();
  ASSERT_NE(pointer, nullptr);
  nrq_memory_deallocate_checked(pointer);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, DeallocationDoesNotHoldTheGlobalAllocatorRegistryLock) {
  BlockingDeallocateState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, blocking_deallocate_allocate, blocking_deallocate_wait, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* pointer = nrq_memory_allocate_from(allocator, 128, 64);
  ASSERT_NE(pointer, nullptr);
  std::thread worker([&] { nrq_memory_deallocate_checked(pointer); });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.entered; });
  }
  void* unrelated = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.release = true;
  }
  state.condition.notify_all();
  worker.join();
  ASSERT_NE(unrelated, nullptr);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
  ASSERT_EQ(nrq_allocator_destroy(unrelated), int32_t{1});
}

TEST(AllocatorTest, ExplicitReleaseRecordKeepsAllocatorAliveWithoutOperationPin) {
  BlockingDeallocateState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, blocking_deallocate_allocate, blocking_deallocate_wait, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* pointer = nrq_memory_allocate_from(allocator, 128, 64);
  ASSERT_NE(pointer, nullptr);
  std::thread worker([&] { nrq_memory_deallocate_checked(pointer); });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.entered; });
  }
  // The in-flight ownership record is the lifetime reference. Destroy and reset
  // must both see it even though the deallocation path no longer increments the
  // operation pin.
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{0});
  ASSERT_EQ(nrq_allocator_reset(allocator), int32_t{0});
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.release = true;
  }
  state.condition.notify_all();
  worker.join();
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, ExplicitReallocationRecordKeepsAllocatorAliveWithoutOperationPin) {
  BlockingReallocateState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, blocking_reallocate_allocate,
      blocking_reallocate_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* pointer = nrq_memory_allocate_from(allocator, 32, 16);
  ASSERT_NE(pointer, nullptr);
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.block = true;
  }
  std::atomic<void*> resized = nullptr;
  std::thread worker([&] { resized = nrq_memory_reallocate(pointer, 256); });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.entered; });
  }
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{0});
  ASSERT_EQ(nrq_allocator_reset(allocator), int32_t{0});
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.release = true;
  }
  state.condition.notify_all();
  worker.join();
  void* replacement = resized.load();
  ASSERT_NE(replacement, nullptr);
  nrq_memory_deallocate_checked(replacement);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, SecureReleaseDoesNotHoldTheGlobalAllocatorRegistryLock) {
  BlockingDeallocateState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, blocking_deallocate_allocate, blocking_deallocate_wait, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* previous = nrq_memory_use_allocator(allocator);
  void* pointer = nrq_memory_secure_allocate(128, 64);
  ASSERT_EQ(nrq_memory_use_allocator(previous), allocator);
  ASSERT_NE(pointer, nullptr);
  std::memset(pointer, 0xA5, 128);
  std::thread worker([&] { nrq_memory_secure_release(pointer); });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.entered; });
  }
  void* unrelated = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.release = true;
  }
  state.condition.notify_all();
  worker.join();
  ASSERT_NE(unrelated, nullptr);
  ASSERT_TRUE(state.all_zero);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
  ASSERT_EQ(nrq_allocator_destroy(unrelated), int32_t{1});
}

TEST(AllocatorTest, ReallocationDoesNotHoldTheGlobalAllocatorRegistryLock) {
  BlockingReallocateState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, blocking_reallocate_allocate,
      blocking_reallocate_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* pointer = nrq_memory_allocate_from(allocator, 32, 16);
  ASSERT_NE(pointer, nullptr);
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.block = true;
  }
  std::atomic<void*> resized = nullptr;
  std::thread worker([&] { resized = nrq_memory_reallocate(pointer, 256); });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.entered; });
  }
  void* unrelated = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.release = true;
  }
  state.condition.notify_all();
  worker.join();
  void* new_pointer = resized.load();
  ASSERT_NE(unrelated, nullptr);
  ASSERT_NE(new_pointer, nullptr);
  nrq_memory_deallocate_checked(new_pointer);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
  ASSERT_EQ(nrq_allocator_destroy(unrelated), int32_t{1});
}

TEST(AllocatorTest, ReallocationWaitsForARecycledAddressThatIsStillRetiring) {
  RecycledAddressState state;
  void* shared = test_aligned_malloc(4096, 64);
  ASSERT_NE(shared, nullptr);
  state.shared = shared;
  const NrqCustomAllocatorVTable callbacks{
      &state, recycled_address_allocate, recycled_address_deallocate, nullptr};
  // Two allocator instances share the callbacks but keep separate live sets, so
  // each can legitimately name `shared`: the retiring block of one is the
  // reallocation result of the other.
  void* retiring_allocator = nrq_allocator_create_custom(&callbacks);
  void* growing_allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(retiring_allocator, nullptr);
  ASSERT_NE(growing_allocator, nullptr);

  void* retiring = nrq_memory_allocate_from(retiring_allocator, 64, 64);
  ASSERT_EQ(retiring, shared);
  void* growing = nrq_memory_allocate_from(growing_allocator, 128, 64);
  ASSERT_NE(growing, nullptr);
  ASSERT_NE(growing, shared);

  std::thread release_thread([&] { nrq_memory_deallocate_checked(retiring); });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.retire_entered; });
  }

  std::atomic<void*> replacement = nullptr;
  std::thread grow_thread(
      [&] { replacement = nrq_memory_reallocate(growing, 256); });
  // The reallocation has now released its source block and is about to claim
  // `shared` in the registry. `retiring` still owns the record there, so the
  // claim has to wait for the release below instead of reporting a conflict.
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.grow_deallocated; });
    state.retire_release = true;
  }
  state.condition.notify_all();
  release_thread.join();
  grow_thread.join();

  ASSERT_EQ(replacement.load(), shared);
  nrq_memory_deallocate_checked(shared);
  ASSERT_EQ(nrq_allocator_destroy(retiring_allocator), int32_t{1});
  ASSERT_EQ(nrq_allocator_destroy(growing_allocator), int32_t{1});
  test_aligned_free(shared);
}

TEST(AllocatorTest, AllocatorStatisticsDoNotHoldTheGlobalRegistryLock) {
  BlockingAllocatorState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, blocking_allocate, blocking_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  std::atomic<void*> allocation = nullptr;
  std::thread allocator_worker([&] {
    allocation = nrq_memory_allocate_from(allocator, 128, 64);
  });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.entered; });
  }

  std::atomic<bool> query_started = false;
  std::thread query_worker([&] {
    query_started = true;
    (void)nrq_memory_allocator_free_bytes(
        static_cast<uint64_t>(reinterpret_cast<uintptr_t>(allocator)));
    (void)nrq_memory_profiler_capture();
  });
  while (!query_started.load()) std::this_thread::yield();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));

  std::atomic<bool> creator_finished = false;
  std::atomic<void*> unrelated = nullptr;
  std::thread creator_worker([&] {
    unrelated = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
    creator_finished = true;
  });
  for (int attempt = 0; attempt < 100 && !creator_finished.load(); ++attempt)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  const bool created_before_allocator_callback = creator_finished.load();

  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.release = true;
  }
  state.condition.notify_all();
  allocator_worker.join();
  query_worker.join();
  creator_worker.join();
  void* pointer = allocation.load();
  ASSERT_NE(pointer, nullptr);
  nrq_memory_deallocate_checked(pointer);
  ASSERT_NE(unrelated.load(), nullptr);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
  ASSERT_EQ(nrq_allocator_destroy(unrelated.load()), int32_t{1});
  ASSERT_TRUE(created_before_allocator_callback);
}

TEST(AllocatorTest, InFlightAllocationPreventsAllocatorReset) {
  BlockingAllocatorState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, blocking_allocate, blocking_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  std::atomic<void*> result = nullptr;
  std::thread worker([&] {
    result = nrq_memory_allocate_from(allocator, 128, 64);
  });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.entered; });
  }
  const int32_t reset_while_allocating = nrq_allocator_reset(allocator);
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.release = true;
  }
  state.condition.notify_all();
  worker.join();
  ASSERT_EQ(reset_while_allocating, int32_t{0});
  void* pointer = result.load();
  ASSERT_NE(pointer, nullptr);
  nrq_memory_deallocate_checked(pointer);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, ResetPreservesLiveAllocationOwners) {
  void* allocator = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 4096);
  ASSERT_NE(allocator, nullptr);
  auto* pointer = static_cast<unsigned char*>(
      nrq_memory_allocate_from(allocator, 32, 16));
  ASSERT_NE(pointer, nullptr);
  pointer[0] = 73;
  ASSERT_EQ(nrq_allocator_reset(allocator), int32_t{0});
  ASSERT_EQ(static_cast<int>(pointer[0]), 73);
  nrq_memory_deallocate_checked(pointer);
  ASSERT_EQ(nrq_allocator_reset(allocator), int32_t{1});
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, ConcurrentSharedRetainsAndReleasesKeepFinalOwnerAlive) {
  void* pointer = nrq_memory_shared_allocate(64, 16);
  ASSERT_NE(pointer, nullptr);
  constexpr size_t kWorkers = 8;
  std::atomic<size_t> ready = 0;
  std::atomic<size_t> failures = 0;
  std::atomic<bool> release_now = false;
  std::vector<std::thread> workers;
  for (size_t index = 0; index < kWorkers; ++index) {
    workers.emplace_back([&] {
      const bool retained = nrq_memory_shared_retain(pointer) != nullptr;
      if (!retained) ++failures;
      ++ready;
      if (!retained) return;
      while (!release_now.load()) std::this_thread::yield();
      if (nrq_memory_shared_release(pointer) != 1) ++failures;
    });
  }
  while (ready.load() != kWorkers) std::this_thread::yield();
  const uint64_t count_while_retained = nrq_memory_shared_count(pointer);
  release_now = true;
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(count_while_retained, static_cast<uint64_t>(kWorkers + 1));
  ASSERT_EQ(failures.load(), size_t{0});
  ASSERT_EQ(nrq_memory_shared_count(pointer), uint64_t{1});
  ASSERT_EQ(nrq_memory_shared_release(pointer), int32_t{1});
  ASSERT_EQ(nrq_memory_shared_count(pointer), uint64_t{0});
}

TEST(AllocatorTest, SharedRootMetadataHandlesInlineAndOverflowOffsets) {
  // Four managed fields stay in the inline metadata; ten force the vector
  // fallback. Both must register, release, and restore the same layout.
  for (const size_t count : {size_t{4}, size_t{10}}) {
    std::array<size_t, 10> offsets{};
    for (size_t index = 0; index < count; ++index)
      offsets[index] = index * sizeof(void*);
    void* pointer = nrq_memory_shared_allocate_rooted(
        128, 16, 128, offsets.data(), count);
    ASSERT_NE(pointer, nullptr);
    ASSERT_EQ(nrq_memory_shared_count(pointer), uint64_t{1});
    ASSERT_EQ(nrq_memory_shared_release(pointer), int32_t{1});
  }
}

TEST(AllocatorTest, SharedControlShardsAllowIndependentObjectsToProgress) {
  constexpr size_t kObjects = 64;
  std::array<void*, kObjects> pointers{};
  for (void*& pointer : pointers) {
    pointer = nrq_memory_shared_allocate(32, 16);
    ASSERT_NE(pointer, nullptr);
  }
  std::atomic<size_t> failures = 0;
  std::vector<std::thread> workers;
  for (size_t index = 0; index < kObjects; index += 2) {
    workers.emplace_back([&, index] {
      for (size_t round = 0; round < 512; ++round) {
        if (nrq_memory_shared_retain(pointers[index]) == nullptr) {
          ++failures;
          return;
        }
        if (nrq_memory_shared_release(pointers[index]) != 1) ++failures;
        if (nrq_memory_shared_retain(pointers[index + 1]) == nullptr) {
          ++failures;
          return;
        }
        if (nrq_memory_shared_release(pointers[index + 1]) != 1) ++failures;
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(failures.load(), size_t{0});
  for (void* pointer : pointers) {
    ASSERT_EQ(nrq_memory_shared_count(pointer), uint64_t{1});
    ASSERT_EQ(nrq_memory_shared_release(pointer), int32_t{1});
  }
}

TEST(AllocatorTest, ArenaResetRetainsItsCapacityBoundedInitialChunk) {
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 4096);
  ASSERT_NE(arena, nullptr);
  void* first = nrq_memory_allocate_from(arena, 64, 16);
  ASSERT_NE(first, nullptr);
  nrq_memory_deallocate_checked(first);
  ASSERT_EQ(nrq_allocator_reset(arena), int32_t{1});
  void* reused = nrq_memory_allocate_from(arena, 64, 16);
  ASSERT_NE(reused, nullptr);
  ASSERT_EQ(reused, first);
  nrq_memory_deallocate_checked(reused);
  ASSERT_EQ(nrq_allocator_destroy(arena), int32_t{1});
}

TEST(AllocatorTest, FinalSharedReleaseDoesNotHoldTheGlobalRegistryLock) {
  BlockingDeallocateState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, blocking_deallocate_allocate, blocking_deallocate_wait, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* previous = nrq_memory_set_default_allocator(allocator);
  void* pointer = nrq_memory_shared_allocate(128, 64);
  ASSERT_NE(pointer, nullptr);
  ASSERT_EQ(nrq_memory_set_default_allocator(previous), allocator);
  std::atomic<int32_t> released = 0;
  std::thread worker([&] { released = nrq_memory_shared_release(pointer); });
  {
    std::unique_lock<std::mutex> lock(state.mutex);
    state.condition.wait(lock, [&] { return state.entered; });
  }
  ASSERT_EQ(nrq_memory_shared_count(pointer), uint64_t{0});
  ASSERT_EQ(nrq_memory_shared_retain(pointer), nullptr);
  ASSERT_EQ(nrq_memory_shared_release(pointer), int32_t{0});
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{0});
  ASSERT_EQ(nrq_allocator_reset(allocator), int32_t{0});
  void* unrelated = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.release = true;
  }
  state.condition.notify_all();
  worker.join();
  ASSERT_NE(unrelated, nullptr);
  ASSERT_EQ(released.load(), int32_t{1});
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
  ASSERT_EQ(nrq_allocator_destroy(unrelated), int32_t{1});
}

TEST(AllocatorTest, PoolRejectsRequestsLargerThanItsCapacity) {
  void* allocator = nrq_allocator_create(NRQ_ALLOCATOR_POOL, 32);
  ASSERT_NE(allocator, nullptr);
  void* previous = nrq_memory_use_allocator(allocator);
  ASSERT_EQ(nrq_memory_allocate(64, 8), nullptr);
  ASSERT_EQ(nrq_memory_use_allocator(previous), allocator);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, PerAllocationAllocatorDoesNotChangeThreadSelection) {
  void* allocator = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 4096);
  ASSERT_NE(allocator, nullptr);
  ASSERT_EQ(nrq_memory_get_allocator(), nullptr);
  void* pointer = nrq_memory_allocate_from(allocator, 48, 16);
  ASSERT_NE(pointer, nullptr);
  ASSERT_EQ(nrq_memory_get_allocator(), nullptr);
  nrq_memory_deallocate_checked(pointer);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, ArenaResetInvalidatesLiveAllocationsAndReusesStorage) {
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 64);
  ASSERT_NE(arena, nullptr);
  void* first = nrq_memory_allocate_from(arena, 32, 8);
  ASSERT_NE(first, nullptr);
  void* second = nrq_memory_allocate_from(arena, 32, 8);
  ASSERT_NE(second, nullptr);
  // The ordinary reset contract still refuses live owners; the arena bulk reset
  // deliberately invalidates them and releases the backing chunks.
  ASSERT_EQ(nrq_allocator_reset(arena), int32_t{0});
  ASSERT_EQ(nrq_arena_reset(arena), int32_t{1});
  void* reused = nrq_memory_allocate_from(arena, 32, 8);
  ASSERT_NE(reused, nullptr);
  std::memset(reused, 0x5a, 32);
  ASSERT_EQ(static_cast<unsigned char*>(reused)[31], 0x5a);
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{1});
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{0});
}

TEST(AllocatorTest, ArenaAlignsRequestsAndGrowsAdditionalBlocks) {
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 16);
  ASSERT_NE(arena, nullptr);
  void* small = nrq_memory_allocate_from(arena, 1, 1);
  ASSERT_NE(small, nullptr);
  void* large = nrq_memory_allocate_from(arena, 256, 64);
  ASSERT_NE(large, nullptr);
  ASSERT_EQ(reinterpret_cast<uintptr_t>(large) % 64, uintptr_t{0});
  ASSERT_EQ(nrq_arena_reset(arena), int32_t{1});
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{1});
}

TEST(AllocatorTest, PoolReleaseReturnsSlotForReuse) {
  void* pool = nrq_allocator_create(NRQ_ALLOCATOR_POOL, 64);
  ASSERT_NE(pool, nullptr);
  void* first = nrq_memory_allocate_from(pool, 32, 8);
  ASSERT_NE(first, nullptr);
  nrq_memory_deallocate_checked(first);
  void* reused = nrq_memory_allocate_from(pool, 32, 8);
  ASSERT_EQ(reused, first);
  nrq_memory_deallocate_checked(reused);
  ASSERT_EQ(nrq_arena_destroy(pool), int32_t{1});
}

TEST(AllocatorTest, PoolBulkResetInvalidatesLiveSlots) {
  void* pool = nrq_allocator_create(NRQ_ALLOCATOR_POOL, 64);
  ASSERT_NE(pool, nullptr);
  void* first = nrq_memory_allocate_from(pool, 32, 8);
  ASSERT_NE(first, nullptr);
  ASSERT_EQ(nrq_arena_reset(pool), int32_t{1});
  void* second = nrq_memory_allocate_from(pool, 32, 8);
  ASSERT_NE(second, nullptr);
  ASSERT_EQ(nrq_arena_destroy(pool), int32_t{1});
}

TEST(AllocatorTest, ArenaBulkOperationsRejectNonRegionAllocators) {
  void* general = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
  ASSERT_NE(general, nullptr);
  ASSERT_EQ(nrq_arena_reset(general), int32_t{0});
  ASSERT_EQ(nrq_arena_destroy(general), int32_t{0});
  ASSERT_EQ(nrq_allocator_destroy(general), int32_t{1});
}

TEST(AllocatorTest, TlsfReusesAndCoalescesMixedSizeBlocks) {
  void* allocator = nrq_allocator_create(NRQ_ALLOCATOR_TLSF, 64 * 1024);
  ASSERT_NE(allocator, nullptr);
  void* previous = nrq_memory_use_allocator(allocator);
  std::vector<void*> allocations;
  for (size_t index = 0; index < 80; ++index) {
    const size_t bytes = 17 + (index * 37) % 511;
    const size_t alignment = size_t{1} << (3 + index % 5);
    void* pointer = nrq_memory_allocate(bytes, alignment);
    ASSERT_NE(pointer, nullptr);
    ASSERT_EQ(reinterpret_cast<uintptr_t>(pointer) % alignment, uintptr_t{0});
    allocations.push_back(pointer);
  }
  for (auto pointer = allocations.rbegin(); pointer != allocations.rend(); ++pointer)
    nrq_memory_deallocate_checked(*pointer);
  void* large = nrq_memory_allocate(48 * 1024, 16);
  ASSERT_NE(large, nullptr);
  nrq_memory_deallocate_checked(large);
  ASSERT_EQ(nrq_memory_use_allocator(previous), allocator);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, ContiguousArrayAllocationHonorsExplicitAlignment) {
  void* values = nrq_memory_allocate_array(32, sizeof(uint64_t), 64);
  ASSERT_NE(values, nullptr);
  ASSERT_EQ(reinterpret_cast<uintptr_t>(values) % uintptr_t{64}, uintptr_t{0});
  nrq_memory_deallocate_checked(values);
  ASSERT_EQ(nrq_memory_allocate_array(SIZE_MAX, 2, 64), nullptr);
}

TEST(AllocatorTest, ContiguousArrayAllocationFromExplicitAllocatorHonorsAlignmentAndHandlesFailures) {
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 4096);
  ASSERT_NE(arena, nullptr);
  void* values = nrq_memory_allocate_array_from(arena, 32, sizeof(uint64_t), 64);
  ASSERT_NE(values, nullptr);
  ASSERT_EQ(reinterpret_cast<uintptr_t>(values) % uintptr_t{64}, uintptr_t{0});
  ASSERT_EQ(nrq_memory_allocate_array_from(arena, SIZE_MAX, 2, 64), nullptr);
  ASSERT_EQ(nrq_memory_allocate_array_from(arena, 0, sizeof(uint64_t), 64), nullptr);
  nrq_memory_deallocate_checked(values);
  ASSERT_EQ(nrq_allocator_destroy(arena), int32_t{1});
}

TEST(AllocatorTest, ConcurrentUsersKeepAllocatorAliveUntilThreadExit) {
  void* allocator = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
  ASSERT_NE(allocator, nullptr);
  std::atomic<bool> completed = false;
  std::thread worker([allocator, &completed] {
    nrq_memory_use_allocator(allocator);
    for (int index = 0; index < 256; ++index) {
      void* pointer = nrq_memory_allocate(24, 16);
      if (!pointer) return;
      nrq_memory_deallocate_checked(pointer);
    }
    completed = true;
    // Deliberately leave the allocator selected: the thread-local destructor
    // must release its selection when this worker exits.
  });
  worker.join();
  ASSERT_TRUE(completed.load());
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, SecureBuffersAreZeroedAndProfilerTracksLifetime) {
  nrq_memory_profiler_start();
  auto* secret = static_cast<unsigned char*>(nrq_memory_secure_allocate(32, 16));
  ASSERT_NE(secret, nullptr);
  ASSERT_EQ(secret[0], static_cast<unsigned char>(0));
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), uint64_t{32});
  secret[0] = 0xA5;
  nrq_memory_secure_zero(secret, 32);
  ASSERT_EQ(secret[0], static_cast<unsigned char>(0));
  nrq_memory_secure_release(secret);
  const NrqMemoryProfile profile = nrq_memory_profiler_capture();
  ASSERT_EQ(profile.current_bytes, uint64_t{0});
  ASSERT_EQ(profile.total_bytes, uint64_t{32});
  ASSERT_EQ(profile.peak_bytes, uint64_t{32});
  ASSERT_EQ(profile.allocations, uint64_t{1});
  ASSERT_EQ(profile.deallocations, uint64_t{1});
  nrq_memory_profiler_stop();
}

TEST(AllocatorTest, SecureZeroSupportsZeroAndPartialPrefixRanges) {
  auto* secret = static_cast<unsigned char*>(nrq_memory_secure_allocate(32, 16));
  ASSERT_NE(secret, nullptr);
  for (size_t index = 0; index < 32; ++index)
    ASSERT_EQ(secret[index], static_cast<unsigned char>(0));
  std::memset(secret, 0xA5, 32);
  nrq_memory_secure_zero(secret, 0);
  for (size_t index = 0; index < 32; ++index)
    ASSERT_EQ(secret[index], static_cast<unsigned char>(0xA5));
  nrq_memory_secure_zero(secret, 12);
  for (size_t index = 0; index < 12; ++index)
    ASSERT_EQ(secret[index], static_cast<unsigned char>(0));
  for (size_t index = 12; index < 32; ++index)
    ASSERT_EQ(secret[index], static_cast<unsigned char>(0xA5));
  nrq_memory_secure_zero(secret, 32);
  for (size_t index = 0; index < 32; ++index)
    ASSERT_EQ(secret[index], static_cast<unsigned char>(0));
  nrq_memory_secure_release(secret);
  nrq_memory_secure_release(nullptr);
}

TEST(AllocatorTest, SecureZeroRejectsNullInvalidAndOverflowRanges) {
  EXPECT_FATAL(nrq_memory_secure_zero(nullptr, 0));
  EXPECT_FATAL(nrq_memory_secure_zero(nullptr, 16));
  EXPECT_FATAL(fatal_secure_zero_interior());
  EXPECT_FATAL(fatal_secure_zero_oversized());
  EXPECT_FATAL(fatal_secure_zero_overflow());
  EXPECT_FATAL(fatal_secure_zero_non_secure());
  EXPECT_FATAL(fatal_secure_zero_shared());
}

TEST(AllocatorTest, SecureDuplicateCopiesBoundedPrefixIntoIndependentOwner) {
  nrq_memory_profiler_start();
  auto* source =
      static_cast<unsigned char*>(nrq_memory_secure_allocate(32, 16));
  ASSERT_NE(source, nullptr);
  for (size_t index = 0; index < 32; ++index)
    source[index] = static_cast<unsigned char>(index + 1);

  ASSERT_EQ(nrq_memory_secure_duplicate(nullptr, 8, 16), nullptr);
  ASSERT_EQ(nrq_memory_secure_duplicate(source, 0, 16), nullptr);

  auto* copy = static_cast<unsigned char*>(
      nrq_memory_secure_duplicate(source, 16, 16));
  ASSERT_NE(copy, nullptr);
  ASSERT_NE(copy, source);
  ASSERT_EQ(reinterpret_cast<std::uintptr_t>(copy) % 16, uintptr_t{0});
  for (size_t index = 0; index < 16; ++index)
    ASSERT_EQ(copy[index], static_cast<unsigned char>(index + 1));
  for (size_t index = 0; index < 32; ++index)
    ASSERT_EQ(source[index], static_cast<unsigned char>(index + 1));

  copy[0] = 0xEE;
  std::memset(source, 0x7B, 32);
  ASSERT_EQ(copy[0], static_cast<unsigned char>(0xEE));
  ASSERT_EQ(copy[15], static_cast<unsigned char>(16));
  for (size_t index = 0; index < 32; ++index)
    ASSERT_EQ(source[index], static_cast<unsigned char>(0x7B));

  auto* full = static_cast<unsigned char*>(
      nrq_memory_secure_duplicate(source, 32, 16));
  ASSERT_NE(full, nullptr);
  for (size_t index = 0; index < 32; ++index)
    ASSERT_EQ(full[index], static_cast<unsigned char>(0x7B));

  nrq_memory_secure_release(copy);
  nrq_memory_secure_release(full);
  ASSERT_EQ(source[0], static_cast<unsigned char>(0x7B));
  nrq_memory_secure_release(source);
  const NrqMemoryProfile profile = nrq_memory_profiler_capture();
  ASSERT_EQ(profile.current_bytes, uint64_t{0});
  ASSERT_EQ(profile.total_bytes, uint64_t{80});
  ASSERT_EQ(profile.allocations, uint64_t{3});
  ASSERT_EQ(profile.deallocations, uint64_t{3});
  nrq_memory_profiler_stop();
}

TEST(AllocatorTest, SecureDuplicateRejectsInvalidSourcesAndSizes) {
  EXPECT_FATAL(fatal_secure_duplicate_oversized());
  EXPECT_FATAL(fatal_secure_duplicate_interior());
  EXPECT_FATAL(fatal_secure_duplicate_non_secure());
  EXPECT_FATAL(fatal_secure_duplicate_shared());
  EXPECT_FATAL(fatal_secure_duplicate_released());
}

TEST(AllocatorTest, SecureDuplicateAllocationFailureClearsInFlightState) {
  RejectingSecureAllocatorState state;
  state.reject = false;
  const NrqCustomAllocatorVTable callbacks{
      &state, rejecting_secure_allocate, rejecting_secure_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* previous = nrq_memory_use_allocator(allocator);
  nrq_memory_profiler_start();

  auto* source =
      static_cast<unsigned char*>(nrq_memory_secure_allocate(32, 16));
  ASSERT_NE(source, nullptr);
  std::memset(source, 0x5A, 32);

  state.reject = true;
  ASSERT_EQ(nrq_memory_secure_duplicate(source, 16, 16), nullptr);
  ASSERT_EQ(state.allocation_calls, 2);
  // A failed duplication must release the source in-flight guard so later
  // secure operations on the source proceed normally.
  nrq_memory_secure_zero(source, 8);
  for (size_t index = 0; index < 8; ++index)
    ASSERT_EQ(source[index], static_cast<unsigned char>(0));
  for (size_t index = 8; index < 32; ++index)
    ASSERT_EQ(source[index], static_cast<unsigned char>(0x5A));

  state.reject = false;
  auto* copy = static_cast<unsigned char*>(
      nrq_memory_secure_duplicate(source, 16, 16));
  ASSERT_NE(copy, nullptr);
  ASSERT_EQ(copy[7], static_cast<unsigned char>(0));
  ASSERT_EQ(copy[8], static_cast<unsigned char>(0x5A));

  nrq_memory_secure_release(copy);
  nrq_memory_secure_release(source);
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), uint64_t{0});
  nrq_memory_profiler_stop();
  nrq_memory_use_allocator(previous);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, SecureLifecycleRejectsCrossApiMisuse) {
  EXPECT_FATAL(fatal_deallocate_secure());
  EXPECT_FATAL(fatal_reallocate_secure());
  EXPECT_FATAL(fatal_reallocate_secure_zero_bytes());
  EXPECT_FATAL(fatal_secure_release_non_secure());
  EXPECT_FATAL(fatal_secure_release_shared());
  EXPECT_FATAL(fatal_secure_release_double());
}

TEST(AllocatorTest, SecureAllocationRejectsEmptyAndInvalidRequestsWithoutRegistryEntry) {
  nrq_memory_profiler_start();
  ASSERT_EQ(nrq_memory_secure_allocate(0, 16), nullptr);
  ASSERT_EQ(nrq_memory_secure_allocate(16, 0), nullptr);
  ASSERT_EQ(nrq_memory_secure_allocate(16, 3), nullptr);
  ASSERT_EQ(nrq_memory_secure_allocate(SIZE_MAX, 16), nullptr);
  nrq_memory_secure_release(nullptr);
  const NrqMemoryProfile profile = nrq_memory_profiler_capture();
  ASSERT_EQ(profile.current_bytes, uint64_t{0});
  ASSERT_EQ(profile.allocations, uint64_t{0});
  ASSERT_EQ(profile.deallocations, uint64_t{0});
  nrq_memory_profiler_stop();
}

TEST(AllocatorTest, SecureAllocationFailureLeavesAllocatorUsable) {
  RejectingSecureAllocatorState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, rejecting_secure_allocate, rejecting_secure_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* previous = nrq_memory_use_allocator(allocator);
  nrq_memory_profiler_start();

  ASSERT_EQ(nrq_memory_secure_allocate(32, 16), nullptr);
  ASSERT_EQ(state.allocation_calls, 1);
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), uint64_t{0});

  state.reject = false;
  auto* secret = static_cast<unsigned char*>(nrq_memory_secure_allocate(32, 16));
  ASSERT_NE(secret, nullptr);
  ASSERT_EQ(state.allocation_calls, 2);
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), uint64_t{32});
  std::memset(secret, 0xA5, 32);
  nrq_memory_secure_release(secret);
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), uint64_t{0});
  nrq_memory_profiler_stop();
  nrq_memory_use_allocator(previous);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, SecureReleaseZeroesFullAllocationAfterPartialPrefixZero) {
  ZeroCheckingDeallocateState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, zero_checking_allocate, zero_checking_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  void* previous = nrq_memory_use_allocator(allocator);

  auto* secret = static_cast<unsigned char*>(nrq_memory_secure_allocate(64, 16));
  ASSERT_NE(secret, nullptr);
  std::memset(secret, 0xA5, 64);
  nrq_memory_secure_zero(secret, 12);
  for (size_t index = 0; index < 12; ++index)
    ASSERT_EQ(secret[index], static_cast<unsigned char>(0));
  for (size_t index = 12; index < 64; ++index)
    ASSERT_EQ(secret[index], static_cast<unsigned char>(0xA5));
  nrq_memory_secure_release(secret);
  ASSERT_TRUE(state.all_zero);
  ASSERT_EQ(state.observed_bytes, size_t{64});

  nrq_memory_use_allocator(previous);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, NaturalAndOverAlignedDefaultAllocationsKeepTheirContract) {
  // Natural-aligned blocks no longer carry a private prefix, so this test
  // writes every byte of each block and verifies alignment before release. An
  // over-aligned block still takes the prefix path and must round-trip too.
  for (size_t alignment : {size_t{1}, size_t{2}, size_t{4}, size_t{8},
                           size_t{16}, size_t{32}, size_t{64}, size_t{4096}}) {
    constexpr size_t kBytes = 8192;
    auto* block = static_cast<unsigned char*>(
        nrq_memory_allocate(kBytes, alignment));
    ASSERT_NE(block, nullptr);
    ASSERT_EQ(reinterpret_cast<std::uintptr_t>(block) % alignment, 0u);
    std::memset(block, 0x5a, kBytes);
    ASSERT_EQ(block[0], 0x5a);
    ASSERT_EQ(block[kBytes - 1], 0x5a);
    nrq_memory_deallocate_checked(block);
  }
}

TEST(AllocatorTest, DefaultCachePreservesAlignmentAcrossReuse) {
  for (size_t alignment : {size_t{1}, size_t{8}, size_t{16}, size_t{64}}) {
    auto* first = static_cast<unsigned char*>(nrq_memory_allocate(48, alignment));
    ASSERT_NE(first, nullptr);
    ASSERT_EQ(reinterpret_cast<std::uintptr_t>(first) % alignment, 0u);
    std::memset(first, 0x3c, 48);
    nrq_memory_deallocate_checked(first);

    auto* second = static_cast<unsigned char*>(nrq_memory_allocate(48, alignment));
    ASSERT_EQ(second, first);
    ASSERT_EQ(reinterpret_cast<std::uintptr_t>(second) % alignment, 0u);
    ASSERT_EQ(second[47], 0x3c);
    nrq_memory_deallocate_checked(second);
  }
}

TEST(AllocatorTest, DefaultSmallAllocationCacheReusesAndKeepsProfilingAccurate) {
  nrq_memory_profiler_start();
  void* first = nrq_memory_allocate(64, 1);
  ASSERT_NE(first, nullptr);
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), uint64_t{64});

  nrq_memory_deallocate_checked(first);
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), uint64_t{0});

  void* second = nrq_memory_allocate(64, 1);
  ASSERT_EQ(second, first);
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), uint64_t{64});
  nrq_memory_deallocate_checked(second);

  const NrqMemoryProfile profile = nrq_memory_profiler_capture();
  ASSERT_EQ(profile.current_bytes, uint64_t{0});
  ASSERT_EQ(profile.total_bytes, uint64_t{128});
  ASSERT_EQ(profile.allocations, uint64_t{2});
  ASSERT_EQ(profile.deallocations, uint64_t{2});
  nrq_memory_profiler_stop();
}

TEST(AllocatorTest, RegistryHandlesBulkChurnAndKeepsProfilingExact) {
  constexpr int kBlocks = 20000;
  nrq_memory_profiler_start();
  std::vector<unsigned char*> blocks;
  blocks.reserve(kBlocks);
  for (int index = 0; index < kBlocks; ++index) {
    const size_t bytes = 32 + static_cast<size_t>(index % 4) * 32;
    auto* block = static_cast<unsigned char*>(nrq_memory_allocate(bytes, 16));
    ASSERT_NE(block, nullptr);
    block[0] = static_cast<unsigned char>(index);
    block[bytes - 1] = static_cast<unsigned char>(index * 3);
    blocks.push_back(block);
  }
  for (auto block = blocks.rbegin(); block != blocks.rend(); ++block)
    nrq_memory_deallocate_checked(*block);
  const NrqMemoryProfile profile = nrq_memory_profiler_capture();
  ASSERT_EQ(profile.current_bytes, uint64_t{0});
  ASSERT_EQ(profile.allocations, uint64_t{kBlocks});
  ASSERT_EQ(profile.deallocations, uint64_t{kBlocks});
  nrq_memory_profiler_stop();
}

TEST(AllocatorTest, RegistryReusesBulkCapacityAfterCompleteRelease) {
  constexpr int kBlocks = 8192;
  nrq_memory_profiler_start();
  for (int round = 0; round < 2; ++round) {
    std::vector<unsigned char*> blocks;
    blocks.reserve(kBlocks);
    for (int index = 0; index < kBlocks; ++index) {
      const size_t bytes = 64 + static_cast<size_t>(index % 8) * 64;
      auto* block = static_cast<unsigned char*>(nrq_memory_allocate(bytes, 16));
      ASSERT_NE(block, nullptr);
      block[0] = static_cast<unsigned char>((round + index) % 251);
      blocks.push_back(block);
    }
    for (auto block = blocks.rbegin(); block != blocks.rend(); ++block)
      nrq_memory_deallocate_checked(*block);
  }
  const NrqMemoryProfile profile = nrq_memory_profiler_capture();
  ASSERT_EQ(profile.current_bytes, uint64_t{0});
  ASSERT_EQ(profile.allocations, uint64_t{2 * kBlocks});
  ASSERT_EQ(profile.deallocations, uint64_t{2 * kBlocks});
  nrq_memory_profiler_stop();
}

TEST(AllocatorTest, RegistryMovesReallocationsAcrossShardsWithoutLosingOwnership) {
  constexpr int kBlocks = 4096;
  std::vector<unsigned char*> blocks;
  blocks.reserve(kBlocks);
  for (int index = 0; index < kBlocks; ++index) {
    auto* block = static_cast<unsigned char*>(nrq_memory_allocate(64, 16));
    ASSERT_NE(block, nullptr);
    block[0] = static_cast<unsigned char>(index % 251);
    blocks.push_back(block);
  }
  for (int index = 0; index < kBlocks; ++index) {
    auto* grown = static_cast<unsigned char*>(
        nrq_memory_reallocate(blocks[static_cast<size_t>(index)], 2048));
    ASSERT_NE(grown, nullptr);
    ASSERT_EQ(static_cast<int>(grown[0]), index % 251);
    grown[2047] = static_cast<unsigned char>((index * 5) % 251);
    blocks[static_cast<size_t>(index)] = grown;
  }
  for (auto block = blocks.rbegin(); block != blocks.rend(); ++block)
    nrq_memory_deallocate_checked(*block);
}

TEST(AllocatorTest, DefaultRegistrySupportsCrossThreadBulkOwnership) {
  constexpr int kWorkers = 8;
  constexpr int kBlocksPerWorker = 2000;
  std::vector<unsigned char*> blocks;
  std::mutex blocks_mutex;
  nrq_memory_profiler_start();
  std::vector<std::thread> workers;
  workers.reserve(kWorkers);
  for (int worker = 0; worker < kWorkers; ++worker) {
    workers.emplace_back([&, worker] {
      for (int index = 0; index < kBlocksPerWorker; ++index) {
        const size_t bytes = 48 + static_cast<size_t>(index % 4) * 16;
        auto* block = static_cast<unsigned char*>(nrq_memory_allocate(bytes, 16));
        if (!block) continue;
        block[0] = static_cast<unsigned char>((worker + index) % 251);
        std::lock_guard<std::mutex> lock(blocks_mutex);
        blocks.push_back(block);
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(blocks.size(), size_t{kWorkers * kBlocksPerWorker});

  // Release on different threads than the allocating threads. The default
  // allocator's thread-local cache and the shared shards must both accept it.
  workers.clear();
  for (int worker = 0; worker < kWorkers; ++worker) {
    workers.emplace_back([&] {
      for (;;) {
        unsigned char* block = nullptr;
        {
          std::lock_guard<std::mutex> lock(blocks_mutex);
          if (blocks.empty()) return;
          block = blocks.back();
          blocks.pop_back();
        }
        nrq_memory_deallocate_checked(block);
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
  const NrqMemoryProfile profile = nrq_memory_profiler_capture();
  ASSERT_EQ(profile.current_bytes, uint64_t{0});
  ASSERT_EQ(profile.allocations, uint64_t{kWorkers * kBlocksPerWorker});
  ASSERT_EQ(profile.deallocations, uint64_t{kWorkers * kBlocksPerWorker});
  nrq_memory_profiler_stop();
}

TEST(AllocatorTest, FileMappingsReportSizeAndUnmapDeterministically) {
  namespace fs = std::filesystem;
  const fs::path path = unique_temp_path("allocator_mapping_unit");
  const unsigned char original[] = {1, 2, 3, 4};
  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(out.good());
    out.write(reinterpret_cast<const char*>(original), sizeof(original));
  }
  const std::string utf8 = path_to_utf8(path);
  void* mapping = nrq_memory_map_file(utf8.c_str(), 1);
  ASSERT_NE(mapping, nullptr);
  ASSERT_EQ(nrq_memory_mapping_size(mapping), uint64_t{4});
  auto* bytes = static_cast<unsigned char*>(mapping);
  ASSERT_EQ(bytes[0], static_cast<unsigned char>(1));
  unsigned char value = 0;
  ASSERT_EQ(nrq_memory_mapping_read(mapping, 1, 1, &value), int32_t{1});
  ASSERT_EQ(value, static_cast<unsigned char>(2));
  const unsigned char replacement = 9;
  ASSERT_EQ(nrq_memory_mapping_write(mapping, 0, 1, &replacement), int32_t{1});
  ASSERT_EQ(nrq_memory_unmap_file(mapping), int32_t{1});
  ASSERT_EQ(nrq_memory_mapping_size(mapping), uint64_t{0});
  ASSERT_EQ(nrq_memory_unmap_file(mapping), int32_t{0});

  unsigned char updated[sizeof(original)]{};
  {
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good());
    in.read(reinterpret_cast<char*>(updated), sizeof(updated));
    ASSERT_EQ(in.gcount(), static_cast<std::streamsize>(sizeof(updated)));
  }
  ASSERT_EQ(updated[0], static_cast<unsigned char>(9));
  std::error_code ec;
  fs::remove(path, ec);
}

TEST(AllocatorTest, ReallocatePreservesContentsAndAllocatorIdentity) {
  // Reallocation must keep the owning allocator and the alignment recorded when
  // the block was created, and it must carry the surviving bytes across.
  void* region = nrq_allocator_create(NRQ_ALLOCATOR_FREE_LIST, 64 * 1024);
  ASSERT_NE(region, nullptr);
  auto* first = static_cast<unsigned char*>(nrq_memory_allocate_from(region, 8, 16));
  ASSERT_NE(first, nullptr);
  for (int index = 0; index < 8; ++index)
    first[index] = static_cast<unsigned char>(index + 1);

  auto* grown = static_cast<unsigned char*>(nrq_memory_reallocate(first, 4096));
  ASSERT_NE(grown, nullptr);
  ASSERT_EQ(reinterpret_cast<uintptr_t>(grown) % 16, uintptr_t{0});
  for (int index = 0; index < 8; ++index)
    ASSERT_EQ(static_cast<int>(grown[index]), index + 1);

  // The block still belongs to its original allocator, so destroying the
  // allocator must fail while the resized allocation is live.
  ASSERT_EQ(nrq_allocator_destroy(region), int32_t{0});

  auto* shrunk = static_cast<unsigned char*>(nrq_memory_reallocate(grown, 8));
  ASSERT_NE(shrunk, nullptr);
  ASSERT_EQ(static_cast<int>(shrunk[7]), 8);
  nrq_memory_deallocate_checked(shrunk);
  ASSERT_EQ(nrq_allocator_destroy(region), int32_t{1});
}

TEST(AllocatorTest, FailedReallocatePreservesTheOriginalOwnerRecord) {
  CustomAllocatorState state;
  const NrqCustomAllocatorVTable callbacks{
      &state, custom_allocate, custom_deallocate, nullptr};
  void* allocator = nrq_allocator_create_custom(&callbacks);
  ASSERT_NE(allocator, nullptr);
  auto* pointer = static_cast<unsigned char*>(
      nrq_memory_allocate_from(allocator, 16, 16));
  ASSERT_NE(pointer, nullptr);
  pointer[0] = 91;
  state.fail_allocation = true;
  ASSERT_EQ(nrq_memory_reallocate(pointer, 64), nullptr);
  ASSERT_EQ(static_cast<int>(pointer[0]), 91);
  state.fail_allocation = false;
  nrq_memory_deallocate_checked(pointer);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, ReallocateAllocatesWhenPointerIsNull) {
  auto* value = static_cast<unsigned char*>(nrq_memory_reallocate(nullptr, 32));
  ASSERT_NE(value, nullptr);
  value[0] = 42;
  ASSERT_EQ(static_cast<int>(value[0]), 42);
  nrq_memory_deallocate_checked(value);
  ASSERT_EQ(nrq_memory_reallocate(nullptr, 0), nullptr);
}

TEST(AllocatorTest, ReallocateRespectsStackAndRegionLifetimeRules) {
  // A stack allocator can only resize its most recent block, because releasing
  // anything else would break the LIFO order it guarantees.
  void* stack = nrq_allocator_create(NRQ_ALLOCATOR_STACK, 64 * 1024);
  ASSERT_NE(stack, nullptr);
  auto* below = static_cast<unsigned char*>(nrq_memory_allocate_from(stack, 64, 8));
  auto* top = static_cast<unsigned char*>(nrq_memory_allocate_from(stack, 64, 8));
  ASSERT_NE(below, nullptr);
  ASSERT_NE(top, nullptr);
  ASSERT_EQ(nrq_memory_reallocate(below, 128), nullptr);
  auto* resized = static_cast<unsigned char*>(nrq_memory_reallocate(top, 128));
  ASSERT_TRUE(resized == top);
  nrq_memory_deallocate_checked(resized);
  nrq_memory_deallocate_checked(below);
  ASSERT_EQ(nrq_allocator_destroy(stack), int32_t{1});

  // A region allocator extends its bump pointer when the block is the most
  // recent allocation, which keeps the address stable.
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 64 * 1024);
  ASSERT_NE(arena, nullptr);
  auto* block = static_cast<unsigned char*>(nrq_memory_allocate_from(arena, 64, 8));
  ASSERT_NE(block, nullptr);
  block[0] = 3;
  auto* extended = static_cast<unsigned char*>(nrq_memory_reallocate(block, 1024));
  ASSERT_TRUE(extended == block);
  ASSERT_EQ(static_cast<int>(extended[0]), 3);
  nrq_memory_deallocate_checked(extended);
  ASSERT_EQ(nrq_allocator_destroy(arena), int32_t{1});
}

TEST(AllocatorTest, DefaultAllocatorPolicyGovernsExplicitAllocations) {
  void* pool = nrq_allocator_create(NRQ_ALLOCATOR_POOL, 64);
  ASSERT_NE(pool, nullptr);
  ASSERT_EQ(nrq_memory_allocator_kind(0), int32_t{NRQ_ALLOCATOR_GENERAL});
  ASSERT_EQ(nrq_memory_set_default_allocator(pool), nullptr);
  // Handle zero now means "the configured default", so the kind follows it.
  ASSERT_EQ(nrq_memory_allocator_kind(0), int32_t{NRQ_ALLOCATOR_POOL});
  ASSERT_EQ(nrq_memory_get_default_allocator(), pool);
  // The policy default cannot be destroyed while allocations may still land in
  // it, and it must be restorable to the general-purpose default.
  ASSERT_EQ(nrq_allocator_destroy(pool), int32_t{0});

  auto* value = static_cast<unsigned char*>(nrq_memory_allocate(8, 8));
  ASSERT_NE(value, nullptr);
  value[0] = 42;
  ASSERT_EQ(static_cast<int>(value[0]), 42);
  nrq_memory_deallocate_checked(value);

  ASSERT_EQ(nrq_memory_set_default_allocator(nullptr), pool);
  ASSERT_EQ(nrq_memory_get_default_allocator(), nullptr);
  ASSERT_EQ(nrq_memory_allocator_kind(0), int32_t{NRQ_ALLOCATOR_GENERAL});
  ASSERT_EQ(nrq_allocator_destroy(pool), int32_t{1});
}

TEST(AllocatorTest, ReportsFreeSpaceAndFragmentation) {
  const size_t capacity = 64 * 1024;
  void* region = nrq_allocator_create(NRQ_ALLOCATOR_FREE_LIST, capacity);
  ASSERT_NE(region, nullptr);
  const uint64_t handle = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(region));
  ASSERT_EQ(nrq_memory_allocator_free_bytes(handle), static_cast<uint64_t>(capacity));
  ASSERT_EQ(nrq_memory_allocator_fragmentation_bytes(handle), uint64_t{0});

  auto* first = static_cast<unsigned char*>(nrq_memory_allocate_from(region, 1024, 8));
  auto* second = static_cast<unsigned char*>(nrq_memory_allocate_from(region, 1024, 8));
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  ASSERT_EQ(nrq_memory_allocator_free_bytes(handle),
            static_cast<uint64_t>(capacity - 2048));

  // Freeing the lower block leaves a hole that cannot serve the largest
  // remaining request; that difference is the fragmentation estimate.
  nrq_memory_deallocate_checked(first);
  ASSERT_EQ(nrq_memory_allocator_free_bytes(handle),
            static_cast<uint64_t>(capacity - 1024));
  ASSERT_EQ(nrq_memory_allocator_fragmentation_bytes(handle), uint64_t{1024});

  nrq_memory_deallocate_checked(second);
  ASSERT_EQ(nrq_memory_allocator_fragmentation_bytes(handle), uint64_t{0});
  ASSERT_EQ(nrq_allocator_destroy(region), int32_t{1});
}

TEST(AllocatorTest, ProfilerReportsSizeHistogramAndAllocatorAttribution) {
  const NrqMemoryProfile before = nrq_memory_profiler_capture();
  nrq_memory_profiler_start();
  void* pool = nrq_allocator_create(NRQ_ALLOCATOR_POOL, 64);
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 64 * 1024);
  ASSERT_NE(pool, nullptr);
  ASSERT_NE(arena, nullptr);
  auto* small = nrq_memory_allocate_from(pool, 32, 8);
  auto* large = nrq_memory_allocate_from(arena, 4096, 8);
  ASSERT_NE(small, nullptr);
  ASSERT_NE(large, nullptr);

  const NrqMemoryProfile profile = nrq_memory_profiler_capture();
  ASSERT_EQ(profile.allocations, uint64_t{2});
  ASSERT_EQ(profile.allocations_le_64, uint64_t{1});
  ASSERT_EQ(profile.allocations_le_4096, uint64_t{1});
  ASSERT_EQ(profile.largest_allocation, uint64_t{4096});
  ASSERT_EQ(profile.pool_bytes, before.pool_bytes + 32);
  ASSERT_EQ(profile.arena_bytes, before.arena_bytes + 4096);
  ASSERT_TRUE(profile.free_bytes > before.free_bytes);
  ASSERT_TRUE(profile.largest_free_block > 0);
  ASSERT_EQ(profile.fragmentation_bytes,
            profile.free_bytes > profile.largest_free_block
                ? profile.free_bytes - profile.largest_free_block
                : 0);

  nrq_memory_deallocate_checked(small);
  nrq_memory_deallocate_checked(large);
  nrq_memory_profiler_stop();
  const NrqMemoryProfile after = nrq_memory_profiler_capture();
  ASSERT_EQ(after.pool_bytes, before.pool_bytes);
  ASSERT_EQ(after.arena_bytes, before.arena_bytes);
  nrq_allocator_destroy(pool);
  nrq_allocator_destroy(arena);
}
TEST(AllocatorTest, BenchmarksSmallLargeAndMixedWorkloads) {
  // Timings are recorded for CI visibility; this is not a claim that one
  // strategy is faster than another on arbitrary workloads. Each worker keeps a
  // bounded window of live blocks so region-backed strategies never run out of
  // space, and the measured work stays comparable across strategies.
  constexpr int kSmallAllocations = 20000;
  constexpr int kMixedAllocations = 4000;
  constexpr size_t kLiveWindow = 128;
  const NrqAllocatorKind kinds[] = {
      NRQ_ALLOCATOR_GENERAL, NRQ_ALLOCATOR_POOL, NRQ_ALLOCATOR_ARENA,
      NRQ_ALLOCATOR_STACK, NRQ_ALLOCATOR_SLAB, NRQ_ALLOCATOR_BUDDY,
      NRQ_ALLOCATOR_FREE_LIST, NRQ_ALLOCATOR_TLSF};
  for (NrqAllocatorKind kind : kinds) {
    // A pool's capacity is its largest request class, not a region size, so it
    // is sized to the largest block this benchmark asks for.
    const size_t capacity = (kind == NRQ_ALLOCATOR_POOL || kind == NRQ_ALLOCATOR_SLAB)
        ? 4096 : 1024 * 1024;
    void* allocator = nrq_allocator_create(kind, capacity);
    ASSERT_NE(allocator, nullptr);
    std::vector<void*> blocks;
    blocks.reserve(kLiveWindow);

    const auto small_start = std::chrono::steady_clock::now();
    for (int index = 0; index < kSmallAllocations; ++index) {
      void* block = nrq_memory_allocate_from(allocator, 48, 8);
      ASSERT_NE(block, nullptr);
      blocks.push_back(block);
      if (blocks.size() == kLiveWindow) {
        for (auto live = blocks.rbegin(); live != blocks.rend(); ++live)
          nrq_memory_deallocate_checked(*live);
        blocks.clear();
      }
    }
    const auto small_end = std::chrono::steady_clock::now();
    for (auto live = blocks.rbegin(); live != blocks.rend(); ++live)
      nrq_memory_deallocate_checked(*live);
    blocks.clear();

    const auto mixed_start = std::chrono::steady_clock::now();
    for (int index = 0; index < kMixedAllocations; ++index) {
      const size_t bytes = 16 + static_cast<size_t>(index % 32) * 128;
      void* block = nrq_memory_allocate_from(allocator, bytes, 8);
      ASSERT_NE(block, nullptr);
      blocks.push_back(block);
      if (blocks.size() == kLiveWindow) {
        for (auto live = blocks.rbegin(); live != blocks.rend(); ++live)
          nrq_memory_deallocate_checked(*live);
        blocks.clear();
      }
    }
    const auto mixed_end = std::chrono::steady_clock::now();
    for (auto live = blocks.rbegin(); live != blocks.rend(); ++live)
      nrq_memory_deallocate_checked(*live);
    blocks.clear();

    const auto small_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        small_end - small_start).count();
    const auto mixed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        mixed_end - mixed_start).count();
    std::cout << "[benchmark] allocator kind " << static_cast<int>(kind) << ": "
              << kSmallAllocations << " small allocations in " << small_ns / 1000
              << " us, " << kMixedAllocations << " mixed allocations in "
              << mixed_ns / 1000 << " us" << std::endl;
    ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
  }
}

TEST(AllocatorTest, BenchmarksSharedAllocatorContentionAcrossThreads) {
  constexpr int kIterationsPerThread = 10000;
  void* allocator = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
  ASSERT_NE(allocator, nullptr);
  for (int worker_count : {1, 2, 4}) {
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    workers.reserve(worker_count);
    const auto start = std::chrono::steady_clock::now();
    for (int worker = 0; worker < worker_count; ++worker) {
      workers.emplace_back([&] {
        for (int i = 0; i < kIterationsPerThread; ++i) {
          void* block = nrq_memory_allocate_from(allocator, 64, 16);
          if (!block) { ++failures; continue; }
          static_cast<unsigned char*>(block)[0] = static_cast<unsigned char>(i);
          nrq_memory_deallocate_checked(block);
        }
      });
    }
    for (std::thread& worker : workers) worker.join();
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();
    ASSERT_EQ(failures.load(), 0);
    std::cout << "[benchmark] shared general allocator with " << worker_count
              << " thread(s): " << worker_count * kIterationsPerThread
              << " allocate/free pairs in " << elapsed << " us" << std::endl;
  }
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, BenchmarksDefaultAllocationContentionAcrossThreads) {
  constexpr int kIterationsPerThread = 10000;
  for (int worker_count : {1, 2, 4}) {
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    workers.reserve(worker_count);
    const auto start = std::chrono::steady_clock::now();
    for (int worker = 0; worker < worker_count; ++worker) {
      workers.emplace_back([&] {
        for (int i = 0; i < kIterationsPerThread; ++i) {
          auto* block = static_cast<unsigned char*>(nrq_memory_allocate(64, 16));
          if (!block) { ++failures; continue; }
          block[0] = static_cast<unsigned char>(i);
          nrq_memory_deallocate_checked(block);
        }
      });
    }
    for (std::thread& worker : workers) worker.join();
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();
    ASSERT_EQ(failures.load(), 0);
    std::cout << "[benchmark] default allocator with " << worker_count
              << " thread(s): " << worker_count * kIterationsPerThread
              << " allocate/free pairs in " << elapsed << " us" << std::endl;
  }
}

TEST(AllocatorTest, BenchmarksExplicitHandleAllocationContention) {
  constexpr int kIterationsPerThread = 10000;
  void* allocator = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
  ASSERT_NE(allocator, nullptr);
  for (int worker_count : {1, 2, 4}) {
    std::atomic<int> failures{0};
    std::vector<std::thread> workers;
    workers.reserve(worker_count);
    const auto start = std::chrono::steady_clock::now();
    for (int worker = 0; worker < worker_count; ++worker) {
      workers.emplace_back([&] {
        for (int i = 0; i < kIterationsPerThread; ++i) {
          auto* block = static_cast<unsigned char*>(
              nrq_memory_allocate_from(allocator, 64, 16));
          if (!block) { ++failures; continue; }
          block[0] = static_cast<unsigned char>(i);
          nrq_memory_deallocate_checked(block);
        }
      });
    }
    for (std::thread& worker : workers) worker.join();
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();
    ASSERT_EQ(failures.load(), 0);
    std::cout << "[benchmark] explicit general handle with " << worker_count
              << " thread(s): " << worker_count * kIterationsPerThread
              << " allocate/free pairs in " << elapsed << " us" << std::endl;
  }
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

TEST(AllocatorTest, GeneralHeapSupportsConcurrentAllocateWriteAndRelease) {
  void* allocator = nrq_allocator_create(NRQ_ALLOCATOR_GENERAL, 0);
  ASSERT_NE(allocator, nullptr);
  constexpr int kWorkers = 8;
  constexpr int kIterations = 2000;
  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  workers.reserve(kWorkers);
  for (int worker = 0; worker < kWorkers; ++worker) {
    workers.emplace_back([&, worker] {
      for (int iteration = 0; iteration < kIterations; ++iteration) {
        auto* bytes = static_cast<uint64_t*>(
            nrq_memory_allocate_from(allocator, sizeof(uint64_t), alignof(uint64_t)));
        if (!bytes) {
          ++failures;
          continue;
        }
        *bytes = (static_cast<uint64_t>(worker) << 32) |
                 static_cast<uint32_t>(iteration);
        if (*bytes != ((static_cast<uint64_t>(worker) << 32) |
                       static_cast<uint32_t>(iteration))) ++failures;
        nrq_memory_deallocate_checked(bytes);
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(failures.load(), 0);
  ASSERT_EQ(nrq_allocator_destroy(allocator), int32_t{1});
}

// Destroying the arena the process selected as its default would leave every
// later explicit allocation following freed storage, so the destroy is refused
// while it is selected and accepted once the default is restored.
TEST(AllocatorTest, RefusesToDestroyTheDefaultArena) {
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 64 * 1024);
  ASSERT_NE(arena, nullptr);
  void* previous = nrq_memory_set_default_allocator(arena);
  EXPECT_EQ(nrq_arena_destroy(arena), 0);
  // The refusal leaves the arena usable rather than half destroyed.
  void* block = nrq_arena_allocate(arena, 32, 8);
  ASSERT_NE(block, nullptr);
  nrq_memory_set_default_allocator(previous);
  EXPECT_EQ(nrq_arena_destroy(arena), 1);
}

// --- Round 4: region accounting, reallocation serialization, tail publication --

// A bulk region release frees storage no deallocation path visits. The profiler's
// current figure describes live explicit allocations, so it has to follow the
// reset or destroy that dropped them.
TEST(AllocatorTest, ProfilerCurrentBytesFollowArenaResetAndDestroy) {
  nrq_memory_profiler_start();
  const uint64_t baseline = nrq_memory_profiler_get_current_bytes();
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 64 * 1024);
  ASSERT_NE(arena, nullptr);

  ASSERT_NE(nrq_memory_allocate_from(arena, 1024, 16), nullptr);
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), baseline + 1024);
  ASSERT_EQ(nrq_arena_reset(arena), int32_t{1});
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), baseline);

  ASSERT_NE(nrq_memory_allocate_from(arena, 2048, 16), nullptr);
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), baseline + 2048);
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{1});
  ASSERT_EQ(nrq_memory_profiler_get_current_bytes(), baseline);
  nrq_memory_profiler_stop();
}

// Shared storage is released through its reference count: the final release is
// what unregisters the GC root and runs the teardowns. A bulk reset that erased
// the record would free storage a live token still names.
TEST(AllocatorTest, ArenaResetRefusesWhileASharedAllocationIsLive) {
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 64 * 1024);
  ASSERT_NE(arena, nullptr);
  void* previous = nrq_memory_set_default_allocator(arena);
  void* shared = nrq_memory_shared_allocate(16, alignof(uint64_t));
  ASSERT_NE(shared, nullptr);

  ASSERT_EQ(nrq_arena_reset(arena), int32_t{0});
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{0});
  // The refusal leaves the token usable: it still owns a live block.
  ASSERT_EQ(nrq_memory_shared_count(shared), uint64_t{1});
  ASSERT_EQ(nrq_memory_shared_release(shared), int32_t{1});
  ASSERT_EQ(nrq_arena_reset(arena), int32_t{1});

  nrq_memory_set_default_allocator(previous);
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{1});
}

TEST(AllocatorTest, ArenaResetRefusesWhileASecureAllocationIsLive) {
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 64 * 1024);
  ASSERT_NE(arena, nullptr);
  void* previous = nrq_memory_set_default_allocator(arena);
  auto* secret = static_cast<unsigned char*>(nrq_memory_secure_allocate(16, 8));
  ASSERT_NE(secret, nullptr);
  std::memset(secret, 0x5A, 16);

  // Bulk teardown clears no bytes, so it must refuse instead of silently
  // dropping the record and returning the region to the arena.
  ASSERT_EQ(nrq_arena_reset(arena), int32_t{0});
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{0});
  for (size_t index = 0; index < 16; ++index)
    ASSERT_EQ(secret[index], static_cast<unsigned char>(0x5A));

  nrq_memory_secure_release(secret);
  nrq_memory_set_default_allocator(previous);
  ASSERT_EQ(nrq_arena_reset(arena), int32_t{1});
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{1});
}

// Reallocating an address owns its registry record for the duration of the
// allocator call. A second caller used to stop with a diagnostic; it has to wait
// for the record, exactly like an allocation that recycles an address.
TEST(AllocatorTest, ConcurrentInPlaceReallocationOfOneAddressSerializes) {
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 256 * 1024);
  ASSERT_NE(arena, nullptr);
  auto* block = static_cast<unsigned char*>(
      nrq_memory_allocate_from(arena, 32, 16));
  ASSERT_NE(block, nullptr);
  std::memset(block, 0x5A, 32);
  // The last allocation grows in place, so every later call keeps its record.
  ASSERT_EQ(nrq_memory_reallocate(block, 128), block);

  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  for (int worker = 0; worker < 8; ++worker) {
    workers.emplace_back([&] {
      for (int iteration = 0; iteration < 4000; ++iteration) {
        if (nrq_memory_reallocate(block, 128) != block) ++failures;
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(failures.load(), 0);
  for (size_t index = 0; index < 32; ++index) ASSERT_EQ(block[index], 0x5A);
  nrq_memory_deallocate_checked(block);
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{1});
}

// In-place arena growth moves the chunk's used figure. The published bump window
// has to move with it, or the next allocation the compiled fast path serves
// starts at the old end and overwrites the tail the growth just promised.
TEST(AllocatorTest, ArenaInPlaceGrowthKeepsItsTailForTheNextAllocation) {
  void* arena = nrq_allocator_create(NRQ_ALLOCATOR_ARENA, 64 * 1024);
  ASSERT_NE(arena, nullptr);
  auto* block = static_cast<unsigned char*>(
      nrq_memory_allocate_from(arena, 32, 16));
  ASSERT_NE(block, nullptr);
  std::memset(block, 0x5A, 32);
  auto* grown = static_cast<unsigned char*>(nrq_memory_reallocate(block, 64));
  ASSERT_EQ(grown, block);
  std::memset(grown + 32, 0x7E, 32);
  auto* next = static_cast<unsigned char*>(
      nrq_memory_allocate_from(arena, 16, 16));
  ASSERT_NE(next, nullptr);
  // The next allocation starts after the grown tail rather than inside it.
  ASSERT_EQ(next, grown + 64);
  for (size_t index = 0; index < 32; ++index)
    ASSERT_EQ(grown[32 + index], static_cast<unsigned char>(0x7E));
  nrq_memory_deallocate_checked(next);
  nrq_memory_deallocate_checked(grown);
  ASSERT_EQ(nrq_arena_destroy(arena), int32_t{1});
}
