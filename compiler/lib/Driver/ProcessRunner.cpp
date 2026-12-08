#include "nirqoba/Driver/ProcessRunner.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <thread>
#include <vector>
#include <string>

namespace nirq {
using namespace std;
namespace {

#ifdef _WIN32
// Converts a UTF-8 string to UTF-16 wstring for Win32 API calls.
static wstring to_wstring(const string& str) {
  if (str.empty()) return {};
  int size_needed = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
  if (size_needed <= 0) return {};
  wstring result(size_needed, 0);
  MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), &result[0], size_needed);
  return result;
}

// Converts a UTF-16 string back to UTF-8.
static string to_string(const wchar_t* wstr, size_t length) {
  if (length == 0 || !wstr) return {};
  int size_needed = WideCharToMultiByte(CP_UTF8, 0, wstr, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
  if (size_needed <= 0) return {};
  string result(size_needed, 0);
  WideCharToMultiByte(CP_UTF8, 0, wstr, static_cast<int>(length), &result[0], size_needed, nullptr, nullptr);
  return result;
}

// Formats a command line argument according to the Microsoft CommandLineToArgvW rules:
// - Arguments with whitespace or quotes must be enclosed in quotes.
// - Backslashes immediately preceding a double quote must be doubled.
// - Trailing backslashes before the closing quote must also be doubled.
static wstring quote_argument(const wstring& arg) {
  if (arg.empty()) {
    return L"\"\"";
  }

  bool needs_quotes = false;
  for (wchar_t c : arg) {
    if (c == L' ' || c == L'\t' || c == L'\n' || c == L'\v' || c == L'\"') {
      needs_quotes = true;
      break;
    }
  }

  if (!needs_quotes) {
    return arg;
  }

  wstring result = L"\"";
  size_t num_backslashes = 0;

  for (wchar_t c : arg) {
    if (c == L'\\') {
      ++num_backslashes;
    } else if (c == L'\"') {
      // 2N + 1 backslashes before quote
      result.append(num_backslashes * 2 + 1, L'\\');
      result.push_back(L'\"');
      num_backslashes = 0;
    } else {
      result.append(num_backslashes, L'\\');
      num_backslashes = 0;
      result.push_back(c);
    }
  }

  // 2N backslashes before closing quote
  result.append(num_backslashes * 2, L'\\');
  result.push_back(L'\"');
  return result;
}
#endif

}  // namespace

