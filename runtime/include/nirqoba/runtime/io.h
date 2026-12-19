// runtime/include/nirqoba/runtime/io.h
// C ABI I/O functions exposed by the Nirqoba runtime.
//
// These declarations are the ABI boundary established in Phase 1 & 2.
// The compiler emits calls to these symbols; the runtime library provides
// the definitions. Nothing above this boundary may assume how the
// implementations work (WriteFile, stdio, etc.).
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Writes `byte_len` bytes from `utf8` followed by a newline ('\n') to stdout.
int32_t nrq_print_string(const char* utf8, size_t byte_len);

// Writes a NUL-terminated UTF-8 string followed by a newline to stdout.
// Used when printing a `string` value (for example one returned by
// `file.read_text`), where the length is not known statically.
int32_t nrq_print_cstr(const char* utf8);

// Scalar printing helpers (Phase 2): format value followed by '\n' to stdout.
int32_t nrq_print_int(int64_t val);
int32_t nrq_print_uint(uint64_t val);
// Prints a pointer's address, or NULL for a null pointer; never dereferences.
int32_t nrq_print_pointer(const void* value);
int32_t nrq_print_f64(double val);
int32_t nrq_print_f32(float val);
int32_t nrq_print_bool(int32_t val);
int32_t nrq_print_char(uint32_t code_point);

// Console input (Phase 4): reads up to max_bytes-1 bytes from stdin into out_buf,
// strips trailing '\r' and '\n', and writes the byte count to *out_bytes_read.
// Returns 0 on success or a Win32 error code on failure.
int32_t nrq_read_line(char* out_buf, size_t max_bytes, size_t* out_bytes_read);

// Writes exactly `len` bytes of `data` to the standard output or standard
// error stream. These bytes are written verbatim: there is no newline, prefix,
// shell interpretation or text encoding conversion. An empty write (`len == 0`)
// succeeds as a no-op even when the standard handle is invalid. Returns 0 only
// when every byte was written; otherwise returns the platform error code.
// The implementation is unbuffered (each byte reaches the OS write call before
// returning) and serializes calls per stream so one call's bytes are not
// interleaved with another call's bytes. Order between concurrent calls is
// unspecified.
int32_t nrq_io_write_stdout(const char* data, int64_t len);
int32_t nrq_io_write_stderr(const char* data, int64_t len);

// Reads one line from stdin into a newly allocated owned text buffer, stripping
// the trailing newline, and writes `prompt` to stdout first when it is non-null.
// At end of input the result is the empty string; the buffer is released by the
// same `nrq_file_text_release` every owned string uses.
char* nrq_input_line(const char* prompt);

// Initialises the Nirqoba runtime.
void nrq_runtime_init(void);

// Shuts down the Nirqoba runtime.
void nrq_runtime_shutdown(void);
// Best-effort termination cleanup used by system.exit. Unlike normal shutdown,
// it never waits for a registry or operation lock held by another thread.
void nrq_runtime_shutdown_for_exit(void);

#ifdef __cplusplus
}
#endif
