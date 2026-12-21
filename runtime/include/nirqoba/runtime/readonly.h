// Source-aware readonly tracking runtime.
//
// A tracked working value owns no storage until its first write. It starts by
// sharing the source's bytes, records the source's version counter, and lazily
// copies the bytes into private storage on the first write (copy-on-write).
// All state is ordinary heap memory reached through an opaque handle owned by
// one lexical binding; there is no global registry, polling, lock or thread
// bookkeeping. Readonly borrows (`readonly T&`) do not use this runtime at all.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Creates a handle over `size` bytes of `source`, tracking `*source_version`.
// The returned handle is null only when allocation fails or `source` is null.
void* nrq_ro_create(void* source, uint64_t* source_version, size_t size);

// Returns the current readable storage: shared source bytes until the first
// write, private bytes afterwards. Reading never allocates and never marks the
// working value changed.
void* nrq_ro_read_ptr(void* handle);

// Returns writable storage. On the first write the bytes are copied into
// private storage and the working value becomes dirty. Later writes reuse it.
void* nrq_ro_write_ptr(void* handle);

// True when the working value has local modifications not committed to source.
int32_t nrq_ro_has_changes(void* handle);

// True when the working value still agrees with the source: no local changes
// and the source has not advanced since the working value's baseline.
int32_t nrq_ro_updated(void* handle);

// Pulls source bytes back into the working value and resets its baseline.
// Returns 0 without changing anything when the working value is dirty and the
// source changed meanwhile (a conflict); otherwise returns 1.
int32_t nrq_ro_refresh(void* handle);

// Writes local changes back to the source and bumps the source version.
// Returns 0 without changing anything when the working value is dirty and the
// source changed meanwhile (a conflict); otherwise returns 1. A clean working
// value adopts the current source version without copying.
int32_t nrq_ro_commit(void* handle);

// Copies the current value into caller-provided `out` storage and releases the
// handle and any private copy. The caller clears its handle slot afterwards.
// A null handle (already detached) writes a zeroed `size`-byte value to `out`
// so a repeated detach through unusual control flow is deterministic.
void nrq_ro_detach(void* handle, void* out, size_t size);

// Releases the handle and any private copy. Null is a no-op.
void nrq_ro_destroy(void* handle);

// Live tracked handles, for tests that assert deterministic cleanup.
int64_t nrq_ro_live_handles(void);

// Bytes currently held in private copy-on-write buffers. A clean working value
// contributes zero: it shares the source's bytes rather than copying them.
int64_t nrq_ro_live_owned_bytes(void);

#ifdef __cplusplus
}
#endif
