// runtime/include/nirqoba/runtime/env.h
// Process environment and termination support for `lib/std/env.nrqba`.
//
// All names and values are UTF-8 at this boundary and convert to UTF-16 inside
// `env_windows.cpp`, so non-ASCII values round-trip losslessly. The process
// environment is process-wide state: `nrq_env_set` and `nrq_env_remove` mutate
// the current process, while child processes receive an isolated copy of it
// (see `process.h`).
//
// Functions that return 0 on success return a Win32 error code on failure.
// `ERROR_ENVVAR_NOT_FOUND` (203) is the predictable answer for a missing name.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Returns 1 if environment variable `name` exists in the current process
// environment, or 0 if `name` is null, empty or unset.
int32_t nrq_env_has(const char* name);

// Reads `name` into a newly allocated NUL-terminated UTF-8 buffer returned via
// `out_value` (release with nrq_env_free). Returns 0 on success,
// ERROR_ENVVAR_NOT_FOUND (203) when unset, or another Win32 error code.
int32_t nrq_env_read(const char* name, void** out_value);

// Sets `name` to `value` in the current process environment. An empty value
// defines the variable as an empty string. Returns 0 or a Win32 error code.
int32_t nrq_env_set(const char* name, const char* value);

// Removes `name` from the current process environment. Returns 0 on success
// or ERROR_ENVVAR_NOT_FOUND (203) when the variable was not defined.
int32_t nrq_env_remove(const char* name);

// Enumerates the current process environment. Returns an opaque snapshot
// handle, or null on allocation/OS failure; release it with nrq_env_list_free.
// Entries are sorted by name. Drive pseudo-variables (`=C:=...`) are omitted.
void* nrq_env_list_open(void);
int64_t nrq_env_list_count(const void* list);
const char* nrq_env_list_name(const void* list, int64_t index);
const char* nrq_env_list_value(const void* list, int64_t index);
void nrq_env_list_free(void* list);

// Returns a borrowed C string view of `buf` (or "" when null). `buf` must come
// from nrq_env_read or nrq_env_list_open.
const char* nrq_env_cstr_view(const void* buf);

// Frees a UTF-8 buffer returned by nrq_env_read.
void nrq_env_free(void* buffer);

// Win32 error code of the most recent failing environment call on this thread.
int32_t nrq_env_last_error(void);

// Ends the process immediately with `code` as its exit status. Never returns.
void nrq_env_exit(int64_t code);

#ifdef __cplusplus
}
#endif
