#pragma once

#include <cstdint>
#include <optional>

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/Builders.h"

namespace nirq::runtime {

enum class MemoryEffectKind {
  Unspecified,
  None,     // memory(none)
  ErrnoMem, // errnoMem: readwrite, other: none
  // Reads and writes global state (the standard streams, the heap, allocator
  // statistics) but touches neither argument memory nor inaccessible memory.
  OtherReadWrite,
  // As OtherReadWrite, and also reads through a pointer argument.
  OtherReadWriteArgRead,
  // Reads and writes runtime state (TLS, shadow stack, heap bookkeeping) but
  // reaches no memory through a pointer argument, so argument memory is
  // untouched. Inaccessible memory may still be touched (allocator metadata),
  // and errno/target memory never is.
  ArgNoneOtherReadWrite,
  // As ArgNoneOtherReadWrite, and also reads and writes memory reached through
  // pointer arguments. Used where the entry point dereferences its arguments but
  // the effects still cannot reach errno or target extension memory.
  ArgReadWriteOtherReadWrite,
  // As ArgNoneOtherReadWrite, but the only argument memory touched is read: the
  // entry point copies what its pointer arguments describe without writing it.
  // `argmem` must not become NoModRef here, or a call that reads a descriptor out
  // of caller storage can be reordered with the store that filled it in.
  ArgReadOtherReadWrite,
};

struct RuntimeFunctionPolicy {
  bool nounwind = false;
  bool willreturn = false;
  bool noreturn = false;
  bool cold = false;
  MemoryEffectKind memory = MemoryEffectKind::Unspecified;
  bool return_noalias = false;
  uint32_t nocapture_args_mask = 0;
};

inline std::optional<RuntimeFunctionPolicy> get_runtime_function_policy(llvm::StringRef symbol) {
  // 1. Pure math
  if (symbol == "nrq_pow_i64" || symbol == "nrq_abs" || symbol == "nrq_floor" ||
      symbol == "nrq_ceil") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::None;
    return policy;
  }
  // MSVC's sqrt reports a negative argument through errno, so the call cannot
  // claim memory(none): a program that reads errno afterwards must not see the
  // store elided or moved across it.
  if (symbol == "nrq_sqrt" || symbol == "nrq_sin" || symbol == "nrq_cos" ||
      symbol == "nrq_pow_f64") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::ErrnoMem;
    return policy;
  }

  // 2. Fatal, bounds fail, and exit
  if (symbol == "nrq_memory_array_bounds_fail") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.noreturn = true;
    policy.cold = true;
    // Formats and writes a diagnostic to the error stream. It takes no
    // arguments, so argument memory is untouched even though globals are not.
    policy.memory = MemoryEffectKind::OtherReadWrite;
    return policy;
  }
  if (symbol == "nrq_fatal_error") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.noreturn = true;
    policy.cold = true;
    // Reads the caller's message and writes the error stream.
    policy.memory = MemoryEffectKind::OtherReadWriteArgRead;
    return policy;
  }
  if (symbol == "nrq_nve_guard") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    // Reads the caller's metadata, obligation-id and category strings, updates
    // the process guard counter/deadline state, and writes stderr on failure.
    // It cannot be removed, reordered across observable effects, or reduced to
    // a pure call: the predicate and every resource decision live inside it.
    policy.memory = MemoryEffectKind::OtherReadWriteArgRead;
    policy.nocapture_args_mask = (1u << 1) | (1u << 2) | (1u << 3);
    return policy;
  }
  if (symbol == "nrq_nve_reject_guard") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    // Returns the acceptance status used to choose between the continue path
    // and the safe rejection path. It writes the fixed rejection event when
    // rejected, so it cannot be removed or reordered across observable effects.
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::OtherReadWrite;
    return policy;
  }
  if (symbol == "nrq_nve_capability" || symbol == "nrq_nve_policy" ||
      symbol == "nrq_nve_trust_boundary" || symbol == "nrq_nve_provenance") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::OtherReadWriteArgRead;
    policy.nocapture_args_mask = (1u << 0);
    return policy;
  }
  if (symbol == "nrq_nve_deadline_ok" ||
      symbol == "nrq_nve_guard_budget_ok" ||
      symbol == "nrq_nve_remaining_guards" ||
      symbol == "nrq_nve_remaining_ms") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    // Reads the immutable policy snapshot, monotonic clock and atomic guard
    // counter; never memory(none), so it cannot be hoisted across guards.
    policy.memory = MemoryEffectKind::OtherReadWrite;
    return policy;
  }
  if (symbol == "nrq_runtime_fatal") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.noreturn = true;
    policy.cold = true;
    policy.memory = MemoryEffectKind::OtherReadWriteArgRead;
    policy.nocapture_args_mask = (1u << 0);
    return policy;
  }
  if (symbol == "nrq_system_exit" || symbol == "nrq_env_exit") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.noreturn = true;
    policy.cold = true;
    // Flushes the standard streams before terminating.
    policy.memory = MemoryEffectKind::OtherReadWrite;
    return policy;
  }
  if (symbol == "nrq_env_has") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::OtherReadWriteArgRead;
    policy.nocapture_args_mask = (1u << 0);
    return policy;
  }

  // 3. Print functions
  if (symbol == "nrq_print_int" || symbol == "nrq_print_uint" ||
      symbol == "nrq_print_f64" || symbol == "nrq_print_bool" ||
      symbol == "nrq_print_char") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::OtherReadWrite;
    return policy;
  }
  if (symbol == "nrq_print_string" || symbol == "nrq_print_cstr") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::OtherReadWriteArgRead;
    policy.nocapture_args_mask = (1u << 0);
    return policy;
  }

  // 4. Memory Allocators
  // Note: NO allocsize attribute attached to any allocator (avoids MallocLike uninit
  // miscompiles on zero-initialized GC storage, and avoids dead-allocation elimination
  // bypassing observable custom allocator callbacks / profiler counters).
  // Return noalias is used instead for alias analysis.
  if (symbol == "nrq_memory_allocate" || symbol == "nrq_memory_allocate_array" ||
      symbol == "nrq_memory_shared_allocate" || symbol == "nrq_memory_secure_allocate") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.return_noalias = true;
    return policy;
  }
  // Duplication reads argument 0's secure bytes into a fresh allocation. It is
  // not willreturn: an invalid, non-secure or oversized source terminates with a
  // runtime diagnostic. The result does not alias the source, and the source
  // pointer is captured only for the duration of the call.
  if (symbol == "nrq_memory_secure_duplicate") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.return_noalias = true;
    policy.memory = MemoryEffectKind::ArgReadOtherReadWrite;
    policy.nocapture_args_mask = (1u << 0);
    return policy;
  }
  // The managed allocators take a size (and at most a trace callback pointer),
  // never storage they read or write on the caller's behalf. The object they
  // return is new memory, not argument memory, and collection they may trigger
  // touches runtime state only.
  if (symbol == "nrq_gc_allocate" || symbol == "nrq_gc_allocate_pinned" ||
      symbol == "nrq_gc_allocate_array") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.return_noalias = true;
    policy.memory = MemoryEffectKind::ArgNoneOtherReadWrite;
    return policy;
  }
  // The typed array entry point also reads the reference-offset descriptor out of
  // argument 2 and copies it into the instance's layout record. Its argument
  // memory is therefore read, not untouched, even though it writes none of it.
  if (symbol == "nrq_gc_allocate_array_typed") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.return_noalias = true;
    policy.memory = MemoryEffectKind::ArgReadOtherReadWrite;
    policy.nocapture_args_mask = (1u << 2);
    return policy;
  }
  if (symbol == "nrq_memory_allocate_from" ||
      symbol == "nrq_memory_allocate_array_from") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.return_noalias = true;
    policy.nocapture_args_mask = (1u << 0);
    return policy;
  }
  // Reallocation grows a block in place when it can, and then returns the
  // argument pointer itself: the result may alias argument 0, and the block stays
  // reachable from it, so neither `noalias` on the result nor `nocapture` on the
  // argument holds. It copies the old contents and may free them on the move
  // path, so both reads and writes of argument memory occur.
  if (symbol == "nrq_memory_reallocate") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    return policy;
  }

  // 5. System queries & memory introspection
  if (symbol == "nrq_runtime_version") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::None;
    return policy;
  }
  if (symbol == "nrq_system_timestamp_ms" || symbol == "nrq_time_now_ms" ||
      symbol == "nrq_time_now_us" || symbol == "nrq_time_now_ns" ||
      symbol == "nrq_system_cpu_count" || symbol == "nrq_system_thread_count" ||
      symbol == "nrq_system_cpu_features" || symbol == "nrq_system_total_bytes" ||
      symbol == "nrq_system_used_bytes" ||
      symbol == "nrq_system_device_memory_total_bytes" ||
      symbol == "nrq_system_device_memory_used_bytes" ||
      symbol == "nrq_memory_available_bytes") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    return policy;
  }

  // 6. Bounds check functions
  // Note: NOT willreturn because they may terminate execution on failure.
  if (symbol == "nrq_memory_array_bounds_check" ||
      symbol == "nrq_memory_array_range_check" ||
      symbol == "nrq_memory_bounds_check") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    // A failing check formats and writes a diagnostic to the error stream before
    // terminating, so the call is not `memory(none)`: that claim would let LLVM
    // remove or reorder the write, and would also let it hoist the check itself
    // above the store that makes it fail.
    policy.memory = MemoryEffectKind::OtherReadWrite;
    return policy;
  }

  // 7. GC mutator protocol and root management
  //
  // These routines report failures through nrq_runtime_fatal (which terminates
  // the process) and never propagate a C++ exception, so every one of them is
  // nounwind. None of them is marked memory(none): they read and write the
  // shadow stack, the global root table, the remembered set and allocator
  // statistics. The ones that only publish or remove bookkeeping for the
  // current activation cannot wait on another thread, so they also return.
  // The mutator protocol takes no pointer arguments: it publishes or retires
  // this thread's state and parks for the collector. No caller storage is
  // reachable from it.
  if (symbol == "nrq_gc_mutator_enter" || symbol == "nrq_gc_mutator_leave") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.memory = MemoryEffectKind::ArgNoneOtherReadWrite;
    return policy;
  }
  // Compiled loop back-edges check `nrq_gc_inline_config.stw_requested` inline
  // and only branch into `nrq_gc_safepoint` when another thread has actually
  // requested a stop-the-world handshake, so the call itself is cold.
  if (symbol == "nrq_gc_safepoint") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.cold = true;
    policy.memory = MemoryEffectKind::ArgNoneOtherReadWrite;
    return policy;
  }
  // Frame begin/end touch only this thread's frame chain, the shadow-stack
  // vector and the debug trace ring. Neither has a pointer argument, and neither
  // dereferences the marker, so no caller storage is reachable from the call.
  if (symbol == "nrq_gc_root_frame_begin" || symbol == "nrq_gc_root_frame_end") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.cold = true;
    policy.memory = MemoryEffectKind::ArgNoneOtherReadWrite;
    return policy;
  }
  // The root slot itself is retained by the shadow stack (no nocapture on
  // argument 0), while the reference-offset array is copied into root metadata
  // and never kept.
  if (symbol == "nrq_gc_root_register_typed") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.cold = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    policy.nocapture_args_mask = (1u << 2);
    return policy;
  }
  // Every frame registration entry reads the slot addresses out of `slots`,
  // reads the descriptor, and (during a cycle) may mark the referents those
  // slots hold, so argument memory is genuinely read and written. Nothing here
  // can reach errno, and none of it captures or keeps an argument pointer.
  if (symbol == "nrq_gc_root_register" ||
      symbol == "nrq_gc_root_register_frame" ||
      symbol == "nrq_gc_root_register_frame_static" ||
      symbol == "nrq_gc_root_frame_open") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    if (symbol == "nrq_gc_root_frame_open") policy.cold = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    return policy;
  }
  if (symbol == "nrq_gc_root_register_array" ||
      symbol == "nrq_gc_root_clear_array_references") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    policy.nocapture_args_mask = (1u << 3);
    return policy;
  }
  // The write barriers publish a new reference into the shadow stack and the
  // remembered set. They are emitted on the assignment path, so they must not
  // be treated as throwing call sites either.
  if (symbol == "nrq_gc_root_store" || symbol == "nrq_gc_root_store_release" ||
      symbol == "nrq_gc_root_copy") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.cold = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    return policy;
  }
  // The slot address is only compared, never stored or dereferenced, so no
  // caller storage is reachable through the argument.
  if (symbol == "nrq_gc_root_unregister") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::ArgNoneOtherReadWrite;
    policy.nocapture_args_mask = (1u << 0);
    return policy;
  }
  // Unpinning is not willreturn: the slow path takes the collector mutex. It also
  // records the object in this thread's transfer-pin buffer, which outlives the
  // call, so the argument is captured rather than merely inspected.
  if (symbol == "nrq_gc_unpin") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.cold = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    return policy;
  }
  // Both consult the object index and, during a cycle, read and set mark bits
  // through the object header, so argument memory is read and written. They are
  // not marked willreturn: the table lookup can take the collector mutex.
  if (symbol == "nrq_gc_pin" || symbol == "nrq_gc_pin_transfer") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    if (symbol == "nrq_gc_pin_transfer") policy.cold = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    return policy;
  }
  // This one publication writes the root slot it is handed, so its argument
  // memory is genuinely read and written. The planned entry point also writes the
  // compiler-emitted site cache, which is outside the caller's arguments, so the
  // same policy covers both.
  if (symbol == "nrq_gc_allocate_array_typed_rooted" ||
      symbol == "nrq_gc_allocate_array_planned" ||
      symbol == "nrq_gc_allocate_soa_planned") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    if (symbol != "nrq_gc_allocate_array_typed_rooted") policy.cold = true;
    policy.return_noalias = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    return policy;
  }
  if (symbol == "nrq_gc_layout_id") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.cold = true;
    policy.memory = MemoryEffectKind::OtherReadWriteArgRead;
    policy.nocapture_args_mask = (1u << 0);
    return policy;
  }
  // The configuration marker the entry wrapper calls. It does nothing, but it
  // must survive optimization: as a side-effecting call it is what makes the
  // linker require the library built from the matching configuration.
  if (symbol == "nrq_runtime_abi_v1_production" ||
      symbol == "nrq_runtime_abi_v1_development") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::OtherReadWrite;
    return policy;
  }
  // Development-only instrumentation. Both write the runtime's trace rings and
  // nothing else, so neither allocates, collects or blocks a mutator: they can
  // be called between an allocation and the statement that consumes it. The
  // site description and the site id are read-only arguments the runtime copies.
  if (symbol == "nrq_gc_debug_declare_site") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::OtherReadWriteArgRead;
    policy.nocapture_args_mask = (1u << 1);
    return policy;
  }
  if (symbol == "nrq_gc_debug_tag_allocation") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::OtherReadWrite;
    return policy;
  }
  // A collection waits for every other mutator to park, so it is not marked
  // willreturn; it still cannot unwind.
  // A collection has no pointer arguments. Trace callbacks it invokes receive
  // objects reached from the heap, not from this call's argument list, so its
  // argument memory is untouched even though the heap and runtime state are.
  if (symbol == "nrq_gc_collect" || symbol == "nrq_gc_collect_minor") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.memory = MemoryEffectKind::ArgNoneOtherReadWrite;
    return policy;
  }
  // Initialization and shutdown run once around the program.
  if (symbol == "nrq_gc_init" || symbol == "nrq_gc_shutdown") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.memory = MemoryEffectKind::ArgNoneOtherReadWrite;
    return policy;
  }
  // Policy switches and statistics queries: no pointer argument is dereferenced;
  // the counters and mutex they touch are runtime state.
  if (symbol == "nrq_gc_enable" || symbol == "nrq_gc_disable" ||
      symbol == "nrq_gc_set_threshold" || symbol == "nrq_gc_is_enabled" ||
      symbol == "nrq_gc_get_allocated_bytes" ||
      symbol == "nrq_gc_get_collected_bytes" ||
      symbol == "nrq_gc_get_collection_count" ||
      symbol == "nrq_gc_get_live_objects" ||
      symbol == "nrq_gc_get_minor_collection_count" ||
      symbol == "nrq_gc_get_major_collection_count" ||
      symbol == "nrq_gc_get_threshold" ||
      symbol == "nrq_gc_pin_count" || symbol == "nrq_gc_pin_violations" ||
      symbol == "nrq_gc_transfer_pin_fallbacks" ||
      symbol == "nrq_gc_ref_count_start" || symbol == "nrq_gc_ref_count_stop") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::ArgNoneOtherReadWrite;
    return policy;
  }
  // The reference-count query walks the object graph through the same descriptors
  // the marker uses, so it reads the fields of every live object, including
  // through its own argument. It takes the collector mutex and so does not return
  // "immediately" in the attribute's sense.
  if (symbol == "nrq_gc_get_ref_count") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    return policy;
  }

  // 8. Synchronization primitives
  // The mutex family reports failure through nrq_runtime_fatal. Locking may
  // wait for another thread, so only create/unlock/destroy return immediately.
  if (symbol == "nrq_mutex_lock") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    return policy;
  }
  if (symbol == "nrq_mutex_create" || symbol == "nrq_mutex_unlock" ||
      symbol == "nrq_mutex_destroy" || symbol == "nrq_mutex_try_lock" ||
      symbol == "nrq_mutex_is_locked") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    return policy;
  }
  if (symbol == "nrq_mutex_lock_for") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    return policy;
  }

  // Portable atomics: always return, never unwind, and read/write the atomic
  // location reached through their address argument.
  if (symbol == "nrq_atomic_is_lock_free" || symbol == "nrq_atomic_fence" ||
      symbol == "nrq_atomic_load" || symbol == "nrq_atomic_store" ||
      symbol == "nrq_atomic_exchange" ||
      symbol == "nrq_atomic_compare_exchange" ||
      symbol == "nrq_atomic_fetch_add" || symbol == "nrq_atomic_fetch_sub" ||
      symbol == "nrq_atomic_fetch_and" || symbol == "nrq_atomic_fetch_or" ||
      symbol == "nrq_atomic_fetch_xor") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn = true;
    policy.memory = MemoryEffectKind::ArgReadWriteOtherReadWrite;
    return policy;
  }

  // Extended synchronization: non-blocking lifecycle and query calls return
  // immediately; blocking locks/waits only promise not to unwind.
  if (symbol == "nrq_rwlock_create" || symbol == "nrq_rwlock_try_read_lock" ||
      symbol == "nrq_rwlock_read_unlock" ||
      symbol == "nrq_rwlock_try_write_lock" ||
      symbol == "nrq_rwlock_write_unlock" || symbol == "nrq_rwlock_destroy" ||
      symbol == "nrq_rwlock_read_lock" || symbol == "nrq_rwlock_read_lock_for" ||
      symbol == "nrq_rwlock_write_lock" ||
      symbol == "nrq_rwlock_write_lock_for" ||
      symbol == "nrq_condvar_create" || symbol == "nrq_condvar_wait" ||
      symbol == "nrq_condvar_wait_for" || symbol == "nrq_condvar_notify_one" ||
      symbol == "nrq_condvar_notify_all" || symbol == "nrq_condvar_destroy" ||
      symbol == "nrq_sem_create" || symbol == "nrq_sem_acquire" ||
      symbol == "nrq_sem_try_acquire" || symbol == "nrq_sem_acquire_for" ||
      symbol == "nrq_sem_release" || symbol == "nrq_sem_count" ||
      symbol == "nrq_sem_destroy" || symbol == "nrq_barrier_create" ||
      symbol == "nrq_barrier_wait" || symbol == "nrq_barrier_parties" ||
      symbol == "nrq_barrier_destroy" || symbol == "nrq_once_create" ||
      symbol == "nrq_once_enter" || symbol == "nrq_once_finish" ||
      symbol == "nrq_once_is_done" || symbol == "nrq_once_destroy") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn =
        symbol == "nrq_rwlock_create" ||
        symbol == "nrq_rwlock_try_read_lock" ||
        symbol == "nrq_rwlock_read_unlock" ||
        symbol == "nrq_rwlock_try_write_lock" ||
        symbol == "nrq_rwlock_write_unlock" ||
        symbol == "nrq_rwlock_destroy" || symbol == "nrq_condvar_create" ||
        symbol == "nrq_condvar_notify_one" ||
        symbol == "nrq_condvar_notify_all" ||
        symbol == "nrq_condvar_destroy" || symbol == "nrq_sem_create" ||
        symbol == "nrq_sem_try_acquire" || symbol == "nrq_sem_release" ||
        symbol == "nrq_sem_count" || symbol == "nrq_sem_destroy" ||
        symbol == "nrq_barrier_create" || symbol == "nrq_barrier_parties" ||
        symbol == "nrq_barrier_destroy" || symbol == "nrq_once_create" ||
        symbol == "nrq_once_is_done" || symbol == "nrq_once_destroy";
    return policy;
  }

  // Native threads, futures, cancellation tokens, priorities and groups.
  if (symbol == "nrq_thread_spawn" || symbol == "nrq_thread_spawn_noarg" ||
      symbol == "nrq_thread_join" || symbol == "nrq_thread_detach" ||
      symbol == "nrq_thread_is_finished" ||
      symbol == "nrq_thread_current_id" || symbol == "nrq_thread_id" ||
      symbol == "nrq_thread_sleep_ms" || symbol == "nrq_thread_yield" ||
      symbol == "nrq_thread_hardware_concurrency" ||
      symbol == "nrq_thread_live_count" || symbol == "nrq_future_create" ||
      symbol == "nrq_future_complete" || symbol == "nrq_future_fail" ||
      symbol == "nrq_future_cancel" || symbol == "nrq_future_is_ready" ||
      symbol == "nrq_future_status" || symbol == "nrq_future_error" ||
      symbol == "nrq_future_wait" || symbol == "nrq_future_get" ||
      symbol == "nrq_future_then" || symbol == "nrq_future_then_ctx" ||
      symbol == "nrq_future_then_owned" || symbol == "nrq_future_clear_then" ||
      symbol == "nrq_future_destroy" ||
      symbol == "nrq_future_live_count" ||
      symbol == "nrq_cancel_token_create" ||
      symbol == "nrq_cancel_token_cancel" ||
      symbol == "nrq_cancel_token_is_cancelled" ||
      symbol == "nrq_cancel_token_wait" ||
      symbol == "nrq_cancel_token_on_cancel" ||
      symbol == "nrq_cancel_token_on_cancel_ctx" ||
      symbol == "nrq_cancel_token_on_cancel_owned" ||
      symbol == "nrq_cancel_token_clear_on_cancel" ||
      symbol == "nrq_cancel_token_destroy" ||
      symbol == "nrq_cancel_token_live_count" ||
      symbol == "nrq_event_create" || symbol == "nrq_event_set" ||
      symbol == "nrq_event_reset" || symbol == "nrq_event_is_set" ||
      symbol == "nrq_event_wait" || symbol == "nrq_event_wait_cancel" ||
      symbol == "nrq_event_wait_until" ||
      symbol == "nrq_event_wait_cancel_until" ||
      symbol == "nrq_event_wait_any" ||
      symbol == "nrq_event_wait_any_cancel" ||
      symbol == "nrq_event_wait_any_until" ||
      symbol == "nrq_event_wait_any_cancel_until" ||
      symbol == "nrq_event_wait_all" || symbol == "nrq_event_wait_all_until" ||
      symbol == "nrq_event_native_handle" || symbol == "nrq_event_destroy" ||
      symbol == "nrq_event_live_count" ||
      symbol == "nrq_timer_create" || symbol == "nrq_timer_create_at" ||
      symbol == "nrq_timer_arm" || symbol == "nrq_timer_cancel" ||
      symbol == "nrq_timer_is_active" || symbol == "nrq_timer_deadline" ||
      symbol == "nrq_timer_wait" || symbol == "nrq_timer_wait_cancel" ||
      symbol == "nrq_timer_wait_until" ||
      symbol == "nrq_timer_wait_cancel_until" ||
      symbol == "nrq_timer_destroy" || symbol == "nrq_timer_live_count" ||
      symbol == "nrq_task_spawn_priority" ||
      symbol == "nrq_task_set_priority" || symbol == "nrq_task_priority" ||
      symbol == "nrq_task_set_current_priority" ||
      symbol == "nrq_task_group_create" || symbol == "nrq_task_group_add" ||
      symbol == "nrq_task_group_wait" || symbol == "nrq_task_group_cancel" ||
      symbol == "nrq_task_group_count" ||
      symbol == "nrq_task_group_destroy") {
    RuntimeFunctionPolicy policy;
    policy.nounwind = true;
    policy.willreturn =
        symbol == "nrq_thread_spawn" || symbol == "nrq_thread_spawn_noarg" ||
        symbol == "nrq_thread_detach" || symbol == "nrq_thread_is_finished" ||
        symbol == "nrq_thread_current_id" || symbol == "nrq_thread_id" ||
        symbol == "nrq_thread_yield" ||
        symbol == "nrq_thread_hardware_concurrency" ||
        symbol == "nrq_thread_live_count" || symbol == "nrq_future_create" ||
        symbol == "nrq_future_is_ready" || symbol == "nrq_future_status" ||
        symbol == "nrq_future_error" || symbol == "nrq_future_destroy" ||
        symbol == "nrq_future_live_count" ||
        symbol == "nrq_cancel_token_create" ||
        symbol == "nrq_cancel_token_is_cancelled" ||
        symbol == "nrq_cancel_token_destroy" ||
        symbol == "nrq_cancel_token_live_count" ||
        symbol == "nrq_event_create" || symbol == "nrq_event_set" ||
        symbol == "nrq_event_reset" || symbol == "nrq_event_is_set" ||
        symbol == "nrq_event_native_handle" || symbol == "nrq_event_destroy" ||
        symbol == "nrq_event_live_count" ||
        symbol == "nrq_timer_create" || symbol == "nrq_timer_create_at" ||
        symbol == "nrq_timer_arm" || symbol == "nrq_timer_cancel" ||
        symbol == "nrq_timer_is_active" || symbol == "nrq_timer_deadline" ||
        symbol == "nrq_timer_destroy" || symbol == "nrq_timer_live_count" ||
        symbol == "nrq_task_spawn_priority" ||
        symbol == "nrq_task_set_priority" || symbol == "nrq_task_priority" ||
        symbol == "nrq_task_set_current_priority" ||
        symbol == "nrq_task_group_create" || symbol == "nrq_task_group_add" ||
        symbol == "nrq_task_group_count";
    return policy;
  }

  return std::nullopt;
}

