// runtime/src/atomic.cpp
// Portable atomic operations over caller-provided aligned storage.
//
// Operations use std::atomic_ref on unsigned integers of the requested width,
// so the generated code is the target's native atomic instruction rather than
// a lock-based fallback where the hardware provides one. The runtime never
// stores hidden state next to a location: nothing here allocates per atomic.

#include "nirqoba/runtime/atomic.h"
#include "nirqoba/runtime/fatal.h"

#include <atomic>
#include <cstdint>

namespace {

std::memory_order to_memory_order(int64_t order, const char* who) {
  switch (order) {
    case 0: return std::memory_order_relaxed;
    case 1: return std::memory_order_acquire;  // consume is strengthened
    case 2: return std::memory_order_acquire;
    case 3: return std::memory_order_release;
    case 4: return std::memory_order_acq_rel;
    case 5: return std::memory_order_seq_cst;
    default: nrq_runtime_fatal(who);
  }
  return std::memory_order_seq_cst;
}

// Per-operation ordering validation. C++ atomic_ref operations have
// preconditions on which orderings are meaningful: a load cannot be release or
// acq_rel, and a store cannot be acquire, consume or acq_rel. Passing those to
// the standard library is undefined behavior, so diagnose them here instead.
std::memory_order load_order(int64_t order, const char* who) {
  if (order == 3 || order == 4) nrq_runtime_fatal(who);
  return to_memory_order(order, who);
}

std::memory_order store_order(int64_t order, const char* who) {
  if (order == 1 || order == 2 || order == 4) nrq_runtime_fatal(who);
  return to_memory_order(order, who);
}

std::memory_order modify_order(int64_t order, const char* who) {
  return to_memory_order(order, who);
}

// The failure ordering of a compare-exchange must not ask for a store, and
// must not be stronger than the success ordering. Check the numeric ranks
// after normalizing consume to acquire.
void check_failure_order(int64_t success, int64_t failure, const char* who) {
  if (failure == 3 || failure == 4) nrq_runtime_fatal(who);
  const int64_t normalized_failure = failure == 1 ? 2 : failure;
  const int64_t normalized_success = success == 1 ? 2 : success;
  if (normalized_failure > normalized_success) nrq_runtime_fatal(who);
}

template <typename T>
T* checked_address(void* address, const char* who) {
  if (address == nullptr) nrq_runtime_fatal(who);
  if ((reinterpret_cast<uintptr_t>(address) % sizeof(T)) != 0) nrq_runtime_fatal(who);
  return static_cast<T*>(address);
}

template <typename T, typename Operation>
uint64_t apply(void* address, uint64_t value, int64_t order, Operation operation,
               const char* who) {
  std::atomic_ref<T> ref(*checked_address<T>(address, who));
  return static_cast<uint64_t>(operation(ref, static_cast<T>(value),
                                         modify_order(order, who)));
}

// Dispatches by width. `operation(ref, value, order)` returns the previous
// value for exchange and fetch operations.
template <typename Operation>
uint64_t modify(void* address, int64_t size, uint64_t value, int64_t order,
                Operation operation, const char* who) {
  switch (size) {
    case 1: return apply<uint8_t>(address, value, order, operation, who);
    case 2: return apply<uint16_t>(address, value, order, operation, who);
    case 4: return apply<uint32_t>(address, value, order, operation, who);
    case 8: return apply<uint64_t>(address, value, order, operation, who);
    default: nrq_runtime_fatal(who);
  }
  return 0;
}

template <typename T>
uint64_t load_typed(void* address, int64_t order, const char* who) {
  std::atomic_ref<T> ref(*checked_address<T>(address, who));
  return static_cast<uint64_t>(ref.load(load_order(order, who)));
}

template <typename T>
void store_typed(void* address, uint64_t value, int64_t order, const char* who) {
  std::atomic_ref<T> ref(*checked_address<T>(address, who));
  ref.store(static_cast<T>(value), store_order(order, who));
}

template <typename T>
uint64_t exchange_typed(void* address, uint64_t value, int64_t order, const char* who) {
  std::atomic_ref<T> ref(*checked_address<T>(address, who));
  return static_cast<uint64_t>(
      ref.exchange(static_cast<T>(value), modify_order(order, who)));
}

template <typename T>
uint64_t cas_typed(void* address, uint64_t expected, uint64_t desired,
                   int64_t success_order, int64_t failure_order, const char* who) {
  std::atomic_ref<T> ref(*checked_address<T>(address, who));
  // The exchange must happen exactly when the returned raw bits equal the
  // expected raw bits. Comparing in T would truncate an out-of-width expected
  // value and store `desired` while returning a different value, so treat such
  // an expected value as a mismatch and report the current value instead.
  if (expected != static_cast<uint64_t>(static_cast<T>(expected))) {
    return static_cast<uint64_t>(
        ref.load(load_order(failure_order, who)));
  }
  T observed = static_cast<T>(expected);
  ref.compare_exchange_strong(observed, static_cast<T>(desired),
                              modify_order(success_order, who),
                              load_order(failure_order, who));
  return static_cast<uint64_t>(observed);
}

}  // namespace

