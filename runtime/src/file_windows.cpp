// runtime/src/file_windows.cpp
// Windows x64 implementation of File I/O for Nirqoba Phase 5 using Win32 API directly.

#ifndef _WIN32
#  error "file_windows.cpp is the Windows-only runtime file implementation."
#endif

#include "nirqoba/runtime/file.h"

#include "nirqoba/runtime/allocator.h"

#include "runtime_buffers.h"
#include "runtime_shutdown.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "win32_utf.h"

static const char kEmptyString[] = "";
using nirq::win32::filetime_to_unix_ms;
using nirq::win32::utf8_path_to_wide;
using nirq::win32::wide_to_utf8;
namespace {
struct FileResource {
    explicit FileResource(HANDLE value) : handle(value) {}
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::mutex operation_mutex;
};

// A token carries a slot index in its low half and a generation in its high
// half. Closing a handle clears the slot; reusing that slot increments the
// generation, so a stale token from before the close can never name the new
// resource. A node-based map allocated and freed once per open/close just to
// hold this pair; the slot table stores it inline and keeps lookup O(1).
struct FileSlot {
    std::shared_ptr<FileResource> resource;
    uint32_t generation = 0;
};

std::mutex file_resource_mutex;
std::vector<FileSlot> file_slots;
uint32_t next_file_generation = 1;

bool decode_file_token(void* token, uint32_t& index, uint32_t& generation) {
    const uintptr_t raw = reinterpret_cast<uintptr_t>(token);
    const uint32_t encoded_index = static_cast<uint32_t>(raw & 0xffffffffu);
    generation = static_cast<uint32_t>(raw >> 32);
    if (encoded_index == 0 || generation == 0) return false;
    index = encoded_index - 1;
    return true;
}

std::shared_ptr<FileResource> find_file_resource(void* token) {
    uint32_t index = 0;
    uint32_t generation = 0;
    if (!decode_file_token(token, index, generation)) return nullptr;
    std::lock_guard<std::mutex> lock(file_resource_mutex);
    if (index >= file_slots.size()) return nullptr;
    FileSlot& slot = file_slots[index];
    if (slot.generation != generation) return nullptr;
    return slot.resource;
}

}

namespace nirq::runtime {

void release_file_resources(bool wait) noexcept {
    std::vector<std::shared_ptr<FileResource>> doomed;
    {
        std::unique_lock<std::mutex> lock(file_resource_mutex, std::defer_lock);
        if (wait) lock.lock();
        else if (!lock.try_lock()) return;
        doomed.reserve(file_slots.size());
        for (auto& slot : file_slots)
            if (slot.resource) doomed.push_back(std::move(slot.resource));
        file_slots.clear();
    }
    for (auto& resource : doomed) {
        std::lock_guard<std::mutex> operation_lock(resource->operation_mutex);
        if (resource->handle != INVALID_HANDLE_VALUE) {
            CloseHandle(resource->handle);
            resource->handle = INVALID_HANDLE_VALUE;
        }
    }
}

}  // namespace nirq::runtime

