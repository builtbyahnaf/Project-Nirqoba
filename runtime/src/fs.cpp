// runtime/src/fs.cpp
// Windows filesystem runtime hooks behind `lib/std/fs.nrqba`.
//
// Every path crosses the boundary as UTF-8 and is converted to UTF-16 before
// reaching a Win32 API, so Unicode names and contents round-trip losslessly.
// Failures return a Win32 error code (0 means success); the public wrappers
// keep those codes in `Result.Err`. Directory listings are sorted so callers
// observe deterministic order independent of the on-disk enumeration order.

#include "nirqoba/runtime/fs_ops.h"

#ifndef _WIN32
#  error "fs.cpp is the Windows-only runtime filesystem implementation."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "win32_utf.h"

#ifndef ERROR_CANT_RESOLVE_FILENAME
#  define ERROR_CANT_RESOLVE_FILENAME 1921L
#endif

namespace {

using nirq::win32::duplicate_utf8;
using nirq::win32::filetime_to_unix_ms;
using nirq::win32::utf8_path_to_wide;
using nirq::win32::wide_to_utf8;
using nirq::win32::win32_error_text;

int32_t portable_attributes(DWORD attrs) {
    int32_t out = 0;
    if (attrs & FILE_ATTRIBUTE_READONLY) out |= 1;
    if (attrs & FILE_ATTRIBUTE_HIDDEN) out |= 2;
    if (attrs & FILE_ATTRIBUTE_SYSTEM) out |= 4;
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) out |= 8;
    if (attrs & FILE_ATTRIBUTE_ARCHIVE) out |= 16;
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) out |= 32;
    return out;
}

DWORD nonzero_error(DWORD error) {
    return error != ERROR_SUCCESS ? error : ERROR_GEN_FAILURE;
}

int32_t status_from(DWORD error) {
    return static_cast<int32_t>(nonzero_error(error));
}

// A trailing separator makes Windows resolve a reparse point to its target
// before reporting attributes, which would hide the reparse bit. Trim them
// (keeping drive roots like `C:\` intact) before metadata queries.
std::wstring trim_trailing_separators(const std::wstring& raw) {
    std::wstring path = raw;
    while (path.size() > 1 &&
           (path.back() == L'\\' || path.back() == L'/')) {
        if (path.size() == 3 && path[1] == L':') break;
        path.pop_back();
    }
    return path;
}

std::wstring join_child_path(const std::wstring& directory,
                             const wchar_t* child) {
    std::wstring out = directory;
    if (!out.empty() && out.back() != L'\\' && out.back() != L'/') {
        out.push_back(L'\\');
    }
    out += child;
    return out;
}

constexpr int32_t kReparseRejected =
    static_cast<int32_t>(ERROR_CANT_RESOLVE_FILENAME);

struct ScopedHandle {
    HANDLE handle = INVALID_HANDLE_VALUE;

    ScopedHandle() = default;
    explicit ScopedHandle(HANDLE value) : handle(value) {}
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;

    ScopedHandle(ScopedHandle&& other) noexcept : handle(other.handle) {
        other.handle = INVALID_HANDLE_VALUE;
    }
    ScopedHandle& operator=(ScopedHandle&& other) noexcept {
        if (this != &other) {
            reset();
            handle = other.handle;
            other.handle = INVALID_HANDLE_VALUE;
        }
        return *this;
    }
    ~ScopedHandle() { reset(); }

    void reset(HANDLE value = INVALID_HANDLE_VALUE) {
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        handle = value;
    }
    HANDLE get() const { return handle; }
    bool valid() const { return handle != INVALID_HANDLE_VALUE; }
};

struct ParsedPath {
    std::wstring root;
    std::vector<std::wstring> components;
};

struct PinnedDirectories {
    std::vector<ScopedHandle> handles;
};

bool has_device_path_prefix(const std::wstring& path) {
    return path.size() >= 4 && path[0] == L'\\' && path[1] == L'\\' &&
           (path[2] == L'?' || path[2] == L'.') && path[3] == L'\\';
}

int32_t full_path_wide(const std::wstring& raw, std::wstring* out) {
    if (raw.empty() || out == nullptr) return ERROR_INVALID_PARAMETER;
    std::wstring input = raw;
    for (wchar_t& ch : input) {
        if (ch == L'/') ch = L'\\';
    }
    if (has_device_path_prefix(input)) return ERROR_INVALID_NAME;

    DWORD capacity = GetFullPathNameW(input.c_str(), 0, nullptr, nullptr);
    if (capacity == 0) return status_from(GetLastError());
    std::wstring buffer;
    for (;;) {
        if (capacity > 32768) return ERROR_FILENAME_EXCED_RANGE;
        buffer.resize(static_cast<size_t>(capacity) + 1);
        const DWORD written = GetFullPathNameW(
            input.c_str(), static_cast<DWORD>(buffer.size()), buffer.data(),
            nullptr);
        if (written == 0) return status_from(GetLastError());
        if (written < static_cast<DWORD>(buffer.size())) {
            buffer.resize(written);
            break;
        }
        capacity = written;
    }
    if (buffer.empty()) return ERROR_INVALID_PARAMETER;
    if (has_device_path_prefix(buffer)) return ERROR_INVALID_NAME;
    *out = std::move(buffer);
    return 0;
}

int32_t parse_absolute_path(const std::wstring& raw, ParsedPath* out) {
    if (out == nullptr) return ERROR_INVALID_PARAMETER;
    std::wstring full;
    const int32_t status = full_path_wide(raw, &full);
    if (status != 0) return status;

    ParsedPath parsed;
    std::wstring rest;
    if (full.size() >= 3 && full[1] == L':' && full[2] == L'\\') {
        parsed.root = full.substr(0, 3);
        rest = full.substr(3);
    } else if (full.size() >= 2 && full[0] == L'\\' && full[1] == L'\\') {
        const size_t server_end = full.find(L'\\', 2);
        if (server_end == std::wstring::npos) return ERROR_INVALID_NAME;
        const size_t share_end = full.find(L'\\', server_end + 1);
        if (share_end == std::wstring::npos) {
            parsed.root = full;
        } else {
            parsed.root = full.substr(0, share_end);
            rest = full.substr(share_end + 1);
        }
    } else {
        return ERROR_INVALID_NAME;
    }

    size_t start = 0;
    while (start <= rest.size()) {
        size_t end = rest.find(L'\\', start);
        if (end == std::wstring::npos) end = rest.size();
        if (end > start) {
            const std::wstring component = rest.substr(start, end - start);
            if (component == L".") {
                // Already resolved by GetFullPathNameW; keep skipping defensively.
            } else if (component == L"..") {
                if (parsed.components.empty()) return ERROR_INVALID_NAME;
                parsed.components.pop_back();
            } else {
                parsed.components.push_back(component);
            }
        }
        if (end == rest.size()) break;
        start = end + 1;
    }
    *out = std::move(parsed);
    return 0;
}