ProcessResult run_process(const string& executable,
                          const vector<string>& arguments) {
  ProcessResult result;
#ifdef _WIN32
  // Create pipes for stdout/stderr redirection.
  SECURITY_ATTRIBUTES sa;
  sa.nLength = sizeof(SECURITY_ATTRIBUTES);
  sa.bInheritHandle = TRUE;
  sa.lpSecurityDescriptor = nullptr;

  HANDLE hChildRead = INVALID_HANDLE_VALUE;
  HANDLE hChildWrite = INVALID_HANDLE_VALUE;
  HANDLE hNullInput = INVALID_HANDLE_VALUE;
  HANDLE hInheritedInput = INVALID_HANDLE_VALUE;
  SECURITY_ATTRIBUTES sa_inherit{};
  HANDLE hErrorRead = INVALID_HANDLE_VALUE;
  HANDLE hErrorWrite = INVALID_HANDLE_VALUE;

  if (!CreatePipe(&hChildRead, &hChildWrite, &sa, 0)) {
    result.output = "Failed to create pipe for child process output";
    return result;
  }
  if (!CreatePipe(&hErrorRead, &hErrorWrite, &sa, 0)) {
    CloseHandle(hChildRead);
    CloseHandle(hChildWrite);
    result.output = "Failed to create pipe for child process error output";
    return result;
  }

  // Ensure read handles are not inherited by the child.
  SetHandleInformation(hChildRead, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(hErrorRead, HANDLE_FLAG_INHERIT, 0);

  // Build the complete command line string.
  wstring cmdline = quote_argument(to_wstring(executable));
  for (const auto& arg : arguments) {
    cmdline += L" " + quote_argument(to_wstring(arg));
  }

  STARTUPINFOW si;
  ZeroMemory(&si, sizeof(si));
  si.cb = sizeof(si);
  si.dwFlags |= STARTF_USESTDHANDLES;
  si.hStdOutput = hChildWrite;
  si.hStdError = hErrorWrite;
  // The child's standard input is this driver's own, so a program launched by
  // `run` reads the console or pipe the driver was given and `input()` reaches
  // the terminal instead of meeting an invalid handle. A driver with no stdin of
  // its own passes the NUL device, which reads as end of input rather than as a
  // bad-handle failure.
  // STARTF_USESTDHANDLES requires inheritable handles, and the driver's own
  // console stdin is usually not inheritable. Duplicate it as inheritable for
  // the child and close the copy after CreateProcess; fall back to NUL when the
  // driver has no usable stdin.
  sa_inherit = sa;
  HANDLE stdin_source = GetStdHandle(STD_INPUT_HANDLE);
  if (stdin_source != nullptr && stdin_source != INVALID_HANDLE_VALUE &&
      DuplicateHandle(GetCurrentProcess(), stdin_source, GetCurrentProcess(),
                      &hInheritedInput, 0, TRUE, DUPLICATE_SAME_ACCESS)) {
    si.hStdInput = hInheritedInput;
  } else {
    hNullInput = CreateFileW(L"NUL", GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, &sa_inherit,
                             OPEN_EXISTING, 0, nullptr);
    si.hStdInput = hNullInput;
  }

  PROCESS_INFORMATION pi;
  ZeroMemory(&pi, sizeof(pi));

  vector<wchar_t> cmdline_buf(cmdline.begin(), cmdline.end());
  cmdline_buf.push_back(L'\0');

  BOOL success = CreateProcessW(
      // A non-null application name disables PATH lookup. The command line's
      // first token is the quoted executable, so leaving this null lets the
      // system resolve commands such as `cl.exe` through PATH.
      nullptr,
      cmdline_buf.data(),
      nullptr,
      nullptr,
      TRUE,  // inherit handles
      0,
      nullptr,
      nullptr,
      &si,
      &pi);

  // Close the write ends in the parent so EOF can be read from both pipes.
  CloseHandle(hChildWrite);
  CloseHandle(hErrorWrite);
  if (hNullInput != INVALID_HANDLE_VALUE) CloseHandle(hNullInput);
  if (hInheritedInput != INVALID_HANDLE_VALUE) CloseHandle(hInheritedInput);

  if (!success) {
    CloseHandle(hChildRead);
    CloseHandle(hErrorRead);
    result.launched = false;
    result.exit_code = -1;
    DWORD err = GetLastError();
    result.output = "CreateProcessW failed with error " + std::to_string(err);
    return result;
  }

  result.launched = true;

  // Both pipes are drained at the same time. A child that writes more than a
  // pipe buffer of error output while its standard output is being read would
  // otherwise block forever on the full pipe, so the error side is read by its
  // own thread and joined once the output side has reached EOF.
  std::thread error_reader([&]() {
    char error_buffer[4096];
    DWORD error_read = 0;
    while (ReadFile(hErrorRead, error_buffer, sizeof(error_buffer), &error_read,
                    nullptr) &&
           error_read > 0) {
      result.error_output.append(error_buffer, error_read);
    }
  });
  // Destroying a joinable std::thread calls std::terminate. A throwing append
  // must not take the process down with it, so the join is guaranteed on every
  // exit path.
  struct JoinOnExit {
    std::thread& thread;
    ~JoinOnExit() {
      if (thread.joinable()) thread.join();
    }
  } join_on_exit{error_reader};

  char buffer[4096];
  DWORD bytes_read = 0;
  while (ReadFile(hChildRead, buffer, sizeof(buffer), &bytes_read, nullptr) && bytes_read > 0) {
    result.output.append(buffer, bytes_read);
  }
  CloseHandle(hChildRead);
  error_reader.join();
  CloseHandle(hErrorRead);

  // Wait for child process termination.
  WaitForSingleObject(pi.hProcess, INFINITE);

  DWORD exit_code = 0;
  if (GetExitCodeProcess(pi.hProcess, &exit_code)) {
    result.exit_code = static_cast<int>(exit_code);
  } else {
    result.exit_code = -1;
  }

  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
#else
  result.output = "ProcessRunner is only implemented for Windows in Phase 1";
  result.launched = false;
  result.exit_code = -1;
#endif
  return result;
}

}  // namespace nirq
