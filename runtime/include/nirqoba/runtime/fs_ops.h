#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Opens `path` in binary mode ("rb") and reads all bytes into a newly allocated
// buffer returned via `out_data` and `out_len`. Returns 0 on success or a
// non-zero errno code on failure. Release `out_data` with `nrq_fs_free_bytes`.
int32_t nrq_fs_read_bytes(const char* path, void** out_data, int64_t* out_len);

// Reads a single byte at `index` from a buffer returned by `nrq_fs_read_bytes`.
uint8_t nrq_fs_byte_at(const void* data, int64_t index);

// Frees a byte buffer returned by `nrq_fs_read_bytes`.
void nrq_fs_free_bytes(void* data);

// Writes `len` raw bytes to `path` in binary mode ("wb"). Returns 0 on success.
int32_t nrq_fs_write_bytes(const char* path, const void* data, int64_t len);

// Returns 1 if `path` exists and can be opened for reading, 0 otherwise.
int32_t nrq_fs_exists(const char* path);

// Queries the byte length of `path` in binary mode. Returns 0 on success.
int32_t nrq_fs_byte_size(const char* path, int64_t* out_size);

// Reads `path` as a NUL-terminated UTF-8 buffer into `out_str` (freed with
// `nrq_fs_free_bytes`). Returns 0 on success or a non-zero error code.
int32_t nrq_fs_read_text_copy(const char* path, void** out_str);

// Returns a borrowed NUL-terminated C string view of `buf` (or "" if null).
const char* nrq_fs_cstr_view(const void* buf);

// Returns 1 if `path` exists and is a regular file (not a directory), 0 otherwise.
int32_t nrq_fs_is_file(const char* path);

// Returns 1 if `path` exists and is a directory, 0 otherwise.
int32_t nrq_fs_is_dir(const char* path);

// Creates a single directory at `path`. Returns 0 on success.
int32_t nrq_fs_create_dir(const char* path);

// Recursively creates `path` and all missing parent directories. Returns 0 on success.
int32_t nrq_fs_create_dir_all(const char* path);

// Removes a file at `path`. Returns 0 on success.
int32_t nrq_fs_remove_file(const char* path);

// Removes an empty directory at `path`. Returns 0 on success.
int32_t nrq_fs_remove_dir(const char* path);

// Renames or moves `src` to `dst` (replacing an existing target file). Returns 0 on success.
int32_t nrq_fs_rename(const char* src, const char* dst);

// Lists entries in directory `path` (excluding `.` and `..`) into an opaque
// handle, sorted by UTF-8 byte order for deterministic iteration.
int32_t nrq_fs_list_dir_open(const char* path, void** out_list, int64_t* out_count);
const char* nrq_fs_list_dir_entry(const void* list, int64_t index);
void nrq_fs_list_dir_free(void* list);

// Queries the process working directory as a newly allocated UTF-8 path (freed
// with nrq_fs_free_bytes). Returns 0 or a Win32 error code.
int32_t nrq_fs_current_dir(void** out_path);

// Copies `src` to `dst`. When `overwrite` is 0 an existing destination is an
// error (ERROR_FILE_EXISTS); when non-zero it is replaced. Returns 0 or a
// Win32 error code.
int32_t nrq_fs_copy_file(const char* src, const char* dst, int32_t overwrite);

// Moves or renames `src` to `dst`, with the same overwrite contract as copy.
int32_t nrq_fs_move_file(const char* src, const char* dst, int32_t overwrite);

// Opens `path` for appending (creating it when absent) and writes `len` bytes.
int32_t nrq_fs_append_bytes(const char* path, const void* data, int64_t len);

// Appends `len` bytes of UTF-8 text to `path`.
int32_t nrq_fs_append_text(const char* path, const char* text, int64_t len);

// Recursively removes directory `path` and all of its contents. Read-only
// entries are made writable for removal. Symlink/reparse directories are
// removed as links and never traversed. Returns 0 or a Win32 error code.
int32_t nrq_fs_remove_dir_all(const char* path);

#ifdef __cplusplus
}
#endif
