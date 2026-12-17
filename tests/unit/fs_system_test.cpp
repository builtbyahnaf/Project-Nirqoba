#include "test_harness.h"

#include <windows.h>

#include <cstring>
#include <filesystem>
#include <string>

#include "nirqoba/runtime/fs_ops.h"

using namespace std;

namespace {

string unicode_dir_name() {
  return string("nrq_unicode_") + "\xE6\x97\xA5\xE6\x9C\xAC_\xCE\xB1\xCE\xB2\xCE\xB3";
}

string entry_at(const void* list, int64_t index) {
  const char* value = nrq_fs_list_dir_entry(list, index);
  return value != nullptr ? string(value) : string();
}

}  // namespace

TEST(FsSystemRuntimeTest, UnicodePathsRoundTripFilesAndListings) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / unicode_dir_name();
  const string root_str = root.string();
  std::error_code ec;
  fs::remove_all(root, ec);

  ASSERT_EQ(nrq_fs_create_dir(root_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_is_dir(root_str.c_str()), int32_t{1});

  const fs::path first = root / "caf\xC3\xA9.txt";
  const fs::path second = root / "\xE6\x96\x87\xE4\xBB\xB6.txt";
  const string first_str = first.string();
  const string second_str = second.string();

  const char* payload = "unicode-content-\xCE\xB1";
  ASSERT_EQ(nrq_fs_write_bytes(first_str.c_str(), payload,
                               static_cast<int64_t>(strlen(payload))),
            int32_t{0});
  ASSERT_EQ(nrq_fs_is_file(first_str.c_str()), int32_t{1});
  ASSERT_EQ(nrq_fs_exists(second_str.c_str()), int32_t{0});

  ASSERT_EQ(nrq_fs_rename(first_str.c_str(), second_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(first_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(second_str.c_str()), int32_t{1});

  void* text = nullptr;
  ASSERT_EQ(nrq_fs_read_text_copy(second_str.c_str(), &text), int32_t{0});
  ASSERT_NE(text, nullptr);
  ASSERT_EQ(string(nrq_fs_cstr_view(text)), string(payload));
  nrq_fs_free_bytes(text);

  void* list = nullptr;
  int64_t count = 0;
  ASSERT_EQ(nrq_fs_list_dir_open(root_str.c_str(), &list, &count), int32_t{0});
  ASSERT_EQ(count, int64_t{1});
  ASSERT_EQ(entry_at(list, 0), second.filename().string());
  nrq_fs_list_dir_free(list);

  ASSERT_EQ(nrq_fs_remove_file(second_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_remove_dir(root_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(root_str.c_str()), int32_t{0});
}

TEST(FsSystemRuntimeTest, DirectoryListingIsSortedDeterministically) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_sorted_listing";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});

  for (const char* name : {"charlie.txt", "alpha.txt", "bravo.txt"}) {
    const fs::path file = root / name;
    const string path_str = file.string();
    ASSERT_EQ(nrq_fs_write_bytes(path_str.c_str(), "x", 1), int32_t{0});
  }

  void* list = nullptr;
  int64_t count = 0;
  ASSERT_EQ(nrq_fs_list_dir_open(root.string().c_str(), &list, &count),
            int32_t{0});
  ASSERT_EQ(count, int64_t{3});
  ASSERT_EQ(entry_at(list, 0), string("alpha.txt"));
  ASSERT_EQ(entry_at(list, 1), string("bravo.txt"));
  ASSERT_EQ(entry_at(list, 2), string("charlie.txt"));
  nrq_fs_list_dir_free(list);

  std::filesystem::remove_all(root, ec);
}

TEST(FsSystemRuntimeTest, NestedDirectoryCreationAcceptsExistingLevels) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_nested_create";
  std::error_code ec;
  fs::remove_all(root, ec);

  const fs::path deep = root / "one" / "two" / "three";
  const string deep_str = deep.string();
  ASSERT_EQ(nrq_fs_create_dir_all(deep_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_is_dir(deep_str.c_str()), int32_t{1});
  ASSERT_EQ(nrq_fs_create_dir_all(deep_str.c_str()), int32_t{0});

  const fs::path file = deep / "leaf.txt";
  ASSERT_EQ(nrq_fs_write_bytes(file.string().c_str(), "z", 1), int32_t{0});
  ASSERT_NE(nrq_fs_create_dir_all(file.string().c_str()), int32_t{0});

  std::filesystem::remove_all(root, ec);
}

TEST(FsSystemRuntimeTest, CurrentDirectoryQueryReturnsExistingDirectory) {
  void* raw = nullptr;
  ASSERT_EQ(nrq_fs_current_dir(&raw), int32_t{0});
  ASSERT_NE(raw, nullptr);
  const string current = nrq_fs_cstr_view(raw);
  ASSERT_TRUE(!current.empty());
  ASSERT_EQ(nrq_fs_is_dir(current.c_str()), int32_t{1});
  const string expected = std::filesystem::current_path().string();
  ASSERT_EQ(current, expected);
  nrq_fs_free_bytes(raw);
}
