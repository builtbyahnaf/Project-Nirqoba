#include "test_harness.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/io.h"

using namespace std;

namespace {

struct TemporaryFile {
  filesystem::path path;
  HANDLE handle = INVALID_HANDLE_VALUE;

  explicit TemporaryFile(const wstring& name) {
    static atomic<unsigned> counter{0};
    path = filesystem::temp_directory_path() /
           (L"nirqoba-io-test-" + to_wstring(++counter) + L"-" + name);
    handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  }

  ~TemporaryFile() {
    if (handle != INVALID_HANDLE_VALUE && handle != nullptr) CloseHandle(handle);
    error_code error;
    filesystem::remove(path, error);
  }

  HANDLE release_handle() {
    HANDLE value = handle;
    handle = INVALID_HANDLE_VALUE;
    return value;
  }
};

vector<uint8_t> read_all(const filesystem::path& path) {
  ifstream in(path, ios::binary);
  return vector<uint8_t>((istreambuf_iterator<char>(in)),
                         istreambuf_iterator<char>());
}

int32_t write_bytes_to_stdout(const string& data) {
  return nrq_io_write_stdout(data.data(),
                             static_cast<int64_t>(data.size()));
}

}  // namespace

TEST(IoTest, WritesExactBytesAndHandlesEmptyAndInvalidStreams) {
  HANDLE saved_out = GetStdHandle(STD_OUTPUT_HANDLE);
  HANDLE saved_err = GetStdHandle(STD_ERROR_HANDLE);

  TemporaryFile out_file(L"stdout.bin");
  TemporaryFile err_file(L"stderr.bin");
  ASSERT_TRUE(out_file.handle != INVALID_HANDLE_VALUE);
  ASSERT_TRUE(err_file.handle != INVALID_HANDLE_VALUE);

  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, out_file.handle));
  ASSERT_TRUE(SetStdHandle(STD_ERROR_HANDLE, err_file.handle));
  const string out_text = string("alpha\r\n日本語") + '\0' + "tail";
  const string err_text = "stderr-only\nsecond";
  const int32_t out_status = nrq_io_write_stdout(
      out_text.data(), static_cast<int64_t>(out_text.size()));
  const int32_t err_status = nrq_io_write_stderr(
      err_text.data(), static_cast<int64_t>(err_text.size()));
  const int32_t empty_status = nrq_io_write_stdout(nullptr, 0);
  const int32_t negative_status = nrq_io_write_stdout("x", -1);
  const int32_t null_data_status = nrq_io_write_stdout(nullptr, 1);

  SetStdHandle(STD_OUTPUT_HANDLE, nullptr);
  const int32_t empty_invalid_status = nrq_io_write_stdout("", 0);
  const int32_t invalid_status = write_bytes_to_stdout("x");
  SetStdHandle(STD_ERROR_HANDLE, INVALID_HANDLE_VALUE);
  const int32_t err_empty_invalid_status = nrq_io_write_stderr("", 0);
  const int32_t err_invalid_status = nrq_io_write_stderr("x", 1);

  SetStdHandle(STD_OUTPUT_HANDLE, saved_out);
  SetStdHandle(STD_ERROR_HANDLE, saved_err);
  CloseHandle(out_file.release_handle());
  CloseHandle(err_file.release_handle());

  ASSERT_EQ(out_status, int32_t{0});
  ASSERT_EQ(err_status, int32_t{0});
  ASSERT_EQ(empty_status, int32_t{0});
  ASSERT_NE(negative_status, int32_t{0});
  ASSERT_NE(null_data_status, int32_t{0});
  ASSERT_EQ(empty_invalid_status, int32_t{0});
  ASSERT_NE(invalid_status, int32_t{0});
  ASSERT_EQ(err_empty_invalid_status, int32_t{0});
  ASSERT_NE(err_invalid_status, int32_t{0});

  const vector<uint8_t> expected_out(out_text.begin(), out_text.end());
  const vector<uint8_t> expected_err(err_text.begin(), err_text.end());
  ASSERT_TRUE(read_all(out_file.path) == expected_out);
  ASSERT_TRUE(read_all(err_file.path) == expected_err);
}

TEST(IoTest, LargePipeWriteLoopsUntilEveryByteIsWritten) {
  HANDLE saved_out = GetStdHandle(STD_OUTPUT_HANDLE);
  HANDLE read_end = nullptr;
  HANDLE write_end = nullptr;
  ASSERT_TRUE(CreatePipe(&read_end, &write_end, nullptr, 0));

  vector<uint8_t> received;
  thread reader([&]() {
    uint8_t buffer[4096];
    DWORD got = 0;
    while (ReadFile(read_end, buffer, sizeof(buffer), &got, nullptr) && got > 0) {
      received.insert(received.end(), buffer, buffer + got);
      // Slow the reader so the writer meets partial pipe writes and blocks
      // until the reader drains the pipe.
      Sleep(1);
    }
  });

  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, write_end));
  const size_t total = 1024 * 1024 + 137;
  string data(total, '\0');
  for (size_t i = 0; i < total; ++i) {
    data[i] = static_cast<char>((i * 37 + 11) & 0xff);
  }
  const int32_t status = write_bytes_to_stdout(data);
  SetStdHandle(STD_OUTPUT_HANDLE, saved_out);
  CloseHandle(write_end);
  reader.join();
  CloseHandle(read_end);

  ASSERT_EQ(status, int32_t{0});
  ASSERT_EQ(received.size(), total);
  ASSERT_TRUE(memcmp(received.data(), data.data(), total) == 0);
}

TEST(IoTest, ConcurrentWritesAreSerializedPerStream) {
  HANDLE saved_out = GetStdHandle(STD_OUTPUT_HANDLE);
  TemporaryFile out_file(L"concurrent.bin");
  ASSERT_TRUE(out_file.handle != INVALID_HANDLE_VALUE);
  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, out_file.handle));

  const size_t block_size = 8192;
  const int thread_count = 8;
  const int calls_per_thread = 4;
  vector<int32_t> statuses(thread_count, -1);
  vector<thread> workers;
  for (int id = 0; id < thread_count; ++id) {
    workers.emplace_back([&, id]() {
      string block(block_size, static_cast<char>('A' + id));
      for (int call = 0; call < calls_per_thread; ++call) {
        const int32_t status = write_bytes_to_stdout(block);
        if (status != 0) statuses[id] = status;
      }
      if (statuses[id] == -1) statuses[id] = 0;
    });
  }
  for (thread& worker : workers) worker.join();
  SetStdHandle(STD_OUTPUT_HANDLE, saved_out);
  CloseHandle(out_file.release_handle());

  for (int id = 0; id < thread_count; ++id) ASSERT_EQ(statuses[id], int32_t{0});
  const vector<uint8_t> bytes = read_all(out_file.path);
  ASSERT_EQ(bytes.size(), block_size * thread_count * calls_per_thread);
  vector<int> block_counts(thread_count, 0);
  for (size_t offset = 0; offset < bytes.size(); offset += block_size) {
    const uint8_t first = bytes[offset];
    for (size_t i = 1; i < block_size; ++i) {
      ASSERT_EQ(bytes[offset + i], first);
    }
    ASSERT_TRUE(first >= 'A' && first < 'A' + thread_count);
    block_counts[first - 'A'] += 1;
  }
  for (int id = 0; id < thread_count; ++id) {
    ASSERT_EQ(block_counts[id], calls_per_thread);
  }
}