int32_t open_inspect_handle(const std::wstring& path, HANDLE* out_handle,
                            BY_HANDLE_FILE_INFORMATION* out_info) {
    if (out_handle == nullptr) return ERROR_INVALID_PARAMETER;
    *out_handle = INVALID_HANDLE_VALUE;
    HANDLE handle = CreateFileW(
        path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return status_from(GetLastError());
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info)) {
        const DWORD error = nonzero_error(GetLastError());
        CloseHandle(handle);
        return status_from(error);
    }
    if (out_info != nullptr) *out_info = info;
    *out_handle = handle;
    return 0;
}

int32_t open_directory_handle_verified(const std::wstring& path,
                                       HANDLE* out_handle,
                                       BY_HANDLE_FILE_INFORMATION* out_info) {
    HANDLE handle = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION info{};
    const int32_t status = open_inspect_handle(path, &handle, &info);
    if (status != 0) return status;
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        CloseHandle(handle);
        return kReparseRejected;
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        CloseHandle(handle);
        return ERROR_DIRECTORY;
    }
    if (out_info != nullptr) *out_info = info;
    *out_handle = handle;
    return 0;
}

// Pins the root and every strict ancestor directory of `path` with handles
// that deny delete sharing, so no validated component can be renamed, removed
// or replaced by a reparse point while a child operation is in progress.
int32_t pin_path_ancestors(const ParsedPath& path, std::wstring* out_final,
                           PinnedDirectories* pinned) {
    if (out_final == nullptr || pinned == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    std::wstring current = path.root;
    HANDLE root_handle = INVALID_HANDLE_VALUE;
    int32_t status =
        open_directory_handle_verified(current, &root_handle, nullptr);
    if (status == ERROR_DIRECTORY) status = ERROR_PATH_NOT_FOUND;
    if (status != 0) return status;
    pinned->handles.emplace_back(root_handle);

    const size_t component_count = path.components.size();
    const size_t strict_count = component_count > 0 ? component_count - 1 : 0;
    for (size_t i = 0; i < strict_count; ++i) {
        current = join_child_path(current, path.components[i].c_str());
        HANDLE handle = INVALID_HANDLE_VALUE;
        status = open_directory_handle_verified(current, &handle, nullptr);
        if (status == ERROR_DIRECTORY) status = ERROR_PATH_NOT_FOUND;
        if (status != 0) return status;
        pinned->handles.emplace_back(handle);
    }

    if (component_count == 0) {
        *out_final = std::move(current);
    } else {
        *out_final = join_child_path(
            current, path.components[component_count - 1].c_str());
    }
    return 0;
}

// Creates every missing component while pinning each validated directory in
// turn. An existing reparse point or non-directory component fails closed.
int32_t create_directory_tree_secure(const ParsedPath& path) {
    std::wstring current = path.root;
    PinnedDirectories pinned;
    HANDLE root_handle = INVALID_HANDLE_VALUE;
    int32_t status =
        open_directory_handle_verified(current, &root_handle, nullptr);
    if (status == ERROR_DIRECTORY) return ERROR_ALREADY_EXISTS;
    if (status != 0) return status;
    pinned.handles.emplace_back(root_handle);

    for (const std::wstring& component : path.components) {
        current = join_child_path(current, component.c_str());
        HANDLE handle = INVALID_HANDLE_VALUE;
        status = open_directory_handle_verified(current, &handle, nullptr);
        if (status == 0) {
            pinned.handles.emplace_back(handle);
            continue;
        }
        if (status == ERROR_DIRECTORY) return ERROR_ALREADY_EXISTS;
        if (status != ERROR_FILE_NOT_FOUND &&
            status != ERROR_PATH_NOT_FOUND) {
            return status;
        }
        if (!CreateDirectoryW(current.c_str(), nullptr)) {
            const DWORD create_error = nonzero_error(GetLastError());
            if (create_error != ERROR_ALREADY_EXISTS) {
                return status_from(create_error);
            }
        }
        handle = INVALID_HANDLE_VALUE;
        status = open_directory_handle_verified(current, &handle, nullptr);
        if (status == ERROR_DIRECTORY) return ERROR_ALREADY_EXISTS;
        if (status != 0) return status;
        pinned.handles.emplace_back(handle);
    }
    return 0;
}

int32_t create_directory_single_secure(const ParsedPath& path) {
    PinnedDirectories pinned;
    std::wstring final_path;
    int32_t status = pin_path_ancestors(path, &final_path, &pinned);
    if (status != 0) return status;
    if (!CreateDirectoryW(final_path.c_str(), nullptr)) {
        return status_from(GetLastError());
    }
    HANDLE created_handle = INVALID_HANDLE_VALUE;
    status =
        open_directory_handle_verified(final_path, &created_handle, nullptr);
    if (status != 0) return status;
    ScopedHandle created(created_handle);
    return 0;
}

int32_t remove_leaf_pinned(const std::wstring& path, DWORD attrs,
                           ScopedHandle* pinned) {
    const bool is_directory = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if ((attrs & FILE_ATTRIBUTE_READONLY) != 0) {
        SetFileAttributesW(path.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
    }
    if (pinned != nullptr) pinned->reset();
    BOOL removed = is_directory ? RemoveDirectoryW(path.c_str())
                                : DeleteFileW(path.c_str());
    if (removed) return 0;
    DWORD error = nonzero_error(GetLastError());
    if (error != ERROR_ACCESS_DENIED) return status_from(error);

    HANDLE retry_raw = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION retry_info{};
    const int32_t reopen_status =
        open_inspect_handle(path, &retry_raw, &retry_info);
    if (reopen_status == ERROR_FILE_NOT_FOUND ||
        reopen_status == ERROR_PATH_NOT_FOUND) {
        return 0;
    }
    if (reopen_status != 0) return status_from(error);
    ScopedHandle retry(retry_raw);
    const DWORD cleared =
        retry_info.dwFileAttributes &
        ~(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN |
          FILE_ATTRIBUTE_SYSTEM);
    SetFileAttributesW(path.c_str(), cleared);
    retry.reset();
    const bool retry_is_directory =
        (retry_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    removed = retry_is_directory ? RemoveDirectoryW(path.c_str())
                                 : DeleteFileW(path.c_str());
    if (removed) return 0;
    error = nonzero_error(GetLastError());
    return status_from(error);
}

int32_t remove_tree_anchored(const std::wstring& directory_path,
                             ScopedHandle* pinned_root,
                             const BY_HANDLE_FILE_INFORMATION& root_info) {
    std::vector<std::wstring> children;
    const std::wstring pattern = join_child_path(directory_path, L"*");
    WIN32_FIND_DATAW data{};
    HANDLE search = FindFirstFileW(pattern.c_str(), &data);
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if (std::wcscmp(data.cFileName, L".") == 0 ||
                std::wcscmp(data.cFileName, L"..") == 0) {
                continue;
            }
            children.emplace_back(data.cFileName);
        } while (FindNextFileW(search, &data));
        const DWORD enum_error = GetLastError();
        FindClose(search);
        if (enum_error != ERROR_NO_MORE_FILES) {
            return status_from(enum_error);
        }
    } else {
        const DWORD error = nonzero_error(GetLastError());
        if (error != ERROR_FILE_NOT_FOUND) return status_from(error);
    }

    for (const std::wstring& child_name : children) {
        const std::wstring child_path =
            join_child_path(directory_path, child_name.c_str());
        HANDLE child_raw = INVALID_HANDLE_VALUE;
        BY_HANDLE_FILE_INFORMATION child_info{};
        const int32_t open_status =
            open_inspect_handle(child_path, &child_raw, &child_info);
        if (open_status != 0) {
            if (open_status == ERROR_FILE_NOT_FOUND ||
                open_status == ERROR_PATH_NOT_FOUND) {
                continue;
            }
            return open_status;
        }
        ScopedHandle child(child_raw);
        const DWORD attrs = child_info.dwFileAttributes;
        const bool is_directory = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const bool is_link = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        if (is_directory && !is_link) {
            const int32_t nested =
                remove_tree_anchored(child_path, &child, child_info);
            if (nested != 0) return nested;
            continue;
        }
        const int32_t removed = remove_leaf_pinned(child_path, attrs, &child);
        if (removed != 0) return removed;
    }

    if ((root_info.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0) {
        SetFileAttributesW(
            directory_path.c_str(),
            root_info.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
    }
    if (pinned_root != nullptr) pinned_root->reset();
    if (RemoveDirectoryW(directory_path.c_str())) return 0;
    DWORD error = nonzero_error(GetLastError());
    if (error == ERROR_ACCESS_DENIED) {
        HANDLE retry_raw = INVALID_HANDLE_VALUE;
        BY_HANDLE_FILE_INFORMATION retry_info{};
        const int32_t reopen_status = open_inspect_handle(
            directory_path, &retry_raw, &retry_info);
        if (reopen_status == 0) {
            ScopedHandle retry(retry_raw);
            SetFileAttributesW(
                directory_path.c_str(),
                retry_info.dwFileAttributes &
                    ~(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN |
                      FILE_ATTRIBUTE_SYSTEM));
            retry.reset();
            if (RemoveDirectoryW(directory_path.c_str())) return 0;
            error = nonzero_error(GetLastError());
        }
    }
    return status_from(error);
}

int32_t remove_tree_secure(const ParsedPath& path) {
    PinnedDirectories pinned;
    std::wstring final_path;
    int32_t status = pin_path_ancestors(path, &final_path, &pinned);
    if (status != 0) return status;

    HANDLE final_raw = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION info{};
    status = open_inspect_handle(final_path, &final_raw, &info);
    if (status != 0) return status;
    ScopedHandle final_handle(final_raw);

    const DWORD attrs = info.dwFileAttributes;
    const bool is_directory = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const bool is_link = (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    if (is_link) {
        return remove_leaf_pinned(final_path, attrs, &final_handle);
    }
    if (!is_directory) return ERROR_DIRECTORY;
    return remove_tree_anchored(final_path, &final_handle, info);
}

int32_t open_secure_file_handle(const std::wstring& raw_path, DWORD access,
                                DWORD disposition, bool truncate, bool append,
                                HANDLE* out_handle) {
    if (out_handle == nullptr) return ERROR_INVALID_PARAMETER;
    *out_handle = INVALID_HANDLE_VALUE;

    ParsedPath parsed;
    int32_t status = parse_absolute_path(raw_path, &parsed);
    if (status != 0) return status;
    PinnedDirectories pinned;
    std::wstring final_path;
    status = pin_path_ancestors(parsed, &final_path, &pinned);
    if (status != 0) return status;

    HANDLE handle = CreateFileW(
        final_path.c_str(), access, FILE_SHARE_READ, nullptr, disposition,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_BACKUP_SEMANTICS |
            FILE_FLAG_OPEN_REPARSE_POINT,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD error = nonzero_error(GetLastError());
        if (error == ERROR_ACCESS_DENIED) {
            // Opening a directory junction with file write access can fail
            // before the post-open attribute check. Inspect the final path
            // without following it so reparse points keep their dedicated
            // fail-closed code.
            HANDLE inspect_raw = INVALID_HANDLE_VALUE;
            BY_HANDLE_FILE_INFORMATION inspect_info{};
            if (open_inspect_handle(final_path, &inspect_raw, &inspect_info) ==
                0) {
                ScopedHandle inspect(inspect_raw);
                if ((inspect_info.dwFileAttributes &
                     FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
                    return kReparseRejected;
                }
            }
        }
        return status_from(error);
    }

    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info)) {
        const DWORD error = nonzero_error(GetLastError());
        CloseHandle(handle);
        return status_from(error);
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        CloseHandle(handle);
        return kReparseRejected;
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        CloseHandle(handle);
        return ERROR_ACCESS_DENIED;
    }

    if (truncate) {
        LARGE_INTEGER zero{};
        if (!SetFilePointerEx(handle, zero, nullptr, FILE_BEGIN)) {
            const DWORD error = nonzero_error(GetLastError());
            CloseHandle(handle);
            return status_from(error);
        }
        if (!SetEndOfFile(handle)) {
            const DWORD error = nonzero_error(GetLastError());
            CloseHandle(handle);
            return status_from(error);
        }
    }
    if (append) {
        LARGE_INTEGER zero{};
        if (!SetFilePointerEx(handle, zero, nullptr, FILE_END)) {
            const DWORD error = nonzero_error(GetLastError());
            CloseHandle(handle);
            return status_from(error);
        }
    }
    *out_handle = handle;
    return 0;
}

struct NrqDirList {
    std::vector<std::string> entries;
};

constexpr int32_t kOpenRead = 1;
constexpr int32_t kOpenWrite = 2;
constexpr int32_t kOpenAppend = 4;
constexpr int32_t kOpenCreate = 8;
constexpr int32_t kOpenTruncate = 16;
constexpr int32_t kOpenExclusive = 32;
constexpr int32_t kOpenSecure = 64;

struct NrqFile {
    HANDLE handle;
    bool readable;
    bool writable;
    bool append;
    bool locked;
};

std::atomic<uint64_t> g_temp_counter{0};

bool valid_temp_fragment(const char* fragment, std::wstring* out) {
    out->clear();
    if (fragment == nullptr || fragment[0] == '\0') return true;
    const std::wstring wide = nirq::win32::utf8_to_wide(fragment);
    if (wide.empty()) return false;
    for (wchar_t ch : wide) {
        if (ch < 0x20) return false;
        switch (ch) {
            case L'<': case L'>': case L':': case L'"': case L'/':
            case L'\\': case L'|': case L'?': case L'*':
                return false;
            default: break;
        }
    }
    *out = wide;
    return true;
}

int32_t temp_directory_wide(std::wstring* out) {
    DWORD size = GetTempPathW(0, nullptr);
    if (size == 0) return status_from(GetLastError());
    std::wstring buffer;
    for (;;) {
        buffer.resize(size + 1);
        const DWORD length = GetTempPathW(size + 1, buffer.data());
        if (length == 0) return status_from(GetLastError());
        if (length <= size) {
            buffer.resize(length);
            break;
        }
        if (size > 32768) return ERROR_INSUFFICIENT_BUFFER;
        size = length;
    }
    while (buffer.size() > 1 && buffer.back() == L'\\') {
        if (buffer.size() == 3 && buffer[1] == L':') break;
        buffer.pop_back();
    }
    if (buffer.empty()) return ERROR_PATH_NOT_FOUND;
    *out = buffer;
    return 0;
}

int32_t create_temp_entry(const char* prefix, const char* suffix,
                          bool directory, void** out_path) {
    if (out_path == nullptr) return ERROR_INVALID_PARAMETER;
    *out_path = nullptr;
    std::wstring wide_prefix;
    std::wstring wide_suffix;
    if (!valid_temp_fragment(prefix, &wide_prefix) ||
        !valid_temp_fragment(suffix, &wide_suffix)) {
        return ERROR_INVALID_PARAMETER;
    }
    if (wide_prefix.size() + wide_suffix.size() > 180) {
        return ERROR_FILENAME_EXCED_RANGE;
    }
    std::wstring temp_root;
    const int32_t root_status = temp_directory_wide(&temp_root);
    if (root_status != 0) return root_status;

    const unsigned long process_id = GetCurrentProcessId();
    for (int attempt = 0; attempt < 256; ++attempt) {
        const uint64_t counter = g_temp_counter.fetch_add(1);
        std::wstring name = wide_prefix;
        name += L"nrq";
        name += std::to_wstring(process_id);
        name += L"-";
        name += std::to_wstring(counter);
        name += wide_suffix;
        const std::wstring candidate = join_child_path(temp_root, name.c_str());
        DWORD error = ERROR_SUCCESS;
        if (directory) {
            if (CreateDirectoryW(candidate.c_str(), nullptr)) {
                char* copy = duplicate_utf8(wide_to_utf8(candidate));
                if (copy == nullptr) {
                    RemoveDirectoryW(candidate.c_str());
                    return ERROR_NOT_ENOUGH_MEMORY;
                }
                *out_path = copy;
                return 0;
            }
            error = nonzero_error(GetLastError());
            if (error == ERROR_ALREADY_EXISTS) continue;
            return status_from(error);
        }
        HANDLE handle = CreateFileW(
            candidate.c_str(), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            CloseHandle(handle);
            char* copy = duplicate_utf8(wide_to_utf8(candidate));
            if (copy == nullptr) {
                DeleteFileW(candidate.c_str());
                return ERROR_NOT_ENOUGH_MEMORY;
            }
            *out_path = copy;
            return 0;
        }
        error = nonzero_error(GetLastError());
        if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS) {
            continue;
        }
        return status_from(error);
    }
    return ERROR_ALREADY_EXISTS;
}

int32_t write_all_bytes(HANDLE handle, const void* data, int64_t len) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    int64_t total = 0;
    while (total < len) {
        const size_t remaining = static_cast<size_t>(len - total);
        const DWORD request = static_cast<DWORD>(
            std::min<size_t>(remaining, 0x7fffffffu));
        DWORD written = 0;
        if (!WriteFile(handle, bytes + total, request, &written, nullptr)) {
            return status_from(GetLastError());
        }
        if (written == 0) return ERROR_WRITE_FAULT;
        total += static_cast<int64_t>(written);
    }
    return 0;
}

}  // namespace

