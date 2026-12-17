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

TEST(FsSystemRuntimeTest, CopyAndMoveHonorOverwritePolicies) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_copy_move";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});

  const fs::path src = root / "src.txt";
  const fs::path dst = root / "dst.txt";
  const string src_str = src.string();
  const string dst_str = dst.string();
  ASSERT_EQ(nrq_fs_write_bytes(src_str.c_str(), "source", 6), int32_t{0});

  ASSERT_EQ(nrq_fs_copy_file(src_str.c_str(), dst_str.c_str(), 0), int32_t{0});
  void* text = nullptr;
  ASSERT_EQ(nrq_fs_read_text_copy(dst_str.c_str(), &text), int32_t{0});
  ASSERT_EQ(string(nrq_fs_cstr_view(text)), string("source"));
  nrq_fs_free_bytes(text);

  ASSERT_EQ(nrq_fs_write_bytes(dst_str.c_str(), "existing", 8), int32_t{0});
  ASSERT_NE(nrq_fs_copy_file(src_str.c_str(), dst_str.c_str(), 0), int32_t{0});
  text = nullptr;
  ASSERT_EQ(nrq_fs_read_text_copy(dst_str.c_str(), &text), int32_t{0});
  ASSERT_EQ(string(nrq_fs_cstr_view(text)), string("existing"));
  nrq_fs_free_bytes(text);

  ASSERT_EQ(nrq_fs_copy_file(src_str.c_str(), dst_str.c_str(), 1), int32_t{0});
  text = nullptr;
  ASSERT_EQ(nrq_fs_read_text_copy(dst_str.c_str(), &text), int32_t{0});
  ASSERT_EQ(string(nrq_fs_cstr_view(text)), string("source"));
  nrq_fs_free_bytes(text);

  ASSERT_NE(nrq_fs_move_file(src_str.c_str(), dst_str.c_str(), 0), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(src_str.c_str()), int32_t{1});
  ASSERT_EQ(nrq_fs_move_file(src_str.c_str(), dst_str.c_str(), 1), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(src_str.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_is_file(dst_str.c_str()), int32_t{1});

  ASSERT_NE(nrq_fs_copy_file(src_str.c_str(), dst_str.c_str(), 1), int32_t{0});
  fs::remove_all(root, ec);
}

TEST(FsSystemRuntimeTest, AppendTextAndBytesExtendAnExistingFile) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_append_test";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "log.txt").string();

  ASSERT_EQ(nrq_fs_write_bytes(path.c_str(), "head", 4), int32_t{0});
  ASSERT_EQ(nrq_fs_append_text(path.c_str(), "-tail", 5), int32_t{0});
  const uint8_t extra[3] = {0x00, 0x2D, 0xFF};
  ASSERT_EQ(nrq_fs_append_bytes(path.c_str(), extra, 3), int32_t{0});

  int64_t size = 0;
  ASSERT_EQ(nrq_fs_byte_size(path.c_str(), &size), int32_t{0});
  ASSERT_EQ(size, int64_t{12});
  void* raw = nullptr;
  int64_t len = 0;
  ASSERT_EQ(nrq_fs_read_bytes(path.c_str(), &raw, &len), int32_t{0});
  ASSERT_EQ(len, int64_t{12});
  ASSERT_EQ(nrq_fs_byte_at(raw, 0), uint8_t{'h'});
  ASSERT_EQ(nrq_fs_byte_at(raw, 4), uint8_t{'-'});
  ASSERT_EQ(nrq_fs_byte_at(raw, 9), uint8_t{0x00});
  ASSERT_EQ(nrq_fs_byte_at(raw, 11), uint8_t{0xFF});
  nrq_fs_free_bytes(raw);

  const string created = (root / "created.txt").string();
  ASSERT_EQ(nrq_fs_append_text(created.c_str(), "new", 3), int32_t{0});
  raw = nullptr;
  ASSERT_EQ(nrq_fs_read_bytes(created.c_str(), &raw, &len), int32_t{0});
  ASSERT_EQ(len, int64_t{3});
  ASSERT_EQ(nrq_fs_byte_at(raw, 1), uint8_t{'e'});
  nrq_fs_free_bytes(raw);

  fs::remove_all(root, ec);
}

