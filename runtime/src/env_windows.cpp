// runtime/src/env_windows.cpp
// Windows x64 implementation of `nrq_env_has` and `nrq_env_exit`.
//
// `nrq_env_has` probes the Win32 environment block via `GetEnvironmentVariableA`
// so an unset variable (`ERROR_ENVVAR_NOT_FOUND`, code 203) is distinguished
// from a variable explicitly set to the empty string.
//
// `nrq_env_exit` flushes standard streams and asks Win32 `ExitProcess` to end
// the process with `code` immediately, bypassing normal unwinding so nothing
// after `env.exit(code)` runs.

#ifndef _WIN32
#  error "env_windows.cpp is the Windows-only runtime environment implementation."
#endif

#include "nirqoba/runtime/env.h"

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdio>

extern "C" {

int32_t nrq_env_has(const char* name) {
    if (!name || name[0] == '\0') return 0;
    SetLastError(ERROR_SUCCESS);
    char probe[2];
    const DWORD result = GetEnvironmentVariableA(name, probe, sizeof(probe));
    if (result > 0) return 1;
    return GetLastError() == ERROR_ENVVAR_NOT_FOUND ? 0 : 1;
}

void nrq_env_exit(int64_t code) {
    std::fflush(nullptr);
    ExitProcess(static_cast<UINT>(code));
}

}  // extern "C"
