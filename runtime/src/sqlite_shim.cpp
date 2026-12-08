// runtime/src/sqlite_shim.cpp
// Opt-in C ABI shim over vendored SQLite 3 amalgamation (`nirqoba_sqlite`).
// Uses pure CRT allocation so consumers never depend on C++ STL (`msvcprt`).

#include "nirqoba/runtime/sqlite_shim.h"

#include "sqlite3.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

void* dup_cstr(const char* src) {
  if (src == nullptr) src = "";
  const size_t len = std::strlen(src);
  auto* copy = static_cast<char*>(std::malloc(len + 1));
  if (copy == nullptr) return nullptr;
  if (len > 0) std::memcpy(copy, src, len);
  copy[len] = '\0';
  return copy;
}

void* dup_bytes(const void* src, size_t len) {
  if (len == 0) return nullptr;
  auto* copy = static_cast<uint8_t*>(std::malloc(len));
  if (copy == nullptr) return nullptr;
  if (src != nullptr) std::memcpy(copy, src, len);
  return copy;
}

void write_err(int32_t code, const char* msg, int32_t* out_code,
               void** out_msg) {
  if (out_code != nullptr) *out_code = code;
  if (out_msg != nullptr) *out_msg = dup_cstr(msg != nullptr ? msg : "");
}

void write_db_err(sqlite3* db, int32_t rc, int32_t* out_code, void** out_msg) {
  const char* msg = (db != nullptr) ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
  write_err(rc, msg, out_code, out_msg);
}

void write_stmt_err(sqlite3_stmt* stmt, int32_t rc, int32_t* out_code,
                    void** out_msg) {
  sqlite3* db = (stmt != nullptr) ? sqlite3_db_handle(stmt) : nullptr;
  write_db_err(db, rc, out_code, out_msg);
}

}  // namespace

