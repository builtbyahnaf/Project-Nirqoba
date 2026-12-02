// runtime/include/nirqoba/runtime/system.h
// C ABI System, Time, GC, and Memory Allocation functions for Nirqoba Phases 6.5-6.7.
#pragma once

#include <stdint.h>
#include "nirqoba/runtime/allocator.h"
#include "nirqoba/runtime/gc.h"

#ifdef __cplusplus
extern "C" {
#endif

// Returns milliseconds since Unix epoch (January 1, 1970).
int64_t nrq_time_now_ms(void);
// Monotonic steady-clock timestamps in microseconds and nanoseconds, backed by
// the OS high-resolution performance counter (QueryPerformanceCounter on Windows).
// Use for elapsed-time intervals where millisecond wall clocks are too coarse.
int64_t nrq_time_now_us(void);
int64_t nrq_time_now_ns(void);
// Monotonic cycle counter (`__rdtsc`), for measurements where milliseconds are too
// coarse. Not a wall clock: compare deltas on one machine, do not convert to time
// without calibrating the counter.
int64_t nrq_time_cycles(void);
int32_t nrq_system_cpu_count(void);
// Snapshot estimate of threads currently owned by this process.
uint32_t nrq_system_thread_count(void);
// Returns detected CPU feature flags. Bits: 0=SSE2, 1=AVX, 2=AVX2.
// A set bit means the operating system reports the feature usable by this process.
uint64_t nrq_system_cpu_features(void);

// Installed physical memory in bytes, as reported by the operating system.
uint64_t nrq_system_total_bytes(void);
// DXGI estimates of local device-memory total and current use. Return zero
// when no supported hardware adapter or query interface is available.
uint64_t nrq_system_device_memory_total_bytes(void);
uint64_t nrq_system_device_memory_used_bytes(void);
// Working-set size of the current process in bytes. This is a reported
// estimate of resident memory, not a guarantee about total process footprint.
uint64_t nrq_system_used_bytes(void);

// Value of the environment variable `name`, borrowed from the process
// environment: valid for the life of the process and never released by the
// language. Null when the variable is unset, which the caller reads as "".
const char* nrq_env_get(const char* name);

// Exits the process with the given exit code.
void nrq_system_exit(int32_t exit_code);

// Memory allocation (Phase 6.7).
void* nrq_memory_allocate(size_t bytes, size_t alignment);
void nrq_memory_deallocate(void* ptr, size_t bytes, size_t alignment);
void nrq_memory_deallocate_checked(void* ptr);

#ifdef __cplusplus
}
#endif
