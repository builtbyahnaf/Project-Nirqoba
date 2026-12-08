// gc_inline.h — shared ABI between compiler-inlined TLAB allocation and GC.
//
// Defines the read-mostly global gate (`nrq_gc_inline_config`) and the
// per-thread bump-pointer buffer (`nrq_gc_fast_tls`) used by compiler-generated
// fast paths to allocate H0/H8/H16 objects directly without entering the
// runtime dispatcher. Every field offset is part of the compiled-code ABI and is
// static_asserted in runtime/src/gc.cpp.

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
#include <atomic>
#endif

#ifdef __cplusplus
extern "C" {
#endif

struct nrq_object_layout;

enum {
  NRQ_GC_INLINE_PENDING_CAPACITY = 32,
  NRQ_GC_INLINE_KIND_NONE = 0,
  NRQ_GC_INLINE_KIND_COMPACT = 1,
  NRQ_GC_INLINE_KIND_EXTENDED = 2,
  NRQ_GC_INLINE_TLAB_BYTES = 65536,
  NRQ_GC_INLINE_SPAN_ALIGNMENT = 8,
  NRQ_GC_INLINE_GATE_PHASE_BIT = 1u << 0,
  NRQ_GC_INLINE_GATE_DUE_BIT = 1u << 1,
  NRQ_GC_INLINE_GATE_DEBUG_ALLOC_BIT = 1u << 2,
  NRQ_GC_INLINE_GATE_DIAG_ROOTS_BIT = 1u << 3,
  NRQ_GC_INLINE_GATE_STORE_BARRIER_BIT = 1u << 5,
  // Gate bits that disable inline TLAB allocation and inline static frames;
  // `STORE_BARRIER_BIT` only affects reference write barriers.
  NRQ_GC_INLINE_GATE_ALLOC_MASK = 0xFFFFFFDFu,
};

typedef struct NrqGcPendingRange {
  void* page;
  uint8_t* begin;
  uint8_t* end;
} NrqGcPendingRange;

// Fast shadow-stack root entry (16 bytes). `layout == NULL` denotes the
// canonical single-pointer root (`&kPointerRootLayout`), allowing compiler-
// inlined frames to publish pointer roots without referencing a runtime layout
// symbol. Bit 0 of `layout` is set iff the slot is also tracked in `SlotIndex`.
typedef struct NrqGcFastRoot {
  void* slot;
  const void* layout;
} NrqGcFastRoot;

// Fast shadow-stack frame record (16 bytes). `marker == 0` denotes a frame
// opened inline by generated code; `marker >= 1` denotes a runtime-opened frame.
typedef struct NrqGcFastFrame {
  uint64_t marker;
  NrqGcFastRoot* prev_root_cursor;
} NrqGcFastFrame;

// Stack-allocated intrusive frame record for static single-pointer root
// activations. The `void* slots[slot_count]` storage immediately follows this
// header in the activation's entry alloca so fast frame open/close is a single
// pointer push/pop on `NrqGcFastTls::stack_frame_top` with no capacity check.
typedef struct NrqGcStackFrame {
  struct NrqGcStackFrame* prev;
  uint64_t slot_count;
} NrqGcStackFrame;

// Read-mostly collector configuration checked on every inline fast path.
// `packed_state` packs `gate` in the low 32 bits and `initial_state` in the
// high 32 bits of a single 64-bit atomic word so writers (64-bit release store)
// and readers (64-bit acquire load in compiled code and C++ inline helpers)
// share one atomic width with no mixed-width accesses or torn snapshots.
// `gate` is 0 iff the collector is Idle, automatic collection is not yet due,
// and debug allocation event tracing is disabled.
// `store_barrier` mirrors the generational write-barrier gate so compiler-
// inlined pointer stores can bypass `nrq_gc_root_store` when both
// `collection_phase == Idle` and `store_barrier == 0`.
// `stw_requested` is the single atomic stop-the-world handshake flag (0 = idle,
// 1 = stop requested) checked inline by compiled loop safepoint polls before
// entering the cold `nrq_gc_safepoint` park path.
typedef struct NrqGcInlineConfig {
  uint64_t packed_state;
  size_t accounting_batch;
  uint32_t store_barrier;
  uint32_t stw_requested;
} NrqGcInlineConfig;

// Per-thread fast allocation state. Hot fields for inline bump allocation and
// stack-frame linking sit inside the first 64-byte cache line (offsets 0..63).
// Zero-initialization leaves `tlab_cursor == NULL`, `ext_cursor == NULL`, and
// `h0_fast_layout == NULL`, routing unregistered threads to the slow path.
typedef struct NrqGcFastTls {
  uint8_t* tlab_cursor;
  uint8_t* tlab_end;
  NrqGcStackFrame* stack_frame_top;
  void* transfer_pin_fast;
  size_t pending_bytes;
  size_t pending_count;
  uint8_t* ext_cursor;
  uint8_t* ext_end;
  NrqGcFastFrame* frame_end;
  NrqGcPendingRange* tlab_active_range;
  void* tlab_page;
  NrqGcPendingRange* ext_active_range;
  void* ext_page;
  uint32_t tlab_kind;
  uint8_t tlab_payload_zero;
  uint8_t h0_payload_zero;
  uint8_t reserved0[2];
  uint32_t inline_barrier;
  uint32_t pending_range_count;
  size_t unflushed_bytes;
  uint8_t* h0_cursor;
  uint8_t* h0_end;
  NrqGcPendingRange* h0_active_range;
  void* h0_page;
  const void* h0_fast_layout;
  uint8_t* h0_state_cursor;
  size_t h0_slot_bytes;
  NrqGcFastRoot* root_cursor;
  NrqGcFastRoot* root_end;
  NrqGcFastFrame* frame_cursor;
  NrqGcPendingRange pending_ranges[NRQ_GC_INLINE_PENDING_CAPACITY];
} NrqGcFastTls;

#if defined(_MSC_VER)
#define NRQ_THREAD_LOCAL __declspec(thread)
#elif defined(__cplusplus)
#define NRQ_THREAD_LOCAL thread_local
#else
#define NRQ_THREAD_LOCAL _Thread_local
#endif

extern NrqGcInlineConfig nrq_gc_inline_config;
extern NRQ_THREAD_LOCAL NrqGcFastTls nrq_gc_fast_tls;

// Resolves a validated layout descriptor to its 32-bit header layout ID
// (0 on null/error). Called only on the cold first-site initialization path.
uint32_t nrq_gc_layout_id(const struct nrq_object_layout* layout);

// Mirrors NRQ_GC_EVENT_ALLOCATION selection into the gate bits of
// `nrq_gc_inline_config.packed_state` so development builds never skip debug
// allocation event emission.
void nrq_gc_set_inline_debug_alloc(int32_t enabled);

#ifdef __cplusplus
}  // extern "C"

