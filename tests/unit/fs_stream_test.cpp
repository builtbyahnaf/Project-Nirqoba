#include "test_harness.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include "win32_errors_linux.h"
#endif

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "nirqoba/runtime/fs_ops.h"

using namespace std;

namespace {

constexpr int32_t kRead = 1;
constexpr int32_t kWrite = 2;
constexpr int32_t kAppend = 4;
constexpr int32_t kCreate = 8;
constexpr int32_t kTruncate = 16;
constexpr int32_t kExclusive = 32;

string read_text_file(const char* path) {
  void* raw = nullptr;
  if (nrq_fs_read_text_copy(path, &raw) != 0) return string();
  const string out = nrq_fs_cstr_view(raw);
  nrq_fs_free_bytes(raw);
  return out;
}

string read_chunk_string(void* file, int64_t max_bytes) {
  void* raw = nullptr;
  int64_t len = 0;
  ASSERT_EQ(nrq_fs_file_read_chunk(file, max_bytes, &raw, &len), int32_t{0});
  string out;
  if (raw != nullptr && len > 0) {
    out.assign(static_cast<const char*>(raw), static_cast<size_t>(len));
  }
  nrq_fs_free_bytes(raw);
  return out;
}

}  // namespace

TEST(FsStreamRuntimeTest, CreateWriteReadSeekTellAndSizeRoundTrip) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_stream_basic";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "stream.txt").string();

  void* file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kCreate | kTruncate, &file),
            int32_t{0});
  ASSERT_NE(file, nullptr);
  ASSERT_EQ(nrq_fs_file_write(file, "hello world", 11), int32_t{0});
  ASSERT_EQ(nrq_fs_file_flush(file), int32_t{0});
  int64_t size = 0;
  ASSERT_EQ(nrq_fs_file_size(file, &size), int32_t{0});
  ASSERT_EQ(size, int64_t{11});
  int64_t pos = 0;
  ASSERT_EQ(nrq_fs_file_tell(file, &pos), int32_t{0});
  ASSERT_EQ(pos, int64_t{11});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  ASSERT_EQ(read_text_file(path.c_str()), string("hello world"));

  file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead, &file), int32_t{0});
  ASSERT_EQ(read_chunk_string(file, 5), string("hello"));
  ASSERT_EQ(nrq_fs_file_tell(file, &pos), int32_t{0});
  ASSERT_EQ(pos, int64_t{5});
  ASSERT_EQ(nrq_fs_file_seek(file, 6, 0, &pos), int32_t{0});
  ASSERT_EQ(pos, int64_t{6});
  ASSERT_EQ(read_chunk_string(file, 64), string("world"));
  ASSERT_EQ(read_chunk_string(file, 64), string(""));
  ASSERT_EQ(nrq_fs_file_seek(file, -3, 2, &pos), int32_t{0});
  ASSERT_EQ(pos, int64_t{8});
  ASSERT_EQ(read_chunk_string(file, 64), string("rld"));
  ASSERT_EQ(nrq_fs_file_seek(file, -1, 0, nullptr),
            static_cast<int32_t>(ERROR_NEGATIVE_SEEK));
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  fs::remove_all(root, ec);
}

