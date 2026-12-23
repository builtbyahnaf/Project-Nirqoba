#include "test_harness.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include "win32_errors_linux.h"
#include <fcntl.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/io.h"

using namespace std;

namespace {

vector<uint8_t> read_all(const filesystem::path& path) {
  ifstream in(path, ios::binary);
  return vector<uint8_t>((istreambuf_iterator<char>(in)),
                         istreambuf_iterator<char>());
}

int32_t write_bytes_to_stdout(const string& data) {
  return nrq_io_write_stdout(data.data(),
                             static_cast<int64_t>(data.size()));
}

#if defined(_WIN32)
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
#else
struct TemporaryFile {
  filesystem::path path;
  int fd = -1;

  explicit TemporaryFile(const string& name) {
    static atomic<unsigned> counter{0};
    path = filesystem::temp_directory_path() /
           ("nirqoba-io-test-" + to_string(++counter) + "-" + name);
    fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  }

  ~TemporaryFile() {
    if (fd >= 0) ::close(fd);
    error_code error;
    filesystem::remove(path, error);
  }
};
#endif

#if defined(_WIN32)
vector<uint8_t> read_all(const filesystem::path& path);
#endif

}  // namespace

TEST(IoTest, WritesExactBytesAndHandlesEmptyAndInvalidStreams) {
  const string out_text = string("alpha\r\n") + "\xE6\x97\xA5\xE6\x9C\xAC" +
                          '\0' + "tail";
  const string err_text = "stderr-only\nsecond";

#if defined(_WIN32)
  HANDLE saved_out = GetStdHandle(STD_OUTPUT_HANDLE);
  HANDLE saved_err = GetStdHandle(STD_ERROR_HANDLE);
  TemporaryFile out_file(L"stdout.bin");
  TemporaryFile err_file(L"stderr.bin");
  ASSERT_TRUE(out_file.handle != INVALID_HANDLE_VALUE);
  ASSERT_TRUE(err_file.handle != INVALID_HANDLE_VALUE);
  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, out_file.handle));
  ASSERT_TRUE(SetStdHandle(STD_ERROR_HANDLE, err_file.handle));
#else
  const int saved_out = ::dup(STDOUT_FILENO);
  const int saved_err = ::dup(STDERR_FILENO);
  TemporaryFile out_file("stdout.bin");
  TemporaryFile err_file("stderr.bin");
  ASSERT_TRUE(out_file.fd >= 0);
  ASSERT_TRUE(err_file.fd >= 0);
  ASSERT_EQ(::dup2(out_file.fd, STDOUT_FILENO), STDOUT_FILENO);
  ASSERT_EQ(::dup2(err_file.fd, STDERR_FILENO), STDERR_FILENO);
#endif

  const int32_t out_status = nrq_io_write_stdout(
      out_text.data(), static_cast<int64_t>(out_text.size()));
  const int32_t err_status = nrq_io_write_stderr(
      err_text.data(), static_cast<int64_t>(err_text.size()));
  const int32_t empty_status = nrq_io_write_stdout(nullptr, 0);
  const int32_t negative_status = nrq_io_write_stdout("x", -1);
  const int32_t null_data_status = nrq_io_write_stdout(nullptr, 1);

#if defined(_WIN32)
  SetStdHandle(STD_OUTPUT_HANDLE, nullptr);
#else
  ::close(STDOUT_FILENO);
#endif
  const int32_t empty_invalid_status = nrq_io_write_stdout("", 0);
  const int32_t invalid_status = write_bytes_to_stdout("x");
#if defined(_WIN32)
  SetStdHandle(STD_ERROR_HANDLE, INVALID_HANDLE_VALUE);
#else
  ::close(STDERR_FILENO);
#endif
  const int32_t err_empty_invalid_status = nrq_io_write_stderr("", 0);
  const int32_t err_invalid_status = nrq_io_write_stderr("x", 1);