inline constexpr uint64_t nrq_gc_inline_pack_state(
    uint32_t gate, uint32_t initial_state) noexcept {
  return (static_cast<uint64_t>(initial_state) << 32) |
         static_cast<uint64_t>(gate);
}

inline constexpr uint32_t nrq_gc_inline_unpack_gate(uint64_t packed) noexcept {
  return static_cast<uint32_t>(packed);
}

inline constexpr uint32_t nrq_gc_inline_unpack_initial_state(
    uint64_t packed) noexcept {
  return static_cast<uint32_t>(packed >> 32);
}

namespace nirq::gc::inline_detail {

inline void commit_inline_bump(NrqGcFastTls& tls, uint8_t* new_cursor,
                               void* payload, size_t payload_bytes,
                               void** root_slot) {
  std::atomic_ref<size_t>(tls.pending_bytes)
      .store(tls.pending_bytes + payload_bytes, std::memory_order_relaxed);
  std::atomic_ref<size_t>(tls.pending_count)
      .store(tls.pending_count + 1, std::memory_order_relaxed);
  if (root_slot) *root_slot = payload;
  (void)new_cursor;
}

inline void* try_allocate_tlab_inline(uint32_t expected_kind, size_t header_bytes,
                                      uint32_t layout_id, uint32_t elements,
                                      size_t payload_bytes, size_t span,
                                      void** root_slot) {
  if (layout_id == 0 || span == 0 || span > NRQ_GC_INLINE_TLAB_BYTES)
    return nullptr;
  const uint64_t packed_state =
      std::atomic_ref<uint64_t>(nrq_gc_inline_config.packed_state)
          .load(std::memory_order_acquire);
  if ((nrq_gc_inline_unpack_gate(packed_state) &
       static_cast<uint32_t>(NRQ_GC_INLINE_GATE_ALLOC_MASK)) != 0)
    return nullptr;
  const uint32_t initial_state =
      nrq_gc_inline_unpack_initial_state(packed_state);
  NrqGcFastTls& tls = nrq_gc_fast_tls;
  uint8_t*& cursor_ref = expected_kind == NRQ_GC_INLINE_KIND_COMPACT
                             ? tls.tlab_cursor
                             : tls.ext_cursor;
  uint8_t* end = expected_kind == NRQ_GC_INLINE_KIND_COMPACT ? tls.tlab_end
                                                             : tls.ext_end;
  uint8_t* cursor = cursor_ref;
  // The bump only records spans against an existing range; without one the
  // accounting has nowhere to go, so fall back to the slow path that installs
  // it. A cursor at or past its end means the window is stale: the subtraction
  // below would wrap and pass the capacity test.
  NrqGcPendingRange* active_range =
      expected_kind == NRQ_GC_INLINE_KIND_COMPACT ? tls.tlab_active_range
                                                  : tls.ext_active_range;
  if (active_range == nullptr || cursor == nullptr || end <= cursor)
    return nullptr;
  if (static_cast<size_t>(end - cursor) < span) return nullptr;
  uint8_t* new_cursor = cursor + span;
  cursor_ref = new_cursor;
  if (header_bytes == 8) {
    uint32_t* header = reinterpret_cast<uint32_t*>(cursor);
    header[0] = initial_state;
    header[1] = layout_id;
  } else {
    uint32_t* header = reinterpret_cast<uint32_t*>(cursor);
    header[0] = elements;
    header[1] = initial_state;
    header[2] = layout_id;
    header[3] = 0;
  }
  void* payload = cursor + header_bytes;
  commit_inline_bump(tls, new_cursor, payload, payload_bytes, root_slot);
  return payload;
}

}  // namespace nirq::gc::inline_detail

