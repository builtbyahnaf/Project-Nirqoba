// runtime/src/input_console_windows.cpp
// Win32 console backend: native ReadConsoleInputW record translation, console
// raw-mode save/restore, waiting and pumping. Platform lifecycle hooks shared by
// the Windows console/window sources live here.

#include "input_internal.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#error "input_console_windows.cpp is only compiled for Windows targets"
#endif

#include <cstdint>

namespace {

using nirq::input::Source;

int32_t map_ascii_key(uint32_t cp) {
  if (cp >= 'a' && cp <= 'z') return static_cast<int32_t>(cp - 32);
  if (cp >= 'A' && cp <= 'Z') return static_cast<int32_t>(cp);
  if (cp >= '0' && cp <= '9') return static_cast<int32_t>(cp);
  if (cp == 32) return 32;
  if ((cp >= 0x21 && cp <= 0x2F) || (cp >= 0x3A && cp <= 0x40) ||
      (cp >= 0x5B && cp <= 0x60) || (cp >= 0x7B && cp <= 0x7E)) {
    return static_cast<int32_t>(cp);
  }
  return 0;
}

int32_t canonical_key(uint32_t vk, uint32_t ch) {
  if (vk >= 'A' && vk <= 'Z') return static_cast<int32_t>(vk);
  if (vk >= '0' && vk <= '9') return static_cast<int32_t>(vk);
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
    return static_cast<int32_t>('0' + (vk - VK_NUMPAD0));
  }
  switch (vk) {
    case VK_RETURN: return NRQ_INPUT_KEY_ENTER;
    case VK_ESCAPE: return NRQ_INPUT_KEY_ESCAPE;
    case VK_BACK: return NRQ_INPUT_KEY_BACKSPACE;
    case VK_TAB: return NRQ_INPUT_KEY_TAB;
    case VK_INSERT: return NRQ_INPUT_KEY_INSERT;
    case VK_DELETE: return NRQ_INPUT_KEY_DELETE;
    case VK_HOME: return NRQ_INPUT_KEY_HOME;
    case VK_END: return NRQ_INPUT_KEY_END;
    case VK_PRIOR: return NRQ_INPUT_KEY_PAGE_UP;
    case VK_NEXT: return NRQ_INPUT_KEY_PAGE_DOWN;
    case VK_UP: return NRQ_INPUT_KEY_UP;
    case VK_DOWN: return NRQ_INPUT_KEY_DOWN;
    case VK_LEFT: return NRQ_INPUT_KEY_LEFT;
    case VK_RIGHT: return NRQ_INPUT_KEY_RIGHT;
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT: return NRQ_INPUT_KEY_SHIFT;
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL: return NRQ_INPUT_KEY_CONTROL;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU: return NRQ_INPUT_KEY_ALT;
    case VK_LWIN:
    case VK_RWIN: return NRQ_INPUT_KEY_META;
    case VK_CAPITAL: return NRQ_INPUT_KEY_CAPS_LOCK;
    case VK_NUMLOCK: return NRQ_INPUT_KEY_NUM_LOCK;
    case VK_SCROLL: return NRQ_INPUT_KEY_SCROLL_LOCK;
    case VK_SNAPSHOT: return NRQ_INPUT_KEY_PRINT_SCREEN;
    case VK_PAUSE: return NRQ_INPUT_KEY_PAUSE;
    case VK_APPS: return NRQ_INPUT_KEY_MENU;
    default: break;
  }
  if (vk >= VK_F1 && vk <= VK_F24) {
    return NRQ_INPUT_KEY_F1 + static_cast<int32_t>(vk - VK_F1);
  }
  if (ch >= 0x20 && ch <= 0x7E) {
    const int32_t mapped = map_ascii_key(ch);
    if (mapped != 0) return mapped;
  }
  return NRQ_INPUT_KEY_UNKNOWN;
}