#if defined(_WIN32)
  SetStdHandle(STD_OUTPUT_HANDLE, saved_out);
  SetStdHandle(STD_ERROR_HANDLE, saved_err);
  CloseHandle(out_file.release_handle());
  CloseHandle(err_file.release_handle());
#else
  ASSERT_EQ(::dup2(saved_out, STDOUT_FILENO), STDOUT_FILENO);
  ASSERT_EQ(::dup2(saved_err, STDERR_FILENO), STDERR_FILENO);
  ::close(saved_out);
  ::close(saved_err);
#endif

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
  const size_t total = 1024 * 1024 + 137;
  string data(total, '\0');
  for (size_t i = 0; i < total; ++i) {
    data[i] = static_cast<char>((i * 37 + 11) & 0xff);
  }
  vector<uint8_t> received;

#if defined(_WIN32)
  HANDLE saved_out = GetStdHandle(STD_OUTPUT_HANDLE);
  HANDLE read_end = nullptr;
  HANDLE write_end = nullptr;
  ASSERT_TRUE(CreatePipe(&read_end, &write_end, nullptr, 0));
  thread reader([&]() {
    uint8_t buffer[4096];
    DWORD got = 0;
    while (ReadFile(read_end, buffer, sizeof(buffer), &got, nullptr) && got > 0) {
      received.insert(received.end(), buffer, buffer + got);
      Sleep(1);
    }
  });
  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, write_end));
  const int32_t status = write_bytes_to_stdout(data);
  SetStdHandle(STD_OUTPUT_HANDLE, saved_out);
  CloseHandle(write_end);
  reader.join();
  CloseHandle(read_end);
#else
  const int saved_out = ::dup(STDOUT_FILENO);
  int pipe_fds[2] = {-1, -1};
  ASSERT_EQ(::pipe(pipe_fds), 0);
  thread reader([&]() {
    uint8_t buffer[4096];
    for (;;) {
      const ssize_t got = ::read(pipe_fds[0], buffer, sizeof(buffer));
      if (got <= 0) break;
      received.insert(received.end(), buffer, buffer + got);
    }
  });
  ASSERT_EQ(::dup2(pipe_fds[1], STDOUT_FILENO), STDOUT_FILENO);
  const int32_t status = write_bytes_to_stdout(data);
  ASSERT_EQ(::dup2(saved_out, STDOUT_FILENO), STDOUT_FILENO);
  ::close(saved_out);
  ::close(pipe_fds[1]);
  reader.join();
  ::close(pipe_fds[0]);
#endif

  ASSERT_EQ(status, int32_t{0});
  ASSERT_EQ(received.size(), total);
  ASSERT_TRUE(memcmp(received.data(), data.data(), total) == 0);
}

TEST(IoTest, PrintHelpersFollowCurrentStdoutHandleAndPublishOneLine) {
  string expected_first;
  expected_first.append("ab\0cd", 5);
  expected_first.push_back('\n');
  expected_first += "-42\n";
  expected_first += "18446744073709551615\n";
  expected_first += "1.5\n";
  expected_first += "true\n";
  expected_first += "\xC3\xA9\n";
  expected_first += "NULL\n";

#if defined(_WIN32)
  HANDLE saved_out = GetStdHandle(STD_OUTPUT_HANDLE);
  TemporaryFile first(L"print-first.bin");
  TemporaryFile second(L"print-second.bin");
  ASSERT_TRUE(first.handle != INVALID_HANDLE_VALUE);
  ASSERT_TRUE(second.handle != INVALID_HANDLE_VALUE);

  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, first.handle));
  ASSERT_EQ(nrq_print_string("ab\0cd", 5), int32_t{0});
  ASSERT_EQ(nrq_print_int(-42), int32_t{0});
  ASSERT_EQ(nrq_print_uint(18446744073709551615ULL), int32_t{0});
  ASSERT_EQ(nrq_print_f64(1.5), int32_t{0});
  ASSERT_EQ(nrq_print_bool(1), int32_t{0});
  ASSERT_EQ(nrq_print_char(0xE9), int32_t{0});
  ASSERT_EQ(nrq_print_pointer(nullptr), int32_t{0});

  // Redirecting again must take effect immediately: the handle is not cached
  // from the first print call.
  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, second.handle));
  ASSERT_EQ(nrq_print_cstr("second"), int32_t{0});

  SetStdHandle(STD_OUTPUT_HANDLE, saved_out);
  CloseHandle(first.release_handle());
  CloseHandle(second.release_handle());