inline void* nrq_gc_inline_try_allocate_h8(uint32_t layout_id,
                                           size_t payload_bytes, size_t span,
                                           void** root_slot) {
  return nirq::gc::inline_detail::try_allocate_tlab_inline(
      NRQ_GC_INLINE_KIND_COMPACT, 8, layout_id, 1, payload_bytes, span,
      root_slot);
}

inline void* nrq_gc_inline_try_allocate_h16(uint32_t layout_id,
                                            uint32_t elements,
                                            size_t payload_bytes, size_t span,
                                            void** root_slot) {
  return nirq::gc::inline_detail::try_allocate_tlab_inline(
      NRQ_GC_INLINE_KIND_EXTENDED, 16, layout_id, elements, payload_bytes,
      span, root_slot);
}

inline void* nrq_gc_inline_try_allocate_h0(const void* layout,
                                           size_t payload_bytes,
                                           size_t slot_bytes,
                                           void** root_slot) {
  if (!layout || slot_bytes == 0) return nullptr;
  const uint64_t packed_state =
      std::atomic_ref<uint64_t>(nrq_gc_inline_config.packed_state)
          .load(std::memory_order_acquire);
  if ((nrq_gc_inline_unpack_gate(packed_state) &
       static_cast<uint32_t>(NRQ_GC_INLINE_GATE_ALLOC_MASK)) != 0)
    return nullptr;
  const uint32_t initial_state =
      nrq_gc_inline_unpack_initial_state(packed_state);
  NrqGcFastTls& tls = nrq_gc_fast_tls;
  if (tls.h0_fast_layout != layout || tls.h0_slot_bytes != slot_bytes)
    return nullptr;
  // `h0_end` is clamped to `accounting_batch` (rounded down to whole slots) by
  // the runtime at slab install and window extension, so a single cursor check
  // guards both slab capacity and accounting-batch flushes without touching or
  // double-counting `unflushed_bytes`.
  uint8_t* cursor = tls.h0_cursor;
  uint8_t* end = tls.h0_end;
  if (!cursor || end <= cursor ||
      static_cast<size_t>(end - cursor) < slot_bytes)
    return nullptr;
  uint8_t* new_cursor = cursor + slot_bytes;
  tls.h0_cursor = new_cursor;
  *tls.h0_state_cursor++ =
      static_cast<uint8_t>((initial_state >> 1) & 1u);
  nirq::gc::inline_detail::commit_inline_bump(
      tls, new_cursor, cursor, payload_bytes, root_slot);
  return cursor;
}
#endif
