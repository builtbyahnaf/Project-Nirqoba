#include "test_harness.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include "win32_errors_linux.h"
#include "posix_errno_win32.h"
#include <cerrno>
#include <unistd.h>
#endif

#include <string>

static const char* null_device() {
#if defined(_WIN32)
  return "NUL";
#else
  return "/dev/null";
#endif
}

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include "nirqoba/runtime/file.h"
#include "nirqoba/runtime/fs_ops.h"

TEST(FileTest, ClosedResourceTokensAreNeverReused) {
  void* stale = nrq_file_open_handle(null_device(), 1);
  ASSERT_NE(stale, nullptr);
  ASSERT_EQ(nrq_file_close_handle(stale), int32_t{0});

  void* current = nrq_file_open_handle(null_device(), 1);
  ASSERT_NE(current, nullptr);
  ASSERT_NE(current, stale);
  ASSERT_EQ(nrq_file_write_handle(stale, "stale"),
            static_cast<int32_t>(ERROR_INVALID_HANDLE));
  ASSERT_EQ(nrq_file_close_handle(stale),
            static_cast<int32_t>(ERROR_INVALID_HANDLE));
  ASSERT_EQ(nrq_file_close_handle(current), int32_t{0});
}

TEST(FileTest, ConcurrentOperationsAndCloseKeepResourceLifetimeSafe) {
  void* handle = nrq_file_open_handle(null_device(), 1);
  ASSERT_NE(handle, nullptr);
  constexpr int kWorkers = 4;
  std::atomic<int> ready = 0;
  std::atomic<bool> start = false;
  std::atomic<int> unexpected_results = 0;
  std::vector<std::thread> workers;
  for (int worker = 0; worker < kWorkers; ++worker) {
    workers.emplace_back([&] {
      ++ready;
      while (!start.load()) std::this_thread::yield();
      for (int attempt = 0; attempt < 500; ++attempt) {
        const int32_t result = nrq_file_write_handle(handle, "x");
        if (result != 0 && result != ERROR_INVALID_HANDLE)
          ++unexpected_results;
      }
    });
  }
  while (ready.load() != kWorkers) std::this_thread::yield();
  start = true;
  const int32_t close_result = nrq_file_close_handle(handle);
  for (std::thread& worker : workers) worker.join();

  ASSERT_EQ(close_result, int32_t{0});
  ASSERT_EQ(unexpected_results.load(), 0);
  ASSERT_EQ(nrq_file_write_handle(handle, "stale"),
            static_cast<int32_t>(ERROR_INVALID_HANDLE));
}

#if !defined(_WIN32)
TEST(FileTest, WriteToBrokenPipeReturnsErrorWithoutSigpipe) {
  int fds[2] = {-1, -1};
  ASSERT_EQ(::pipe(fds), 0);
  ASSERT_EQ(::close(fds[0]), 0);
  // Reopen the write end through procfs so the file API gets a path whose
  // reader is already closed; writing must fail with EPIPE, not kill the
  // process with SIGPIPE.
  const std::string path =
      "/proc/self/fd/" + std::to_string(static_cast<long long>(fds[1]));
  const int32_t expected = nirq::posix::win32_from_errno(EPIPE);
  ASSERT_EQ(nrq_file_write_text(path.c_str(), "payload"), expected);
  ASSERT_EQ(nrq_file_append_text(path.c_str(), "payload"), expected);
  ASSERT_EQ(::close(fds[1]), 0);
}
#endif

#if defined(__linux__)
TEST(FileTest, ReadsZeroSizeProcfsFilesAndTreatsReadErrorsAsEmpty) {
  const char* status = nrq_file_read_text("/proc/self/status");
  ASSERT_NE(status, nullptr);
  ASSERT_TRUE(std::strlen(status) > 0);
  ASSERT_TRUE(std::strstr(status, "Name:") != nullptr);

  const auto directory =
      std::filesystem::temp_directory_path() /
      ("nrq_file_read_dir_" + std::to_string(static_cast<long long>(::getpid())));
  std::error_code ec;
  std::filesystem::create_directories(directory, ec);
  ASSERT_FALSE(ec);
  const std::string path = directory.string();
  const char* failed = nrq_file_read_text(path.c_str());
  ASSERT_NE(failed, nullptr);
  ASSERT_EQ(std::strlen(failed), static_cast<size_t>(0));
  std::filesystem::remove(directory, ec);
}
#endif