namespace {

// Reads `bytes_to_read` through the same bounded ReadFile loop used by the
// text readers. `buffer_for(offset, request)` supplies where the next chunk
// lands; the inflight probe reuses one fixed buffer instead of allocating the
// whole file. Returns true only when every requested byte was observed.
template <typename BufferFor, typename OnChunk>
bool read_file_chunks(HANDLE handle,
                      size_t bytes_to_read,
                      size_t chunk_limit,
                      BufferFor&& buffer_for,
                      OnChunk&& on_chunk,
                      size_t* out_total,
                      DWORD* out_error = nullptr) {
    if (out_total != nullptr) *out_total = 0;
    if (out_error != nullptr) *out_error = ERROR_SUCCESS;
    if (chunk_limit == 0) {
        if (bytes_to_read == 0) return true;
        if (out_error != nullptr) *out_error = ERROR_READ_FAULT;
        return false;
    }
    size_t total = 0;
    while (total < bytes_to_read) {
        const size_t remaining = bytes_to_read - total;
        const size_t bounded = std::min<size_t>(remaining, chunk_limit);
        const DWORD request = static_cast<DWORD>(
            std::min<size_t>(bounded, 0x7fffffffu));
        if (request == 0) break;
        char* buffer = buffer_for(total, request);
        if (buffer == nullptr) {
            if (out_error != nullptr) *out_error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        DWORD chunk = 0;
        if (!ReadFile(handle, buffer, request, &chunk, nullptr)) {
            if (out_error != nullptr) *out_error = GetLastError();
            break;
        }
        if (chunk == 0) {
            // No bytes and no ReadFile failure means an unexpected short read:
            // the file was smaller than its reported size or changed underneath.
            if (out_error != nullptr) *out_error = ERROR_READ_FAULT;
            break;
        }
        on_chunk(buffer, total, chunk);
        total += chunk;
    }
    if (out_total != nullptr) *out_total = total;
    if (total != bytes_to_read && out_error != nullptr &&
        *out_error == ERROR_SUCCESS) {
        *out_error = ERROR_READ_FAULT;
    }
    return total == bytes_to_read;
}

// Reads a regular file to EOF into `out` through the shared bounded ReadFile
// loop. The reported size is only a reservation hint; a short block marks EOF
// on a regular file, while a real ReadFile failure rejects the read so callers
// never publish a silent partial string.
bool read_all_handle(HANDLE h, std::string& out) {
    out.clear();
    constexpr size_t kBlock = 64 * 1024;
    try {
        LARGE_INTEGER size{};
        if (GetFileSizeEx(h, &size) && size.QuadPart > 0) {
            out.reserve(static_cast<size_t>(size.QuadPart));
        }
        char buffer[kBlock];
        for (;;) {
            size_t got = 0;
            DWORD error = ERROR_SUCCESS;
            const bool full_block = read_file_chunks(
                h, kBlock, kBlock,
                [&](size_t, size_t) { return buffer; },
                [](char*, size_t, DWORD) {}, &got, &error);
            if (!full_block && !(error == ERROR_READ_FAULT && got < kBlock)) {
                return false;
            }
            if (got > 0) out.append(buffer, got);
            if (got < kBlock) return true;
        }
    } catch (...) {
        return false;
    }
}

}  // namespace

extern "C" {

const char* nrq_file_read_text(const char* path) {
    if (!path || path[0] == '\0') return kEmptyString;

    const std::wstring wide_path = utf8_path_to_wide(path);
    if (wide_path.empty()) return kEmptyString;
    HANDLE h = CreateFileW(wide_path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return kEmptyString;
    }

    std::string content;
    const bool ok = read_all_handle(h, content);
    CloseHandle(h);
    if (!ok) return kEmptyString;

    // The returned string is borrowed by the language, so its lifetime is the
    // process. Allocate it from the runtime-owned arena; shutdown releases it.
    char* buffer = nirq::runtime::allocate_process_string(content.size() + 1);
    if (!buffer) return kEmptyString;
    if (!content.empty()) std::memcpy(buffer, content.data(), content.size());
    buffer[content.size()] = '\0';
    return buffer;
}

namespace {

std::atomic<uint64_t> live_owned_texts{0};

// A read failure must still produce a non-null owned-text value, even when
// the deterministic allocator cannot provide the one-byte empty buffer.  This
// sentinel is process-lifetime storage and is intentionally not counted as a
// live allocation; nrq_file_text_release recognizes it and leaves it alone.
char kOwnedTextAllocationFailure[] = "";

// Reads the file into a deterministic allocation of exactly the requested size.
// A failure path still returns an owned empty string, because the language-level
// destructor always runs and must always have something valid to release.
char* empty_owned_text() {
    char* buffer = static_cast<char*>(nrq_memory_allocate(1, 1));
    if (!buffer) return kOwnedTextAllocationFailure;
    buffer[0] = '\0';
    live_owned_texts.fetch_add(1, std::memory_order_relaxed);
    return buffer;
}

char* read_owned_text(const char* path) {
    if (!path || path[0] == '\0') return empty_owned_text();

    const std::wstring wide_path = utf8_path_to_wide(path);
    if (wide_path.empty()) return empty_owned_text();
    HANDLE h = CreateFileW(wide_path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) return empty_owned_text();

    std::string content;
    const bool ok = read_all_handle(h, content);
    CloseHandle(h);
    if (!ok || content.empty()) return empty_owned_text();

    char* buffer = static_cast<char*>(nrq_memory_allocate(content.size() + 1, 1));
    if (!buffer) return kOwnedTextAllocationFailure;
    live_owned_texts.fetch_add(1, std::memory_order_relaxed);
    std::memcpy(buffer, content.data(), content.size());
    buffer[content.size()] = '\0';
    return buffer;
}

}  // namespace

char* nrq_file_read_text_owned(const char* path) {
    return read_owned_text(path);
}

// Windows-only probe for the >4 GiB text-read regression. It streams the file
// through the same read_file_chunks loop as nrq_file_read_text/read_owned_text
// but reuses a fixed 1 MiB scratch buffer, so exercising a 4 GiB logical sparse
// file does not commit a 4 GiB allocation. On success returns 0 and reports the
// bytes read, the non-zero byte count/XOR and the first/last non-zero offsets;
// read/open failures return the corresponding Win32 error code.
int32_t nrq_file_validate_large_text_windows(
    const char* path,
    int64_t* out_size,
    int64_t* out_nonzero,
    int64_t* out_checksum,
    int64_t* out_first_nonzero,
    int64_t* out_last_nonzero
) {
    if (out_size) *out_size = 0;
    if (out_nonzero) *out_nonzero = 0;
    if (out_checksum) *out_checksum = 0;
    if (out_first_nonzero) *out_first_nonzero = -1;
    if (out_last_nonzero) *out_last_nonzero = -1;
    if (!path || path[0] == '\0' || !out_size || !out_nonzero ||
        !out_checksum || !out_first_nonzero || !out_last_nonzero) {
        return ERROR_INVALID_PARAMETER;
    }

    const std::wstring wide_path = utf8_path_to_wide(path);
    if (wide_path.empty()) return ERROR_INVALID_PARAMETER;
    HANDLE h = CreateFileW(wide_path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) return static_cast<int32_t>(GetLastError());

    LARGE_INTEGER file_size;
    if (!GetFileSizeEx(h, &file_size)) {
        const DWORD error = GetLastError();
        CloseHandle(h);
        return static_cast<int32_t>(error != ERROR_SUCCESS ? error : ERROR_GEN_FAILURE);
    }
    if (file_size.QuadPart < 0 ||
        static_cast<uint64_t>(file_size.QuadPart) >
            static_cast<uint64_t>(static_cast<size_t>(-1))) {
        CloseHandle(h);
        return ERROR_FILE_INVALID;
    }

    const size_t bytes_to_read = static_cast<size_t>(file_size.QuadPart);
    constexpr size_t kProbeChunk = 1024 * 1024;
    std::vector<char> scratch;
    try {
        scratch.resize(kProbeChunk);
    } catch (...) {
        CloseHandle(h);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    int64_t nonzero = 0;
    uint64_t checksum = 0;
    int64_t first_nonzero = -1;
    int64_t last_nonzero = -1;
    size_t total_read = 0;
    DWORD read_error = ERROR_SUCCESS;
    const bool complete = read_file_chunks(
        h, bytes_to_read, kProbeChunk,
        [&](size_t, size_t request) -> char* {
            return request <= scratch.size() ? scratch.data() : nullptr;
        },
        [&](char* data, size_t offset, DWORD count) {
            for (DWORD index = 0; index < count; ++index) {
                const uint8_t value = static_cast<uint8_t>(data[index]);
                if (value == 0) continue;
                ++nonzero;
                checksum ^= static_cast<uint64_t>(value);
                const int64_t position =
                    static_cast<int64_t>(offset + static_cast<size_t>(index));
                if (first_nonzero < 0) first_nonzero = position;
                last_nonzero = position;
            }
        },
        &total_read, &read_error);
    CloseHandle(h);

    *out_size = static_cast<int64_t>(total_read);
    *out_nonzero = nonzero;
    *out_checksum = static_cast<int64_t>(checksum);
    *out_first_nonzero = first_nonzero;
    *out_last_nonzero = last_nonzero;
    return complete ? 0 : static_cast<int32_t>(read_error);
}

char* nrq_owned_text_allocate(int64_t bytes) {
    if (bytes <= 0) return nullptr;
    char* buffer = static_cast<char*>(
        nrq_memory_allocate(static_cast<size_t>(bytes), 1));
    if (!buffer) return nullptr;
    live_owned_texts.fetch_add(1, std::memory_order_relaxed);
    buffer[0] = '\0';
    return buffer;
}

void nrq_file_text_release(char* text) {
    if (!text || text == kOwnedTextAllocationFailure) return;
    nrq_memory_deallocate_checked(text);
    live_owned_texts.fetch_sub(1, std::memory_order_relaxed);
}

int32_t nrq_file_text_live_count(void) {
    return static_cast<int32_t>(live_owned_texts.load(std::memory_order_relaxed));
}

int32_t nrq_file_write_text(const char* path, const char* text) {
    if (!path) return ERROR_INVALID_PARAMETER;
    if (!text) text = kEmptyString;

    const std::wstring wide_path = utf8_path_to_wide(path);
    if (wide_path.empty()) return ERROR_INVALID_PARAMETER;
    HANDLE h = CreateFileW(wide_path.c_str(), GENERIC_WRITE,
                           FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return static_cast<int32_t>(GetLastError());
    }

    const size_t len = strlen(text);
    size_t written = 0;
    while (written < len) {
        const size_t remaining = len - written;
        const DWORD request = static_cast<DWORD>(
            remaining > MAXDWORD ? MAXDWORD : remaining);
        DWORD chunk = 0;
        if (!WriteFile(h, text + written, request, &chunk, nullptr)) {
            int32_t err = static_cast<int32_t>(GetLastError());
            CloseHandle(h);
            return err;
        }
        if (chunk == 0) {
            CloseHandle(h);
            return ERROR_WRITE_FAULT;
        }
        written += chunk;
    }

    CloseHandle(h);
    return 0;
}

int32_t nrq_file_append_text(const char* path, const char* text) {
    if (!path) return ERROR_INVALID_PARAMETER;
    if (!text) text = kEmptyString;

    const std::wstring wide_path = utf8_path_to_wide(path);
    if (wide_path.empty()) return ERROR_INVALID_PARAMETER;
    // FILE_APPEND_DATA makes each WriteFile append at the current end of file
    // without a separate seek, matching Linux O_APPEND append semantics.
    HANDLE h = CreateFileW(wide_path.c_str(), FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return static_cast<int32_t>(GetLastError());
    }

    const size_t len = strlen(text);
    size_t written = 0;
    while (written < len) {
        const size_t remaining = len - written;
        const DWORD request = static_cast<DWORD>(
            remaining > MAXDWORD ? MAXDWORD : remaining);
        DWORD chunk = 0;
        if (!WriteFile(h, text + written, request, &chunk, nullptr)) {
            int32_t err = static_cast<int32_t>(GetLastError());
            CloseHandle(h);
            return err;
        }
        if (chunk == 0) {
            CloseHandle(h);
            return ERROR_WRITE_FAULT;
        }
        written += chunk;
    }

    CloseHandle(h);
    return 0;
}

int32_t nrq_file_exists(const char* path) {
    if (!path || path[0] == '\0') return 0;
    const std::wstring wide_path = utf8_path_to_wide(path);
    if (wide_path.empty()) return 0;
    DWORD attr = GetFileAttributesW(wide_path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return 0;
    if (attr & FILE_ATTRIBUTE_DIRECTORY) return 0;
    return 1;
}

void* nrq_file_open_handle(const char* path, int32_t writable) {
    if (!path || !*path) return nullptr;
    const DWORD access = writable ? (GENERIC_READ | GENERIC_WRITE) : GENERIC_READ;
    const DWORD creation = writable ? OPEN_ALWAYS : OPEN_EXISTING;
    const std::wstring wide_path = utf8_path_to_wide(path);
    if (wide_path.empty()) return nullptr;
    HANDLE handle = CreateFileW(
        wide_path.c_str(), access,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        creation, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return nullptr;
    try {
        auto resource = std::make_shared<FileResource>(handle);
        std::lock_guard<std::mutex> lock(file_resource_mutex);
        size_t index = 0;
        while (index < file_slots.size() && file_slots[index].resource) ++index;
        if (index == file_slots.size()) file_slots.emplace_back();
        if (next_file_generation == 0) next_file_generation = 1;
        FileSlot& slot = file_slots[index];
        slot.generation = next_file_generation++;
        slot.resource = std::move(resource);
        const uint64_t raw = (static_cast<uint64_t>(slot.generation) << 32) |
                             (static_cast<uint64_t>(index) + 1);
        return reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
    } catch (...) {
        CloseHandle(handle);
        return nullptr;
    }
}

int32_t nrq_file_close_handle(void* opaque) {
    if (!opaque) return 0;
    uint32_t index = 0;
    uint32_t generation = 0;
    if (!decode_file_token(opaque, index, generation)) return ERROR_INVALID_HANDLE;
    std::shared_ptr<FileResource> resource;
    {
        std::lock_guard<std::mutex> lock(file_resource_mutex);
        if (index >= file_slots.size()) return ERROR_INVALID_HANDLE;
        FileSlot& slot = file_slots[index];
        if (slot.generation != generation || !slot.resource) return ERROR_INVALID_HANDLE;
        resource = std::move(slot.resource);
    }
    std::lock_guard<std::mutex> operation_lock(resource->operation_mutex);
    if (resource->handle == INVALID_HANDLE_VALUE) return ERROR_INVALID_HANDLE;
    const BOOL closed = CloseHandle(resource->handle);
    const DWORD error = closed ? ERROR_SUCCESS : GetLastError();
    resource->handle = INVALID_HANDLE_VALUE;
    return static_cast<int32_t>(error);
}

int32_t nrq_file_write_handle(void* opaque, const char* text) {
    if (!opaque) return ERROR_INVALID_HANDLE;
    std::shared_ptr<FileResource> resource = find_file_resource(opaque);
    if (!resource) return ERROR_INVALID_HANDLE;
    std::lock_guard<std::mutex> operation_lock(resource->operation_mutex);
    if (resource->handle == INVALID_HANDLE_VALUE) return ERROR_INVALID_HANDLE;
    if (!text) text = kEmptyString;
    const size_t length = std::strlen(text);
    size_t offset = 0;
    while (offset < length) {
        const DWORD request = static_cast<DWORD>(std::min<size_t>(length - offset, MAXDWORD));
        DWORD written = 0;
        if (!WriteFile(resource->handle, text + offset, request, &written, nullptr))
            return static_cast<int32_t>(GetLastError());
        if (written == 0) return ERROR_WRITE_FAULT;
        offset += written;
    }
    return 0;
}

int64_t nrq_file_read_handle(void* opaque, void* destination, size_t capacity) {
    if (!opaque || (!destination && capacity != 0)) return -ERROR_INVALID_PARAMETER;
    if (capacity == 0) return 0;
    std::shared_ptr<FileResource> resource = find_file_resource(opaque);
    if (!resource) return -ERROR_INVALID_HANDLE;
    std::lock_guard<std::mutex> operation_lock(resource->operation_mutex);
    if (resource->handle == INVALID_HANDLE_VALUE) return -ERROR_INVALID_HANDLE;
    const DWORD request = static_cast<DWORD>(std::min<size_t>(capacity, MAXDWORD));
    DWORD count = 0;
    if (!ReadFile(resource->handle, destination, request, &count, nullptr))
        return -static_cast<int64_t>(GetLastError());
    return static_cast<int64_t>(count);
}

}  // extern "C"

namespace {
thread_local DWORD nrq_last_file_error = ERROR_SUCCESS;

void remember_file_error(DWORD error) { nrq_last_file_error = error; }

// Builds the `path\*` wide pattern a directory enumeration starts from.
bool directory_pattern(const char* path, std::wstring& pattern) {
    std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) return false;
    while (wide.size() > 1 && wide.back() == L'\\') {
        if (wide.size() == 3 && wide[1] == L':') break;
        wide.pop_back();
    }
    if (wide.back() != L'\\') wide.push_back(L'\\');
    wide.push_back(L'*');
    pattern = std::move(wide);
    return true;
}

bool is_directory_entry(const wchar_t* name) {
    return std::wcscmp(name, L".") == 0 || std::wcscmp(name, L"..") == 0;
}
}  // namespace

int32_t nrq_file_last_error(void) {
    return static_cast<int32_t>(nrq_last_file_error);
}

int32_t nrq_file_remove(const char* path) {
    if (!path || path[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return static_cast<int32_t>(ERROR_INVALID_PARAMETER);
    }
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return static_cast<int32_t>(ERROR_INVALID_PARAMETER);
    }
    if (DeleteFileW(wide.c_str())) return 0;
    DWORD error = GetLastError();
    // A directory is removed with RemoveDirectory rather than DeleteFile.
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_ACCESS_DENIED) {
        if (RemoveDirectoryW(wide.c_str())) return 0;
        error = GetLastError();
    }
    remember_file_error(error);
    return static_cast<int32_t>(error);
}

int32_t nrq_file_rename(const char* from, const char* to) {
    if (!from || !to || from[0] == '\0' || to[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return static_cast<int32_t>(ERROR_INVALID_PARAMETER);
    }
    const std::wstring wide_from = utf8_path_to_wide(from);
    const std::wstring wide_to = utf8_path_to_wide(to);
    if (wide_from.empty() || wide_to.empty()) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return static_cast<int32_t>(ERROR_INVALID_PARAMETER);
    }
    if (MoveFileExW(wide_from.c_str(), wide_to.c_str(), MOVEFILE_REPLACE_EXISTING)) return 0;
    const DWORD error = GetLastError();
    remember_file_error(error);
    return static_cast<int32_t>(error);
}

int32_t nrq_file_mkdir(const char* path) {
    if (!path || path[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return static_cast<int32_t>(ERROR_INVALID_PARAMETER);
    }
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return static_cast<int32_t>(ERROR_INVALID_PARAMETER);
    }
    if (CreateDirectoryW(wide.c_str(), nullptr)) return 0;
    const DWORD error = GetLastError();
    remember_file_error(error);
    return static_cast<int32_t>(error);
}

int32_t nrq_file_list_count(const char* path) {
    std::wstring pattern;
    if (!directory_pattern(path, pattern)) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(pattern.c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE) {
        remember_file_error(GetLastError());
        return -1;
    }
    int32_t count = 0;
    do {
        if (is_directory_entry(entry.cFileName)) continue;
        ++count;
    } while (FindNextFileW(search, &entry));
    FindClose(search);
    return count;
}

char* nrq_file_list_name(const char* path, int64_t index) {
    std::wstring pattern;
    if (index < 0 || !directory_pattern(path, pattern)) {
        return nrq_owned_text_allocate(1);
    }
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(pattern.c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE) {
        remember_file_error(GetLastError());
        return nrq_owned_text_allocate(1);
    }
    int64_t current = 0;
    char* name = nullptr;
    do {
        if (is_directory_entry(entry.cFileName)) continue;
        if (current == index) {
            const std::string utf8 = wide_to_utf8(entry.cFileName);
            name = nrq_owned_text_allocate(static_cast<int64_t>(utf8.size()) + 1);
            if (name) {
                std::memcpy(name, utf8.data(), utf8.size());
                name[utf8.size()] = '\0';
            }
            break;
        }
        ++current;
    } while (FindNextFileW(search, &entry));
    FindClose(search);
    return name ? name : nrq_owned_text_allocate(1);
}

int64_t nrq_file_size(const char* path) {
    if (!path) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(wide.c_str(), GetFileExInfoStandard, &data)) {
        remember_file_error(GetLastError());
        return -1;
    }
    return (static_cast<int64_t>(data.nFileSizeHigh) << 32) |
           static_cast<int64_t>(data.nFileSizeLow);
}

int64_t nrq_file_modified_time(const char* path) {
    if (!path) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    const std::wstring wide = utf8_path_to_wide(path);
    if (wide.empty()) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(wide.c_str(), GetFileExInfoStandard, &data)) {
        remember_file_error(GetLastError());
        return -1;
    }
    return filetime_to_unix_ms(data.ftLastWriteTime);
}