inline void apply_runtime_function_attributes(
    mlir::LLVM::LLVMFuncOp func_op, mlir::OpBuilder& builder) {
  if (!func_op) return;
  auto maybe_policy = get_runtime_function_policy(func_op.getSymName());
  if (!maybe_policy) return;

  const auto& policy = *maybe_policy;
  llvm::SmallVector<mlir::Attribute, 4> passthrough_attrs;

  if (policy.nounwind) {
    func_op.setNoUnwind(true);
    passthrough_attrs.push_back(builder.getStringAttr("nounwind"));
  }
  if (policy.willreturn) {
    func_op.setWillReturn(true);
    passthrough_attrs.push_back(builder.getStringAttr("willreturn"));
  }
  if (policy.noreturn) {
    func_op.setNoreturn(true);
    passthrough_attrs.push_back(builder.getStringAttr("noreturn"));
  }
  if (policy.cold) {
    func_op.setCold(true);
    passthrough_attrs.push_back(builder.getStringAttr("cold"));
  }

  if (!passthrough_attrs.empty()) {
    func_op->setAttr("passthrough", builder.getArrayAttr(passthrough_attrs));
  }

  if (policy.memory == MemoryEffectKind::None) {
    auto mem_attr = mlir::LLVM::MemoryEffectsAttr::get(
        builder.getContext(),
        /*other=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*argMem=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*inaccessibleMem=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*errnoMem=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*targetMem0=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*targetMem1=*/mlir::LLVM::ModRefInfo::NoModRef);
    func_op.setMemoryEffectsAttr(mem_attr);
  } else if (policy.memory == MemoryEffectKind::ErrnoMem) {
    auto mem_attr = mlir::LLVM::MemoryEffectsAttr::get(
        builder.getContext(),
        /*other=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*argMem=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*inaccessibleMem=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*errnoMem=*/mlir::LLVM::ModRefInfo::ModRef,
        /*targetMem0=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*targetMem1=*/mlir::LLVM::ModRefInfo::NoModRef);
    func_op.setMemoryEffectsAttr(mem_attr);
  } else if (policy.memory == MemoryEffectKind::OtherReadWrite ||
             policy.memory == MemoryEffectKind::OtherReadWriteArgRead) {
    auto mem_attr = mlir::LLVM::MemoryEffectsAttr::get(
        builder.getContext(),
        /*other=*/mlir::LLVM::ModRefInfo::ModRef,
        /*argMem=*/policy.memory == MemoryEffectKind::OtherReadWriteArgRead
            ? mlir::LLVM::ModRefInfo::Ref
            : mlir::LLVM::ModRefInfo::NoModRef,
        /*inaccessibleMem=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*errnoMem=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*targetMem0=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*targetMem1=*/mlir::LLVM::ModRefInfo::NoModRef);
    func_op.setMemoryEffectsAttr(mem_attr);
  } else if (policy.memory == MemoryEffectKind::ArgNoneOtherReadWrite ||
             policy.memory == MemoryEffectKind::ArgReadWriteOtherReadWrite ||
             policy.memory == MemoryEffectKind::ArgReadOtherReadWrite) {
    // The GC protocol lives in TLS and file-static state, so "other" is always
    // read and written. Its bookkeeping also includes memory the program cannot
    // name, so "inaccessible" stays ModRef rather than an unprovable claim. What
    // is claimed is the argument split: an entry point that never dereferences a
    // pointer argument cannot be the reason a caller's alloca is reloaded.
    auto mem_attr = mlir::LLVM::MemoryEffectsAttr::get(
        builder.getContext(),
        /*other=*/mlir::LLVM::ModRefInfo::ModRef,
        /*argMem=*/policy.memory == MemoryEffectKind::ArgNoneOtherReadWrite
            ? mlir::LLVM::ModRefInfo::NoModRef
            : (policy.memory == MemoryEffectKind::ArgReadOtherReadWrite
                   ? mlir::LLVM::ModRefInfo::Ref
                   : mlir::LLVM::ModRefInfo::ModRef),
        /*inaccessibleMem=*/mlir::LLVM::ModRefInfo::ModRef,
        /*errnoMem=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*targetMem0=*/mlir::LLVM::ModRefInfo::NoModRef,
        /*targetMem1=*/mlir::LLVM::ModRefInfo::NoModRef);
    func_op.setMemoryEffectsAttr(mem_attr);
  }

  if (policy.return_noalias && func_op.getNumResults() > 0) {
    func_op.setResultAttr(
        0,
        mlir::LLVM::LLVMDialect::getNoAliasAttrName(),
        builder.getUnitAttr());
  }

  if (policy.nocapture_args_mask != 0) {
    for (unsigned idx = 0; idx < func_op.getNumArguments(); ++idx) {
      if ((policy.nocapture_args_mask & (1u << idx)) != 0) {
        func_op.setArgAttr(
            idx,
            mlir::LLVM::LLVMDialect::getNoCaptureAttrName(),
            builder.getUnitAttr());
      }
    }
  }
}

} // namespace nirq::runtime