extern "C" {

int32_t nrq_sqlite_open(const char* path, void** out_db, int32_t* out_err_code,
                        void** out_err_msg) {
  if (out_db != nullptr) *out_db = nullptr;
  if (out_err_code != nullptr) *out_err_code = 0;
  if (out_err_msg != nullptr) *out_err_msg = nullptr;
  if (path == nullptr || out_db == nullptr) {
    write_err(SQLITE_MISUSE, "invalid null path or output pointer",
              out_err_code, out_err_msg);
    return SQLITE_MISUSE;
  }
  sqlite3* db = nullptr;
  const int rc = sqlite3_open_v2(
      path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
  if (rc != SQLITE_OK) {
    write_db_err(db, rc, out_err_code, out_err_msg);
    if (db != nullptr) sqlite3_close_v2(db);
    return rc;
  }
  *out_db = db;
  return SQLITE_OK;
}

int32_t nrq_sqlite_close(void* db) {
  if (db == nullptr) return SQLITE_OK;
  return sqlite3_close_v2(static_cast<sqlite3*>(db));
}

int32_t nrq_sqlite_exec(void* db, const char* sql, int32_t* out_err_code,
                        void** out_err_msg) {
  if (out_err_code != nullptr) *out_err_code = 0;
  if (out_err_msg != nullptr) *out_err_msg = nullptr;
  if (db == nullptr || sql == nullptr) {
    write_err(SQLITE_MISUSE, "database handle is closed or sql is null",
              out_err_code, out_err_msg);
    return SQLITE_MISUSE;
  }
  char* errmsg = nullptr;
  const int rc =
      sqlite3_exec(static_cast<sqlite3*>(db), sql, nullptr, nullptr, &errmsg);
  if (rc != SQLITE_OK) {
    if (errmsg != nullptr) {
      write_err(rc, errmsg, out_err_code, out_err_msg);
      sqlite3_free(errmsg);
    } else {
      write_db_err(static_cast<sqlite3*>(db), rc, out_err_code, out_err_msg);
    }
    return rc;
  }
  return SQLITE_OK;
}

int32_t nrq_sqlite_prepare(void* db, const char* sql, void** out_stmt,
                           int32_t* out_err_code, void** out_err_msg) {
  if (out_stmt != nullptr) *out_stmt = nullptr;
  if (out_err_code != nullptr) *out_err_code = 0;
  if (out_err_msg != nullptr) *out_err_msg = nullptr;
  if (db == nullptr || sql == nullptr || out_stmt == nullptr) {
    write_err(SQLITE_MISUSE, "database handle is closed or sql is null",
              out_err_code, out_err_msg);
    return SQLITE_MISUSE;
  }
  sqlite3_stmt* stmt = nullptr;
  const int rc = sqlite3_prepare_v2(static_cast<sqlite3*>(db), sql, -1, &stmt,
                                    nullptr);
  if (rc != SQLITE_OK) {
    write_db_err(static_cast<sqlite3*>(db), rc, out_err_code, out_err_msg);
    return rc;
  }
  if (stmt == nullptr) {
    write_err(SQLITE_ERROR, "empty SQL statement", out_err_code, out_err_msg);
    return SQLITE_ERROR;
  }
  *out_stmt = stmt;
  return SQLITE_OK;
}

int32_t nrq_sqlite_finalize(void* stmt) {
  if (stmt == nullptr) return SQLITE_OK;
  return sqlite3_finalize(static_cast<sqlite3_stmt*>(stmt));
}

int32_t nrq_sqlite_step(void* stmt, int32_t* out_has_row, int32_t* out_err_code,
                        void** out_err_msg) {
  if (out_has_row != nullptr) *out_has_row = 0;
  if (out_err_code != nullptr) *out_err_code = 0;
  if (out_err_msg != nullptr) *out_err_msg = nullptr;
  if (stmt == nullptr) {
    write_err(SQLITE_MISUSE, "statement handle is finalized", out_err_code,
              out_err_msg);
    return SQLITE_MISUSE;
  }
  auto* st = static_cast<sqlite3_stmt*>(stmt);
  const int rc = sqlite3_step(st);
  if (rc == SQLITE_ROW) {
    if (out_has_row != nullptr) *out_has_row = 1;
    return SQLITE_OK;
  }
  if (rc == SQLITE_DONE) {
    if (out_has_row != nullptr) *out_has_row = 0;
    return SQLITE_OK;
  }
  write_stmt_err(st, rc, out_err_code, out_err_msg);
  return rc;
}

int32_t nrq_sqlite_reset(void* stmt, int32_t* out_err_code,
                         void** out_err_msg) {
  if (out_err_code != nullptr) *out_err_code = 0;
  if (out_err_msg != nullptr) *out_err_msg = nullptr;
  if (stmt == nullptr) {
    write_err(SQLITE_MISUSE, "statement handle is finalized", out_err_code,
              out_err_msg);
    return SQLITE_MISUSE;
  }
  auto* st = static_cast<sqlite3_stmt*>(stmt);
  const int rc = sqlite3_reset(st);
  if (rc != SQLITE_OK) {
    write_stmt_err(st, rc, out_err_code, out_err_msg);
  }
  return rc;
}

int32_t nrq_sqlite_clear_bindings(void* stmt, int32_t* out_err_code,
                                  void** out_err_msg) {
  if (out_err_code != nullptr) *out_err_code = 0;
  if (out_err_msg != nullptr) *out_err_msg = nullptr;
  if (stmt == nullptr) {
    write_err(SQLITE_MISUSE, "statement handle is finalized", out_err_code,
              out_err_msg);
    return SQLITE_MISUSE;
  }
  auto* st = static_cast<sqlite3_stmt*>(stmt);
  const int rc = sqlite3_clear_bindings(st);
  if (rc != SQLITE_OK) {
    write_stmt_err(st, rc, out_err_code, out_err_msg);
  }
  return rc;
}

int64_t nrq_sqlite_last_insert_rowid(void* db) {
  if (db == nullptr) return 0;
  return static_cast<int64_t>(
      sqlite3_last_insert_rowid(static_cast<sqlite3*>(db)));
}

int32_t nrq_sqlite_changes(void* db) {
  if (db == nullptr) return 0;
  return static_cast<int32_t>(sqlite3_changes(static_cast<sqlite3*>(db)));
}

}  // extern "C"
