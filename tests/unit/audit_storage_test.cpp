// Platform audit storage primitive tests (S5): exclusive append, atomic
// replacement, truncation, removal and explicit error codes.
#include "test_harness.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "audit_storage.h"
#include "nirqoba/runtime/audit.h"

namespace {

std::atomic<int> g_storage_counter{0};

class StorageDir {
 public:
  explicit StorageDir(const char* tag) {
    const std::string name =
        std::string("nrq_audit_storage_") + tag + "_" +
        std::to_string(g_storage_counter.fetch_add(1)) + "_" +
        std::to_string(std::rand());
    path_ = std::filesystem::temp_directory_path() / name;
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
    std::filesystem::create_directories(path_, ec);
  }
  ~StorageDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  std::string file(const std::string& name) const {
    return (path_ / name).string();
  }
  std::filesystem::path path() const { return path_; }

 private:
  std::filesystem::path path_;
};

}  // namespace

TEST(AuditStorageTest, AppendWriteSyncReadAndExclusiveLock) {
  using namespace nirq::audit;
  StorageDir dir("append");
  const std::string path = dir.file("audit.log");
  void* handle = nullptr;
  ASSERT_EQ(storage::open_append(path, &handle), NRQ_AUDIT_OK);
  ASSERT_TRUE(handle != nullptr);

  const std::string first = "first-line\n";
  const std::string second = "second-line\n";
  ASSERT_EQ(storage::write_all(handle,
                               reinterpret_cast<const uint8_t*>(first.data()),
                               first.size()),
            NRQ_AUDIT_OK);
  ASSERT_EQ(storage::write_all(handle,
                               reinterpret_cast<const uint8_t*>(second.data()),
                               second.size()),
            NRQ_AUDIT_OK);
  ASSERT_EQ(storage::write_all(handle, nullptr, 0), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::sync_file(handle), NRQ_AUDIT_OK);

  // Readers may open the file while the append writer holds its share.
  std::string contents;
  ASSERT_EQ(storage::read_file(path, contents), NRQ_AUDIT_OK);
  ASSERT_EQ(contents, first + second);

  // A second writer cannot interleave records.
  void* second_handle = nullptr;
  ASSERT_EQ(storage::open_append(path, &second_handle),
            NRQ_AUDIT_ERR_LOCKED);
  ASSERT_TRUE(second_handle == nullptr);

  ASSERT_EQ(storage::close_file(handle), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::open_append(path, &second_handle), NRQ_AUDIT_OK);
  ASSERT_TRUE(second_handle != nullptr);
  ASSERT_EQ(storage::close_file(second_handle), NRQ_AUDIT_OK);

  // Invalid handles and paths fail explicitly.
  ASSERT_EQ(storage::open_append("", &handle), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::open_append(path, nullptr), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::write_all(nullptr, reinterpret_cast<const uint8_t*>("x"),
                               1),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::sync_file(nullptr), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::close_file(nullptr), NRQ_AUDIT_OK);
  std::string missing;
  ASSERT_EQ(storage::read_file(dir.file("absent.log"), missing),
            NRQ_AUDIT_ERR_STORAGE);
  ASSERT_TRUE(missing.empty());
  ASSERT_EQ(storage::read_file("", missing), NRQ_AUDIT_ERR_INVALID);
}