extern "C" {

int32_t nrq_fs_read_bytes(const char* path, void** out_data, int64_t* out_len) {
    if (path == nullptr || out_data == nullptr || out_len == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    *out_data = nullptr;
    *out_len = 0;

    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    HANDLE handle = CreateFileW(
        wide.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return status_from(GetLastError());
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(handle, &size)) {
        const DWORD error = nonzero_error(GetLastError());
        CloseHandle(handle);
        return status_from(error);
    }
    if (size.QuadPart < 0 ||
        static_cast<uint64_t>(size.QuadPart) >
            static_cast<uint64_t>(static_cast<size_t>(-1))) {
        CloseHandle(handle);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    if (size.QuadPart == 0) {
        CloseHandle(handle);
        return 0;
    }

    const size_t byte_count = static_cast<size_t>(size.QuadPart);
    void* buffer = std::malloc(byte_count);
    if (buffer == nullptr) {
        CloseHandle(handle);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    size_t total = 0;
    auto* bytes = static_cast<uint8_t*>(buffer);
    while (total < byte_count) {
        const size_t remaining = byte_count - total;
        const DWORD request = static_cast<DWORD>(
            std::min<size_t>(remaining, 0x7fffffffu));
        DWORD chunk = 0;
        if (!ReadFile(handle, bytes + total, request, &chunk, nullptr)) {
            const DWORD error = nonzero_error(GetLastError());
            std::free(buffer);
            CloseHandle(handle);
            return status_from(error);
        }
        if (chunk == 0) {
            std::free(buffer);
            CloseHandle(handle);
            return ERROR_READ_FAULT;
        }
        total += chunk;
    }
    CloseHandle(handle);
    *out_data = buffer;
    *out_len = static_cast<int64_t>(byte_count);
    return 0;
}

uint8_t nrq_fs_byte_at(const void* data, int64_t index) {
    if (data == nullptr || index < 0) return 0;
    const auto* bytes = static_cast<const uint8_t*>(data);
    return bytes[static_cast<size_t>(index)];
}

void nrq_fs_free_bytes(void* data) {
    if (data != nullptr) std::free(data);
}

int32_t nrq_fs_write_bytes(const char* path, const void* data, int64_t len) {
    if (path == nullptr || len < 0 || (len > 0 && data == nullptr)) {
        return ERROR_INVALID_PARAMETER;
    }
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    HANDLE handle = CreateFileW(
        wide.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return status_from(GetLastError());
    }
    const int32_t write_status = write_all_bytes(handle, data, len);
    if (write_status != 0) {
        CloseHandle(handle);
        return write_status;
    }
    if (!CloseHandle(handle)) {
        return status_from(GetLastError());
    }
    return 0;
}

int32_t nrq_fs_write_atomic(const char* path, const void* data, int64_t len) {
    if (path == nullptr || path[0] == '\0' || len < 0 ||
        (len > 0 && data == nullptr)) {
        return ERROR_INVALID_PARAMETER;
    }
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    std::wstring full;
    int32_t status = full_path_wide(wide, &full);
    if (status != 0) return status;
    const size_t separator = full.find_last_of(L'\\');
    if (separator == std::wstring::npos || separator + 1 >= full.size()) {
        return ERROR_INVALID_PARAMETER;
    }
    const std::wstring directory = full.substr(0, separator);

    const unsigned long process_id = GetCurrentProcessId();
    std::wstring temp_path;
    HANDLE temp = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 256; ++attempt) {
        const uint64_t counter = g_temp_counter.fetch_add(1);
        std::wstring temp_name = L".nrq-tmp-";
        temp_name += std::to_wstring(process_id);
        temp_name += L"-";
        temp_name += std::to_wstring(counter);
        temp_path = join_child_path(directory, temp_name.c_str());
        temp = CreateFileW(temp_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                           nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (temp != INVALID_HANDLE_VALUE) break;
        const DWORD error = nonzero_error(GetLastError());
        if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS) {
            continue;
        }
        return status_from(error);
    }
    if (temp == INVALID_HANDLE_VALUE) return ERROR_ALREADY_EXISTS;

    status = write_all_bytes(temp, data, len);
    if (status == 0 && !FlushFileBuffers(temp)) {
        status = status_from(GetLastError());
    }
    if (!CloseHandle(temp) && status == 0) {
        status = status_from(GetLastError());
    }
    if (status != 0) {
        DeleteFileW(temp_path.c_str());
        return status;
    }
    if (!MoveFileExW(temp_path.c_str(), full.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD error = nonzero_error(GetLastError());
        DeleteFileW(temp_path.c_str());
        return status_from(error);
    }
    return 0;
}

int32_t nrq_fs_exists(const char* path) {
    if (path == nullptr || path[0] == '\0') return 0;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return 0;
    return GetFileAttributesW(wide.c_str()) != INVALID_FILE_ATTRIBUTES ? 1 : 0;
}

int32_t nrq_fs_same_file(const char* first, const char* second,
                         int32_t* out_same) {
    if (out_same != nullptr) *out_same = 0;
    if (first == nullptr || second == nullptr || out_same == nullptr ||
        first[0] == '\0' || second[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    auto inspect = [](const char* path,
                      BY_HANDLE_FILE_INFORMATION* out_info) -> int32_t {
        const std::wstring wide = utf8_path_to_wide(path);
        if (wide.empty()) return static_cast<int32_t>(ERROR_INVALID_PARAMETER);
        HANDLE handle = CreateFileW(
            wide.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            return status_from(GetLastError());
        }
        const BOOL ok = GetFileInformationByHandle(handle, out_info);
        const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
        CloseHandle(handle);
        return ok ? 0 : status_from(error);
    };
    BY_HANDLE_FILE_INFORMATION first_info{};
    BY_HANDLE_FILE_INFORMATION second_info{};
    const int32_t first_status = inspect(first, &first_info);
    if (first_status != 0) return first_status;
    const int32_t second_status = inspect(second, &second_info);
    if (second_status != 0) return second_status;
    if (first_info.dwVolumeSerialNumber == second_info.dwVolumeSerialNumber &&
        first_info.nFileIndexHigh == second_info.nFileIndexHigh &&
        first_info.nFileIndexLow == second_info.nFileIndexLow) {
        *out_same = 1;
    }
    return 0;
}

int32_t nrq_fs_link_count(const char* path, int64_t* out_links) {
    if (out_links != nullptr) *out_links = 0;
    if (path == nullptr || path[0] == '\0' || out_links == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    HANDLE handle = CreateFileW(
        wide.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_BACKUP_SEMANTICS,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return status_from(GetLastError());
    }
    BY_HANDLE_FILE_INFORMATION info{};
    const BOOL ok = GetFileInformationByHandle(handle, &info);
    const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(handle);
    if (!ok) return status_from(error);
    *out_links = static_cast<int64_t>(info.nNumberOfLinks);
    return 0;
}

int32_t nrq_fs_byte_size(const char* path, int64_t* out_size) {
    if (path == nullptr || out_size == nullptr) return ERROR_INVALID_PARAMETER;
    *out_size = 0;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(wide.c_str(), GetFileExInfoStandard, &data)) {
        return status_from(GetLastError());
    }
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return ERROR_DIRECTORY;
    }
    *out_size = (static_cast<int64_t>(data.nFileSizeHigh) << 32) |
                static_cast<int64_t>(data.nFileSizeLow);
    return 0;
}

int32_t nrq_fs_read_text_copy(const char* path, void** out_str) {
    if (out_str == nullptr) return ERROR_INVALID_PARAMETER;
    *out_str = nullptr;
    void* raw = nullptr;
    int64_t len = 0;
    const int32_t rc = nrq_fs_read_bytes(path, &raw, &len);
    if (rc != 0) return rc;
    auto* text = static_cast<char*>(std::malloc(static_cast<size_t>(len) + 1));
    if (text == nullptr) {
        nrq_fs_free_bytes(raw);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    if (len > 0 && raw != nullptr) {
        std::memcpy(text, raw, static_cast<size_t>(len));
    }
    text[len] = '\0';
    nrq_fs_free_bytes(raw);
    *out_str = text;
    return 0;
}

const char* nrq_fs_cstr_view(const void* buf) {
    return (buf != nullptr) ? static_cast<const char*>(buf) : "";
}

int32_t nrq_fs_is_file(const char* path) {
    if (path == nullptr || path[0] == '\0') return 0;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return 0;
    const DWORD attrs = GetFileAttributesW(wide.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return 0;
    return (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0 ? 1 : 0;
}

int32_t nrq_fs_is_dir(const char* path) {
    if (path == nullptr || path[0] == '\0') return 0;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return 0;
    const DWORD attrs = GetFileAttributesW(wide.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return 0;
    return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0 ? 1 : 0;
}

int32_t nrq_fs_create_dir(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    ParsedPath parsed;
    int32_t status = parse_absolute_path(wide, &parsed);
    if (status != 0) return status;
    return create_directory_single_secure(parsed);
}

int32_t nrq_fs_create_dir_all(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    ParsedPath parsed;
    int32_t status = parse_absolute_path(wide, &parsed);
    if (status != 0) return status;
    return create_directory_tree_secure(parsed);
}

int32_t nrq_fs_remove_file(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    ParsedPath parsed;
    int32_t status = parse_absolute_path(wide, &parsed);
    if (status != 0) return status;
    PinnedDirectories pinned;
    std::wstring final_path;
    status = pin_path_ancestors(parsed, &final_path, &pinned);
    if (status != 0) return status;
    if (DeleteFileW(final_path.c_str())) return 0;
    return status_from(GetLastError());
}

int32_t nrq_fs_remove_dir(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    ParsedPath parsed;
    int32_t status = parse_absolute_path(wide, &parsed);
    if (status != 0) return status;
    PinnedDirectories pinned;
    std::wstring final_path;
    status = pin_path_ancestors(parsed, &final_path, &pinned);
    if (status != 0) return status;
    if (RemoveDirectoryW(final_path.c_str())) return 0;
    return status_from(GetLastError());
}

int32_t nrq_fs_rename(const char* src, const char* dst) {
    if (src == nullptr || dst == nullptr || src[0] == '\0' || dst[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    const std::wstring wide_src = utf8_path_to_wide(src);
    const std::wstring wide_dst = utf8_path_to_wide(dst);
    if (wide_src.empty() || wide_dst.empty()) return ERROR_INVALID_PARAMETER;
    if (MoveFileExW(wide_src.c_str(), wide_dst.c_str(),
                    MOVEFILE_REPLACE_EXISTING)) {
        return 0;
    }
    return status_from(GetLastError());
}

int32_t nrq_fs_list_dir_open(const char* path, void** out_list,
                             int64_t* out_count) {
    if (out_list != nullptr) *out_list = nullptr;
    if (out_count != nullptr) *out_count = 0;
    if (path == nullptr || path[0] == '\0' || out_list == nullptr ||
        out_count == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;

    const DWORD attrs = GetFileAttributesW(wide.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return status_from(GetLastError());
    }
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return ERROR_DIRECTORY;
    }

    auto* list = new (std::nothrow) NrqDirList();
    if (list == nullptr) return ERROR_NOT_ENOUGH_MEMORY;

    const std::wstring pattern = join_child_path(wide, L"*");
    WIN32_FIND_DATAW data{};
    HANDLE search = FindFirstFileW(pattern.c_str(), &data);
    if (search == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) {
            *out_list = list;
            *out_count = 0;
            return 0;
        }
        delete list;
        return status_from(error);
    }
    do {
        if (std::wcscmp(data.cFileName, L".") == 0 ||
            std::wcscmp(data.cFileName, L"..") == 0) {
            continue;
        }
        list->entries.push_back(wide_to_utf8(data.cFileName));
    } while (FindNextFileW(search, &data));
    const DWORD enum_error = GetLastError();
    FindClose(search);
    if (enum_error != ERROR_NO_MORE_FILES) {
        delete list;
        return status_from(enum_error);
    }
    std::sort(list->entries.begin(), list->entries.end());
    *out_list = list;
    *out_count = static_cast<int64_t>(list->entries.size());
    return 0;
}

const char* nrq_fs_list_dir_entry(const void* list_ptr, int64_t index) {
    if (list_ptr == nullptr || index < 0) return "";
    const auto* list = static_cast<const NrqDirList*>(list_ptr);
    if (static_cast<size_t>(index) >= list->entries.size()) return "";
    return list->entries[static_cast<size_t>(index)].c_str();
}

void nrq_fs_list_dir_free(void* list_ptr) {
    delete static_cast<NrqDirList*>(list_ptr);
}

int32_t nrq_fs_current_dir(void** out_path) {
    if (out_path == nullptr) return ERROR_INVALID_PARAMETER;
    *out_path = nullptr;
    DWORD size = 260;
    std::wstring buffer;
    for (;;) {
        buffer.resize(size);
        SetLastError(ERROR_SUCCESS);
        const DWORD length =
            GetCurrentDirectoryW(size, buffer.data());
        if (length == 0) return status_from(GetLastError());
        if (length < size) {
            buffer.resize(length);
            break;
        }
        if (size >= 32768) return ERROR_INSUFFICIENT_BUFFER;
        size = std::min<DWORD>(size * 2, 32768);
    }
    char* copy = duplicate_utf8(wide_to_utf8(buffer));
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    *out_path = copy;
    return 0;
}

int32_t nrq_fs_copy_file(const char* src, const char* dst, int32_t overwrite) {
    if (src == nullptr || dst == nullptr || src[0] == '\0' ||
        dst[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    const std::wstring wide_src = utf8_path_to_wide(src);
    const std::wstring wide_dst = utf8_path_to_wide(dst);
    if (wide_src.empty() || wide_dst.empty()) {
        return ERROR_INVALID_PARAMETER;
    }
    if (!CopyFileW(wide_src.c_str(), wide_dst.c_str(),
                   overwrite != 0 ? FALSE : TRUE)) {
        return status_from(GetLastError());
    }
    return 0;
}

int32_t nrq_fs_move_file(const char* src, const char* dst, int32_t overwrite) {
    if (src == nullptr || dst == nullptr || src[0] == '\0' ||
        dst[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    const std::wstring wide_src = utf8_path_to_wide(src);
    const std::wstring wide_dst = utf8_path_to_wide(dst);
    if (wide_src.empty() || wide_dst.empty()) {
        return ERROR_INVALID_PARAMETER;
    }
    const DWORD flags = overwrite != 0 ? MOVEFILE_REPLACE_EXISTING : 0;
    if (!MoveFileExW(wide_src.c_str(), wide_dst.c_str(), flags)) {
        return status_from(GetLastError());
    }
    return 0;
}

int32_t nrq_fs_append_bytes(const char* path, const void* data, int64_t len) {
    if (path == nullptr || len < 0 || (len > 0 && data == nullptr)) {
        return ERROR_INVALID_PARAMETER;
    }
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    HANDLE handle = CreateFileW(wide.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return status_from(GetLastError());
    }
    LARGE_INTEGER zero{};
    if (!SetFilePointerEx(handle, zero, nullptr, FILE_END)) {
        const DWORD error = nonzero_error(GetLastError());
        CloseHandle(handle);
        return status_from(error);
    }
    const int32_t write_status = write_all_bytes(handle, data, len);
    if (write_status != 0) {
        CloseHandle(handle);
        return write_status;
    }
    if (!CloseHandle(handle)) {
        return status_from(GetLastError());
    }
    return 0;
}

int32_t nrq_fs_append_text(const char* path, const char* text, int64_t len) {
    if (text == nullptr && len > 0) return ERROR_INVALID_PARAMETER;
    return nrq_fs_append_bytes(path, text, len);
}

int32_t nrq_fs_remove_dir_all(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    ParsedPath parsed;
    int32_t status = parse_absolute_path(wide, &parsed);
    if (status != 0) return status;
    return remove_tree_secure(parsed);
}

int32_t nrq_fs_stats(const char* path, int64_t* out_size,
                     int64_t* out_modified_ms, int64_t* out_created_ms,
                     int32_t* out_attributes) {
    if (out_size != nullptr) *out_size = 0;
    if (out_modified_ms != nullptr) *out_modified_ms = 0;
    if (out_created_ms != nullptr) *out_created_ms = 0;
    if (out_attributes != nullptr) *out_attributes = 0;
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    const std::wstring wide = trim_trailing_separators(utf8_path_to_wide(path));
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(wide.c_str(), GetFileExInfoStandard, &data)) {
        return status_from(GetLastError());
    }
    if (out_size != nullptr) {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            *out_size = 0;
        } else {
            *out_size = (static_cast<int64_t>(data.nFileSizeHigh) << 32) |
                        static_cast<int64_t>(data.nFileSizeLow);
        }
    }
    if (out_modified_ms != nullptr) {
        *out_modified_ms = filetime_to_unix_ms(data.ftLastWriteTime);
    }
    if (out_created_ms != nullptr) {
        *out_created_ms = filetime_to_unix_ms(data.ftCreationTime);
    }
    if (out_attributes != nullptr) {
        *out_attributes = portable_attributes(data.dwFileAttributes);
    }
    return 0;
}

int32_t nrq_fs_modified_time(const char* path, int64_t* out_ms) {
    if (out_ms == nullptr) return ERROR_INVALID_PARAMETER;
    *out_ms = 0;
    return nrq_fs_stats(path, nullptr, out_ms, nullptr, nullptr);
}

int32_t nrq_fs_set_readonly(const char* path, int32_t readonly) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    const DWORD attrs = GetFileAttributesW(wide.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        return status_from(GetLastError());
    }
    DWORD updated = attrs;
    if (readonly != 0) {
        updated |= FILE_ATTRIBUTE_READONLY;
    } else {
        updated &= ~FILE_ATTRIBUTE_READONLY;
    }
    if (!SetFileAttributesW(wide.c_str(), updated)) {
        return status_from(GetLastError());
    }
    return 0;
}

int32_t nrq_fs_error_message(int32_t code, void** out_str) {
    if (out_str == nullptr) return ERROR_INVALID_PARAMETER;
    *out_str = nullptr;
    const std::string text = win32_error_text(static_cast<DWORD>(code));
    char* copy = duplicate_utf8(text);
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    *out_str = copy;
    return 0;
}

int32_t nrq_fs_temp_dir(void** out_path) {
    if (out_path == nullptr) return ERROR_INVALID_PARAMETER;
    *out_path = nullptr;
    std::wstring temp_root;
    const int32_t root_status = temp_directory_wide(&temp_root);
    if (root_status != 0) return root_status;
    char* copy = duplicate_utf8(wide_to_utf8(temp_root));
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    *out_path = copy;
    return 0;
}

int32_t nrq_fs_create_temp_file(const char* prefix, const char* suffix,
                                void** out_path) {
    return create_temp_entry(prefix, suffix, false, out_path);
}

int32_t nrq_fs_create_temp_dir(const char* prefix, void** out_path) {
    return create_temp_entry(prefix, "", true, out_path);
}

int32_t nrq_fs_open(const char* path, int32_t mode, void** out_file) {
    if (out_file == nullptr) return ERROR_INVALID_PARAMETER;
    *out_file = nullptr;
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;

    const bool read = (mode & kOpenRead) != 0;
    const bool write = (mode & kOpenWrite) != 0;
    const bool append = (mode & kOpenAppend) != 0;
    const bool create = (mode & kOpenCreate) != 0;
    const bool truncate = (mode & kOpenTruncate) != 0;
    const bool exclusive = (mode & kOpenExclusive) != 0;
    const bool secure = (mode & kOpenSecure) != 0;
    const bool write_intent = write || append;
    if (!read && !write_intent) return ERROR_INVALID_PARAMETER;
    if (exclusive && !create) return ERROR_INVALID_PARAMETER;
    if (truncate && !write_intent) return ERROR_INVALID_PARAMETER;

    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return ERROR_INVALID_PARAMETER;
    DWORD access = 0;
    if (read) access |= GENERIC_READ;
    if (write_intent) access |= GENERIC_WRITE;

    HANDLE handle = INVALID_HANDLE_VALUE;
    if (secure) {
        DWORD secure_disposition = OPEN_EXISTING;
        if (exclusive) {
            secure_disposition = CREATE_NEW;
        } else if (create) {
            secure_disposition = OPEN_ALWAYS;
        }
        const int32_t secure_status = open_secure_file_handle(
            wide, access, secure_disposition, truncate, append, &handle);
        if (secure_status != 0) return secure_status;
    } else {
        DWORD disposition = OPEN_EXISTING;
        if (exclusive) {
            disposition = CREATE_NEW;
        } else if (create) {
            disposition = truncate ? CREATE_ALWAYS : OPEN_ALWAYS;
        } else if (truncate) {
            disposition = TRUNCATE_EXISTING;
        }

        handle = CreateFileW(
            wide.c_str(), access,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            return status_from(GetLastError());
        }
        if (append) {
            LARGE_INTEGER zero{};
            if (!SetFilePointerEx(handle, zero, nullptr, FILE_END)) {
                const DWORD error = nonzero_error(GetLastError());
                CloseHandle(handle);
                return status_from(error);
            }
        }
    }
    auto* file = new (std::nothrow) NrqFile{handle, read, write_intent, append,
                                           false};
    if (file == nullptr) {
        CloseHandle(handle);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    *out_file = file;
    return 0;
}

int32_t nrq_fs_file_read_chunk(void* file_ptr, int64_t max_bytes,
                               void** out_data, int64_t* out_len) {
    if (out_data != nullptr) *out_data = nullptr;
    if (out_len != nullptr) *out_len = 0;
    if (file_ptr == nullptr || out_data == nullptr || out_len == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    if (max_bytes <= 0) return ERROR_INVALID_PARAMETER;
    const auto* file = static_cast<const NrqFile*>(file_ptr);
    if (!file->readable) return ERROR_ACCESS_DENIED;

    const uint64_t wanted = std::min<uint64_t>(
        static_cast<uint64_t>(max_bytes), 0x7fffffffu);
    const size_t request = static_cast<size_t>(wanted);
    auto* buffer = static_cast<uint8_t*>(std::malloc(request));
    if (buffer == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    DWORD got = 0;
    if (!ReadFile(file->handle, buffer, static_cast<DWORD>(request), &got,
                  nullptr)) {
        const DWORD error = nonzero_error(GetLastError());
        std::free(buffer);
        return status_from(error);
    }
    if (got == 0) {
        std::free(buffer);
        return 0;
    }
    *out_data = buffer;
    *out_len = static_cast<int64_t>(got);
    return 0;
}

int32_t nrq_fs_file_write(void* file_ptr, const void* data, int64_t len) {
    if (file_ptr == nullptr || len < 0 || (len > 0 && data == nullptr)) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    if (!file->writable) return ERROR_ACCESS_DENIED;
    if (file->append) {
        LARGE_INTEGER zero{};
        if (!SetFilePointerEx(file->handle, zero, nullptr, FILE_END)) {
            return status_from(GetLastError());
        }
    }
    return write_all_bytes(file->handle, data, len);
}

int32_t nrq_fs_file_seek(void* file_ptr, int64_t offset, int32_t origin,
                         int64_t* out_pos) {
    if (out_pos != nullptr) *out_pos = 0;
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    DWORD method = FILE_BEGIN;
    if (origin == 1) {
        method = FILE_CURRENT;
    } else if (origin == 2) {
        method = FILE_END;
    } else if (origin != 0) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    LARGE_INTEGER distance{};
    distance.QuadPart = offset;
    LARGE_INTEGER position{};
    if (!SetFilePointerEx(file->handle, distance, &position, method)) {
        return status_from(GetLastError());
    }
    if (position.QuadPart < 0) return ERROR_NEGATIVE_SEEK;
    if (out_pos != nullptr) *out_pos = position.QuadPart;
    return 0;
}

int32_t nrq_fs_file_tell(void* file_ptr, int64_t* out_pos) {
    if (out_pos != nullptr) *out_pos = 0;
    if (file_ptr == nullptr || out_pos == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    LARGE_INTEGER zero{};
    LARGE_INTEGER position{};
    if (!SetFilePointerEx(file->handle, zero, &position, FILE_CURRENT)) {
        return status_from(GetLastError());
    }
    *out_pos = position.QuadPart;
    return 0;
}

int32_t nrq_fs_file_size(void* file_ptr, int64_t* out_size) {
    if (out_size != nullptr) *out_size = 0;
    if (file_ptr == nullptr || out_size == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file->handle, &size)) {
        return status_from(GetLastError());
    }
    *out_size = size.QuadPart;
    return 0;
}

int32_t nrq_fs_file_flush(void* file_ptr) {
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    if (!FlushFileBuffers(file->handle)) {
        return status_from(GetLastError());
    }
    return 0;
}

int32_t nrq_fs_file_same(void* first_ptr, void* second_ptr, int32_t* out_same) {
    if (out_same != nullptr) *out_same = 0;
    if (first_ptr == nullptr || second_ptr == nullptr || out_same == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    const auto* first = static_cast<const NrqFile*>(first_ptr);
    const auto* second = static_cast<const NrqFile*>(second_ptr);
    BY_HANDLE_FILE_INFORMATION first_info{};
    BY_HANDLE_FILE_INFORMATION second_info{};
    if (!GetFileInformationByHandle(first->handle, &first_info)) {
        return status_from(GetLastError());
    }
    if (!GetFileInformationByHandle(second->handle, &second_info)) {
        return status_from(GetLastError());
    }
    if (first_info.dwVolumeSerialNumber == second_info.dwVolumeSerialNumber &&
        first_info.nFileIndexHigh == second_info.nFileIndexHigh &&
        first_info.nFileIndexLow == second_info.nFileIndexLow) {
        *out_same = 1;
    }
    return 0;
}

int32_t nrq_fs_file_truncate(void* file_ptr, int64_t size) {
    if (file_ptr == nullptr || size < 0) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    if (!file->writable) return ERROR_ACCESS_DENIED;
    LARGE_INTEGER zero{};
    LARGE_INTEGER saved{};
    if (!SetFilePointerEx(file->handle, zero, &saved, FILE_CURRENT)) {
        return status_from(GetLastError());
    }
    LARGE_INTEGER target{};
    target.QuadPart = size;
    if (!SetFilePointerEx(file->handle, target, nullptr, FILE_BEGIN)) {
        return status_from(GetLastError());
    }
    const BOOL ended = SetEndOfFile(file->handle);
    const DWORD end_error = ended ? ERROR_SUCCESS : GetLastError();
    LARGE_INTEGER restore{};
    restore.QuadPart = saved.QuadPart;
    const BOOL restored =
        SetFilePointerEx(file->handle, restore, nullptr, FILE_BEGIN);
    if (!ended) return status_from(end_error);
    return restored ? 0 : status_from(GetLastError());
}

int32_t nrq_fs_file_lock(void* file_ptr, int32_t exclusive) {
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    const bool want_exclusive = exclusive != 0;
    if (want_exclusive && !file->writable) return ERROR_ACCESS_DENIED;
    if (!want_exclusive && !file->readable) return ERROR_ACCESS_DENIED;
    if (file->locked) return ERROR_LOCK_VIOLATION;
    OVERLAPPED overlapped{};
    const DWORD flags = want_exclusive ? LOCKFILE_EXCLUSIVE_LOCK : 0;
    if (!LockFileEx(file->handle, flags, 0, MAXDWORD, MAXDWORD,
                    &overlapped)) {
        return status_from(GetLastError());
    }
    file->locked = true;
    return 0;
}

int32_t nrq_fs_file_try_lock(void* file_ptr, int32_t exclusive,
                             int32_t* out_acquired) {
    if (out_acquired != nullptr) *out_acquired = 0;
    if (file_ptr == nullptr || out_acquired == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    const bool want_exclusive = exclusive != 0;
    if (want_exclusive && !file->writable) return ERROR_ACCESS_DENIED;
    if (!want_exclusive && !file->readable) return ERROR_ACCESS_DENIED;
    if (file->locked) return ERROR_LOCK_VIOLATION;
    OVERLAPPED overlapped{};
    DWORD flags = LOCKFILE_FAIL_IMMEDIATELY;
    if (want_exclusive) flags |= LOCKFILE_EXCLUSIVE_LOCK;
    if (LockFileEx(file->handle, flags, 0, MAXDWORD, MAXDWORD,
                   &overlapped)) {
        file->locked = true;
        *out_acquired = 1;
        return 0;
    }
    const DWORD error = nonzero_error(GetLastError());
    if (error == ERROR_LOCK_VIOLATION) return 0;
    return status_from(error);
}

int32_t nrq_fs_file_unlock(void* file_ptr) {
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    if (!file->locked) return 0;
    OVERLAPPED overlapped{};
    if (!UnlockFileEx(file->handle, 0, MAXDWORD, MAXDWORD, &overlapped)) {
        return status_from(GetLastError());
    }
    file->locked = false;
    return 0;
}

int32_t nrq_fs_file_close(void* file_ptr) {
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    const BOOL closed = CloseHandle(file->handle);
    const DWORD error = closed ? ERROR_SUCCESS : nonzero_error(GetLastError());
    delete file;
    return error == ERROR_SUCCESS ? 0 : status_from(error);
}

}  // extern "C"
