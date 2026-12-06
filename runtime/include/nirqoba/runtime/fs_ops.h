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

#ifdef __cplusplus
}
#endif
