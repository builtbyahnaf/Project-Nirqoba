import pathlib

CR = chr(13)
LF = chr(10)


def read(path):
    with open(path, "r", newline="", encoding="utf-8") as handle:
        return handle.read().replace(CR + LF, LF)


def write(path, text):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        handle.write(text)


def insert_after(path, marker, addition):
    text = read(path)
    if marker not in text:
        raise SystemExit("missing marker in " + path + ": " + marker[:40])
    write(path, text.replace(marker, marker + addition, 1))


insert_after(
    "runtime/include/nirqoba/runtime/string_ops.h",
    "char* nrq_string_trim(const char* text);\n",
    """
// ASCII case fold of `text`, newly allocated. Bytes outside `A`..`Z` / `a`..`z`
// pass through unchanged, so non-ASCII text keeps its bytes: the language does
// not claim Unicode case mapping.
char* nrq_string_to_lower(const char* text);
char* nrq_string_to_upper(const char* text);

// 1 when `text` begins (respectively ends) with `affix`, 0 otherwise. The empty
// affix is a prefix and a suffix of every string, including the empty one.
int32_t nrq_string_starts_with(const char* text, const char* affix);
int32_t nrq_string_ends_with(const char* text, const char* affix);

// Every occurrence of `needle` in `text` replaced by `replacement`, newly
// allocated. The empty needle replaces nothing and yields a copy of `text`: an
// empty string occurs between every two bytes, and replacing each would grow
// without bound.
char* nrq_string_replace(const char* text, const char* needle,
                         const char* replacement);

// The number of parts `text` splits into at `delimiter`: one more than the
// number of non-overlapping occurrences. The empty delimiter yields one part,
// which is the whole text, so a splitter never loops forever.
int64_t nrq_string_split_count(const char* text, const char* delimiter);

// The `index`th part of `text` split at `delimiter`, newly allocated, and the
// empty string for an index outside `0 .. count - 1`. Every part is a copy, so
// the result is owned and never aliases the input.
char* nrq_string_split_at(const char* text, const char* delimiter,
                          int64_t index);

// UTF-8 code-point iteration. `nrq_string_code_point_count` counts the
// sequences in `text`, and `nrq_string_code_point_at` decodes the `index`th one
// to its Unicode scalar value. A byte that does not begin a well-formed sequence
// - a stray continuation byte, an overlong or truncated lead - is one U+FFFD, so
// every byte still belongs to exactly one answer and iteration terminates.
int64_t nrq_string_code_point_count(const char* text);
int32_t nrq_string_code_point_at(const char* text, int64_t index);
""",
)

insert_after(
    "runtime/include/nirqoba/runtime/file.h",
    "int64_t nrq_file_read_handle(void* resource, void* destination, size_t capacity);\n",
    """
// The Win32 error of the most recent failing call in this thread. A successful
// call does not clear it, so read it only after a function reported failure.
int32_t nrq_file_last_error(void);

// Deletes `path`, which may name a file or an empty directory. Returns 0 on
// success, or the Win32 error code; no failure aborts the program.
int32_t nrq_file_remove(const char* path);

// Renames `from` to `to`, replacing an existing `to`. Returns 0 on success, or
// the Win32 error code.
int32_t nrq_file_rename(const char* from, const char* to);

// Creates `path` as a directory. Returns 0 on success, or the Win32 error code;
// an existing directory is ERROR_ALREADY_EXISTS.
int32_t nrq_file_mkdir(const char* path);

// The number of entries `path` holds, without `.` and `..`. Returns -1 on
// failure and keeps the error for nrq_file_last_error.
int32_t nrq_file_list_count(const char* path);

// The `index`th entry name of `path`, newly allocated as owned text, so the
// language releases it like a file read. The empty string answers an index
// outside `0 .. nrq_file_list_count(path) - 1`.
char* nrq_file_list_name(const char* path, int64_t index);

// The size in bytes of the file at `path`, or -1 when it cannot be read.
int64_t nrq_file_size(const char* path);

// The last-write time of `path` as Unix milliseconds, or -1 when the file
// cannot be read.
int64_t nrq_file_modified_time(const char* path);
""",
)

