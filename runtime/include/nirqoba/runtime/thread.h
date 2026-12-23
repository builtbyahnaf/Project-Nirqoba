// Native operating-system threads.
//
// A thread runs an ordinary C-ABI entry function on its own OS thread. The
// runtime wraps the entry with the GC mutator enter/leave protocol, so a thread
// body written in Nirqoba can allocate and publish managed values without any
// per-object registration: the collector sees the thread through the same
// mutator registry it already uses for generated functions.
//
// Handles are opaque generation tokens, not raw OS handles. A handle stays
// valid until it is joined or detached; destroying it through either call
// retires the token, so a stale handle is rejected deterministically.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*nrq_thread_entry_fn)(void* arg);

// Starts a thread that calls `entry(arg)` once. `entry` must not be null.
// Returns an opaque handle, or null when the OS could not create the thread.
void* nrq_thread_spawn(nrq_thread_entry_fn entry, void* arg);
// Starts a thread whose body accepts no argument. This is the form a
// capture-free `fn() -> void` language function lowers to.
void* nrq_thread_spawn_noarg(void (*entry)(void));

// Waits for the thread to finish, then retires the handle. Answers 0 on
// success. Joining the current thread, joining twice, or joining a detached
// handle is a runtime fatal error.
int32_t nrq_thread_join(void* handle);
// Releases the handle without waiting. The OS thread keeps running and owns
// itself once it finishes. Detaching twice or detaching a joined handle is a
// runtime fatal error.
int32_t nrq_thread_detach(void* handle);
// Non-blocking: 1 once the thread's entry has returned (or is about to), 0
// while it still runs. A detached or joined handle is rejected as fatal.
int32_t nrq_thread_is_finished(void* handle);

// Runtime-assigned unique positive thread identity. The value is stable for a
// thread's lifetime and is never reused within one process. Zero is never a
// valid identity.
uint64_t nrq_thread_current_id(void);
uint64_t nrq_thread_id(void* handle);

// Cooperative timing helpers for OS threads. `nrq_thread_sleep_ms` blocks the
// calling thread without polling (negative durations are treated as zero);
// `nrq_thread_yield` offers the remainder of the time slice to the OS.
void nrq_thread_sleep_ms(int64_t milliseconds);
void nrq_thread_yield(void);
int64_t nrq_thread_hardware_concurrency(void);

// Number of thread handles currently registered. Spawn counts the handle
// before the entry starts; join or detach retires it (a detached thread keeps
// running without being counted). Intended for diagnostics and leak checks.
int64_t nrq_thread_live_count(void);

#ifdef __cplusplus
}
#endif