#else
  const int saved_out = ::dup(STDOUT_FILENO);
  TemporaryFile first("print-first.bin");
  TemporaryFile second("print-second.bin");
  ASSERT_TRUE(first.fd >= 0);
  ASSERT_TRUE(second.fd >= 0);

  ASSERT_EQ(::dup2(first.fd, STDOUT_FILENO), STDOUT_FILENO);
  ASSERT_EQ(nrq_print_string("ab\0cd", 5), int32_t{0});
  ASSERT_EQ(nrq_print_int(-42), int32_t{0});
  ASSERT_EQ(nrq_print_uint(18446744073709551615ULL), int32_t{0});
  ASSERT_EQ(nrq_print_f64(1.5), int32_t{0});
  ASSERT_EQ(nrq_print_bool(1), int32_t{0});
  ASSERT_EQ(nrq_print_char(0xE9), int32_t{0});
  ASSERT_EQ(nrq_print_pointer(nullptr), int32_t{0});

  ASSERT_EQ(::dup2(second.fd, STDOUT_FILENO), STDOUT_FILENO);
  ASSERT_EQ(nrq_print_cstr("second"), int32_t{0});

  ASSERT_EQ(::dup2(saved_out, STDOUT_FILENO), STDOUT_FILENO);
  ::close(saved_out);
#endif

  const vector<uint8_t> first_bytes = read_all(first.path);
  const vector<uint8_t> second_bytes = read_all(second.path);
  ASSERT_TRUE(string(first_bytes.begin(), first_bytes.end()) == expected_first);
  ASSERT_TRUE(string(second_bytes.begin(), second_bytes.end()) == "second\n");
}

TEST(IoTest, PrintHelpersRejectInvalidUnicodeAndClampExtremeFloats) {
#if defined(_WIN32)
  HANDLE saved_out = GetStdHandle(STD_OUTPUT_HANDLE);
  TemporaryFile out(L"print-validation.bin");
  ASSERT_TRUE(out.handle != INVALID_HANDLE_VALUE);
  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, out.handle));
#else
  const int saved_out = ::dup(STDOUT_FILENO);
  TemporaryFile out("print-validation.bin");
  ASSERT_TRUE(out.fd >= 0);
  ASSERT_EQ(::dup2(out.fd, STDOUT_FILENO), STDOUT_FILENO);
#endif
  ASSERT_EQ(nrq_print_char(0x10FFFF), int32_t{0});
  ASSERT_EQ(nrq_print_f64(std::numeric_limits<double>::max()), int32_t{0});
  ASSERT_EQ(nrq_print_f64(-std::numeric_limits<double>::max()), int32_t{0});
  ASSERT_EQ(
      nrq_print_f64(std::numeric_limits<double>::infinity()), int32_t{0});
  ASSERT_EQ(
      nrq_print_f64(-std::numeric_limits<double>::infinity()), int32_t{0});
  ASSERT_EQ(nrq_print_f64(std::numeric_limits<double>::quiet_NaN()),
            int32_t{0});
  ASSERT_EQ(nrq_print_f64(std::numeric_limits<double>::denorm_min()),
            int32_t{0});
  const int32_t surrogate_low = nrq_print_char(0xD800);
  const int32_t surrogate_high = nrq_print_char(0xDFFF);
  const int32_t out_of_range = nrq_print_char(0x110000);