string_impl = r"""
int32_t nrq_string_starts_with(const char* text, const char* affix) {
    const char* head = or_empty(affix);
    const size_t head_length = std::strlen(head);
    return std::strncmp(or_empty(text), head, head_length) == 0 ? 1 : 0;
}

int32_t nrq_string_ends_with(const char* text, const char* affix) {
    const char* source = or_empty(text);
    const char* tail = or_empty(affix);
    const size_t source_length = std::strlen(source);
    const size_t tail_length = std::strlen(tail);
    if (tail_length > source_length) return 0;
    return std::memcmp(source + source_length - tail_length, tail,
                       tail_length) == 0
               ? 1
               : 0;
}

char* nrq_string_to_lower(const char* text) {
    const char* source = or_empty(text);
    const size_t length = std::strlen(source);
    char* copy = own_copy(source, length);
    if (!copy) return nullptr;
    for (size_t index = 0; index < length; ++index) {
        const unsigned char byte = static_cast<unsigned char>(copy[index]);
        if (byte >= 'A' && byte <= 'Z')
            copy[index] = static_cast<char>(byte + ('a' - 'A'));
    }
    return copy;
}

char* nrq_string_to_upper(const char* text) {
    const char* source = or_empty(text);
    const size_t length = std::strlen(source);
    char* copy = own_copy(source, length);
    if (!copy) return nullptr;
    for (size_t index = 0; index < length; ++index) {
        const unsigned char byte = static_cast<unsigned char>(copy[index]);
        if (byte >= 'a' && byte <= 'z')
            copy[index] = static_cast<char>(byte - ('a' - 'A'));
    }
    return copy;
}

char* nrq_string_replace(const char* text, const char* needle,
                         const char* replacement) {
    const char* source = or_empty(text);
    const char* target = or_empty(needle);
    const char* insert = or_empty(replacement);
    const size_t source_length = std::strlen(source);
    const size_t needle_length = std::strlen(target);
    // An empty needle occurs between every two bytes; replacing each occurrence
    // has no finite answer, so the empty needle leaves the text alone.
    if (needle_length == 0) return own_copy(source, source_length);

    const size_t insert_length = std::strlen(insert);
    int64_t occurrences = 0;
    const char* scan = source;
    while ((scan = std::strstr(scan, target)) != nullptr) {
        ++occurrences;
        scan += needle_length;
    }
    const int64_t result_length = static_cast<int64_t>(source_length) +
                                  occurrences * (static_cast<int64_t>(insert_length) -
                                                 static_cast<int64_t>(needle_length));
    char* buffer = nrq_owned_text_allocate(result_length + 1);
    if (!buffer) return nullptr;

    const char* cursor = source;
    char* out = buffer;
    while (occurrences > 0) {
        const char* found = std::strstr(cursor, target);
        const size_t run = static_cast<size_t>(found - cursor);
        if (run != 0) {
            std::memcpy(out, cursor, run);
            out += run;
        }
        if (insert_length != 0) {
            std::memcpy(out, insert, insert_length);
            out += insert_length;
        }
        cursor = found + needle_length;
        --occurrences;
    }
    const size_t tail = std::strlen(cursor);
    if (tail != 0) std::memcpy(out, cursor, tail);
    out += tail;
    *out = '\0';
    return buffer;
}

int64_t nrq_string_split_count(const char* text, const char* delimiter) {
    const char* source = or_empty(text);
    const char* separator = or_empty(delimiter);
    const size_t separator_length = std::strlen(separator);
    // An empty delimiter cannot partition a string, so the text is one part.
    if (separator_length == 0) return 1;
    int64_t count = 1;
    const char* scan = source;
    while ((scan = std::strstr(scan, separator)) != nullptr) {
        ++count;
        scan += separator_length;
    }
    return count;
}

char* nrq_string_split_at(const char* text, const char* delimiter,
                          int64_t index) {
    if (index < 0) return own_copy("", 0);
    const char* source = or_empty(text);
    const char* separator = or_empty(delimiter);
    const size_t separator_length = std::strlen(separator);
    if (separator_length == 0) {
        if (index != 0) return own_copy("", 0);
        return own_copy(source, std::strlen(source));
    }
    const char* part = source;
    int64_t current = 0;
    while (current < index) {
        const char* found = std::strstr(part, separator);
        if (!found) return own_copy("", 0);
        part = found + separator_length;
        ++current;
    }
    const char* end = std::strstr(part, separator);
    const size_t part_length =
        end ? static_cast<size_t>(end - part) : std::strlen(part);
    return own_copy(part, part_length);
}

namespace {

// The number of bytes in the UTF-8 sequence `lead` begins: 1 for an ASCII byte
// or a stray continuation/invalid lead, 2, 3 or 4 for a well-formed one. A
// continuation byte is not a lead, so it yields one replacement character.
int64_t utf8_sequence_length(unsigned char lead) {
    if (lead < 0x80) return 1;
    if ((lead & 0xe0) == 0xc0) return 2;
    if ((lead & 0xf0) == 0xe0) return 3;
    if ((lead & 0xf8) == 0xf0) return 4;
    return 1;
}

bool continuation(unsigned char byte) { return (byte & 0xc0) == 0x80; }

// Decodes the sequence at `source`, returning its scalar value and the number of
// bytes consumed. A byte that does not begin a well-formed sequence is one
// U+FFFD, and a truncated or overlong sequence is one U+FFFD too, so a byte
// never belongs to two answers and iteration always advances.
int32_t decode_code_point(const char* source, int64_t& consumed) {
    const unsigned char lead = static_cast<unsigned char>(source[0]);
    const int64_t width = utf8_sequence_length(lead);
    if (width == 1) {
        consumed = 1;
        return lead < 0x80 ? static_cast<int32_t>(lead) : 0xfffd;
    }
    if (width == 2) {
        const unsigned char second = static_cast<unsigned char>(source[1]);
        if (second == 0 || !continuation(second)) {
            consumed = 1;
            return 0xfffd;
        }
        consumed = 2;
        const int32_t value = ((lead & 0x1f) << 6) | (second & 0x3f);
        return value < 0x80 ? 0xfffd : value;
    }
    if (width == 3) {
        const unsigned char second = static_cast<unsigned char>(source[1]);
        const unsigned char third = static_cast<unsigned char>(source[2]);
        if (second == 0 || !continuation(second) || third == 0 ||
            !continuation(third)) {
            consumed = 1;
            return 0xfffd;
        }
        consumed = 3;
        const int32_t value = ((lead & 0x0f) << 12) |
                              ((second & 0x3f) << 6) | (third & 0x3f);
        if (value < 0x800 || (value >= 0xd800 && value <= 0xdfff))
            return 0xfffd;
        return value;
    }
    const unsigned char second = static_cast<unsigned char>(source[1]);
    const unsigned char third = static_cast<unsigned char>(source[2]);
    const unsigned char fourth = static_cast<unsigned char>(source[3]);
    if (second == 0 || !continuation(second) || third == 0 ||
        !continuation(third) || fourth == 0 || !continuation(fourth)) {
        consumed = 1;
        return 0xfffd;
    }
    consumed = 4;
    const int32_t value = ((lead & 0x07) << 18) | ((second & 0x3f) << 12) |
                          ((third & 0x3f) << 6) | (fourth & 0x3f);
    if (value < 0x10000 || value > 0x10ffff) return 0xfffd;
    return value;
}

}  // namespace

int64_t nrq_string_code_point_count(const char* text) {
    const char* cursor = or_empty(text);
    int64_t count = 0;
    while (*cursor != '\0') {
        int64_t consumed = 1;
        decode_code_point(cursor, consumed);
        cursor += consumed;
        ++count;
    }
    return count;
}

int32_t nrq_string_code_point_at(const char* text, int64_t index) {
    if (index < 0) return 0xfffd;
    const char* cursor = or_empty(text);
    int64_t current = 0;
    while (*cursor != '\0') {
        int64_t consumed = 1;
        const int32_t value = decode_code_point(cursor, consumed);
        if (current == index) return value;
        cursor += consumed;
        ++current;
    }
    return 0xfffd;
}
"""