TEST(FsStreamRuntimeTest, AppendAlwaysWritesAtEndEvenAfterSeek) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_stream_append";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "append.txt").string();

  void* file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kAppend | kCreate, &file),
            int32_t{0});
  ASSERT_EQ(nrq_fs_file_write(file, "one", 3), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});

  file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kAppend, &file), int32_t{0});
  ASSERT_EQ(nrq_fs_file_seek(file, 0, 0, nullptr), int32_t{0});
  ASSERT_EQ(nrq_fs_file_write(file, "two", 3), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  ASSERT_EQ(read_text_file(path.c_str()), string("onetwo"));

  ASSERT_EQ(nrq_fs_open(path.c_str(), kAppend | kCreate, &file), int32_t{0});
  ASSERT_EQ(nrq_fs_file_write(file, "3", 1), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  ASSERT_EQ(read_text_file(path.c_str()), string("onetwo3"));
  fs::remove_all(root, ec);
}

TEST(FsStreamRuntimeTest, CreateTruncateExclusiveAndModeValidation) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_stream_modes";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "modes.txt").string();

  // CREATE without TRUNCATE keeps existing bytes.
  void* file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kCreate | kExclusive, &file),
            int32_t{0});
  ASSERT_EQ(nrq_fs_file_write(file, "abc", 3), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});

  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kCreate | kExclusive, &file),
            static_cast<int32_t>(ERROR_FILE_EXISTS));
  ASSERT_EQ(file, nullptr);

  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kCreate, &file), int32_t{0});
  ASSERT_EQ(nrq_fs_file_write(file, "Z", 1), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  ASSERT_EQ(read_text_file(path.c_str()), string("Zbc"));

  // TRUNCATE without CREATE truncates an existing file and fails if missing.
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead | kTruncate, &file),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kTruncate, &file), int32_t{0});
  int64_t size = -1;
  ASSERT_EQ(nrq_fs_file_size(file, &size), int32_t{0});
  ASSERT_EQ(size, int64_t{0});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});

  const string missing = (root / "missing.txt").string();
  ASSERT_EQ(nrq_fs_open(missing.c_str(), kWrite | kTruncate, &file),
            static_cast<int32_t>(ERROR_FILE_NOT_FOUND));
  ASSERT_EQ(nrq_fs_open(missing.c_str(), kRead, &file),
            static_cast<int32_t>(ERROR_FILE_NOT_FOUND));

  ASSERT_EQ(nrq_fs_open(path.c_str(), 0, &file),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead | kExclusive, &file),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kTruncate | kExclusive, &file),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite, nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  fs::remove_all(root, ec);
}

TEST(FsStreamRuntimeTest, LockedFileAndPermissionFailuresAreReported) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_stream_locked";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const fs::path path = root / "locked.txt";
  ASSERT_EQ(nrq_fs_write_bytes(path.string().c_str(), "lock", 4), int32_t{0});

#if defined(_WIN32)
  // Hold the file with no sharing so the runtime open must report a violation.
  HANDLE exclusive = CreateFileW(path.wstring().c_str(), GENERIC_READ, 0,
                                 nullptr, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
  ASSERT_NE(exclusive, INVALID_HANDLE_VALUE);
  void* file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.string().c_str(), kRead, &file),
            static_cast<int32_t>(ERROR_SHARING_VIOLATION));
  ASSERT_EQ(file, nullptr);
  CloseHandle(exclusive);
#else
  // POSIX has no mandatory sharing lock; the read-only handle check below is
  // the cross-platform part of this contract.
  void* file = nullptr;
#endif

  ASSERT_EQ(nrq_fs_open(path.string().c_str(), kRead, &file), int32_t{0});
  ASSERT_EQ(nrq_fs_file_write(file, "x", 1),
            static_cast<int32_t>(ERROR_ACCESS_DENIED));
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});

  const string missing_dir_file =
      (root / "no_such_dir" / "file.txt").string();
#if defined(_WIN32)
  ASSERT_EQ(nrq_fs_open(missing_dir_file.c_str(), kWrite | kCreate, &file),
            static_cast<int32_t>(ERROR_PATH_NOT_FOUND));
#else
  // POSIX reports ENOENT for a missing parent, which maps to FILE_NOT_FOUND.
  ASSERT_EQ(nrq_fs_open(missing_dir_file.c_str(), kWrite | kCreate, &file),
            static_cast<int32_t>(ERROR_FILE_NOT_FOUND));
#endif
  fs::remove_all(root, ec);
}