uint32_t mods_from_console_state(DWORD state) {
  uint32_t modifiers = 0;
  if (state & SHIFT_PRESSED) modifiers |= NRQ_INPUT_MOD_SHIFT;
  if (state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) {
    modifiers |= NRQ_INPUT_MOD_CTRL;
  }
  if (state & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) {
    modifiers |= NRQ_INPUT_MOD_ALT;
  }
  if (state & CAPSLOCK_ON) modifiers |= NRQ_INPUT_MOD_CAPS_LOCK;
  if (state & NUMLOCK_ON) modifiers |= NRQ_INPUT_MOD_NUM_LOCK;
  if (state & SCROLLLOCK_ON) modifiers |= NRQ_INPUT_MOD_SCROLL_LOCK;
  return modifiers;
}

void push_event(Source& source, nrq_input_event event, int64_t now,
                int32_t* generated) {
  nirq::input::emit_locked(source, event, now);
  if (generated) *generated += 1;
}

nrq_input_event blank_event(int32_t kind) {
  nrq_input_event event{};
  event.kind = kind;
  event.repeat_count = 1;
  return event;
}

uint32_t console_button_mask(DWORD state) {
  uint32_t mask = 0;
  if (state & FROM_LEFT_1ST_BUTTON_PRESSED) {
    mask |= 1u << (NRQ_INPUT_BUTTON_LEFT - 1);
  }
  if (state & RIGHTMOST_BUTTON_PRESSED) {
    mask |= 1u << (NRQ_INPUT_BUTTON_RIGHT - 1);
  }
  if (state & FROM_LEFT_2ND_BUTTON_PRESSED) {
    mask |= 1u << (NRQ_INPUT_BUTTON_MIDDLE - 1);
  }
  if (state & FROM_LEFT_3RD_BUTTON_PRESSED) {
    mask |= 1u << (NRQ_INPUT_BUTTON_X1 - 1);
  }
  if (state & FROM_LEFT_4TH_BUTTON_PRESSED) {
    mask |= 1u << (NRQ_INPUT_BUTTON_X2 - 1);
  }
  return mask;
}

int32_t lowest_button(uint32_t mask) {
  for (int32_t button = 1; button <= 5; ++button) {
    if (mask & (1u << (button - 1))) return button;
  }
  return NRQ_INPUT_BUTTON_NONE;
}

void push_mouse(Source& source, int32_t kind, int32_t x, int32_t y,
                int32_t button, uint32_t modifiers, int32_t wheel_x,
                int32_t wheel_y, int64_t now, int32_t* generated) {
  nrq_input_event event = blank_event(kind);
  event.x = x;
  event.y = y;
  event.button = button;
  event.modifiers = modifiers;
  event.wheel_x = wheel_x;
  event.wheel_y = wheel_y;
  push_event(source, event, now, generated);
}

