// runtime/src/win32_utf.h
// Internal helpers that keep the runtime's public boundary in UTF-8 while the
// Windows APIs it calls speak UTF-16. Every path, environment value and process
// argument crosses this conversion layer in both directions.
//
// Paths are converted with `/` accepted as a separator and mapped to `\`, so a
// path produced by the pure-Nirqoba `path` module can be handed to any Win32
// file API without a second normalization pass.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>

namespace nirq::win32 {

// Converts a NUL-terminated UTF-8 string to UTF-16. Invalid UTF-8 is replaced
// instead of failing: a path with a malformed byte still reaches the OS as a
// well-defined string, and well-formed input converts losslessly.
inline std::wstring utf8_to_wide(const char* text) {
    if (text == nullptr || text[0] == '\0') return std::wstring();
    UINT flags = MB_ERR_INVALID_CHARS;
    int size = MultiByteToWideChar(CP_UTF8, flags, text, -1, nullptr, 0);
    if (size <= 0) {
        flags = 0;
        size = MultiByteToWideChar(CP_UTF8, flags, text, -1, nullptr, 0);
        if (size <= 0) return std::wstring();
    }
    std::wstring out(static_cast<size_t>(size), L'\0');
    const int written =
        MultiByteToWideChar(CP_UTF8, flags, text, -1, out.data(), size);
    if (written <= 0) return std::wstring();
    out.resize(static_cast<size_t>(written - 1));
    return out;
}

// Converts UTF-16 to UTF-8. `length` is a count of wchar_t code units, or -1
// to read up to the terminating NUL.
inline std::string wide_to_utf8(const wchar_t* text, int length = -1) {
    if (text == nullptr) return std::string();
    if (length < 0) {
        if (text[0] == L'\0') return std::string();
        const size_t wide_len = std::wcslen(text);
        if (wide_len > static_cast<size_t>(0x7fffffff)) return std::string();
        length = static_cast<int>(wide_len);
    }
    if (length <= 0) return std::string();
    int size = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0,
                                   nullptr, nullptr);
    if (size <= 0) return std::string();
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), size, nullptr,
                        nullptr);
    return out;
}

inline std::string wide_to_utf8(const std::wstring& text) {
    return wide_to_utf8(text.data(), static_cast<int>(text.size()));
}

// Converts a UTF-8 path to UTF-16 and maps `/` to `\`. Windows accepts both
// separators for most APIs, but the Win32 calls that parse paths themselves
// (CreateProcess, FindFirstFile, extended-length prefixes) require `\`.
inline std::wstring utf8_path_to_wide(const char* path) {
    std::wstring wide = utf8_to_wide(path);
    for (wchar_t& ch : wide) {
        if (ch == L'/') ch = L'\\';
    }
    return wide;
}

// Allocates a malloc-compatible copy of `text` (NUL terminated), or nullptr on
// allocation failure. Callers release the copy with std::free or the matching
// runtime free function.
inline char* duplicate_utf8(const std::string& text) {
    char* out = static_cast<char*>(std::malloc(text.size() + 1));
    if (out == nullptr) return nullptr;
    if (!text.empty()) std::memcpy(out, text.data(), text.size());
    out[text.size()] = '\0';
    return out;
}

// Human-readable text for a Win32 error code, without the trailing CRLF that
// FormatMessage includes. Falls back to a numeric form when no message exists.
inline std::string win32_error_text(DWORD error) {
    if (error == ERROR_SUCCESS) return std::string("Success");
    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, error, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::string text;
    if (length > 0 && buffer != nullptr) {
        size_t len = static_cast<size_t>(length);
        while (len > 0 && (buffer[len - 1] == L'\r' ||
                           buffer[len - 1] == L'\n' ||
                           buffer[len - 1] == L' ')) {
            --len;
        }
        text = wide_to_utf8(buffer, static_cast<int>(len));
        LocalFree(buffer);
    }
    if (text.empty()) {
        text = "Windows error " +
               std::to_string(static_cast<unsigned long>(error));
    }
    return text;
}

// FILETIME (100 ns ticks since 1601-01-01 UTC) to Unix milliseconds.
inline int64_t filetime_to_unix_ms(const FILETIME& filetime) {
    const uint64_t ticks =
        (static_cast<uint64_t>(filetime.dwHighDateTime) << 32) |
        static_cast<uint64_t>(filetime.dwLowDateTime);
    constexpr uint64_t kUnixEpochTicks = 116444736000000000ULL;
    if (ticks < kUnixEpochTicks) return 0;
    return static_cast<int64_t>((ticks - kUnixEpochTicks) / 10000ULL);
}

}  // namespace nirq::win32