TEST(FsStreamRuntimeTest, ChunkedStreamingCopiesLargePayloadWithoutWholeRead) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_stream_large";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "large.bin").string();

  const size_t chunk = 4096;
  std::vector<unsigned char> payload(chunk);
  for (size_t i = 0; i < chunk; ++i) {
    payload[i] = static_cast<unsigned char>((i * 31u + 7u) & 0xFFu);
  }
  const int total_chunks = 16;
  const int64_t total_bytes =
      static_cast<int64_t>(chunk) * static_cast<int64_t>(total_chunks);

  void* file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kCreate | kTruncate, &file),
            int32_t{0});
  for (int i = 0; i < total_chunks; ++i) {
    ASSERT_EQ(nrq_fs_file_write(file, payload.data(),
                                static_cast<int64_t>(chunk)),
              int32_t{0});
  }
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});

  file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead, &file), int32_t{0});
  int64_t total = 0;
  int64_t reads = 0;
  for (;;) {
    void* raw = nullptr;
    int64_t len = 0;
    ASSERT_EQ(nrq_fs_file_read_chunk(file, 1000, &raw, &len), int32_t{0});
    if (len == 0) {
      ASSERT_EQ(raw, nullptr);
      break;
    }
    ASSERT_TRUE(len <= 1000);
    const auto* bytes = static_cast<const unsigned char*>(raw);
    for (int64_t i = 0; i < len; ++i) {
      const unsigned char expected =
          payload[static_cast<size_t>((total + i) % chunk)];
      ASSERT_EQ(bytes[i], expected);
    }
    total += len;
    ++reads;
    nrq_fs_free_bytes(raw);
  }
  ASSERT_EQ(total, total_bytes);
  ASSERT_EQ(reads, (total_bytes + 999) / 1000);
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});

  // Reading more than the remaining bytes returns just the remainder.
  file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead, &file), int32_t{0});
  ASSERT_EQ(nrq_fs_file_seek(file, total_bytes - 10, 0, nullptr), int32_t{0});
  ASSERT_EQ(read_chunk_string(file, 100000).size(), size_t{10});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  fs::remove_all(root, ec);
}