void translate_console_record(Source& source, const INPUT_RECORD& record,
                              int64_t now, int32_t* generated) {
  switch (record.EventType) {
    case KEY_EVENT: {
      const KEY_EVENT_RECORD& key = record.Event.KeyEvent;
      const uint32_t modifiers = mods_from_console_state(key.dwControlKeyState);
      const int32_t repeat = key.wRepeatCount > 0 ? key.wRepeatCount : 1;
      const bool down = key.bKeyDown != FALSE;
      const bool repeat_flag = down && repeat > 1;
      const int32_t ch = static_cast<int32_t>(key.uChar.UnicodeChar);
      const int32_t key_code =
          canonical_key(key.wVirtualKeyCode,
                        ch > 0 ? static_cast<uint32_t>(ch) : 0u);

      nrq_input_event event =
          blank_event(down ? NRQ_INPUT_EVENT_KEY_DOWN : NRQ_INPUT_EVENT_KEY_UP);
      event.key_code = key_code;
      event.scan_code = static_cast<int32_t>(key.wVirtualScanCode);
      event.modifiers = modifiers;
      event.repeat_count = down ? repeat : 1;
      event.flags = (down && repeat_flag) ? NRQ_INPUT_FLAG_REPEAT : 0u;
      push_event(source, event, now, generated);

      if (down && key.uChar.UnicodeChar != 0) {
        nirq::input::emit_utf16_unit_locked(source, key.uChar.UnicodeChar,
                                            modifiers, repeat, repeat_flag,
                                            now, generated);
      }
      break;
    }
    case MOUSE_EVENT: {
      const MOUSE_EVENT_RECORD& mouse = record.Event.MouseEvent;
      const uint32_t modifiers =
          mods_from_console_state(mouse.dwControlKeyState);
      const int32_t x = static_cast<int32_t>(mouse.dwMousePosition.X);
      const int32_t y = static_cast<int32_t>(mouse.dwMousePosition.Y);
      const uint32_t new_mask = console_button_mask(mouse.dwButtonState);
      const DWORD flags = mouse.dwEventFlags;

      const bool is_move = (flags & MOUSE_MOVED) != 0 ||
                           (flags == 0 && (x != source.console_last_x ||
                                           y != source.console_last_y ||
                                           !source.console_has_mouse));
      const bool is_wheel = (flags & MOUSE_WHEELED) != 0;
      const bool is_hwheel = (flags & MOUSE_HWHEELED) != 0;

      if (is_move && !is_wheel && !is_hwheel) {
        push_mouse(source, NRQ_INPUT_EVENT_MOUSE_MOVE, x, y,
                   lowest_button(new_mask), modifiers, 0, 0, now, generated);
      }

      const uint32_t changed = new_mask ^ source.console_buttons;
      for (int32_t button = 1; button <= 5; ++button) {
        const uint32_t bit = 1u << (button - 1);
        if ((changed & bit) == 0) continue;
        const bool now_down = (new_mask & bit) != 0;
        push_mouse(source,
                   now_down ? NRQ_INPUT_EVENT_MOUSE_DOWN
                            : NRQ_INPUT_EVENT_MOUSE_UP,
                   x, y, button, modifiers, 0, 0, now, generated);
      }
      source.console_buttons = new_mask;

      if (is_wheel || is_hwheel) {
        const int16_t delta = static_cast<int16_t>((flags >> 16) & 0xFFFFu);
        const int32_t steps = nirq::input::normalize_wheel_delta(delta);
        if (steps != 0) {
          push_mouse(source, NRQ_INPUT_EVENT_MOUSE_WHEEL, x, y,
                     NRQ_INPUT_BUTTON_NONE, modifiers,
                     is_hwheel ? steps : 0, is_wheel ? steps : 0, now,
                     generated);
        }
      }

      source.console_last_x = x;
      source.console_last_y = y;
      source.console_has_mouse = true;
      break;
    }
    case WINDOW_BUFFER_SIZE_EVENT: {
      nrq_input_event event = blank_event(NRQ_INPUT_EVENT_RESIZE);
      event.width = static_cast<int32_t>(record.Event.WindowBufferSizeEvent.dwSize.X);
      event.height = static_cast<int32_t>(record.Event.WindowBufferSizeEvent.dwSize.Y);
      push_event(source, event, now, generated);
      break;
    }
    case FOCUS_EVENT: {
      nrq_input_event event = blank_event(
          record.Event.FocusEvent.bSetFocus ? NRQ_INPUT_EVENT_FOCUS_GAINED
                                            : NRQ_INPUT_EVENT_FOCUS_LOST);
      push_event(source, event, now, generated);
      break;
    }
    default:
      // MENU_EVENT and unknown record types are ignored intentionally.
      break;
  }
}

}  // namespace

bool input_platform_source_init(Source& source, int32_t kind, int32_t* error) {
  *error = NRQ_INPUT_OK;
  if (kind == NRQ_INPUT_SOURCE_CONSOLE) {
    HANDLE handle = GetStdHandle(STD_INPUT_HANDLE);
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
      *error = NRQ_INPUT_ERR_NOT_CONSOLE;
      return false;
    }
    DWORD mode = 0;
    if (!GetConsoleMode(handle, &mode)) {
      const DWORD code = GetLastError();
      *error = (code == ERROR_INVALID_HANDLE || code == ERROR_INVALID_FUNCTION)
                   ? NRQ_INPUT_ERR_NOT_CONSOLE
                   : NRQ_INPUT_ERR_IO;
      return false;
    }
    source.console_handle = handle;
    return true;
  }
  if (kind == NRQ_INPUT_SOURCE_WINDOW || kind == NRQ_INPUT_SOURCE_TERMINAL) {
    return true;
  }
  *error = NRQ_INPUT_ERR_INVALID;
  return false;
}