#if defined(_WIN32)
  SetStdHandle(STD_OUTPUT_HANDLE, saved_out);
  CloseHandle(out.release_handle());
#else
  ASSERT_EQ(::dup2(saved_out, STDOUT_FILENO), STDOUT_FILENO);
  ::close(saved_out);
#endif
  ASSERT_EQ(surrogate_low, static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(surrogate_high, static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(out_of_range, static_cast<int32_t>(ERROR_INVALID_PARAMETER));

  const vector<uint8_t> bytes = read_all(out.path);
  ASSERT_TRUE(!bytes.empty());
  ASSERT_EQ(bytes.back(), static_cast<uint8_t>('\n'));
  const size_t lines =
      static_cast<size_t>(std::count(bytes.begin(), bytes.end(), '\n'));
  ASSERT_EQ(lines, static_cast<size_t>(7));
  ASSERT_TRUE(bytes.size() < 512);
}

TEST(IoTest, ConcurrentPrintAndRawWritesDoNotInterleave) {
  const int thread_count = 8;
  const int iterations = 120;
  const size_t payload_size = 512;
  atomic<int> failures{0};
  multiset<string> expected;
  for (int id = 0; id < thread_count; ++id) {
    for (int i = 0; i < iterations; ++i) {
      string label = "S" + to_string(id) + ":" + to_string(i) + ":";
      label.append(payload_size, static_cast<char>('a' + id));
      expected.insert(label + "\n");
      string raw = "R" + to_string(id) + ":" + to_string(i) + ":";
      raw.append(payload_size, static_cast<char>('A' + id));
      expected.insert(raw + "\n");
      expected.insert(
          to_string(static_cast<long long>((id + 1) * 1000000 + i)) + "\n");
    }
  }

#if defined(_WIN32)
  HANDLE saved_out = GetStdHandle(STD_OUTPUT_HANDLE);
  TemporaryFile out_file(L"concurrent-print.bin");
  ASSERT_TRUE(out_file.handle != INVALID_HANDLE_VALUE);
  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, out_file.handle));
#else
  const int saved_out = ::dup(STDOUT_FILENO);
  TemporaryFile out_file("concurrent-print.bin");
  ASSERT_TRUE(out_file.fd >= 0);
  ASSERT_EQ(::dup2(out_file.fd, STDOUT_FILENO), STDOUT_FILENO);
#endif

  vector<thread> workers;
  workers.reserve(thread_count);
  for (int id = 0; id < thread_count; ++id) {
    workers.emplace_back([&, id]() {
      for (int i = 0; i < iterations; ++i) {
        string label = "S" + to_string(id) + ":" + to_string(i) + ":";
        label.append(payload_size, static_cast<char>('a' + id));
        if (nrq_print_string(label.data(), label.size()) != 0) {
          failures.fetch_add(1, memory_order_relaxed);
        }
        string raw = "R" + to_string(id) + ":" + to_string(i) + ":";
        raw.append(payload_size, static_cast<char>('A' + id));
        raw.push_back('\n');
        if (nrq_io_write_stdout(raw.data(),
                                static_cast<int64_t>(raw.size())) != 0) {
          failures.fetch_add(1, memory_order_relaxed);
        }
        if (nrq_print_int(static_cast<int64_t>((id + 1) * 1000000 + i)) != 0) {
          failures.fetch_add(1, memory_order_relaxed);
        }
      }
    });
  }
  for (thread& worker : workers) worker.join();

#if defined(_WIN32)
  SetStdHandle(STD_OUTPUT_HANDLE, saved_out);
  CloseHandle(out_file.release_handle());
#else
  ASSERT_EQ(::dup2(saved_out, STDOUT_FILENO), STDOUT_FILENO);
  ::close(saved_out);
