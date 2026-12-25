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

// Atomically replaces `path` with `len` bytes from `data`: the bytes are
// written to a temporary file in the destination directory, flushed to
// storage, and renamed over the destination. On failure the destination is
// left unchanged where the platform permits and the temporary file is removed.
// Returns 0 on success or a non-zero error code.
int32_t nrq_fs_write_atomic(const char* path, const void* data, int64_t len);

// Returns 1 if `path` exists and can be opened for reading, 0 otherwise.
int32_t nrq_fs_exists(const char* path);

// Resolves both paths through the operating system (following links and
// normalising aliases) and compares the opened file identities. Sets
// `*out_same` to 1 when both names refer to the same existing file. Returns 0
// on a successful comparison or a non-zero Win32 error code when either path
// cannot be opened or inspected; `*out_same` stays 0 on failure.
int32_t nrq_fs_same_file(const char* first, const char* second,
                         int32_t* out_same);

// Queries the number of hard links naming the existing file at `path` (a
// regular file with no other links answers 1). Sets `*out_links` to 0 on
// failure. Returns 0 or a non-zero Win32 error code. Callers can use this
// before replacing a file in place to avoid mutating another hard-link name.
int32_t nrq_fs_link_count(const char* path, int64_t* out_links);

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

// Retrieves metadata for `path`. Any output pointer may be null. Attribute
// bits are portable: 1 read-only, 2 hidden, 4 system, 8 directory, 16 archive,
// 32 reparse point (symlink or junction). Timestamps are Unix milliseconds.
// Directories report size 0. Returns 0 or a Win32 error code.
int32_t nrq_fs_stats(const char* path, int64_t* out_size,
                     int64_t* out_modified_ms, int64_t* out_created_ms,
                     int32_t* out_attributes);

// Retrieves only the last-write time of `path` in Unix milliseconds.
int32_t nrq_fs_modified_time(const char* path, int64_t* out_ms);

// Sets or clears the read-only attribute of `path`.
int32_t nrq_fs_set_readonly(const char* path, int32_t readonly);

// Allocates a UTF-8 human-readable message for a Win32 error code into
// `out_str` (freed with nrq_fs_free_bytes). Returns 0 or ERROR_NOT_ENOUGH_MEMORY.
int32_t nrq_fs_error_message(int32_t code, void** out_str);

// Retrieves the system temporary directory as a UTF-8 path without a trailing
// separator (freed with nrq_fs_free_bytes).
int32_t nrq_fs_temp_dir(void** out_path);

// Creates a uniquely named empty file in the system temporary directory.
// `prefix` and `suffix` may be empty and must not contain path separators or
// reserved filename characters. The new path is returned in `out_path` (freed
// with nrq_fs_free_bytes). Returns 0, ERROR_INVALID_PARAMETER or a Win32 error.
int32_t nrq_fs_create_temp_file(const char* prefix, const char* suffix,
                                void** out_path);

// Creates a uniquely named directory in the system temporary directory with
// the same naming rules as nrq_fs_create_temp_file.
int32_t nrq_fs_create_temp_dir(const char* prefix, void** out_path);

// Streaming file handles. Open mode is a bit mask:
//   1 READ, 2 WRITE, 4 APPEND, 8 CREATE, 16 TRUNCATE, 32 EXCLUSIVE,
//   64 SECURE.
// At least READ, WRITE or APPEND is required. EXCLUSIVE requires CREATE and
// fails with ERROR_FILE_EXISTS when the path already exists. CREATE without
// TRUNCATE opens an existing file without discarding its contents; TRUNCATE
// requires WRITE or APPEND. APPEND positions writes at the current end of file
// even after a seek. SECURE anchors the open to validated non-reparse ancestor
// directories and rejects a reparse-point target; platforms without that model
// ignore the bit. Returns 0 or a Win32 error code.
int32_t nrq_fs_open(const char* path, int32_t mode, void** out_file);

// Reads up to min(max_bytes, 2^31-1) bytes from the current position into a
// newly allocated buffer (`out_data`, freed with nrq_fs_free_bytes). `out_len`
// is 0 at end of file, where `out_data` stays null. Returns 0 or a Win32 error.
int32_t nrq_fs_file_read_chunk(void* file, int64_t max_bytes, void** out_data,
                               int64_t* out_len);

// Writes all `len` bytes at the current position (or at the end when opened
// with APPEND). Returns 0 or a Win32 error; a failed write may be partial.
int32_t nrq_fs_file_write(void* file, const void* data, int64_t len);

// Moves the file pointer. Origin: 0 begin, 1 current, 2 end. Returns the new
// absolute offset in `out_pos` (which may be null).
int32_t nrq_fs_file_seek(void* file, int64_t offset, int32_t origin,
                         int64_t* out_pos);

// Retrieves the current absolute file offset.
int32_t nrq_fs_file_tell(void* file, int64_t* out_pos);

// Retrieves the current byte size of an open file.
int32_t nrq_fs_file_size(void* file, int64_t* out_size);

// Flushes buffered OS data to the underlying device.
int32_t nrq_fs_file_flush(void* file);

// Compares the operating-system identity of two open handles. Sets `*out_same`
// to 1 when both handles refer to the same file. Returns 0 on success or a
// non-zero error code when an argument is null or an identity query fails.
int32_t nrq_fs_file_same(void* first, void* second, int32_t* out_same);

// Resizes an open writable file to exactly `size` bytes without changing the
// current file offset. A negative size or read-only handle is rejected.
int32_t nrq_fs_file_truncate(void* file, int64_t size);

// Acquires an advisory whole-file lock on an open handle. `exclusive` selects
// an exclusive lock (nonzero) or a shared lock (zero). Blocks until the lock
// is granted. Shared locks require a readable handle and exclusive locks
// require a writable handle. Locking an already-locked handle is an error.
int32_t nrq_fs_file_lock(void* file, int32_t exclusive);

// Attempts to acquire an advisory whole-file lock without blocking. Sets
// `*out_acquired` to 1 when the lock was granted and 0 when another handle
// holds a conflicting lock; returns 0 in both cases. Other validation and I/O
// failures return a non-zero error code and leave `*out_acquired` at 0.
int32_t nrq_fs_file_try_lock(void* file, int32_t exclusive,
                             int32_t* out_acquired);

// Releases an advisory lock previously acquired on `file`. Unlocking a handle
// that holds no lock is harmless and succeeds.
int32_t nrq_fs_file_unlock(void* file);

// Closes and frees a handle returned by nrq_fs_open. The pointer is invalid
// after this call, whether it succeeds or fails. Returns 0 or a Win32 error.
int32_t nrq_fs_file_close(void* file);

#ifdef __cplusplus
}
#endif
