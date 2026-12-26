// runtime/src/input_window_windows.cpp
// Feed-driven Win32 window message decoder. The application owns the window
// procedure and message pump and forwards messages to nrq_input_window_feed.

#include "input_internal.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#error "input_window_windows.cpp is only compiled for Windows targets"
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

void update_window_modifier(Source& source, uint32_t vk, bool down) {
  uint32_t bit = 0;
  switch (vk) {
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
      bit = NRQ_INPUT_MOD_SHIFT;
      break;
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
      bit = NRQ_INPUT_MOD_CTRL;
      break;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
      bit = NRQ_INPUT_MOD_ALT;
      break;
    case VK_LWIN:
    case VK_RWIN:
      bit = NRQ_INPUT_MOD_META;
      break;
    default:
      break;
  }
  if (bit == 0) return;
  if (down) {
    source.window_modifiers |= bit;
  } else {
    source.window_modifiers &= ~bit;
  }
}

int32_t window_key_event(Source& source, bool down, bool sys_key,
                         uint64_t wparam, int64_t lparam, int64_t now,
                         int32_t* generated) {
  const uint32_t vk = static_cast<uint32_t>(wparam & 0xFFFFu);
  update_window_modifier(source, vk, down);
  const uint32_t scan = static_cast<uint32_t>((lparam >> 16) & 0xFF);
  const bool repeat = down && ((lparam & (static_cast<int64_t>(1) << 30)) != 0);
  uint32_t modifiers = source.window_modifiers;
  if (sys_key) modifiers |= NRQ_INPUT_MOD_ALT;

  nrq_input_event event =
      blank_event(down ? NRQ_INPUT_EVENT_KEY_DOWN : NRQ_INPUT_EVENT_KEY_UP);
  event.key_code = canonical_key(vk, 0);
  event.scan_code = static_cast<int32_t>(scan);
  event.modifiers = modifiers;
  event.repeat_count = 1;
  event.flags = repeat ? NRQ_INPUT_FLAG_REPEAT : 0u;
  push_event(source, event, now, generated);
  return 1;
}

int32_t window_mouse_pos(int64_t lparam, int32_t* x, int32_t* y) {
  *x = static_cast<int32_t>(static_cast<int16_t>(lparam & 0xFFFF));
  *y = static_cast<int32_t>(static_cast<int16_t>((lparam >> 16) & 0xFFFF));
  return 0;
}

uint32_t window_mouse_modifiers(uint64_t wparam, uint32_t tracked) {
  uint32_t modifiers = tracked;
  if (wparam & MK_SHIFT) modifiers |= NRQ_INPUT_MOD_SHIFT;
  if (wparam & MK_CONTROL) modifiers |= NRQ_INPUT_MOD_CTRL;
  return modifiers;
}

}  // namespace

