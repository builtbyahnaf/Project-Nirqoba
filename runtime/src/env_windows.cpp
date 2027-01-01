// runtime/src/env_windows.cpp
// Windows x64 implementation of the runtime environment bridge.
//
// Every operation uses the wide Win32 API so names and values round-trip any
// Unicode text. `nrq_env_has` still separates an unset variable
// (`ERROR_ENVVAR_NOT_FOUND`, code 203) from a variable explicitly set to the
// empty string, and `nrq_env_exit` flushes standard streams before terminating.

#ifndef _WIN32
#  error "env_windows.cpp is the Windows-only runtime environment implementation."
#endif

#include "nirqoba/runtime/env.h"

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "win32_utf.h"

namespace {

thread_local int32_t g_nrq_env_last_error = 0;

int32_t remember_env_error(int32_t code) {
    g_nrq_env_last_error = code;
    return code;
}

bool valid_env_name(const std::wstring& name) {
    return !name.empty() && name.find(L'=') == std::wstring::npos;
}

struct EnvEntryRecord {
    std::string name;
    std::string value;
};

struct NrqEnvList {
    std::vector<EnvEntryRecord> entries;
};

}  // namespace

extern "C" {

int32_t nrq_env_read(const char* name, void** out_value) {
    if (out_value == nullptr) return remember_env_error(ERROR_INVALID_PARAMETER);
    *out_value = nullptr;
    if (name == nullptr) return remember_env_error(ERROR_INVALID_PARAMETER);
    const std::wstring wide_name = nirq::win32::utf8_to_wide(name);
    if (!valid_env_name(wide_name)) {
        return remember_env_error(ERROR_INVALID_PARAMETER);
    }

    // The process environment can change between measuring the value and
    // copying it. Retry a bounded number of times when the second call reports
    // a larger value or the value vanishes, instead of copying past the
    // buffer. An already-empty value is returned as an owned empty string.
    for (int attempt = 0; attempt < 8; ++attempt) {
        SetLastError(ERROR_SUCCESS);
        const DWORD needed =
            GetEnvironmentVariableW(wide_name.c_str(), nullptr, 0);
        if (needed == 0) {
            const DWORD error = GetLastError();
            if (error == ERROR_ENVVAR_NOT_FOUND) {
                return remember_env_error(ERROR_ENVVAR_NOT_FOUND);
            }
            if (error != ERROR_SUCCESS) {
                return remember_env_error(static_cast<int32_t>(error));
            }
            // The variable exists and holds the empty string.
            char* empty = nirq::win32::duplicate_utf8(std::string());
            if (empty == nullptr) {
                return remember_env_error(ERROR_NOT_ENOUGH_MEMORY);
            }
            *out_value = empty;
            return 0;
        }
        if (needed >= 0x7fffffffu) {
            return remember_env_error(ERROR_INSUFFICIENT_BUFFER);
        }

        std::vector<wchar_t> buffer(static_cast<size_t>(needed) + 1, L'\0');
        SetLastError(ERROR_SUCCESS);
        const DWORD copied = GetEnvironmentVariableW(
            wide_name.c_str(), buffer.data(), needed + 1);
        if (copied == 0) {
            const DWORD error = GetLastError();
            if (error == ERROR_ENVVAR_NOT_FOUND) {
                return remember_env_error(ERROR_ENVVAR_NOT_FOUND);
            }
            if (error != ERROR_SUCCESS) {
                return remember_env_error(static_cast<int32_t>(error));
            }
            // The variable exists and its value is empty (an empty value
            // measures as one code unit including the terminator).
            char* empty = nirq::win32::duplicate_utf8(std::string());
            if (empty == nullptr) {
                return remember_env_error(ERROR_NOT_ENOUGH_MEMORY);
            }
            *out_value = empty;
            return 0;
        }
        if (copied >= buffer.size()) {
            // The value grew between calls; measure and copy again.
            continue;
        }
        const std::string value = nirq::win32::wide_to_utf8(
            buffer.data(), static_cast<int>(copied));
        char* copy = nirq::win32::duplicate_utf8(value);
        if (copy == nullptr) return remember_env_error(ERROR_NOT_ENOUGH_MEMORY);
        *out_value = copy;
        return 0;
    }
    return remember_env_error(ERROR_MORE_DATA);
}

int32_t nrq_env_has(const char* name) {
    if (name == nullptr || name[0] == '\0') return 0;
    void* value = nullptr;
    const int32_t status = nrq_env_read(name, &value);
    if (value != nullptr) std::free(value);
    return status == 0 ? 1 : 0;
}

int32_t nrq_env_set(const char* name, const char* value) {
    if (name == nullptr) return remember_env_error(ERROR_INVALID_PARAMETER);
    const std::wstring wide_name = nirq::win32::utf8_to_wide(name);
    if (!valid_env_name(wide_name)) {
        return remember_env_error(ERROR_INVALID_PARAMETER);
    }
    const std::wstring wide_value =
        nirq::win32::utf8_to_wide(value != nullptr ? value : "");
    if (!SetEnvironmentVariableW(wide_name.c_str(), wide_value.c_str())) {
        const DWORD error = GetLastError();
        return remember_env_error(
            static_cast<int32_t>(error != 0 ? error : ERROR_GEN_FAILURE));
    }
    return 0;
}

int32_t nrq_env_remove(const char* name) {
    if (name == nullptr) return remember_env_error(ERROR_INVALID_PARAMETER);
    const std::wstring wide_name = nirq::win32::utf8_to_wide(name);
    if (!valid_env_name(wide_name)) {
        return remember_env_error(ERROR_INVALID_PARAMETER);
    }
    // Pin down missing-variable semantics explicitly instead of depending on
    // SetEnvironmentVariableW's behavior for an absent name.
    if (nrq_env_has(name) == 0) {
        return remember_env_error(ERROR_ENVVAR_NOT_FOUND);
    }
    if (!SetEnvironmentVariableW(wide_name.c_str(), nullptr)) {
        const DWORD error = GetLastError();
        return remember_env_error(
            static_cast<int32_t>(error != 0 ? error : ERROR_GEN_FAILURE));
    }
    return 0;
}

void* nrq_env_list_open(void) {
    wchar_t* block = GetEnvironmentStringsW();
    if (block == nullptr) {
        remember_env_error(static_cast<int32_t>(GetLastError()));
        return nullptr;
    }
    auto* list = new (std::nothrow) NrqEnvList();
    if (list == nullptr) {
        FreeEnvironmentStringsW(block);
        remember_env_error(ERROR_NOT_ENOUGH_MEMORY);
        return nullptr;
    }
    const wchar_t* cursor = block;
    while (*cursor != L'\0') {
        const size_t entry_len = std::wcslen(cursor);
        if (entry_len > 0) {
            const std::wstring entry(cursor, entry_len);
            const size_t equals = entry.find(L'=');
            // `=C:=...` drive pseudo-variables have an empty name and are not
            // part of the named environment a program can query.
            if (equals != std::wstring::npos && equals > 0) {
                EnvEntryRecord record;
                record.name = nirq::win32::wide_to_utf8(entry.c_str(),
                                                        static_cast<int>(equals));
                record.value = nirq::win32::wide_to_utf8(
                    entry.c_str() + equals + 1,
                    static_cast<int>(entry_len - equals - 1));
                list->entries.push_back(std::move(record));
            }
        }
        cursor += entry_len + 1;
    }
    FreeEnvironmentStringsW(block);
    std::sort(list->entries.begin(), list->entries.end(),
              [](const EnvEntryRecord& a, const EnvEntryRecord& b) {
                  return a.name < b.name;
              });
    g_nrq_env_last_error = 0;
    return list;
}

int64_t nrq_env_list_count(const void* list_ptr) {
    if (list_ptr == nullptr) return 0;
    const auto* list = static_cast<const NrqEnvList*>(list_ptr);
    return static_cast<int64_t>(list->entries.size());
}

const char* nrq_env_list_name(const void* list_ptr, int64_t index) {
    if (list_ptr == nullptr || index < 0) return "";
    const auto* list = static_cast<const NrqEnvList*>(list_ptr);
    if (static_cast<size_t>(index) >= list->entries.size()) return "";
    return list->entries[static_cast<size_t>(index)].name.c_str();
}

const char* nrq_env_list_value(const void* list_ptr, int64_t index) {
    if (list_ptr == nullptr || index < 0) return "";
    const auto* list = static_cast<const NrqEnvList*>(list_ptr);
    if (static_cast<size_t>(index) >= list->entries.size()) return "";
    return list->entries[static_cast<size_t>(index)].value.c_str();
}

void nrq_env_list_free(void* list_ptr) {
    delete static_cast<NrqEnvList*>(list_ptr);
}

const char* nrq_env_cstr_view(const void* buffer) {
    return buffer != nullptr ? static_cast<const char*>(buffer) : "";
}

void nrq_env_free(void* buffer) {
    std::free(buffer);
}

int32_t nrq_env_last_error(void) {
    return g_nrq_env_last_error;
}

void nrq_env_exit(int64_t code) {
    std::fflush(nullptr);
    ExitProcess(static_cast<UINT>(code));
}

}  // extern "C"
