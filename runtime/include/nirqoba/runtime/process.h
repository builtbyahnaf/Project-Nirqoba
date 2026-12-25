#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Process execution runtime behind `lib/std/process.nrqba`.
//
// Commands are built explicitly and launched with CreateProcessW; there is no
// shell in the default path. Arguments are passed as a quoted argv-style command
// line so whitespace, Unicode and shell metacharacters reach the child
// unchanged. Paths and environment names/values cross the boundary as UTF-8.
//
// Stdio modes: 0 = inherit parent stream, 1 = pipe captured in memory by the
// runtime, 2 = NUL device, 3 = spooled pipe read incrementally with
// nrq_process_read_stream (bounded memory; unread bytes spill to a temporary
// file), 4 = output file set with nrq_process_command_set_output_file.
// Stream selectors: 0 = stdin, 1 = stdout, 2 = stderr. Mode 3 is only valid
// for stdout/stderr. Mode 4 is only created by set_output_file (the file is
// created or truncated when the command is spawned). Calling set_stdio for a
// stream clears any file redirection configured for that stream.
//
// Resource limits: mode-1 captured output is capped at 16 MiB per stream, and
// mode 3 keeps at most 16 MiB of unread spool data per stream. Output beyond
// the limit is drained from the child pipe and discarded so the child cannot
// deadlock on a full pipe or exhaust parent memory/disk space without bound.
// Use nrq_process_stream_truncated to check whether bytes were discarded.

// Creates a command builder with `program` (UTF-8). Returns 0 on success,
// ERROR_INVALID_PARAMETER (87) for a null/empty program, or
// ERROR_NOT_ENOUGH_MEMORY (8). Release with nrq_process_command_free.
int32_t nrq_process_command_create(const char* program, void** out_command);
int32_t nrq_process_command_add_arg(void* command, const char* arg);
// Passing null or "" clears the working directory (inherit the parent's).
int32_t nrq_process_command_set_working_directory(void* command,
                                                  const char* directory);
// Non-zero keeps the parent environment as the base (default); zero starts
// from an empty environment. Later set_env/remove_env operations apply in call
// order on top of that base.
void nrq_process_command_set_inherit_environment(void* command, int32_t inherit);
// Validates that the name is non-empty and has no `=`; value may be empty.
int32_t nrq_process_command_set_env(void* command, const char* name,
                                    const char* value);
int32_t nrq_process_command_remove_env(void* command, const char* name);
int32_t nrq_process_command_set_stdio(void* command, int32_t stream,
                                      int32_t mode);
// Redirects a child output stream (`stream` 1 or 2) to `path` (UTF-8). The
// file is created or truncated when nrq_process_spawn opens it, before the
// child is created; a relative path resolves against the parent's current
// directory, not the configured child working directory. Empty paths and
// streams other than stdout/stderr return ERROR_INVALID_PARAMETER. Write or
// open failures are returned by nrq_process_spawn using the backend's native
// error codes mapped to the documented launch-error codes.
int32_t nrq_process_command_set_output_file(void* command, int32_t stream,
                                            const char* path);
void nrq_process_command_free(void* command);

// Launches the configured command. Returns 0 and a new Process handle, or a
// Win32 error code (for example 2 when the executable is not found, 3 for a
// missing directory, 267 for an invalid directory). Release the returned
// handle with nrq_process_free.
int32_t nrq_process_spawn(void* command, void** out_process);

// Waits for process exit, reaping the process and draining captured streams.
// Returns 0 or a Win32 error code. Safe to call repeatedly after exit.
// Waiting does not hold the internal state lock, so status, terminate and
// close from another thread proceed concurrently.
int32_t nrq_process_wait(void* process);
// Bounded variant of nrq_process_wait. `timeout_ms` < 0 waits indefinitely;
// 0 polls. On timeout returns 0 with *out_timed_out = 1 without reaping the
// still-running process. *out_timed_out is 0 when the process exited or was
// already reaped. Returns ERROR_INVALID_PARAMETER for a timeout below -1.
int32_t nrq_process_wait_timeout(void* process, int64_t timeout_ms,
                                 int32_t* out_timed_out);

// Reports whether the process is still running. If out_running is non-null it
// receives 1 while running or 0 after exit; out_code and out_abnormal are set
// only after exit (0 and 0 while running). Non-blocking. Returns 0 or a Win32
// error code.
int32_t nrq_process_status(void* process, int32_t* out_running,
                           int64_t* out_code, int32_t* out_abnormal);
int32_t nrq_process_is_running(void* process);

// Requests termination of the direct child only (TerminateProcess code 1).
// Descendants remain in the process's Job Object. If the process already
// ended, out_requested receives 0 and the call succeeds.
int32_t nrq_process_terminate(void* process, int32_t* out_requested);
// Requests termination of the whole process tree by terminating the child's
// Job Object with exit code 1. Every child is created suspended, assigned to
// a dedicated Job Object with JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE, then
// resumed, so processes it starts belong to the same job. Reaping or closing
// the Process also terminates any remaining descendants before capture
// readers are joined. out_requested receives 1 when the termination request
// was issued and 0 when the process was already reaped.
int32_t nrq_process_terminate_tree(void* process, int32_t* out_requested);

