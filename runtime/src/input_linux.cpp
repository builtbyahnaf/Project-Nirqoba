// runtime/src/input_linux.cpp
// Source-level POSIX backend for the input runtime. Native Linux validation is
// deferred for 1.167-beta; this file is compiled only on Linux targets.
//
// CONSOLE maps to standard input (fd 0) and requires a TTY. Raw mode uses
// termios save/restore and bytes are parsed by the same portable VT parser as
// TERMINAL sources. WINDOW message decoding is a Win32-only feature and is
// reported as NRQ_INPUT_ERR_UNSUPPORTED rather than emulated.

#include "input_internal.h"

#ifndef _WIN32
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#else
#error "input_linux.cpp is only compiled for Linux targets"
#endif

#include <mutex>
#include <new>

namespace {

using nirq::input::Source;

struct LinuxConsoleState {
  bool raw = false;
  struct termios saved {};
};

void free_state(Source& source) noexcept {
  if (source.platform_state != nullptr) {
    delete static_cast<LinuxConsoleState*>(source.platform_state);
    source.platform_state = nullptr;
  }
}

}  // namespace

bool input_platform_source_init(Source& source, int32_t kind, int32_t* error) {
  *error = NRQ_INPUT_OK;
  if (kind == NRQ_INPUT_SOURCE_CONSOLE) {
    if (!isatty(STDIN_FILENO)) {
      *error = NRQ_INPUT_ERR_NOT_CONSOLE;
      return false;
    }
    auto* state = new (std::nothrow) LinuxConsoleState();
    if (state == nullptr) {
      *error = NRQ_INPUT_ERR_IO;
      return false;
    }
    source.platform_state = state;
    source.linux_fd = STDIN_FILENO;
    return true;
  }
  if (kind == NRQ_INPUT_SOURCE_TERMINAL) {
    return true;
  }
  if (kind == NRQ_INPUT_SOURCE_WINDOW) {
    // Window messages are a Win32 protocol; there is no native Linux decoder.
    *error = NRQ_INPUT_ERR_UNSUPPORTED;
    return false;
  }
  *error = NRQ_INPUT_ERR_INVALID;
  return false;
}

void input_platform_source_close(Source& source) noexcept {
  if (source.kind == NRQ_INPUT_SOURCE_CONSOLE && source.platform_state != nullptr) {
    auto* state = static_cast<LinuxConsoleState*>(source.platform_state);
    if (state->raw) {
      tcsetattr(source.linux_fd, TCSANOW, &state->saved);
      state->raw = false;
    }
    free_state(source);
  }
  source.console_raw = false;
  source.saved_console_mode = 0;
}

int32_t input_platform_is_tty(const Source& source) {
  if (source.kind == NRQ_INPUT_SOURCE_CONSOLE) {
    return isatty(source.linux_fd) ? 1 : 0;
  }
  return 0;
}

int32_t input_platform_console_raw(Source& source, bool enable) {
  std::lock_guard<std::mutex> lock(source.mutex);
  if (source.kind != NRQ_INPUT_SOURCE_CONSOLE ||
      source.platform_state == nullptr) {
    return NRQ_INPUT_ERR_INVALID;
  }
  auto* state = static_cast<LinuxConsoleState*>(source.platform_state);
  if (enable) {
    if (state->raw) return NRQ_INPUT_OK;
    if (tcgetattr(source.linux_fd, &state->saved) != 0) {
      return errno == ENOTTY ? NRQ_INPUT_ERR_NOT_CONSOLE : NRQ_INPUT_ERR_IO;
    }
    struct termios raw = state->saved;
    raw.c_iflag &= ~static_cast<tcflag_t>(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~static_cast<tcflag_t>(OPOST);
    raw.c_cflag |= static_cast<tcflag_t>(CS8);
    raw.c_lflag &= ~static_cast<tcflag_t>(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(source.linux_fd, TCSANOW, &raw) != 0) {
      return NRQ_INPUT_ERR_IO;
    }
    state->raw = true;
    source.console_raw = true;
    return NRQ_INPUT_OK;
  }
  if (!state->raw) return NRQ_INPUT_OK;
  if (tcsetattr(source.linux_fd, TCSANOW, &state->saved) != 0) {
    return NRQ_INPUT_ERR_IO;
  }
  state->raw = false;
  source.console_raw = false;
  return NRQ_INPUT_OK;
}

int32_t input_platform_console_is_raw(const Source& source) {
  return source.console_raw ? 1 : 0;
}

int32_t input_platform_console_wait(Source& source, int32_t timeout_ms,
                                    bool* ready) {
  *ready = false;
  if (source.kind != NRQ_INPUT_SOURCE_CONSOLE) return NRQ_INPUT_ERR_INVALID;
  struct pollfd descriptor;
  descriptor.fd = source.linux_fd;
  descriptor.events = POLLIN;
  descriptor.revents = 0;
  for (;;) {
    const int result = ::poll(&descriptor, 1, timeout_ms);
    if (result > 0) {
      if (descriptor.revents & POLLNVAL) return NRQ_INPUT_ERR_IO;
      *ready = (descriptor.revents & (POLLIN | POLLHUP)) != 0;
      if (!*ready && (descriptor.revents & POLLERR)) return NRQ_INPUT_ERR_IO;
      return NRQ_INPUT_OK;
    }
    if (result == 0) return NRQ_INPUT_OK;
    if (errno == EINTR) continue;
    return NRQ_INPUT_ERR_IO;
  }
}

int32_t input_platform_console_pump(Source& source, int64_t now) {
  if (source.kind != NRQ_INPUT_SOURCE_CONSOLE) return NRQ_INPUT_ERR_INVALID;
  struct pollfd descriptor;
  descriptor.fd = source.linux_fd;
  descriptor.events = POLLIN;
  descriptor.revents = 0;
  const int polled = ::poll(&descriptor, 1, 0);
  if (polled <= 0) return NRQ_INPUT_OK;
  if ((descriptor.revents & POLLNVAL) != 0) return NRQ_INPUT_ERR_IO;
  uint8_t buffer[256];
  ssize_t got = 0;
  do {
    got = ::read(source.linux_fd, buffer, sizeof(buffer));
  } while (got < 0 && errno == EINTR);
  if (got < 0) return NRQ_INPUT_ERR_IO;
  if (got == 0) return NRQ_INPUT_OK;
  std::lock_guard<std::mutex> lock(source.mutex);
  nirq::input::terminal_feed_locked(source, buffer, static_cast<size_t>(got),
                                    now);
  return NRQ_INPUT_OK;
}

int32_t input_platform_window_feed(Source& source, void* hwnd, uint32_t msg,
                                   uint64_t wparam, int64_t lparam,
                                   int64_t now) {
  (void)source;
  (void)hwnd;
  (void)msg;
  (void)wparam;
  (void)lparam;
  (void)now;
  return NRQ_INPUT_ERR_UNSUPPORTED;
}
