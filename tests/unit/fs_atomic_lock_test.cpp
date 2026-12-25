#include "test_harness.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include "win32_errors_linux.h"
#endif

#include <filesystem>
#include <string>

#include "nirqoba/runtime/fs_ops.h"

using namespace std;

namespace {

constexpr int32_t kRead = 1;
constexpr int32_t kWrite = 2;

string read_text_file(const char* path) {
  void* raw = nullptr;
  if (nrq_fs_read_text_copy(path, &raw) != 0) return string();
  const string out = nrq_fs_cstr_view(raw);
  nrq_fs_free_bytes(raw);
  return out;
}

size_t directory_entry_count(const std::filesystem::path& root) {
  std::error_code ec;
  size_t count = 0;
  for (std::filesystem::directory_iterator it(root, ec);
       !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
    ++count;
  }
  return count;
}

}  // namespace

TEST(FsAtomicWriteTest, ReplacesWholeFileAndCleansTemporaryEntries) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_atomic_replace";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string target = (root / "atomic.txt").string();

  ASSERT_EQ(nrq_fs_write_bytes(target.c_str(), "old contents", 12),
            int32_t{0});
  ASSERT_EQ(nrq_fs_write_atomic(target.c_str(), "replacement", 11),
            int32_t{0});
  ASSERT_EQ(read_text_file(target.c_str()), string("replacement"));

  ASSERT_EQ(nrq_fs_write_atomic(target.c_str(), nullptr, 0), int32_t{0});
  ASSERT_EQ(read_text_file(target.c_str()), string(""));
  ASSERT_EQ(nrq_fs_write_atomic(target.c_str(), "x", -1),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_write_atomic(target.c_str(), nullptr, 1),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_write_atomic(nullptr, "x", 1),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_write_atomic("", "x", 1),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));

  // A missing parent fails without creating the destination.
  const string missing =
      (root / "no_such_dir" / "out.txt").string();
  ASSERT_NE(nrq_fs_write_atomic(missing.c_str(), "x", 1), int32_t{0});
  ASSERT_FALSE(fs::exists(missing, ec));

  // No temporary sibling is left behind after replacements or failures.
  ASSERT_EQ(directory_entry_count(root), size_t{1});
  fs::remove_all(root, ec);
}

TEST(FsAtomicWriteTest, FailedReplacementLeavesExistingStateIntact) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_atomic_failure";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});

  const fs::path blocker = root / "blocker";
  ASSERT_EQ(nrq_fs_write_bytes(blocker.string().c_str(), "keep", 4),
            int32_t{0});
  const string child = (blocker / "child.txt").string();
  ASSERT_NE(nrq_fs_write_atomic(child.c_str(), "new", 3), int32_t{0});
  ASSERT_EQ(read_text_file(blocker.string().c_str()), string("keep"));
  ASSERT_EQ(directory_entry_count(root), size_t{1});

  const fs::path destination_dir = root / "destination_dir";
  ASSERT_EQ(nrq_fs_create_dir(destination_dir.string().c_str()), int32_t{0});
  ASSERT_NE(nrq_fs_write_atomic(destination_dir.string().c_str(), "new", 3),
            int32_t{0});
  ASSERT_TRUE(fs::is_directory(destination_dir, ec));
  ASSERT_EQ(directory_entry_count(destination_dir), size_t{0});
  ASSERT_EQ(directory_entry_count(root), size_t{2});
  fs::remove_all(root, ec);
}

