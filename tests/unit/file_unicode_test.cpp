#include "test_harness.h"

#include <cstring>
#include <filesystem>
#include <string>

#include "nirqoba/runtime/file.h"

using namespace std;

namespace {

string unicode_root_name() {
  return string("nrq_legacy_unicode_") + "\xE6\x97\xA5\xE6\x9C\xAC_\xCE\xB1";
}

string unicode_file_name() {
  return string("caf\xC3\xA9_") + "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.txt";
}

}  // namespace

TEST(FileUnicodeRuntimeTest, LegacyTextAndDirectoryAPIsHandleUnicodePaths) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / unicode_root_name();
  std::error_code ec;
  fs::remove_all(root, ec);
  const string root_str = root.string();

  ASSERT_EQ(nrq_file_mkdir(root_str.c_str()), int32_t{0});
  const string file = (root / unicode_file_name()).string();
  const string body = string("h\xC3\xA9llo-") + "\xF0\x9F\x9A\x80" +
                      "-" + "\xE4\xB8\x96\xE7\x95\x8C";

  ASSERT_EQ(nrq_file_write_text(file.c_str(), body.c_str()), int32_t{0});
  ASSERT_EQ(nrq_file_append_text(file.c_str(), "-tail"), int32_t{0});
  const string expected = body + "-tail";

  char* owned = nrq_file_read_text_owned(file.c_str());
  ASSERT_NE(owned, nullptr);
  ASSERT_EQ(string(owned), expected);
  nrq_file_text_release(owned);

  ASSERT_EQ(string(nrq_file_read_text(file.c_str())), expected);
  ASSERT_EQ(nrq_file_exists(file.c_str()), int32_t{1});
  ASSERT_EQ(nrq_file_size(file.c_str()), static_cast<int64_t>(expected.size()));
  ASSERT_TRUE(nrq_file_modified_time(file.c_str()) > 0);

  ASSERT_EQ(nrq_file_list_count(root_str.c_str()), int32_t{1});
  char* name = nrq_file_list_name(root_str.c_str(), 0);
  ASSERT_NE(name, nullptr);
  ASSERT_EQ(string(name), unicode_file_name());
  nrq_file_text_release(name);

  const string renamed = (root / "renamed_unicode.txt").string();
  ASSERT_EQ(nrq_file_rename(file.c_str(), renamed.c_str()), int32_t{0});
  ASSERT_EQ(nrq_file_exists(file.c_str()), int32_t{0});
  ASSERT_EQ(nrq_file_exists(renamed.c_str()), int32_t{1});

  void* handle = nrq_file_open_handle(renamed.c_str(), 0);
  ASSERT_NE(handle, nullptr);
  char buffer[128] = {};
  const int64_t read =
      nrq_file_read_handle(handle, buffer, sizeof(buffer) - 1);
  ASSERT_EQ(read, static_cast<int64_t>(expected.size()));
  ASSERT_EQ(string(buffer), expected);
  ASSERT_EQ(nrq_file_close_handle(handle), int32_t{0});

  ASSERT_EQ(nrq_file_remove(renamed.c_str()), int32_t{0});
  ASSERT_EQ(nrq_file_remove(root_str.c_str()), int32_t{0});
  fs::remove_all(root, ec);
}