file_impl = r"""
namespace {
thread_local DWORD nrq_last_file_error = ERROR_SUCCESS;

void remember_file_error(DWORD error) { nrq_last_file_error = error; }

// Builds the `path\*` pattern a directory enumeration starts from.
bool directory_pattern(const char* path, char (&pattern)[MAX_PATH]) {
    const size_t length = std::strlen(path);
    if (length == 0 || length + 3 > sizeof(pattern)) return false;
    std::memcpy(pattern, path, length);
    pattern[length] = '\\';
    pattern[length + 1] = '*';
    pattern[length + 2] = '\0';
    return true;
}

bool is_directory_entry(const char* name) {
    return std::strcmp(name, ".") == 0 || std::strcmp(name, "..") == 0;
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
    if (DeleteFileA(path)) return 0;
    DWORD error = GetLastError();
    // A directory is removed with RemoveDirectory rather than DeleteFile.
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_ACCESS_DENIED) {
        if (RemoveDirectoryA(path)) return 0;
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
    if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING)) return 0;
    const DWORD error = GetLastError();
    remember_file_error(error);
    return static_cast<int32_t>(error);
}

int32_t nrq_file_mkdir(const char* path) {
    if (!path || path[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return static_cast<int32_t>(ERROR_INVALID_PARAMETER);
    }
    if (CreateDirectoryA(path, nullptr)) return 0;
    const DWORD error = GetLastError();
    remember_file_error(error);
    return static_cast<int32_t>(error);
}

int32_t nrq_file_list_count(const char* path) {
    char pattern[MAX_PATH];
    if (!path || !directory_pattern(path, pattern)) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    WIN32_FIND_DATAA entry;
    HANDLE search = FindFirstFileA(pattern, &entry);
    if (search == INVALID_HANDLE_VALUE) {
        remember_file_error(GetLastError());
        return -1;
    }
    int32_t count = 0;
    do {
        if (is_directory_entry(entry.cFileName)) continue;
        ++count;
    } while (FindNextFileA(search, &entry));
    FindClose(search);
    return count;
}

char* nrq_file_list_name(const char* path, int64_t index) {
    char pattern[MAX_PATH];
    if (index < 0 || !path || !directory_pattern(path, pattern)) {
        return nrq_owned_text_allocate(1);
    }
    WIN32_FIND_DATAA entry;
    HANDLE search = FindFirstFileA(pattern, &entry);
    if (search == INVALID_HANDLE_VALUE) {
        remember_file_error(GetLastError());
        return nrq_owned_text_allocate(1);
    }
    int64_t current = 0;
    char* name = nullptr;
    do {
        if (is_directory_entry(entry.cFileName)) continue;
        if (current == index) {
            const size_t length = std::strlen(entry.cFileName);
            name = nrq_owned_text_allocate(static_cast<int64_t>(length) + 1);
            if (name) {
                std::memcpy(name, entry.cFileName, length);
                name[length] = '\0';
            }
            break;
        }
        ++current;
    } while (FindNextFileA(search, &entry));
    FindClose(search);
    return name ? name : nrq_owned_text_allocate(1);
}

int64_t nrq_file_size(const char* path) {
    if (!path) {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data)) {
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
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data)) {
        remember_file_error(GetLastError());
        return -1;
    }
    const uint64_t ticks = (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime)
                            << 32) |
                           static_cast<uint64_t>(data.ftLastWriteTime.dwLowDateTime);
    // A FILETIME counts 100ns intervals since 1601-01-01; the offset to the Unix
    // epoch and the division to milliseconds are exact for every value the API
    // produces.
    const uint64_t unix_ticks = 116444736000000000ULL;
    if (ticks < unix_ticks) return 0;
    return static_cast<int64_t>((ticks - unix_ticks) / 10000);
}
"""

for path, implementation in (
    ("runtime/src/string_windows.cpp", string_impl),
    ("runtime/src/file_windows.cpp", file_impl),
):
    write(path, read(path) + implementation)

print("runtime patched")
