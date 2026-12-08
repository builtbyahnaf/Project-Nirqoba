#include "test_harness.h"

#include <cstring>
#include <string>

#include "nirqoba/runtime/sqlite_shim.h"

using namespace std;

TEST(SqliteShimTest, MemoryDbTransientBindFts5AndJson1Work) {
  void* db = nullptr;
  int32_t err_code = 0;
  void* err_msg = nullptr;
  ASSERT_EQ(nrq_sqlite_open(":memory:", &db, &err_code, &err_msg), int32_t{0});
  ASSERT_NE(db, nullptr);
  nrq_sqlite_free(err_msg);

  ASSERT_EQ(nrq_sqlite_exec(
                db,
                "CREATE TABLE items(id INTEGER PRIMARY KEY, name TEXT, "
                "score REAL, payload BLOB, note TEXT);",
                &err_code, &err_msg),
            int32_t{0});
  nrq_sqlite_free(err_msg);

  void* ins = nullptr;
  ASSERT_EQ(nrq_sqlite_prepare(
                db, "INSERT INTO items(name, score, payload, note) VALUES(?1,?2,?3,?4);",
                &ins, &err_code, &err_msg),
            int32_t{0});
  ASSERT_NE(ins, nullptr);

  // Verify SQLITE_TRANSIENT copies caller text/blob immediately before buffer overwrite.
  char mutable_text[] = "transient-ok";
  uint8_t mutable_blob[4] = {0xDE, 0xAD, 0xBE, 0xEF};
  ASSERT_EQ(nrq_sqlite_bind_text_copy(ins, 1, mutable_text, -1, &err_code, &err_msg), int32_t{0});
  ASSERT_EQ(nrq_sqlite_bind_double(ins, 2, 98.5, &err_code, &err_msg), int32_t{0});
  ASSERT_EQ(nrq_sqlite_bind_blob_copy(ins, 3, mutable_blob, 4, &err_code, &err_msg), int32_t{0});
  ASSERT_EQ(nrq_sqlite_bind_null(ins, 4, &err_code, &err_msg), int32_t{0});
  std::memset(mutable_text, 'X', sizeof(mutable_text) - 1);
  std::memset(mutable_blob, 0, sizeof(mutable_blob));

  int32_t has_row = 0;
  ASSERT_EQ(nrq_sqlite_step(ins, &has_row, &err_code, &err_msg), int32_t{0});
  ASSERT_EQ(has_row, int32_t{0});
  ASSERT_EQ(nrq_sqlite_last_insert_rowid(db), int64_t{1});
  ASSERT_EQ(nrq_sqlite_changes(db), int32_t{1});
  nrq_sqlite_finalize(ins);

  void* sel = nullptr;
  ASSERT_EQ(nrq_sqlite_prepare(
                db, "SELECT id, name, score, payload, note FROM items;", &sel,
                &err_code, &err_msg),
            int32_t{0});
  ASSERT_EQ(nrq_sqlite_step(sel, &has_row, &err_code, &err_msg), int32_t{0});
  ASSERT_EQ(has_row, int32_t{1});
  ASSERT_EQ(nrq_sqlite_col_count(sel), int32_t{5});
  ASSERT_EQ(nrq_sqlite_col_int64(sel, 0), int64_t{1});

  void* text_copy = nullptr;
  ASSERT_EQ(nrq_sqlite_col_text_copy(sel, 1, &text_copy), int32_t{0});
  ASSERT_EQ(string(nrq_sqlite_cstr_view(text_copy)), string("transient-ok"));
  nrq_sqlite_free(text_copy);

  void* blob_copy = nullptr;
  int64_t blob_len = 0;
  ASSERT_EQ(nrq_sqlite_col_blob_copy(sel, 3, &blob_copy, &blob_len), int32_t{0});
  ASSERT_EQ(blob_len, int64_t{4});
  ASSERT_EQ(nrq_sqlite_byte_at(blob_copy, 0), uint8_t{0xDE});
  ASSERT_EQ(nrq_sqlite_byte_at(blob_copy, 3), uint8_t{0xEF});
  nrq_sqlite_free(blob_copy);

  ASSERT_EQ(nrq_sqlite_col_is_null(sel, 4), int32_t{1});
  nrq_sqlite_finalize(sel);

  // Verify FTS5 & JSON1 compiled into nirqoba_sqlite.
  ASSERT_EQ(nrq_sqlite_exec(
                db,
                "CREATE VIRTUAL TABLE docs USING fts5(body);"
                "INSERT INTO docs(body) VALUES('nirqoba persistence engine');",
                &err_code, &err_msg),
            int32_t{0});
  void* q = nullptr;
  ASSERT_EQ(nrq_sqlite_prepare(
                db,
                "SELECT json_extract('{\"v\":997}', '$.v'), count(*) FROM docs "
                "WHERE docs MATCH 'persistence';",
                &q, &err_code, &err_msg),
            int32_t{0});
  ASSERT_EQ(nrq_sqlite_step(q, &has_row, &err_code, &err_msg), int32_t{0});
  ASSERT_EQ(has_row, int32_t{1});
  ASSERT_EQ(nrq_sqlite_col_int(q, 0), int32_t{997});
  ASSERT_EQ(nrq_sqlite_col_int(q, 1), int32_t{1});
  nrq_sqlite_finalize(q);
  nrq_sqlite_close(db);
}
