// runtime/include/nirqoba/runtime/env.h
// Process environment and termination support for `lib/std/env.nrqba`.
//
// `nrq_env_has` reports whether an environment variable is defined in the
// process block (distinguishing unset variables from variables set to "").
// `nrq_env_exit` terminates the process immediately with `code` as its OS exit
// status without unwinding any remaining frames.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Returns 1 if environment variable `name` exists in the current process
// environment, or 0 if `name` is null or unset.
int32_t nrq_env_has(const char* name);

// Ends the process immediately with `code` as its exit status. Never returns.
void nrq_env_exit(int64_t code);

#ifdef __cplusplus
}
#endif