TEST(FsAdvisoryLockTest, SharedAndExclusiveLocksConflictAcrossHandles) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_lock_conflict";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "lock.txt").string();
  ASSERT_EQ(nrq_fs_write_bytes(path.c_str(), "lock", 4), int32_t{0});

  void* first = nullptr;
  void* second = nullptr;
  void* third = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead | kWrite, &first), int32_t{0});
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead | kWrite, &second), int32_t{0});
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead | kWrite, &third), int32_t{0});

  // Unlocking an unlocked handle is harmless.
  ASSERT_EQ(nrq_fs_file_unlock(first), int32_t{0});

  int32_t acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(first, 0, &acquired), int32_t{0});
  ASSERT_EQ(acquired, int32_t{1});

  // A second shared lock is compatible.
  acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(second, 0, &acquired), int32_t{0});
  ASSERT_EQ(acquired, int32_t{1});

  // A third handle cannot take an exclusive lock while shared locks exist.
  acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(third, 1, &acquired), int32_t{0});
  ASSERT_EQ(acquired, int32_t{0});

  // Locking an already-locked handle is an error rather than a deadlock.
  acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(first, 0, &acquired),
            static_cast<int32_t>(ERROR_LOCK_VIOLATION));
  ASSERT_EQ(acquired, int32_t{0});

  // Releasing both shared locks lets the third handle take an exclusive lock.
  ASSERT_EQ(nrq_fs_file_unlock(first), int32_t{0});
  ASSERT_EQ(nrq_fs_file_unlock(second), int32_t{0});
  acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(third, 1, &acquired), int32_t{0});
  ASSERT_EQ(acquired, int32_t{1});

  // While the exclusive lock is held, shared and exclusive requests fail.
  acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(first, 0, &acquired), int32_t{0});
  ASSERT_EQ(acquired, int32_t{0});
  acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(second, 1, &acquired), int32_t{0});
  ASSERT_EQ(acquired, int32_t{0});

  // Blocking lock succeeds once the conflicting lock is released.
  ASSERT_EQ(nrq_fs_file_unlock(third), int32_t{0});
  ASSERT_EQ(nrq_fs_file_lock(first, 1), int32_t{0});
  ASSERT_EQ(nrq_fs_file_lock(first, 0),
            static_cast<int32_t>(ERROR_LOCK_VIOLATION));
  ASSERT_EQ(nrq_fs_file_unlock(first), int32_t{0});

  ASSERT_EQ(nrq_fs_file_lock(nullptr, 0),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_file_unlock(nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_file_try_lock(nullptr, 1, &acquired),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_file_try_lock(first, 1, nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));

  ASSERT_EQ(nrq_fs_file_close(third), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(second), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(first), int32_t{0});
  fs::remove_all(root, ec);
}

TEST(FsAdvisoryLockTest, LockModeAccessAndCloseRelease) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_lock_access";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "lock.txt").string();
  ASSERT_EQ(nrq_fs_write_bytes(path.c_str(), "lock", 4), int32_t{0});

  void* reader = nullptr;
  void* writer = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead, &reader), int32_t{0});
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite, &writer), int32_t{0});

  // Shared locks require a readable handle; exclusive locks a writable one.
  int32_t acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(writer, 0, &acquired),
            static_cast<int32_t>(ERROR_ACCESS_DENIED));
  ASSERT_EQ(acquired, int32_t{0});
  ASSERT_EQ(nrq_fs_file_try_lock(reader, 1, &acquired),
            static_cast<int32_t>(ERROR_ACCESS_DENIED));
  ASSERT_EQ(acquired, int32_t{0});
  ASSERT_EQ(nrq_fs_file_lock(writer, 0),
            static_cast<int32_t>(ERROR_ACCESS_DENIED));
  ASSERT_EQ(nrq_fs_file_lock(reader, 1),
            static_cast<int32_t>(ERROR_ACCESS_DENIED));

  // Closing a locked handle releases the lock.
  ASSERT_EQ(nrq_fs_file_lock(writer, 1), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(writer), int32_t{0});
  acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(reader, 0, &acquired), int32_t{0});
  ASSERT_EQ(acquired, int32_t{1});
  ASSERT_EQ(nrq_fs_file_unlock(reader), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(reader), int32_t{0});

  void* reopened = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead | kWrite, &reopened), int32_t{0});
  acquired = -1;
  ASSERT_EQ(nrq_fs_file_try_lock(reopened, 1, &acquired), int32_t{0});
  ASSERT_EQ(acquired, int32_t{1});
  ASSERT_EQ(nrq_fs_file_close(reopened), int32_t{0});
  fs::remove_all(root, ec);
}