extern "C" {

int32_t nrq_atomic_is_lock_free(int64_t size) {
  switch (size) {
    case 1: return std::atomic_ref<uint8_t>::is_always_lock_free ? 1 : 0;
    case 2: return std::atomic_ref<uint16_t>::is_always_lock_free ? 1 : 0;
    case 4: return std::atomic_ref<uint32_t>::is_always_lock_free ? 1 : 0;
    case 8: return std::atomic_ref<uint64_t>::is_always_lock_free ? 1 : 0;
    default: return 0;
  }
}

void nrq_atomic_fence(int64_t order) {
  if (order == 1) nrq_runtime_fatal("atomic.fence received the consume ordering");
  std::atomic_thread_fence(to_memory_order(order, "atomic.fence received an invalid memory ordering"));
}

uint64_t nrq_atomic_load(void* address, int64_t size, int64_t order) {
  const char* who = "atomic.load received an invalid address, width, or memory ordering";
  switch (size) {
    case 1: return load_typed<uint8_t>(address, order, who);
    case 2: return load_typed<uint16_t>(address, order, who);
    case 4: return load_typed<uint32_t>(address, order, who);
    case 8: return load_typed<uint64_t>(address, order, who);
    default: nrq_runtime_fatal(who);
  }
  return 0;
}

void nrq_atomic_store(void* address, int64_t size, uint64_t value, int64_t order) {
  const char* who = "atomic.store received an invalid address, width, or memory ordering";
  switch (size) {
    case 1: store_typed<uint8_t>(address, value, order, who); return;
    case 2: store_typed<uint16_t>(address, value, order, who); return;
    case 4: store_typed<uint32_t>(address, value, order, who); return;
    case 8: store_typed<uint64_t>(address, value, order, who); return;
    default: nrq_runtime_fatal(who);
  }
}

uint64_t nrq_atomic_exchange(void* address, int64_t size, uint64_t value, int64_t order) {
  const char* who = "atomic.exchange received an invalid address, width, or memory ordering";
  switch (size) {
    case 1: return exchange_typed<uint8_t>(address, value, order, who);
    case 2: return exchange_typed<uint16_t>(address, value, order, who);
    case 4: return exchange_typed<uint32_t>(address, value, order, who);
    case 8: return exchange_typed<uint64_t>(address, value, order, who);
    default: nrq_runtime_fatal(who);
  }
  return 0;
}

uint64_t nrq_atomic_compare_exchange(void* address, int64_t size, uint64_t expected,
                                     uint64_t desired, int64_t success_order,
                                     int64_t failure_order) {
  const char* who =
      "atomic.compare_exchange received an invalid address, width, or memory ordering";
  check_failure_order(success_order, failure_order, who);
  to_memory_order(success_order, who);
  to_memory_order(failure_order, who);
  switch (size) {
    case 1: return cas_typed<uint8_t>(address, expected, desired, success_order, failure_order, who);
    case 2: return cas_typed<uint16_t>(address, expected, desired, success_order, failure_order, who);
    case 4: return cas_typed<uint32_t>(address, expected, desired, success_order, failure_order, who);
    case 8: return cas_typed<uint64_t>(address, expected, desired, success_order, failure_order, who);
    default: nrq_runtime_fatal(who);
  }
  return 0;
}

uint64_t nrq_atomic_fetch_add(void* address, int64_t size, uint64_t value, int64_t order) {
  return modify(address, size, value, order, [](auto& ref, auto operand, std::memory_order o) {
    return ref.fetch_add(operand, o);
  }, "atomic.fetch_add received an invalid address, width, or memory ordering");
}

uint64_t nrq_atomic_fetch_sub(void* address, int64_t size, uint64_t value, int64_t order) {
  return modify(address, size, value, order, [](auto& ref, auto operand, std::memory_order o) {
    return ref.fetch_sub(operand, o);
  }, "atomic.fetch_sub received an invalid address, width, or memory ordering");
}

uint64_t nrq_atomic_fetch_and(void* address, int64_t size, uint64_t value, int64_t order) {
  return modify(address, size, value, order, [](auto& ref, auto operand, std::memory_order o) {
    return ref.fetch_and(operand, o);
  }, "atomic.fetch_and received an invalid address, width, or memory ordering");
}

uint64_t nrq_atomic_fetch_or(void* address, int64_t size, uint64_t value, int64_t order) {
  return modify(address, size, value, order, [](auto& ref, auto operand, std::memory_order o) {
    return ref.fetch_or(operand, o);
  }, "atomic.fetch_or received an invalid address, width, or memory ordering");
}

uint64_t nrq_atomic_fetch_xor(void* address, int64_t size, uint64_t value, int64_t order) {
  return modify(address, size, value, order, [](auto& ref, auto operand, std::memory_order o) {
    return ref.fetch_xor(operand, o);
  }, "atomic.fetch_xor received an invalid address, width, or memory ordering");
}

}  // extern "C"