#endif

  ASSERT_EQ(failures.load(memory_order_relaxed), 0);
  const vector<uint8_t> bytes = read_all(out_file.path);
  ASSERT_TRUE(!bytes.empty());
  ASSERT_EQ(bytes.back(), uint8_t{'\n'});
  const string all(bytes.begin(), bytes.end());
  size_t offset = 0;
  size_t lines = 0;
  while (offset < all.size()) {
    const size_t newline = all.find('\n', offset);
    ASSERT_TRUE(newline != string::npos);
    const string line = all.substr(offset, newline - offset + 1);
    auto found = expected.find(line);
    ASSERT_TRUE(found != expected.end());
    expected.erase(found);
    offset = newline + 1;
    ++lines;
  }
  ASSERT_EQ(lines, size_t{thread_count * iterations * 3});
  ASSERT_TRUE(expected.empty());
}

#if defined(__linux__)
TEST(IoTest, LinuxPrintHelpersGuardNullInputsAndClosedStdout) {
  const int saved_out = ::dup(STDOUT_FILENO);
  ASSERT_TRUE(saved_out >= 0);
  TemporaryFile out_file("print-guards.bin");
  ASSERT_TRUE(out_file.fd >= 0);
  ASSERT_EQ(::dup2(out_file.fd, STDOUT_FILENO), STDOUT_FILENO);

  // A null string with bytes is rejected without writing anything.
  const int32_t null_bytes_status = nrq_print_string(nullptr, 1);
  // A null string with zero bytes and a null C string each publish one empty
  // line instead of dereferencing the pointer.
  const int32_t null_empty_status = nrq_print_string(nullptr, 0);
  const int32_t null_cstr_status = nrq_print_cstr(nullptr);
  const int32_t empty_cstr_status = nrq_print_cstr("");

  ASSERT_EQ(::dup2(saved_out, STDOUT_FILENO), STDOUT_FILENO);
  ASSERT_NE(null_bytes_status, int32_t{0});
  ASSERT_EQ(null_empty_status, int32_t{0});
  ASSERT_EQ(null_cstr_status, int32_t{0});
  ASSERT_EQ(empty_cstr_status, int32_t{0});
  const vector<uint8_t> written = read_all(out_file.path);
  ASSERT_TRUE(string(written.begin(), written.end()) == "\n\n\n");

  // A closed stdout is a no-op success for print helpers, while an invalid
  // non-empty null string is still rejected before the descriptor check.
  ::close(STDOUT_FILENO);
  const int32_t closed_statuses[] = {
      nrq_print_string("x", 1),
      nrq_print_string(nullptr, 0),
      nrq_print_cstr(nullptr),
      nrq_print_cstr("x"),
      nrq_print_int(-42),
      nrq_print_uint(42),
      nrq_print_f64(1.5),
      nrq_print_f32(1.5f),
      nrq_print_bool(1),
      nrq_print_char('a'),
      nrq_print_pointer(nullptr),
  };
  const int32_t closed_null_status = nrq_print_string(nullptr, 1);
  ASSERT_EQ(::dup2(saved_out, STDOUT_FILENO), STDOUT_FILENO);
  ::close(saved_out);
  for (int32_t status : closed_statuses) ASSERT_EQ(status, int32_t{0});
  ASSERT_NE(closed_null_status, int32_t{0});
}

