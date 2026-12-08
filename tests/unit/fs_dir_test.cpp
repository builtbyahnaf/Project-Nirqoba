#include "test_harness.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "nirqoba/runtime/fs_ops.h"

using namespace std;

TEST(FsDirRuntimeTest, CreateListRenameAndRemoveDirectoriesAndFiles) {
  namespace fs = std::filesystem;
  const fs::path root =
      fs::temp_directory_path() / "nirqoba_unit_fs_dir_test";
  std::error_code ec;
  fs::remove_all(root, ec);

  const fs::path nested = root / "alpha" / "beta";
  const string nested_str = nested.string();
  ASSERT_EQ(nrq_fs_create_dir_all(nested_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_is_dir(nested_str.c_str()), int32_t{1});
  ASSERT_EQ(nrq_fs_is_file(nested_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(nested_str.c_str()), int32_t{1});

  const fs::path file_a = nested / "one.txt";
  const fs::path file_b = nested / "two.txt";
  const char* payload = "hello-fs-0997";
  ASSERT_EQ(nrq_fs_write_bytes(file_a.string().c_str(), payload,
                               static_cast<int64_t>(std::strlen(payload))),
            int32_t{0});
  ASSERT_EQ(nrq_fs_is_file(file_a.string().c_str()), int32_t{1});
  ASSERT_EQ(nrq_fs_is_dir(file_a.string().c_str()), int32_t{0});

  void* text_buf = nullptr;
  ASSERT_EQ(nrq_fs_read_text_copy(file_a.string().c_str(), &text_buf),
            int32_t{0});
  ASSERT_NE(text_buf, nullptr);
  ASSERT_EQ(string(nrq_fs_cstr_view(text_buf)), string("hello-fs-0997"));
  nrq_fs_free_bytes(text_buf);

  ASSERT_EQ(nrq_fs_rename(file_a.string().c_str(), file_b.string().c_str()),
            int32_t{0});
  ASSERT_EQ(nrq_fs_exists(file_a.string().c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_is_file(file_b.string().c_str()), int32_t{1});

  void* dir_list = nullptr;
  int64_t count = 0;
  ASSERT_EQ(nrq_fs_list_dir_open(nested_str.c_str(), &dir_list, &count),
            int32_t{0});
  ASSERT_EQ(count, int64_t{1});
  ASSERT_EQ(string(nrq_fs_list_dir_entry(dir_list, 0)), string("two.txt"));
  nrq_fs_list_dir_free(dir_list);

  ASSERT_EQ(nrq_fs_remove_file(file_b.string().c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_remove_dir(nested_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_remove_dir((root / "alpha").string().c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_remove_dir(root.string().c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(root.string().c_str()), int32_t{0});
}