// Writes all `len` bytes to the child's stdin pipe. Fails with
// ERROR_INVALID_HANDLE (6) when stdin was not configured as a pipe. Writes
// use overlapped I/O and wait on a stop event, so close_stdin(), terminate(),
// wait(), or close() from another thread unblocks the writer with
// ERROR_BROKEN_PIPE (109) without waiting for it to finish.
int32_t nrq_process_write_stdin(void* process, const void* data, int64_t len);
// Bounded stdin write. `timeout_ms` < 0 means no timeout; 0 polls. Returns 0
// when all bytes were accepted (including when *out_timed_out is 1 after a
// timeout), or a Win32 error code such as ERROR_BROKEN_PIPE (109) when the
// child closed stdin or the pipe was stopped. *out_written receives the
// number of bytes the runtime observed as accepted before returning. On
// timeout the in-flight request is cancelled and awaited before returning;
// bytes from that cancelled request may still have reached the pipe, so
// *out_written is a lower bound in that case. *out_timed_out receives 1 only
// on timeout. The caller keeps `data` valid for the duration of the call.
int32_t nrq_process_write_stdin_timeout(void* process, const void* data,
                                        int64_t len, int64_t timeout_ms,
                                        int64_t* out_written,
                                        int32_t* out_timed_out);
// Closes the child's stdin pipe so a child reading to EOF can finish. Any
// concurrent blocked write is stopped first and fails with
// ERROR_BROKEN_PIPE. Succeeds as a no-op when no stdin pipe is open.
int32_t nrq_process_close_stdin(void* process);

// Reads up to `max_bytes` (> 0) from a stream configured with mode 3 into a
// newly allocated buffer (`out_data`, `out_len`; release with
// nrq_process_free_bytes). `stream` is 1 for stdout or 2 for stderr.
// `nonblocking` 0 waits until at least one byte is available or end of file;
// non-zero returns immediately with zero bytes when nothing is pending.
// `out_eof` is set to 1 once the reader reached end of file and every buffered
// byte has been returned. At end of file with no bytes, `out_data` is null and
// `out_len` is 0. Binary-safe: bytes are returned verbatim including NUL.
// Returns ERROR_INVALID_HANDLE when the stream was not opened in mode 3 and
// ERROR_INVALID_PARAMETER for a bad stream, size, or output pointer. Spooled
// storage is reclaimed as consumed bytes are drained and is released by
// nrq_process_close/free.
int32_t nrq_process_read_stream(void* process, int32_t stream,
                                int64_t max_bytes, int32_t nonblocking,
                                void** out_data, int64_t* out_len,
                                int32_t* out_eof);

// Sets `*out_truncated` to 1 when output on `stream` (1 = stdout, 2 = stderr)
// exceeded the runtime capture/spool limit (16 MiB per stream) and excess
// bytes were discarded, or 0 otherwise. Mode 2/3 spool write failures are
// reported as a Win32 error by nrq_process_read_stream after any buffered
// bytes are drained; they are not reported as truncation. Returns 0, or
// ERROR_INVALID_PARAMETER for a null handle/out pointer or a stream other than
// 1 or 2.
int32_t nrq_process_stream_truncated(void* process, int32_t stream,
                                     int32_t* out_truncated);

// Copies captured stdout/stderr bytes into a newly allocated buffer
// (`out_data`, `out_len`; free with nrq_process_free_bytes) or a newly
// allocated NUL-terminated UTF-8 copy (`out_str`). Can be called while the
// process is still running to snapshot output read so far, or after exit.
int32_t nrq_process_stdout_bytes(void* process, void** out_data,
                                 int64_t* out_len);
int32_t nrq_process_stderr_bytes(void* process, void** out_data,
                                 int64_t* out_len);
int32_t nrq_process_stdout_text(void* process, void** out_str);
int32_t nrq_process_stderr_text(void* process, void** out_str);
uint8_t nrq_process_byte_at(const void* data, int64_t index);
const char* nrq_process_cstr_view(const void* buf);
void nrq_process_free_bytes(void* data);

// Releases OS handles. If the process is still running it is terminated and
// reaped first. Captured output and the exit status remain queryable until
// nrq_process_free. Idempotent; returns 0 or a Win32 error code.
int32_t nrq_process_close(void* process);
// Releases all resources (closing first if needed) and deletes the handle.
void nrq_process_free(void* process);

// Queries the current executable image path as allocated UTF-8
// (nrq_process_free_bytes). Returns 0 or a Win32 error code.
int32_t nrq_process_current_executable(void** out_path);
// Allocates a UTF-8 human-readable message for a Win32 code
// (nrq_process_free_bytes). Returns 0 or ERROR_NOT_ENOUGH_MEMORY.
int32_t nrq_process_error_message(int32_t code, void** out_str);

#ifdef __cplusplus
}
#endif