TEST(IoTest, LinuxReadLineValidatesArgumentsAndClosedStdin) {
  char buffer[8];
  size_t bytes = 999;
  std::memcpy(buffer, "keep", 5);

  const int32_t null_buffer_status = nrq_read_line(nullptr, sizeof(buffer), &bytes);
  const int32_t zero_size_status = nrq_read_line(buffer, 0, &bytes);
  ASSERT_NE(null_buffer_status, int32_t{0});
  ASSERT_NE(zero_size_status, int32_t{0});

  const int saved_in = ::dup(STDIN_FILENO);
  ASSERT_TRUE(saved_in >= 0);
  ::close(STDIN_FILENO);
  std::memcpy(buffer, "xyz", 4);
  bytes = 999;
  const int32_t closed_status = nrq_read_line(buffer, sizeof(buffer), &bytes);
  const size_t closed_bytes = bytes;
  const bool closed_cleared = buffer[0] == '\0';
  std::memcpy(buffer, "xyz", 4);
  const int32_t closed_null_count_status =
      nrq_read_line(buffer, sizeof(buffer), nullptr);
  const bool null_count_cleared = buffer[0] == '\0';
  ASSERT_EQ(::dup2(saved_in, STDIN_FILENO), STDIN_FILENO);
  ::close(saved_in);

  ASSERT_EQ(closed_status, static_cast<int32_t>(ERROR_INVALID_HANDLE));
  ASSERT_EQ(closed_bytes, size_t{0});
  ASSERT_TRUE(closed_cleared);
  ASSERT_EQ(closed_null_count_status,
            static_cast<int32_t>(ERROR_INVALID_HANDLE));
  ASSERT_TRUE(null_count_cleared);

  // A null byte-count output pointer is optional on the success path.
  int input_pipe[2] = {-1, -1};
  ASSERT_EQ(::pipe(input_pipe), 0);
  const char input[] = "ok\n";
  ASSERT_EQ(::write(input_pipe[1], input, sizeof(input) - 1),
            static_cast<ssize_t>(sizeof(input) - 1));
  ::close(input_pipe[1]);
  const int restore_in = ::dup(STDIN_FILENO);
  ASSERT_TRUE(restore_in >= 0);
  ASSERT_EQ(::dup2(input_pipe[0], STDIN_FILENO), STDIN_FILENO);
  buffer[0] = '?';
  const int32_t ok_status = nrq_read_line(buffer, sizeof(buffer), nullptr);
  ASSERT_EQ(::dup2(restore_in, STDIN_FILENO), STDIN_FILENO);
  ::close(restore_in);
  ::close(input_pipe[0]);
  ASSERT_EQ(ok_status, int32_t{0});
  ASSERT_TRUE(string(buffer) == "ok");
}
#endif