int32_t input_platform_window_feed(Source& source, void* hwnd, uint32_t msg,
                                   uint64_t wparam, int64_t lparam,
                                   int64_t now) {
  std::lock_guard<std::mutex> lock(source.mutex);
  int32_t generated = 0;

  switch (msg) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
      window_key_event(source, true, msg == WM_SYSKEYDOWN, wparam, lparam, now,
                       &generated);
      break;
    case WM_KEYUP:
    case WM_SYSKEYUP:
      window_key_event(source, false, msg == WM_SYSKEYUP, wparam, lparam, now,
                       &generated);
      break;
    case WM_CHAR: {
      const uint16_t unit = static_cast<uint16_t>(wparam & 0xFFFFu);
      nirq::input::emit_utf16_unit_locked(source, unit, source.window_modifiers,
                                          1, false, now, &generated);
      break;
    }
    case WM_UNICHAR: {
      const uint32_t cp = static_cast<uint32_t>(wparam);
      if (cp != 0xFFFFu && cp <= 0x10FFFFu &&
          !(cp >= 0xD800u && cp <= 0xDFFFu)) {
        nrq_input_event event = blank_event(NRQ_INPUT_EVENT_TEXT);
        event.codepoint = cp;
        event.modifiers = source.window_modifiers;
        event.repeat_count = 1;
        push_event(source, event, now, &generated);
      }
      break;
    }
    case WM_MOUSEMOVE: {
      int32_t x = 0;
      int32_t y = 0;
      window_mouse_pos(lparam, &x, &y);
      const uint32_t modifiers =
          window_mouse_modifiers(wparam, source.window_modifiers);
      int32_t held = NRQ_INPUT_BUTTON_NONE;
      if (wparam & MK_LBUTTON) held = NRQ_INPUT_BUTTON_LEFT;
      else if (wparam & MK_RBUTTON) held = NRQ_INPUT_BUTTON_RIGHT;
      else if (wparam & MK_MBUTTON) held = NRQ_INPUT_BUTTON_MIDDLE;
      else if (wparam & MK_XBUTTON1) held = NRQ_INPUT_BUTTON_X1;
      else if (wparam & MK_XBUTTON2) held = NRQ_INPUT_BUTTON_X2;
      push_mouse(source, NRQ_INPUT_EVENT_MOUSE_MOVE, x, y, held, modifiers, 0,
                 0, now, &generated);
      source.window_last_x = x;
      source.window_last_y = y;
      break;
    }
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
    case WM_XBUTTONUP: {
      int32_t x = 0;
      int32_t y = 0;
      window_mouse_pos(lparam, &x, &y);
      const uint32_t modifiers =
          window_mouse_modifiers(wparam, source.window_modifiers);
      const bool down = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN ||
                        msg == WM_MBUTTONDOWN || msg == WM_XBUTTONDOWN;
      int32_t button = NRQ_INPUT_BUTTON_NONE;
      if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) {
        button = NRQ_INPUT_BUTTON_LEFT;
      } else if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP) {
        button = NRQ_INPUT_BUTTON_RIGHT;
      } else if (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP) {
        button = NRQ_INPUT_BUTTON_MIDDLE;
      } else {
        const uint32_t which = static_cast<uint32_t>((wparam >> 16) & 0xFFFFu);
        button = which == XBUTTON2 ? NRQ_INPUT_BUTTON_X2
                                   : NRQ_INPUT_BUTTON_X1;
      }
      push_mouse(source,
                 down ? NRQ_INPUT_EVENT_MOUSE_DOWN : NRQ_INPUT_EVENT_MOUSE_UP,
                 x, y, button, modifiers, 0, 0, now, &generated);
      source.window_last_x = x;
      source.window_last_y = y;
      break;
    }
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
      const int16_t delta =
          static_cast<int16_t>((static_cast<uint64_t>(wparam) >> 16) & 0xFFFFu);
      const int32_t steps = nirq::input::normalize_wheel_delta(delta);
      int32_t x = 0;
      int32_t y = 0;
      window_mouse_pos(lparam, &x, &y);
      if (hwnd != nullptr) {
        POINT point;
        point.x = x;
        point.y = y;
        if (ScreenToClient(static_cast<HWND>(hwnd), &point)) {
          x = point.x;
          y = point.y;
        }
      }
      const uint32_t modifiers =
          window_mouse_modifiers(wparam & 0xFFFFu, source.window_modifiers);
      push_mouse(source, NRQ_INPUT_EVENT_MOUSE_WHEEL, x, y,
                 NRQ_INPUT_BUTTON_NONE, modifiers,
                 msg == WM_MOUSEHWHEEL ? steps : 0,
                 msg == WM_MOUSEWHEEL ? steps : 0, now, &generated);
      source.window_last_x = x;
      source.window_last_y = y;
      break;
    }
    case WM_SIZE: {
      const int32_t width =
          static_cast<int32_t>(static_cast<uint16_t>(lparam & 0xFFFF));
      const int32_t height =
          static_cast<int32_t>(static_cast<uint16_t>((lparam >> 16) & 0xFFFF));
      nrq_input_event event = blank_event(NRQ_INPUT_EVENT_RESIZE);
      event.width = width;
      event.height = height;
      push_event(source, event, now, &generated);
      break;
    }
    case WM_SETFOCUS: {
      nrq_input_event event = blank_event(NRQ_INPUT_EVENT_FOCUS_GAINED);
      push_event(source, event, now, &generated);
      break;
    }
    case WM_KILLFOCUS: {
      source.window_modifiers = 0;
      nrq_input_event event = blank_event(NRQ_INPUT_EVENT_FOCUS_LOST);
      push_event(source, event, now, &generated);
      break;
    }
    case WM_CLOSE: {
      nrq_input_event event = blank_event(NRQ_INPUT_EVENT_CLOSE);
      push_event(source, event, now, &generated);
      break;
    }
    default:
      // Unrelated messages are ignored; the caller's message pump owns them.
      break;
  }
  return generated;
}
