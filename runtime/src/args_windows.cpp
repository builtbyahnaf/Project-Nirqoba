// runtime/src/args_windows.cpp
// Windows x64 implementation of the process argument bridge.
//
// The descriptor is process-owned static storage, not a heap allocation. It is
// built once by the compiler-emitted entry wrapper and lives until process exit;
// program code never frees it. The argument pointers themselves are owned by the
// CRT and stay valid for the lifetime of the process, so the array shares them
// instead of copying the bytes.
//
// `nrq_args_build` is called once per process by the entry wrapper. Calling it
// again (as the unit tests do) refreshes the one descriptor in place; it does
// not retain the previous argv.

#ifndef _WIN32
#  error "args_windows.cpp is the Windows-only runtime argument implementation."
#endif

#include "nirqoba/runtime/args.h"

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstring>
#include <string>
#include <vector>

#include "win32_utf.h"

using namespace std;

static const char kEmptyString[] = "";
static NrqStringArray g_arguments;
static vector<string> g_unicode_storage;
static vector<const char*> g_unicode_items;

namespace {

bool is_arg_space(wchar_t ch) {
    return ch == L' ' || ch == L'\t' || ch == L'\n' || ch == L'\v' ||
           ch == L'\r';
}

// Splits a UTF-16 Windows command line into arguments using the standard
// backslash/quote rules. Kept here instead of linking shell32 for
// CommandLineToArgvW: the runtime already owns the UTF-8 conversion layer.
vector<wstring> split_windows_command_line(const wchar_t* command_line) {
    vector<wstring> args;
    if (command_line == nullptr) return args;
    const size_t length = std::wcslen(command_line);
    size_t i = 0;
    while (i < length && (command_line[i] == L' ' || command_line[i] == L'\t')) {
        ++i;
    }
    wstring program;
    if (i < length && command_line[i] == L'"') {
        ++i;
        while (i < length && command_line[i] != L'"') {
            program.push_back(command_line[i]);
            ++i;
        }
        if (i < length && command_line[i] == L'"') ++i;
    } else {
        while (i < length && command_line[i] != L' ' &&
               command_line[i] != L'\t') {
            program.push_back(command_line[i]);
            ++i;
        }
    }
    args.push_back(program);

    for (;;) {
        while (i < length &&
               (command_line[i] == L' ' || command_line[i] == L'\t')) {
            ++i;
        }
        if (i >= length) break;
        wstring argument;
        bool in_quotes = false;
        bool started = false;
        while (i < length) {
            const wchar_t ch = command_line[i];
            if (!in_quotes && (ch == L' ' || ch == L'\t')) break;
            started = true;
            if (ch == L'\\') {
                size_t slashes = 0;
                while (i < length && command_line[i] == L'\\') {
                    ++slashes;
                    ++i;
                }
                if (i < length && command_line[i] == L'"') {
                    argument.append(slashes / 2, L'\\');
                    if ((slashes % 2) == 1) {
                        argument.push_back(L'"');
                    } else {
                        in_quotes = !in_quotes;
                    }
                    ++i;
                } else {
                    argument.append(slashes, L'\\');
                }
                continue;
            }
            if (ch == L'"') {
                if (in_quotes && i + 1 < length && command_line[i + 1] == L'"') {
                    argument.push_back(L'"');
                    i += 2;
                    continue;
                }
                in_quotes = !in_quotes;
                ++i;
                continue;
            }
            argument.push_back(ch);
            ++i;
        }
        if (started) args.push_back(argument);
    }
    return args;
}

}  // namespace

extern "C" {

NrqStringArray* nrq_args_build(int32_t argc, const char* const* argv) {
    // Drop the executable path: program arguments start at argv[1].
    const int64_t count = argc > 1 ? static_cast<int64_t>(argc) - 1 : 0;

    g_arguments.length = count;
    g_arguments.items = (count > 0 && argv != nullptr) ? argv + 1 : nullptr;
    return &g_arguments;
}

NrqStringArray* nrq_args_build_wide(const wchar_t* command_line) {
    const vector<wstring> parsed = split_windows_command_line(command_line);
    g_unicode_storage.clear();
    g_unicode_items.clear();
    for (size_t i = 1; i < parsed.size(); ++i) {
        g_unicode_storage.push_back(nirq::win32::wide_to_utf8(parsed[i]));
    }
    g_unicode_items.reserve(g_unicode_storage.size());
    for (const string& item : g_unicode_storage) {
        g_unicode_items.push_back(item.c_str());
    }
    g_arguments.length = static_cast<int64_t>(g_unicode_items.size());
    g_arguments.items = g_unicode_items.empty() ? nullptr : g_unicode_items.data();
    return &g_arguments;
}

// Entry wrapper bridge: parse the process's UTF-16 command line so non-ASCII
// arguments survive instead of passing through the CRT's ANSI argv conversion.
NrqStringArray* nrq_args_build_unicode(void) {
    return nrq_args_build_wide(GetCommandLineW());
}

const NrqStringArray* nrq_args_current(void) {
    // The descriptor is static storage, so this is never null: before the wrapper
    // builds it, length and items are both zero, which is what an argument-less
    // process looks like anyway. A caller therefore needs no null branch.
    return &g_arguments;
}

int64_t nrq_args_length(const NrqStringArray* array) {
    return array ? array->length : 0;
}

const char* nrq_args_get(const NrqStringArray* array, int64_t index) {
    if (!array || !array->items) return kEmptyString;
    if (index < 0 || index >= array->length) return kEmptyString;
    const char* item = array->items[index];
    return item ? item : kEmptyString;
}

int64_t nrq_strlen(const char* text) {
    return text ? static_cast<int64_t>(std::strlen(text)) : 0;
}

}  // extern "C"