TEST(IoTest, ReadLineSeparatesEofFromReadErrors) {
  char buffer[16];
  size_t bytes = 999;

#if defined(_WIN32)
  HANDLE saved_in = GetStdHandle(STD_INPUT_HANDLE);

  // A pipe's read end delivers two lines and then a clean EOF.
  HANDLE read_end = nullptr;
  HANDLE write_end = nullptr;
  ASSERT_TRUE(CreatePipe(&read_end, &write_end, nullptr, 0));
  const char input[] = "hello\r\nworld\n";
  DWORD written = 0;
  ASSERT_TRUE(WriteFile(write_end, input, sizeof(input) - 1, &written,
                        nullptr));
  ASSERT_EQ(written, static_cast<DWORD>(sizeof(input) - 1));
  CloseHandle(write_end);
  ASSERT_TRUE(SetStdHandle(STD_INPUT_HANDLE, read_end));
  ASSERT_EQ(nrq_read_line(buffer, sizeof(buffer), &bytes), int32_t{0});
  ASSERT_EQ(bytes, size_t{5});
  ASSERT_TRUE(string(buffer) == "hello");
  ASSERT_EQ(nrq_read_line(buffer, sizeof(buffer), &bytes), int32_t{0});
  ASSERT_EQ(bytes, size_t{5});
  ASSERT_TRUE(string(buffer) == "world");
  bytes = 999;
  ASSERT_EQ(nrq_read_line(buffer, sizeof(buffer), &bytes), int32_t{0});
  ASSERT_EQ(bytes, size_t{0});
  ASSERT_TRUE(string(buffer) == "");
  CloseHandle(read_end);

  // Reading from a write-only pipe end fails; that must report an error
  // rather than a successful empty line.
  HANDLE bad_read = nullptr;
  HANDLE bad_write = nullptr;
  ASSERT_TRUE(CreatePipe(&bad_read, &bad_write, nullptr, 0));
  ASSERT_TRUE(SetStdHandle(STD_INPUT_HANDLE, bad_write));
  bytes = 999;
  const int32_t bad_status = nrq_read_line(buffer, sizeof(buffer), &bytes);
  ASSERT_NE(bad_status, int32_t{0});
  ASSERT_TRUE(string(buffer) == "");

  SetStdHandle(STD_INPUT_HANDLE, saved_in);
  CloseHandle(bad_write);
  CloseHandle(bad_read);
#else
  const int saved_in = ::dup(STDIN_FILENO);

  int input_pipe[2] = {-1, -1};
  ASSERT_EQ(::pipe(input_pipe), 0);
  const char input[] = "hello\r\nworld\n";
  ASSERT_EQ(::write(input_pipe[1], input, sizeof(input) - 1),
            static_cast<ssize_t>(sizeof(input) - 1));
  ::close(input_pipe[1]);
  ASSERT_EQ(::dup2(input_pipe[0], STDIN_FILENO), STDIN_FILENO);
  ASSERT_EQ(nrq_read_line(buffer, sizeof(buffer), &bytes), int32_t{0});
  ASSERT_EQ(bytes, size_t{5});
  ASSERT_TRUE(string(buffer) == "hello");
  ASSERT_EQ(nrq_read_line(buffer, sizeof(buffer), &bytes), int32_t{0});
  ASSERT_EQ(bytes, size_t{5});
  ASSERT_TRUE(string(buffer) == "world");
  ASSERT_EQ(nrq_read_line(buffer, sizeof(buffer), &bytes), int32_t{0});
  ASSERT_EQ(bytes, size_t{0});
  ASSERT_TRUE(string(buffer) == "");

  int bad_pipe[2] = {-1, -1};
  ASSERT_EQ(::pipe(bad_pipe), 0);
  ASSERT_EQ(::dup2(bad_pipe[1], STDIN_FILENO), STDIN_FILENO);
  bytes = 999;
  const int32_t bad_status = nrq_read_line(buffer, sizeof(buffer), &bytes);
  ASSERT_NE(bad_status, int32_t{0});
  ASSERT_TRUE(string(buffer) == "");

  ASSERT_EQ(::dup2(saved_in, STDIN_FILENO), STDIN_FILENO);
  ::close(saved_in);
  ::close(input_pipe[0]);
  ::close(bad_pipe[0]);
  ::close(bad_pipe[1]);
#endif
}

TEST(IoTest, ConcurrentWritesAreSerializedPerStream) {
  const size_t block_size = 8192;
  const int thread_count = 8;
  const int calls_per_thread = 4;
  vector<int32_t> statuses(thread_count, -1);
  vector<thread> workers;

#if defined(_WIN32)
  HANDLE saved_out = GetStdHandle(STD_OUTPUT_HANDLE);
  TemporaryFile out_file(L"concurrent.bin");
  ASSERT_TRUE(out_file.handle != INVALID_HANDLE_VALUE);
  ASSERT_TRUE(SetStdHandle(STD_OUTPUT_HANDLE, out_file.handle));
#else
  const int saved_out = ::dup(STDOUT_FILENO);
  TemporaryFile out_file("concurrent.bin");
  ASSERT_TRUE(out_file.fd >= 0);
  ASSERT_EQ(::dup2(out_file.fd, STDOUT_FILENO), STDOUT_FILENO);
#endif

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

#if defined(_WIN32)
  SetStdHandle(STD_OUTPUT_HANDLE, saved_out);
  CloseHandle(out_file.release_handle());
#else
  ASSERT_EQ(::dup2(saved_out, STDOUT_FILENO), STDOUT_FILENO);
  ::close(saved_out);
#endif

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