TEST(FsStreamRuntimeTest, SameFileComparesPhysicalIdentity) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_stream_same_file";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "original.txt").string();
  void* file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kCreate | kTruncate, &file),
            int32_t{0});
  ASSERT_EQ(nrq_fs_file_write(file, "identity", 8), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});

  int32_t same = -1;
  ASSERT_EQ(nrq_fs_same_file(path.c_str(), path.c_str(), &same), int32_t{0});
  ASSERT_EQ(same, int32_t{1});

  const string hard_link = (root / "hard-link.txt").string();
  fs::create_hard_link(path, hard_link, ec);
  ASSERT_FALSE(ec);
  same = -1;
  ASSERT_EQ(nrq_fs_same_file(path.c_str(), hard_link.c_str(), &same),
            int32_t{0});
  ASSERT_EQ(same, int32_t{1});

  // Hard-link count exposes aliases so callers can refuse in-place overwrite.
  int64_t links = -1;
  ASSERT_EQ(nrq_fs_link_count(path.c_str(), &links), int32_t{0});
  ASSERT_EQ(links, int64_t{2});
  links = -1;
  ASSERT_EQ(nrq_fs_link_count(hard_link.c_str(), &links), int32_t{0});
  ASSERT_EQ(links, int64_t{2});

  const string other = (root / "other.txt").string();
  file = nullptr;
  ASSERT_EQ(nrq_fs_open(other.c_str(), kWrite | kCreate | kTruncate, &file),
            int32_t{0});
  ASSERT_EQ(nrq_fs_file_write(file, "other", 5), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  same = -1;
  ASSERT_EQ(nrq_fs_same_file(path.c_str(), other.c_str(), &same), int32_t{0});
  ASSERT_EQ(same, int32_t{0});
  links = -1;
  ASSERT_EQ(nrq_fs_link_count(other.c_str(), &links), int32_t{0});
  ASSERT_EQ(links, int64_t{1});

  const string missing = (root / "missing.txt").string();
  same = -1;
  ASSERT_NE(nrq_fs_same_file(path.c_str(), missing.c_str(), &same),
            int32_t{0});
  ASSERT_EQ(same, int32_t{0});
  ASSERT_NE(nrq_fs_same_file(path.c_str(), path.c_str(), nullptr),
            int32_t{0});
  links = -1;
  ASSERT_NE(nrq_fs_link_count(missing.c_str(), &links), int32_t{0});
  ASSERT_EQ(links, int64_t{0});
  ASSERT_EQ(nrq_fs_link_count(path.c_str(), nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_link_count(nullptr, &links),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  fs::remove_all(root, ec);
}

TEST(FsStreamRuntimeTest, HandleIdentityDetectsHardLinksAndDistinctFiles) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_stream_handle_identity";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "original.txt").string();
  const string hard_link = (root / "hard-link.txt").string();
  const string other = (root / "other.txt").string();
  ASSERT_EQ(nrq_fs_write_bytes(path.c_str(), "identity", 8), int32_t{0});
  ASSERT_EQ(nrq_fs_write_bytes(other.c_str(), "other", 5), int32_t{0});
  fs::create_hard_link(path, hard_link, ec);
  ASSERT_FALSE(ec);

  void* first = nullptr;
  void* linked = nullptr;
  void* distinct = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead, &first), int32_t{0});
  ASSERT_EQ(nrq_fs_open(hard_link.c_str(), kRead, &linked), int32_t{0});
  ASSERT_EQ(nrq_fs_open(other.c_str(), kRead, &distinct), int32_t{0});
  // Opening the same name twice must also compare equal.
  void* second = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead, &second), int32_t{0});

  int32_t same = -1;
  ASSERT_EQ(nrq_fs_file_same(first, second, &same), int32_t{0});
  ASSERT_EQ(same, int32_t{1});
  same = -1;
  ASSERT_EQ(nrq_fs_file_same(first, linked, &same), int32_t{0});
  ASSERT_EQ(same, int32_t{1});
  same = -1;
  ASSERT_EQ(nrq_fs_file_same(first, distinct, &same), int32_t{0});
  ASSERT_EQ(same, int32_t{0});

  same = -1;
  ASSERT_EQ(nrq_fs_file_same(nullptr, distinct, &same),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(same, int32_t{0});
  same = -1;
  ASSERT_EQ(nrq_fs_file_same(first, nullptr, &same),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(same, int32_t{0});
  ASSERT_EQ(nrq_fs_file_same(first, distinct, nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));

  ASSERT_EQ(nrq_fs_file_close(second), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(linked), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(distinct), int32_t{0});
  ASSERT_EQ(nrq_fs_file_close(first), int32_t{0});
  fs::remove_all(root, ec);
}

TEST(FsStreamRuntimeTest, HandleTruncateResizesAndPreservesOffset) {
  namespace fs = std::filesystem;
  const fs::path root = fs::current_path() / "nrq_fs_stream_handle_truncate";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_EQ(nrq_fs_create_dir_all(root.string().c_str()), int32_t{0});
  const string path = (root / "truncate.txt").string();

  void* file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kWrite | kCreate | kTruncate, &file),
            int32_t{0});
  ASSERT_EQ(nrq_fs_file_write(file, "0123456789", 10), int32_t{0});
  ASSERT_EQ(nrq_fs_file_seek(file, 4, 0, nullptr), int32_t{0});

  // Shrinking keeps the current offset and reports the new size.
  ASSERT_EQ(nrq_fs_file_truncate(file, 6), int32_t{0});
  int64_t size = -1;
  int64_t pos = -1;
  ASSERT_EQ(nrq_fs_file_size(file, &size), int32_t{0});
  ASSERT_EQ(size, int64_t{6});
  ASSERT_EQ(nrq_fs_file_tell(file, &pos), int32_t{0});
  ASSERT_EQ(pos, int64_t{4});
  ASSERT_EQ(nrq_fs_file_truncate(file, -1),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_file_truncate(nullptr, 0),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  ASSERT_EQ(read_text_file(path.c_str()), string("012345"));

  // Growing extends with zero bytes and leaves the existing prefix intact.
  file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead | kWrite, &file), int32_t{0});
  ASSERT_EQ(nrq_fs_file_truncate(file, 8), int32_t{0});
  ASSERT_EQ(nrq_fs_file_size(file, &size), int32_t{0});
  ASSERT_EQ(size, int64_t{8});
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  void* raw = nullptr;
  int64_t length = 0;
  ASSERT_EQ(nrq_fs_read_bytes(path.c_str(), &raw, &length), int32_t{0});
  ASSERT_EQ(length, int64_t{8});
  if (raw != nullptr) {
    const auto* bytes = static_cast<const unsigned char*>(raw);
    ASSERT_EQ(string(reinterpret_cast<const char*>(bytes), 6), string("012345"));
    ASSERT_EQ(bytes[6], static_cast<unsigned char>(0));
    ASSERT_EQ(bytes[7], static_cast<unsigned char>(0));
  }
  nrq_fs_free_bytes(raw);

  // A read-only handle is rejected.
  file = nullptr;
  ASSERT_EQ(nrq_fs_open(path.c_str(), kRead, &file), int32_t{0});
  ASSERT_EQ(nrq_fs_file_truncate(file, 2),
            static_cast<int32_t>(ERROR_ACCESS_DENIED));
  ASSERT_EQ(nrq_fs_file_close(file), int32_t{0});
  fs::remove_all(root, ec);
}