TEST(FsSystemRuntimeTest, RecursiveRemovalDeletesReadOnlyAndNestedEntries) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_remove_tree";
  std::error_code ec;
  fs::remove_all(root, ec);
  const fs::path deep = root / "a" / "b";
  ASSERT_EQ(nrq_fs_create_dir_all(deep.string().c_str()), int32_t{0});

  const fs::path read_only = deep / "locked.txt";
  ASSERT_EQ(nrq_fs_write_bytes(read_only.string().c_str(), "x", 1), int32_t{0});
  SetFileAttributesW(read_only.wstring().c_str(),
                     FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_NORMAL);

  const fs::path plain = root / "plain.txt";
  ASSERT_EQ(nrq_fs_write_bytes(plain.string().c_str(), "y", 1), int32_t{0});

  ASSERT_EQ(nrq_fs_remove_dir_all(root.string().c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(root.string().c_str()), int32_t{0});
  ASSERT_NE(nrq_fs_remove_dir_all(root.string().c_str()), int32_t{0});

  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const fs::path file = root / "only.txt";
  ASSERT_EQ(nrq_fs_write_bytes(file.string().c_str(), "z", 1), int32_t{0});
  ASSERT_EQ(nrq_fs_remove_dir_all(file.string().c_str()),
            static_cast<int32_t>(ERROR_DIRECTORY));
  ASSERT_EQ(nrq_fs_exists(file.string().c_str()), int32_t{1});
  fs::remove_all(root, ec);
}

TEST(FsSystemRuntimeTest, MetadataReportsSizeTimesTypesAndReadOnlyState) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_metadata";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "data.bin").string();
  ASSERT_EQ(nrq_fs_write_bytes(path.c_str(), "abc", 3), int32_t{0});

  int64_t size = -1;
  int64_t modified = -1;
  int64_t created = -1;
  int32_t attrs = -1;
  ASSERT_EQ(nrq_fs_stats(path.c_str(), &size, &modified, &created, &attrs),
            int32_t{0});
  ASSERT_EQ(size, int64_t{3});
  ASSERT_TRUE(modified > 0);
  ASSERT_TRUE(created > 0);
  ASSERT_EQ(attrs & 8, int32_t{0});
  ASSERT_EQ(attrs & 1, int32_t{0});

  int64_t stamp = 0;
  ASSERT_EQ(nrq_fs_modified_time(path.c_str(), &stamp), int32_t{0});
  ASSERT_EQ(stamp, modified);

  int64_t dir_size = -1;
  int32_t dir_attrs = 0;
  ASSERT_EQ(nrq_fs_stats(root.string().c_str(), &dir_size, nullptr, nullptr,
                         &dir_attrs),
            int32_t{0});
  ASSERT_EQ(dir_size, int64_t{0});
  ASSERT_TRUE((dir_attrs & 8) != 0);
  ASSERT_EQ(attrs & 32, int32_t{0});

  ASSERT_EQ(nrq_fs_set_readonly(path.c_str(), 1), int32_t{0});
  ASSERT_EQ(nrq_fs_stats(path.c_str(), nullptr, nullptr, nullptr, &attrs),
            int32_t{0});
  ASSERT_TRUE((attrs & 1) != 0);
  ASSERT_NE(nrq_fs_remove_file(path.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(path.c_str()), int32_t{1});
  ASSERT_EQ(nrq_fs_set_readonly(path.c_str(), 0), int32_t{0});
  ASSERT_EQ(nrq_fs_stats(path.c_str(), nullptr, nullptr, nullptr, &attrs),
            int32_t{0});
  ASSERT_EQ(attrs & 1, int32_t{0});
  ASSERT_EQ(nrq_fs_remove_file(path.c_str()), int32_t{0});

  ASSERT_NE(nrq_fs_stats(path.c_str(), &size, nullptr, nullptr, nullptr),
            int32_t{0});
  ASSERT_NE(nrq_fs_modified_time(path.c_str(), &stamp), int32_t{0});
  ASSERT_NE(nrq_fs_set_readonly(path.c_str(), 1), int32_t{0});
  fs::remove_all(root, ec);
}