void input_platform_source_close(Source& source) noexcept {
  if (source.kind == NRQ_INPUT_SOURCE_CONSOLE && source.console_raw &&
      source.console_handle != nullptr) {
    SetConsoleMode(static_cast<HANDLE>(source.console_handle),
                   source.saved_console_mode);
    source.console_raw = false;
    source.saved_console_mode = 0;
  }
}

int32_t input_platform_is_tty(const Source& source) {
  if (source.kind == NRQ_INPUT_SOURCE_CONSOLE) return 1;
  return 0;
}

int32_t input_platform_console_raw(Source& source, bool enable) {
  std::lock_guard<std::mutex> lock(source.mutex);
  if (source.kind != NRQ_INPUT_SOURCE_CONSOLE ||
      source.console_handle == nullptr) {
    return NRQ_INPUT_ERR_INVALID;
  }
  HANDLE handle = static_cast<HANDLE>(source.console_handle);
  if (enable) {
    if (source.console_raw) return NRQ_INPUT_OK;
    DWORD current = 0;
    if (!GetConsoleMode(handle, &current)) return NRQ_INPUT_ERR_IO;
    DWORD raw = current;
    raw &= ~static_cast<DWORD>(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT |
                               ENABLE_PROCESSED_INPUT | ENABLE_QUICK_EDIT_MODE |
                               ENABLE_INSERT_MODE);
#ifdef ENABLE_VIRTUAL_TERMINAL_INPUT
    raw &= ~static_cast<DWORD>(ENABLE_VIRTUAL_TERMINAL_INPUT);
#endif
    raw |= ENABLE_EXTENDED_FLAGS | ENABLE_MOUSE_INPUT | ENABLE_WINDOW_INPUT;
    if (!SetConsoleMode(handle, raw)) return NRQ_INPUT_ERR_IO;
    source.saved_console_mode = current;
    source.console_raw = true;
    return NRQ_INPUT_OK;
  }
  if (!source.console_raw) return NRQ_INPUT_OK;
  if (!SetConsoleMode(handle, source.saved_console_mode)) {
    return NRQ_INPUT_ERR_IO;
  }
  source.console_raw = false;
  source.saved_console_mode = 0;
  return NRQ_INPUT_OK;
}

int32_t input_platform_console_is_raw(const Source& source) {
  return source.console_raw ? 1 : 0;
}

int32_t input_platform_console_wait(Source& source, int32_t timeout_ms,
                                    bool* ready) {
  *ready = false;
  if (source.kind != NRQ_INPUT_SOURCE_CONSOLE ||
      source.console_handle == nullptr) {
    return NRQ_INPUT_ERR_INVALID;
  }
  const DWORD wait_ms =
      timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms);
  const DWORD result =
      WaitForSingleObject(static_cast<HANDLE>(source.console_handle), wait_ms);
  if (result == WAIT_OBJECT_0) {
    *ready = true;
    return NRQ_INPUT_OK;
  }
  if (result == WAIT_TIMEOUT) {
    *ready = false;
    return NRQ_INPUT_OK;
  }
  if (result == WAIT_ABANDONED) {
    *ready = true;
    return NRQ_INPUT_OK;
  }
  return NRQ_INPUT_ERR_IO;
}

int32_t input_platform_console_pump(Source& source, int64_t now) {
  std::lock_guard<std::mutex> lock(source.mutex);
  if (source.kind != NRQ_INPUT_SOURCE_CONSOLE ||
      source.console_handle == nullptr) {
    return NRQ_INPUT_ERR_INVALID;
  }
  HANDLE handle = static_cast<HANDLE>(source.console_handle);
  DWORD available = 0;
  if (!GetNumberOfConsoleInputEvents(handle, &available)) {
    return NRQ_INPUT_ERR_IO;
  }
  int32_t generated = 0;
  while (available > 0) {
    INPUT_RECORD records[32];
    DWORD want = available > 32 ? 32 : available;
    DWORD read = 0;
    if (!ReadConsoleInputW(handle, records, want, &read)) {
      return NRQ_INPUT_ERR_IO;
    }
    if (read == 0) break;
    for (DWORD index = 0; index < read; ++index) {
      translate_console_record(source, records[index], now, &generated);
    }
    available -= read;
  }
  return NRQ_INPUT_OK;
}