TEST(FileTest, ConcurrentAppendsKeepWholeWritesIntact) {
  const auto temp_file =
      std::filesystem::temp_directory_path() /
      ("nrq_file_append_atomic_" +
       std::to_string(static_cast<unsigned long long>(
           std::chrono::steady_clock::now().time_since_epoch().count())) +
       ".txt");
  const std::string path = temp_file.string();

  constexpr int kThreads = 4;
  constexpr int kWritesPerThread = 40;
  std::vector<std::string> blocks;
  for (int thread_index = 0; thread_index < kThreads; ++thread_index) {
    blocks.emplace_back(96, static_cast<char>('A' + thread_index));
    blocks.back().push_back('\n');
  }

  std::atomic<bool> start{false};
  std::vector<int32_t> failures(kThreads, 0);
  std::vector<std::thread> workers;
  for (int thread_index = 0; thread_index < kThreads; ++thread_index) {
    workers.emplace_back([&, thread_index] {
      while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
      for (int iteration = 0; iteration < kWritesPerThread; ++iteration) {
        if (nrq_file_append_text(path.c_str(), blocks[thread_index].c_str()) !=
            0) {
          failures[thread_index] = 1;
          return;
        }
      }
    });
  }
  start.store(true, std::memory_order_release);
  for (std::thread& worker : workers) worker.join();
  for (int32_t failure : failures) ASSERT_EQ(failure, int32_t{0});

  const char* content = nrq_file_read_text(path.c_str());
  ASSERT_NE(content, nullptr);
  const std::string text(content);
  ASSERT_EQ(text.size(),
            static_cast<size_t>(kThreads * kWritesPerThread * 97));
  size_t offset = 0;
  while (offset < text.size()) {
    const size_t newline = text.find('\n', offset);
    ASSERT_NE(newline, std::string::npos);
    const std::string line = text.substr(offset, newline - offset);
    ASSERT_EQ(line.size(), static_cast<size_t>(96));
    for (char ch : line) {
      ASSERT_TRUE(ch >= 'A' && ch < static_cast<char>('A' + kThreads));
    }
    for (char ch : line) {
      if (ch != line[0]) {
        ASSERT_TRUE(false);
      }
    }
    offset = newline + 1;
  }
  std::error_code ec;
  std::filesystem::remove(temp_file, ec);
}

TEST(FileTest, BinaryFsReadWriteRoundTripsExactBytes) {
  const auto temp_file =
      std::filesystem::temp_directory_path() / "nrq_fs_binary_unit.bin";
  const std::string path = temp_file.string();
  const uint8_t payload[6] = {0x00, 0x4E, 0x52, 0x51, 0xFF, 0x7A};

  ASSERT_EQ(nrq_fs_write_bytes(path.c_str(), payload, 6), int32_t{0});
  ASSERT_EQ(nrq_fs_exists(path.c_str()), int32_t{1});

  int64_t size = 0;
  ASSERT_EQ(nrq_fs_byte_size(path.c_str(), &size), int32_t{0});
  ASSERT_EQ(size, int64_t{6});

  void* data = nullptr;
  int64_t len = 0;
  ASSERT_EQ(nrq_fs_read_bytes(path.c_str(), &data, &len), int32_t{0});
  ASSERT_NE(data, nullptr);
  ASSERT_EQ(len, int64_t{6});
  for (int64_t i = 0; i < 6; ++i) {
    ASSERT_EQ(nrq_fs_byte_at(data, i), payload[i]);
  }
  nrq_fs_free_bytes(data);

  std::remove(path.c_str());
  ASSERT_EQ(nrq_fs_exists(path.c_str()), int32_t{0});
  ASSERT_NE(nrq_fs_read_bytes(path.c_str(), &data, &len), int32_t{0});
}