TEST(AuditStorageTest, AtomicWriteReplacesAndLeavesNoTemporaryFiles) {
  using namespace nirq::audit;
  StorageDir dir("atomic");
  const std::string path = dir.file("checkpoint.json");

  ASSERT_EQ(storage::atomic_write_file(path, "first", true), NRQ_AUDIT_OK);
  std::string contents;
  ASSERT_EQ(storage::read_file(path, contents), NRQ_AUDIT_OK);
  ASSERT_EQ(contents, std::string("first"));

  ASSERT_EQ(storage::atomic_write_file(path, "second-value", false),
            NRQ_AUDIT_OK);
  ASSERT_EQ(storage::read_file(path, contents), NRQ_AUDIT_OK);
  ASSERT_EQ(contents, std::string("second-value"));

  // The empty payload is valid for an atomic checkpoint/state replacement.
  ASSERT_EQ(storage::atomic_write_file(path, "", true), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::read_file(path, contents), NRQ_AUDIT_OK);
  ASSERT_TRUE(contents.empty());

  // Missing parent directory and empty path fail without creating targets.
  ASSERT_EQ(storage::atomic_write_file(dir.file("missing/target"), "x", true),
            NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(storage::atomic_write_file("", "x", true),
            NRQ_AUDIT_ERR_INVALID);

  // Only the final target remains; temporary files are renamed or removed.
  std::size_t entries = 0;
  for (const auto& entry : std::filesystem::directory_iterator(dir.path())) {
    ASSERT_EQ(entry.path().filename().string(), std::string("checkpoint.json"));
    ++entries;
  }
  ASSERT_EQ(entries, std::size_t{1});
}

TEST(AuditStorageTest, SymlinkAndDirectoryTargetsRejected) {
  using namespace nirq::audit;
  StorageDir dir("reparse");
  const std::string target = dir.file("target.log");
  ASSERT_EQ(storage::atomic_write_file(target, "target-data", true),
            NRQ_AUDIT_OK);
  const std::string link = dir.file("link.log");
  bool linked = false;
#ifdef _WIN32
  const std::string command = "cmd /d /s /c \"mklink \"" + link + "\" \"" +
                              target + "\" >nul 2>&1\"";
  linked = std::system(command.c_str()) == 0;
#else
  std::error_code link_ec;
  std::filesystem::create_symlink(target, link, link_ec);
  linked = !link_ec;
#endif
  if (linked) {
    std::string contents;
    ASSERT_EQ(storage::read_file(link, contents), NRQ_AUDIT_ERR_STORAGE);
    ASSERT_TRUE(contents.empty());
    void* handle = nullptr;
    ASSERT_EQ(storage::open_append(link, &handle), NRQ_AUDIT_ERR_STORAGE);
    ASSERT_TRUE(handle == nullptr);
    ASSERT_EQ(storage::truncate_file(link, 0), NRQ_AUDIT_ERR_STORAGE);
    ASSERT_EQ(storage::atomic_write_file(link, "redirected", true),
              NRQ_AUDIT_ERR_STORAGE);
    // Operations through the link never alter the original target.
    ASSERT_EQ(storage::read_file(target, contents), NRQ_AUDIT_OK);
    ASSERT_EQ(contents, std::string("target-data"));
    std::error_code remove_ec;
    std::filesystem::remove(link, remove_ec);
  }

  const std::string subdir = dir.file("subdir");
  std::error_code ec;
  std::filesystem::create_directories(subdir, ec);
  void* handle = nullptr;
  ASSERT_EQ(storage::open_append(subdir, &handle), NRQ_AUDIT_ERR_STORAGE);
  ASSERT_TRUE(handle == nullptr);
  std::string contents;
  ASSERT_EQ(storage::read_file(subdir, contents), NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(storage::truncate_file(subdir, 0), NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(storage::atomic_write_file(subdir, "x", true),
            NRQ_AUDIT_ERR_STORAGE);
}

TEST(AuditStorageTest, S13InvalidInputsAndMissingParentFailExplicitly) {
  using namespace nirq::audit;
  StorageDir dir("boundaries");
  std::string contents;
  void* handle = nullptr;
  ASSERT_EQ(storage::read_file("", contents), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::open_append("", &handle), NRQ_AUDIT_ERR_INVALID);
  ASSERT_TRUE(handle == nullptr);
  ASSERT_EQ(storage::atomic_write_file("", "x", true),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::truncate_file("", 0), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::rename_replace("", dir.file("x")),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_TRUE(handle == nullptr);

  const std::string missing_parent =
      (dir.path() / "absent_dir" / "file.log").string();
  ASSERT_EQ(storage::open_append(missing_parent, &handle),
            NRQ_AUDIT_ERR_STORAGE);
  ASSERT_TRUE(handle == nullptr);
  ASSERT_EQ(storage::atomic_write_file(missing_parent, "x", true),
            NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(storage::read_file(missing_parent, contents),
            NRQ_AUDIT_ERR_STORAGE);
  ASSERT_TRUE(contents.empty());
  ASSERT_EQ(storage::remove_file(missing_parent), NRQ_AUDIT_ERR_STORAGE);

  // Empty writes and zero-byte truncation are valid explicit operations.
  const std::string path = dir.file("empty.log");
  ASSERT_EQ(storage::open_append(path, &handle), NRQ_AUDIT_OK);
  ASSERT_TRUE(handle != nullptr);
  ASSERT_EQ(storage::write_all(handle, nullptr, 0), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::close_file(handle), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::truncate_file(path, 0), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::read_file(path, contents), NRQ_AUDIT_OK);
  ASSERT_TRUE(contents.empty());
}

TEST(AuditStorageTest, ExistsTruncateRemoveAndRenameSemantics) {
  using namespace nirq::audit;
  StorageDir dir("lifecycle");
  const std::string path = dir.file("file.log");
  bool exists = true;
  ASSERT_EQ(storage::file_exists(path, exists), NRQ_AUDIT_OK);
  ASSERT_FALSE(exists);

  ASSERT_EQ(storage::atomic_write_file(path, "abcdef", true), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::file_exists(path, exists), NRQ_AUDIT_OK);
  ASSERT_TRUE(exists);

  ASSERT_EQ(storage::truncate_file(path, 3), NRQ_AUDIT_OK);
  std::string contents;
  ASSERT_EQ(storage::read_file(path, contents), NRQ_AUDIT_OK);
  ASSERT_EQ(contents, std::string("abc"));

  const std::string moved = dir.file("file.log.1");
  ASSERT_EQ(storage::rename_replace(path, moved), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::file_exists(path, exists), NRQ_AUDIT_OK);
  ASSERT_FALSE(exists);
  ASSERT_EQ(storage::file_exists(moved, exists), NRQ_AUDIT_OK);
  ASSERT_TRUE(exists);

  // Replacing an existing destination is atomic at the rename boundary.
  ASSERT_EQ(storage::atomic_write_file(path, "new", true), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::rename_replace(path, moved), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::read_file(moved, contents), NRQ_AUDIT_OK);
  ASSERT_EQ(contents, std::string("new"));
  ASSERT_EQ(storage::file_exists(path, exists), NRQ_AUDIT_OK);
  ASSERT_FALSE(exists);

  ASSERT_EQ(storage::remove_file(moved), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::remove_file(moved), NRQ_AUDIT_OK);
  ASSERT_EQ(storage::file_exists(moved, exists), NRQ_AUDIT_OK);
  ASSERT_FALSE(exists);

  ASSERT_EQ(storage::truncate_file(dir.file("missing.log"), 0),
            NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(storage::rename_replace(dir.file("missing.log"), moved),
            NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(storage::file_exists("", exists), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::remove_file(""), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::truncate_file("", 0), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(storage::rename_replace("", moved), NRQ_AUDIT_ERR_INVALID);
}