TEST(FsSystemRuntimeTest, ErrorMessagesAreHumanReadable) {
  void* raw = nullptr;
  ASSERT_EQ(nrq_fs_error_message(0, &raw), int32_t{0});
  ASSERT_NE(raw, nullptr);
  const string success = nrq_fs_cstr_view(raw);
  ASSERT_EQ(success, string("Success"));
  nrq_fs_free_bytes(raw);

  raw = nullptr;
  ASSERT_EQ(nrq_fs_error_message(2, &raw), int32_t{0});
  ASSERT_NE(raw, nullptr);
  const string missing = nrq_fs_cstr_view(raw);
  ASSERT_TRUE(!missing.empty());
  ASSERT_NE(missing, success);
  nrq_fs_free_bytes(raw);

  ASSERT_EQ(nrq_fs_error_message(2, nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
}

TEST(FsSystemRuntimeTest, TemporaryFilesAndDirectoriesAreUniqueAndClean) {
  namespace fs = std::filesystem;
  void* root_raw = nullptr;
  ASSERT_EQ(nrq_fs_temp_dir(&root_raw), int32_t{0});
  ASSERT_NE(root_raw, nullptr);
  const string temp_root = nrq_fs_cstr_view(root_raw);
  nrq_fs_free_bytes(root_raw);
  ASSERT_EQ(nrq_fs_is_dir(temp_root.c_str()), int32_t{1});
  ASSERT_TRUE(temp_root.back() != '\\');

  void* first_raw = nullptr;
  void* second_raw = nullptr;
  ASSERT_EQ(nrq_fs_create_temp_file("nrqtest-", ".tmp", &first_raw),
            int32_t{0});
  ASSERT_EQ(nrq_fs_create_temp_file("nrqtest-", ".tmp", &second_raw),
            int32_t{0});
  ASSERT_NE(first_raw, nullptr);
  ASSERT_NE(second_raw, nullptr);
  const string first = nrq_fs_cstr_view(first_raw);
  const string second = nrq_fs_cstr_view(second_raw);
  ASSERT_NE(first, second);
  ASSERT_EQ(nrq_fs_is_file(first.c_str()), int32_t{1});
  ASSERT_EQ(nrq_fs_is_file(second.c_str()), int32_t{1});
  ASSERT_TRUE(first.rfind(temp_root, 0) == 0);
  int64_t created_size = -1;
  ASSERT_EQ(nrq_fs_byte_size(first.c_str(), &created_size), int32_t{0});
  ASSERT_EQ(created_size, int64_t{0});
  ASSERT_EQ(nrq_fs_remove_file(first.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_remove_file(second.c_str()), int32_t{0});
  nrq_fs_free_bytes(first_raw);
  nrq_fs_free_bytes(second_raw);

  void* dir_raw = nullptr;
  ASSERT_EQ(nrq_fs_create_temp_dir("nrqtestdir-", &dir_raw), int32_t{0});
  ASSERT_NE(dir_raw, nullptr);
  const string directory = nrq_fs_cstr_view(dir_raw);
  ASSERT_EQ(nrq_fs_is_dir(directory.c_str()), int32_t{1});
  const string nested = (fs::path(directory) / "nested.txt").string();
  ASSERT_EQ(nrq_fs_write_bytes(nested.c_str(), "x", 1), int32_t{0});
  ASSERT_EQ(nrq_fs_remove_dir_all(directory.c_str()), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(directory.c_str()), int32_t{0});
  nrq_fs_free_bytes(dir_raw);

  void* bad_raw = nullptr;
  ASSERT_EQ(nrq_fs_create_temp_file("bad/prefix", "", &bad_raw),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(bad_raw, nullptr);
  ASSERT_EQ(nrq_fs_create_temp_dir("bad\\prefix", &bad_raw),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_create_temp_file("ok-", "bad*suffix", &bad_raw),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
}
