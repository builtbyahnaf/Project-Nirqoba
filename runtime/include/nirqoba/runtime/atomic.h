// Atomic operations over 1, 2, 4, or 8-byte aligned storage.
//
// Every operation names the memory ordering explicitly using the numbering in
// `nrq_atomic_order` (the same values the language-level `atomic.*` builtins
// use). Invalid widths, misaligned addresses, null addresses, and invalid
// orderings are diagnosed with a runtime fatal instead of being ignored.
//
// The result of every modifying operation is the *previous* value of the
// location, returned as raw zero-extended bits. Compare-exchange takes the
// expected value as raw bits and answers the previous value: the exchange
// happened exactly when that answer equals `expected`.
//
// Lock-freedom is a property of the target, not a promise of this layer.
// `nrq_atomic_is_lock_free` reports the truth for a width on the running
// machine. On the supported x86-64 Windows and Linux targets, 1/2/4/8-byte
// operations are lock-free and implemented with hardware instructions; wider
// storage is not accepted at all.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// relaxed=0, consume=1, acquire=2, release=3, acq_rel=4, seq_cst=5.
// `consume` is accepted and treated as `acquire` on every target.
enum nrq_atomic_order {
  NRQ_ATOMIC_RELAXED = 0,
  NRQ_ATOMIC_CONSUME = 1,
  NRQ_ATOMIC_ACQUIRE = 2,
  NRQ_ATOMIC_RELEASE = 3,
  NRQ_ATOMIC_ACQ_REL = 4,
  NRQ_ATOMIC_SEQ_CST = 5
};

// 1 when operations on `size`-byte locations are lock-free on this target.
int32_t nrq_atomic_is_lock_free(int64_t size);

// Orders memory without touching a location. Accepts every ordering except
// consume; release/acq_rel/seq_cst are the useful fences.
void nrq_atomic_fence(int64_t order);

// Read and write `size`-byte aligned storage.
uint64_t nrq_atomic_load(void* address, int64_t size, int64_t order);
void nrq_atomic_store(void* address, int64_t size, uint64_t value, int64_t order);

// Replace the value and answer the previous value.
uint64_t nrq_atomic_exchange(void* address, int64_t size, uint64_t value, int64_t order);

// Compare-exchange: if the location still equals `expected`, store `desired`.
// `success_order` applies when the exchange happens, `failure_order` when it
// does not (the latter may not be release or acq_rel, and may not be stronger
// than `success_order`). Always answers the value observed.
uint64_t nrq_atomic_compare_exchange(void* address, int64_t size, uint64_t expected,
                                     uint64_t desired, int64_t success_order,
                                     int64_t failure_order);

// Read-modify-write; each answers the previous value.
uint64_t nrq_atomic_fetch_add(void* address, int64_t size, uint64_t value, int64_t order);
uint64_t nrq_atomic_fetch_sub(void* address, int64_t size, uint64_t value, int64_t order);
uint64_t nrq_atomic_fetch_and(void* address, int64_t size, uint64_t value, int64_t order);
uint64_t nrq_atomic_fetch_or(void* address, int64_t size, uint64_t value, int64_t order);
uint64_t nrq_atomic_fetch_xor(void* address, int64_t size, uint64_t value, int64_t order);

#ifdef __cplusplus
}
#endif
