#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Lifecycle & execution (all returned error/text/blob buffers are caller-owned
// copies freed via `nrq_sqlite_free`).
int32_t nrq_sqlite_open(const char* path, void** out_db, int32_t* out_err_code,
                        void** out_err_msg);
int32_t nrq_sqlite_close(void* db);
int32_t nrq_sqlite_exec(void* db, const char* sql, int32_t* out_err_code,
                        void** out_err_msg);
int32_t nrq_sqlite_prepare(void* db, const char* sql, void** out_stmt,
                           int32_t* out_err_code, void** out_err_msg);
int32_t nrq_sqlite_finalize(void* stmt);
int32_t nrq_sqlite_step(void* stmt, int32_t* out_has_row, int32_t* out_err_code,
                        void** out_err_msg);
int32_t nrq_sqlite_reset(void* stmt, int32_t* out_err_code, void** out_err_msg);
int32_t nrq_sqlite_clear_bindings(void* stmt, int32_t* out_err_code,
                                  void** out_err_msg);
int64_t nrq_sqlite_last_insert_rowid(void* db);
int32_t nrq_sqlite_changes(void* db);

// Typed parameter bindings (1-based index). Text and blob helpers pass
// SQLITE_TRANSIENT internally so SQLite copies the payload immediately.
int32_t nrq_sqlite_bind_int(void* stmt, int32_t index, int32_t value,
                            int32_t* out_err_code, void** out_err_msg);
int32_t nrq_sqlite_bind_int64(void* stmt, int32_t index, int64_t value,
                              int32_t* out_err_code, void** out_err_msg);
int32_t nrq_sqlite_bind_double(void* stmt, int32_t index, double value,
                               int32_t* out_err_code, void** out_err_msg);
int32_t nrq_sqlite_bind_null(void* stmt, int32_t index, int32_t* out_err_code,
                             void** out_err_msg);
int32_t nrq_sqlite_bind_text_copy(void* stmt, int32_t index, const char* text,
                                  int32_t byte_len, int32_t* out_err_code,
                                  void** out_err_msg);
int32_t nrq_sqlite_bind_blob_copy(void* stmt, int32_t index, const void* data,
                                  int32_t byte_len, int32_t* out_err_code,
                                  void** out_err_msg);

// Result column inspection (0-based index). String and blob accessors copy
// SQLite's borrowed memory into heap buffers before returning.
int32_t nrq_sqlite_col_count(void* stmt);
int32_t nrq_sqlite_col_is_null(void* stmt, int32_t index);
int32_t nrq_sqlite_col_int(void* stmt, int32_t index);
int64_t nrq_sqlite_col_int64(void* stmt, int32_t index);
double nrq_sqlite_col_double(void* stmt, int32_t index);
int32_t nrq_sqlite_col_name_copy(void* stmt, int32_t index, void** out_str);
int32_t nrq_sqlite_col_text_copy(void* stmt, int32_t index, void** out_str);
int32_t nrq_sqlite_col_blob_copy(void* stmt, int32_t index, void** out_data,
                                 int64_t* out_len);

// Caller-safe buffer reading & release helpers.
const char* nrq_sqlite_cstr_view(const void* buf);
uint8_t nrq_sqlite_byte_at(const void* buf, int64_t index);
void nrq_sqlite_free(void* buf);

#ifdef __cplusplus
}
#endif
