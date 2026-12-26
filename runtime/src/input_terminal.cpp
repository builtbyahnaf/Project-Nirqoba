// runtime/src/input_terminal.cpp
// Portable incremental terminal byte parser: UTF-8 text, control keys,
// xterm/SS3 special keys and modifiers, Kitty CSI-u keyboard events, SGR and
// legacy X10 mouse reports, focus events, resize reports, and OSC/DCS skipping.

#include "input_internal.h"

#include <cstdint>

namespace nirq {

namespace input {

namespace {

nrq_input_event make_event(int32_t kind) {
  nrq_input_event event{};
  event.kind = kind;
  event.repeat_count = 1;
  return event;
}

void emit_event(Source& source, nrq_input_event event, int64_t timestamp_ns,
                int32_t* generated) {
  emit_locked(source, event, timestamp_ns);
  if (generated) *generated += 1;
}

void emit_key(Source& source, int32_t kind, int32_t key_code,
              int32_t scan_code, uint32_t modifiers, int32_t repeat_count,
              bool repeat_flag, int32_t codepoint, int64_t timestamp_ns,
              int32_t* generated) {
  nrq_input_event event = make_event(kind);
  event.key_code = key_code;
  event.scan_code = scan_code;
  event.modifiers = modifiers;
  event.repeat_count = repeat_count > 0 ? repeat_count : 1;
  event.flags = repeat_flag ? NRQ_INPUT_FLAG_REPEAT : 0u;
  event.codepoint = static_cast<uint32_t>(codepoint);
  emit_event(source, event, timestamp_ns, generated);
}

void emit_text(Source& source, uint32_t codepoint, uint32_t modifiers,
               int32_t repeat_count, bool repeat_flag, int64_t timestamp_ns,
               int32_t* generated) {
  nrq_input_event event = make_event(NRQ_INPUT_EVENT_TEXT);
  event.codepoint = codepoint;
  event.modifiers = modifiers;
  event.repeat_count = repeat_count > 0 ? repeat_count : 1;
  event.flags = repeat_flag ? NRQ_INPUT_FLAG_REPEAT : 0u;
  emit_event(source, event, timestamp_ns, generated);
}

void emit_mouse(Source& source, int32_t kind, int32_t x, int32_t y,
                int32_t button, uint32_t modifiers, int32_t wheel_x,
                int32_t wheel_y, int64_t timestamp_ns, int32_t* generated) {
  nrq_input_event event = make_event(kind);
  event.x = x;
  event.y = y;
  event.button = button;
  event.modifiers = modifiers;
  event.wheel_x = wheel_x;
  event.wheel_y = wheel_y;
  emit_event(source, event, timestamp_ns, generated);
}

void emit_resize(Source& source, int32_t width, int32_t height,
                 int64_t timestamp_ns, int32_t* generated) {
  nrq_input_event event = make_event(NRQ_INPUT_EVENT_RESIZE);
  event.width = width;
  event.height = height;
  emit_event(source, event, timestamp_ns, generated);
}

void emit_focus(Source& source, bool gained, int64_t timestamp_ns,
                int32_t* generated) {
  nrq_input_event event =
      make_event(gained ? NRQ_INPUT_EVENT_FOCUS_GAINED
                        : NRQ_INPUT_EVENT_FOCUS_LOST);
  emit_event(source, event, timestamp_ns, generated);
}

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

int32_t map_key_codepoint(uint32_t cp) {
  if (cp == 13) return NRQ_INPUT_KEY_ENTER;
  if (cp == 27) return NRQ_INPUT_KEY_ESCAPE;
  if (cp == 8 || cp == 127) return NRQ_INPUT_KEY_BACKSPACE;
  if (cp == 9) return NRQ_INPUT_KEY_TAB;
  const int32_t ascii = map_ascii_key(cp);
  if (ascii != 0) return ascii;
  if (cp > 0x10FFFFu) return NRQ_INPUT_KEY_UNKNOWN;
  if (cp < 0x20u) return NRQ_INPUT_KEY_UNKNOWN;
  return static_cast<int32_t>(cp);
}

uint32_t xterm_modifiers(uint32_t param) {
  if (param == 0) return 0;
  const uint32_t mask = param > 0 ? param - 1 : 0;
  uint32_t modifiers = 0;
  if (mask & 1u) modifiers |= NRQ_INPUT_MOD_SHIFT;
  if (mask & 2u) modifiers |= NRQ_INPUT_MOD_ALT;
  if (mask & 4u) modifiers |= NRQ_INPUT_MOD_CTRL;
  if (mask & 8u) modifiers |= NRQ_INPUT_MOD_META;
  return modifiers;
}

void handle_terminal_control(Source& source, uint8_t byte, int64_t timestamp_ns,
                             int32_t* generated) {
  switch (byte) {
    case 0x0D:
    case 0x0A:
      emit_key(source, NRQ_INPUT_EVENT_KEY_DOWN, NRQ_INPUT_KEY_ENTER, 0, 0, 1,
               false, 0, timestamp_ns, generated);
      emit_text(source, byte, 0, 1, false, timestamp_ns, generated);
      break;
    case 0x09:
      emit_key(source, NRQ_INPUT_EVENT_KEY_DOWN, NRQ_INPUT_KEY_TAB, 0, 0, 1,
               false, 0, timestamp_ns, generated);
      emit_text(source, 9, 0, 1, false, timestamp_ns, generated);
      break;
    case 0x08:
    case 0x7F:
      emit_key(source, NRQ_INPUT_EVENT_KEY_DOWN, NRQ_INPUT_KEY_BACKSPACE, 0, 0,
               1, false, 0, timestamp_ns, generated);
      break;
    default:
      // Other C0 bytes are lossless text input (for example Ctrl+C = 0x03).
      emit_text(source, byte, 0, 1, false, timestamp_ns, generated);
      break;
  }
}

void process_ground_byte(Source& source, uint8_t byte, int64_t timestamp_ns,
                         int32_t* generated);

void utf8_reset(Source& source) {
  source.utf8_need = 0;
  source.utf8_total = 0;
  source.utf8_cp = 0;
}

void utf8_complete(Source& source, int64_t timestamp_ns, int32_t* generated) {
  const uint32_t cp = source.utf8_cp;
  const uint8_t total = source.utf8_total;
  bool invalid = false;
  if (total == 2 && cp < 0x80u) invalid = true;
  if (total == 3 && (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu))) {
    invalid = true;
  }
  if (total == 4 && (cp < 0x10000u || cp > 0x10FFFFu)) invalid = true;
  utf8_reset(source);
  if (invalid) {
    source.malformed_count += 1;
    emit_text(source, 0xFFFDu, 0, 1, false, timestamp_ns, generated);
  } else {
    emit_text(source, cp, 0, 1, false, timestamp_ns, generated);
  }
}

void process_ground_byte(Source& source, uint8_t byte, int64_t timestamp_ns,
                         int32_t* generated) {
  if (source.utf8_need > 0) {
    if ((byte & 0xC0u) == 0x80u) {
      source.utf8_cp = (source.utf8_cp << 6) | (byte & 0x3Fu);
      source.utf8_need -= 1;
      if (source.utf8_need == 0) {
        utf8_complete(source, timestamp_ns, generated);
      }
      return;
    }
    source.malformed_count += 1;
    utf8_reset(source);
    emit_text(source, 0xFFFDu, 0, 1, false, timestamp_ns, generated);
    process_ground_byte(source, byte, timestamp_ns, generated);
    return;
  }

  if (byte == 0x1B) {
    source.parser_state = kEscape;
    return;
  }
  if (byte < 0x20u || byte == 0x7Fu) {
    handle_terminal_control(source, byte, timestamp_ns, generated);
    return;
  }
  if (byte < 0x80u) {
    emit_text(source, byte, 0, 1, false, timestamp_ns, generated);
    return;
  }
  if (byte >= 0xC2u && byte <= 0xDFu) {
    source.utf8_cp = byte & 0x1Fu;
    source.utf8_need = 1;
    source.utf8_total = 2;
    return;
  }
  if (byte >= 0xE0u && byte <= 0xEFu) {
    source.utf8_cp = byte & 0x0Fu;
    source.utf8_need = 2;
    source.utf8_total = 3;
    return;
  }
  if (byte >= 0xF0u && byte <= 0xF4u) {
    source.utf8_cp = byte & 0x07u;
    source.utf8_need = 3;
    source.utf8_total = 4;
    return;
  }
  source.malformed_count += 1;
  emit_text(source, 0xFFFDu, 0, 1, false, timestamp_ns, generated);
}

void csi_reset(Source& source) {
  source.csi_prefix = 0;
  source.csi_intermediate = 0;
  source.csi_overflow = false;
  source.csi_in_sub = false;
  source.csi_have_sub = false;
  source.csi_has_cur = false;
  source.csi_param_count = 0;
  source.csi_cur = 0;
  source.csi_sub_cur = 0;
  for (uint32_t index = 0; index < 8; ++index) {
    source.csi_params[index] = 0;
    source.csi_subs[index] = 0;
  }
}

void csi_finalize_param(Source& source) {
  if (!source.csi_has_cur && !source.csi_have_sub) return;
  if (source.csi_param_count >= 8) {
    source.csi_overflow = true;
  } else {
    source.csi_params[source.csi_param_count] = source.csi_cur;
    source.csi_subs[source.csi_param_count] =
        source.csi_have_sub ? source.csi_sub_cur : 0;
    source.csi_param_count += 1;
  }
  source.csi_cur = 0;
  source.csi_sub_cur = 0;
  source.csi_in_sub = false;
  source.csi_have_sub = false;
  source.csi_has_cur = false;
}

// Decodes mouse button/modifier bits shared by SGR and legacy X10 reports.
// Returns true when the report was a wheel event; otherwise fills kind/button.
bool decode_mouse_bits(uint32_t bits, bool release, int32_t* kind,
                       int32_t* button, uint32_t* modifiers, int32_t* wheel_x,
                       int32_t* wheel_y) {
  *kind = NRQ_INPUT_EVENT_NONE;
  *button = NRQ_INPUT_BUTTON_NONE;
  *wheel_x = 0;
  *wheel_y = 0;
  *modifiers = 0;
  if (bits & 4u) *modifiers |= NRQ_INPUT_MOD_SHIFT;
  if (bits & 8u) *modifiers |= NRQ_INPUT_MOD_ALT;
  if (bits & 16u) *modifiers |= NRQ_INPUT_MOD_CTRL;

  const uint32_t low = bits & 3u;
  if (bits & 64u) {
    *kind = NRQ_INPUT_EVENT_MOUSE_WHEEL;
    if (low == 0u) {
      *wheel_y = 1;
    } else if (low == 1u) {
      *wheel_y = -1;
    } else if (low == 2u) {
      *wheel_x = -1;
    } else {
      *wheel_x = 1;
    }
    return true;
  }

  int32_t resolved_button = NRQ_INPUT_BUTTON_NONE;
  if ((bits & 128u) != 0u) {
    resolved_button = (low == 0u) ? NRQ_INPUT_BUTTON_X1 : NRQ_INPUT_BUTTON_X2;
  } else if (low == 0u) {
    resolved_button = NRQ_INPUT_BUTTON_LEFT;
  } else if (low == 1u) {
    resolved_button = NRQ_INPUT_BUTTON_MIDDLE;
  } else if (low == 2u) {
    resolved_button = NRQ_INPUT_BUTTON_RIGHT;
  }

  if (bits & 32u) {
    *kind = NRQ_INPUT_EVENT_MOUSE_MOVE;
    *button = resolved_button;
  } else if (release || low == 3u) {
    *kind = NRQ_INPUT_EVENT_MOUSE_UP;
    *button = resolved_button;
  } else {
    *kind = NRQ_INPUT_EVENT_MOUSE_DOWN;
    *button = resolved_button;
  }
  return false;
}

void emit_mouse_report(Source& source, uint32_t bits, bool release, int32_t x,
                       int32_t y, int64_t timestamp_ns, int32_t* generated) {
  int32_t kind = NRQ_INPUT_EVENT_NONE;
  int32_t button = NRQ_INPUT_BUTTON_NONE;
  uint32_t modifiers = 0;
  int32_t wheel_x = 0;
  int32_t wheel_y = 0;
  decode_mouse_bits(bits, release, &kind, &button, &modifiers, &wheel_x,
                    &wheel_y);
  if (kind == NRQ_INPUT_EVENT_NONE) return;
  emit_mouse(source, kind, x, y, button, modifiers, wheel_x, wheel_y,
             timestamp_ns, generated);
}

void handle_csi(Source& source, uint8_t final_byte, int64_t timestamp_ns,
                int32_t* generated) {
  const uint32_t count = source.csi_param_count;
  const char prefix = source.csi_prefix;

  if (source.csi_overflow) {
    source.malformed_count += 1;
    return;
  }

  if (prefix == '<' && (final_byte == 'M' || final_byte == 'm')) {
    if (count < 3u) {
      source.malformed_count += 1;
      return;
    }
    const uint32_t bits = source.csi_params[0];
    const int32_t x = source.csi_params[1] > 0u
                          ? static_cast<int32_t>(source.csi_params[1] - 1u)
                          : 0;
    const int32_t y = source.csi_params[2] > 0u
                          ? static_cast<int32_t>(source.csi_params[2] - 1u)
                          : 0;
    emit_mouse_report(source, bits, final_byte == 'm', x, y, timestamp_ns,
                      generated);
    return;
  }

  if (prefix != 0) {
    // Private-parameter CSI sequences (for example CSI ?25h or CSI >0c) are
    // responses/controls from the terminal, not keyboard input. They are
    // well-formed, so skip them without counting a parse error.
    return;
  }

  if (final_byte == 'I' || final_byte == 'O') {
    if (count == 0u) {
      emit_focus(source, final_byte == 'I', timestamp_ns, generated);
    } else {
      source.malformed_count += 1;
    }
    return;
  }

  if (final_byte == 'M') {
    // Legacy X10 mouse report is handled by the caller switching to kX10.
    return;
  }

  if (final_byte == 'A' || final_byte == 'B' || final_byte == 'C' ||
      final_byte == 'D' || final_byte == 'H' || final_byte == 'F' ||
      final_byte == 'P' || final_byte == 'Q' || final_byte == 'R' ||
      final_byte == 'S') {
    int32_t key = NRQ_INPUT_KEY_UNKNOWN;
    switch (final_byte) {
      case 'A': key = NRQ_INPUT_KEY_UP; break;
      case 'B': key = NRQ_INPUT_KEY_DOWN; break;
      case 'C': key = NRQ_INPUT_KEY_RIGHT; break;
      case 'D': key = NRQ_INPUT_KEY_LEFT; break;
      case 'H': key = NRQ_INPUT_KEY_HOME; break;
      case 'F': key = NRQ_INPUT_KEY_END; break;
      case 'P': key = NRQ_INPUT_KEY_F1; break;
      case 'Q': key = NRQ_INPUT_KEY_F2; break;
      case 'R': key = NRQ_INPUT_KEY_F3; break;
      case 'S': key = NRQ_INPUT_KEY_F4; break;
      default: break;
    }
    const uint32_t mod_param = count >= 2u ? source.csi_params[1] : 0u;
    emit_key(source, NRQ_INPUT_EVENT_KEY_DOWN, key, 0, xterm_modifiers(mod_param),
             1, false, 0, timestamp_ns, generated);
    return;
  }

  if (final_byte == '~') {
    if (count == 0u) {
      source.malformed_count += 1;
      return;
    }
    const uint32_t code = source.csi_params[0];
    int32_t key = NRQ_INPUT_KEY_UNKNOWN;
    switch (code) {
      case 2: key = NRQ_INPUT_KEY_INSERT; break;
      case 3: key = NRQ_INPUT_KEY_DELETE; break;
      case 5: key = NRQ_INPUT_KEY_PAGE_UP; break;
      case 6: key = NRQ_INPUT_KEY_PAGE_DOWN; break;
      case 7: key = NRQ_INPUT_KEY_HOME; break;
      case 8: key = NRQ_INPUT_KEY_END; break;
      case 11: key = NRQ_INPUT_KEY_F1; break;
      case 12: key = NRQ_INPUT_KEY_F2; break;
      case 13: key = NRQ_INPUT_KEY_F3; break;
      case 14: key = NRQ_INPUT_KEY_F4; break;
      case 15: key = NRQ_INPUT_KEY_F5; break;
      case 17: key = NRQ_INPUT_KEY_F6; break;
      case 18: key = NRQ_INPUT_KEY_F7; break;
      case 19: key = NRQ_INPUT_KEY_F8; break;
      case 20: key = NRQ_INPUT_KEY_F9; break;
      case 21: key = NRQ_INPUT_KEY_F10; break;
      case 23: key = NRQ_INPUT_KEY_F11; break;
      case 24: key = NRQ_INPUT_KEY_F12; break;
      case 25: key = NRQ_INPUT_KEY_F13; break;
      case 26: key = NRQ_INPUT_KEY_F14; break;
      case 28: key = NRQ_INPUT_KEY_F15; break;
      case 29: key = NRQ_INPUT_KEY_F16; break;
      case 31: key = NRQ_INPUT_KEY_F17; break;
      case 32: key = NRQ_INPUT_KEY_F18; break;
      case 34: key = NRQ_INPUT_KEY_F19; break;
      case 35: key = NRQ_INPUT_KEY_F20; break;
      default: break;
    }
    if (key == NRQ_INPUT_KEY_UNKNOWN) {
      source.malformed_count += 1;
      return;
    }
    const uint32_t mod_param = count >= 2u ? source.csi_params[1] : 0u;
    emit_key(source, NRQ_INPUT_EVENT_KEY_DOWN, key, 0, xterm_modifiers(mod_param),
             1, false, 0, timestamp_ns, generated);
    return;
  }

  if (final_byte == 'u') {
    // Kitty keyboard protocol: CSI codepoint[;modifiers[:event]] u
    if (count == 0u) {
      source.malformed_count += 1;
      return;
    }
    const uint32_t cp = source.csi_params[0];
    if (cp > 0x10FFFFu) {
      source.malformed_count += 1;
      return;
    }
    const uint32_t mod_param = count >= 2u ? source.csi_params[1] : 0u;
    const uint32_t event_kind = count >= 2u ? source.csi_subs[1] : 0u;
    const uint32_t modifiers = xterm_modifiers(mod_param);
    const int32_t key = map_key_codepoint(cp);
    bool release = false;
    bool repeat = false;
    if (event_kind == 2u) {
      repeat = true;
    } else if (event_kind == 3u) {
      release = true;
    } else if (event_kind != 0u && event_kind != 1u) {
      source.malformed_count += 1;
      return;
    }
    emit_key(source, release ? NRQ_INPUT_EVENT_KEY_UP : NRQ_INPUT_EVENT_KEY_DOWN,
             key, 0, modifiers, 1, repeat, 0, timestamp_ns, generated);
    if (!release) {
      emit_text(source, cp, modifiers, 1, repeat, timestamp_ns, generated);
    }
    return;
  }

  if (final_byte == 't') {
    // Portable resize report accepted by the byte parser: CSI 8;rows;cols t.
    if (count >= 3u && source.csi_params[0] == 8u) {
      const int32_t height = static_cast<int32_t>(source.csi_params[1]);
      const int32_t width = static_cast<int32_t>(source.csi_params[2]);
      if (height > 0 && width > 0) {
        emit_resize(source, width, height, timestamp_ns, generated);
        return;
      }
    }
    source.malformed_count += 1;
    return;
  }

  // Unknown but well-formed CSI sequence is ignored without poisoning input.
}

void process_escape_byte(Source& source, uint8_t byte, int64_t timestamp_ns,
                         int32_t* generated) {
  if (byte == '[') {
    csi_reset(source);
    source.parser_state = kCsi;
    return;
  }
  if (byte == 'O') {
    source.parser_state = kSs3;
    return;
  }
  if (byte == ']') {
    source.parser_state = kString;
    source.vt_string_is_osc = true;
    source.vt_string_len = 0;
    return;
  }
  if (byte == 'P' || byte == 'X' || byte == '^' || byte == '_') {
    source.parser_state = kString;
    source.vt_string_is_osc = false;
    source.vt_string_len = 0;
    return;
  }
  if (byte == 0x1B) {
    emit_key(source, NRQ_INPUT_EVENT_KEY_DOWN, NRQ_INPUT_KEY_ESCAPE, 0, 0, 1,
             false, 0, timestamp_ns, generated);
    return;
  }
  // ESC followed by a non-sequence byte: report the Escape key, then process
  // the byte as ordinary input instead of silently swallowing it.
  emit_key(source, NRQ_INPUT_EVENT_KEY_DOWN, NRQ_INPUT_KEY_ESCAPE, 0, 0, 1,
           false, 0, timestamp_ns, generated);
  source.parser_state = kGround;
  process_ground_byte(source, byte, timestamp_ns, generated);
}

void process_csi_byte(Source& source, uint8_t byte, int64_t timestamp_ns,
                      int32_t* generated) {
  if (byte == 0x1B) {
    source.malformed_count += 1;
    csi_reset(source);
    source.parser_state = kEscape;
    return;
  }
  if (byte < 0x20u) {
    source.malformed_count += 1;
    csi_reset(source);
    source.parser_state = kGround;
    process_ground_byte(source, byte, timestamp_ns, generated);
    return;
  }
  if (byte == 0x7Fu) return;

  if (byte >= 0x3Cu && byte <= 0x3Fu) {
    if (source.csi_param_count == 0u && !source.csi_has_cur &&
        !source.csi_in_sub && source.csi_prefix == 0 &&
        source.csi_intermediate == 0) {
      source.csi_prefix = static_cast<char>(byte);
    } else {
      source.csi_overflow = true;
    }
    return;
  }
  if (byte >= '0' && byte <= '9') {
    const uint32_t digit = static_cast<uint32_t>(byte - '0');
    if (source.csi_overflow) return;
    if (source.csi_in_sub) {
      if (source.csi_sub_cur < 100000000u) {
        source.csi_sub_cur = source.csi_sub_cur * 10u + digit;
      }
    } else {
      if (source.csi_cur < 100000000u) {
        source.csi_cur = source.csi_cur * 10u + digit;
      }
      source.csi_has_cur = true;
    }
    return;
  }
  if (byte == ':') {
    if (!source.csi_in_sub) {
      source.csi_in_sub = true;
      source.csi_have_sub = true;
      source.csi_sub_cur = 0;
    }
    return;
  }
  if (byte == ';') {
    csi_finalize_param(source);
    return;
  }
  if (byte >= 0x20u && byte <= 0x2Fu) {
    if (source.csi_intermediate == 0) {
      source.csi_intermediate = static_cast<char>(byte);
    } else {
      source.csi_overflow = true;
    }
    return;
  }
  if (byte >= 0x40u && byte <= 0x7Eu) {
    csi_finalize_param(source);
    const bool x10_start = byte == 'M' && source.csi_prefix == 0 &&
                           source.csi_param_count == 0 &&
                           source.csi_intermediate == 0 &&
                           !source.csi_overflow;
    if (x10_start) {
      source.x10_have = 0;
      source.parser_state = kX10;
      csi_reset(source);
      return;
    }
    handle_csi(source, byte, timestamp_ns, generated);
    csi_reset(source);
    source.parser_state = kGround;
    return;
  }
  // Bytes outside the CSI grammar abort the sequence deterministically.
  source.malformed_count += 1;
  csi_reset(source);
  source.parser_state = kGround;
}

void process_ss3_byte(Source& source, uint8_t byte, int64_t timestamp_ns,
                      int32_t* generated) {
  int32_t key = NRQ_INPUT_KEY_UNKNOWN;
  switch (byte) {
    case 'A': key = NRQ_INPUT_KEY_UP; break;
    case 'B': key = NRQ_INPUT_KEY_DOWN; break;
    case 'C': key = NRQ_INPUT_KEY_RIGHT; break;
    case 'D': key = NRQ_INPUT_KEY_LEFT; break;
    case 'H': key = NRQ_INPUT_KEY_HOME; break;
    case 'F': key = NRQ_INPUT_KEY_END; break;
    case 'P': key = NRQ_INPUT_KEY_F1; break;
    case 'Q': key = NRQ_INPUT_KEY_F2; break;
    case 'R': key = NRQ_INPUT_KEY_F3; break;
    case 'S': key = NRQ_INPUT_KEY_F4; break;
    default: break;
  }
  if (key == NRQ_INPUT_KEY_UNKNOWN) {
    source.malformed_count += 1;
  } else {
    emit_key(source, NRQ_INPUT_EVENT_KEY_DOWN, key, 0, 0, 1, false, 0,
             timestamp_ns, generated);
  }
  source.parser_state = kGround;
}

void process_x10_byte(Source& source, uint8_t byte, int64_t timestamp_ns,
                      int32_t* generated) {
  source.x10_bytes[source.x10_have] = byte;
  source.x10_have += 1;
  if (source.x10_have < 3) return;
  source.x10_have = 0;
  source.parser_state = kGround;
  if (source.x10_bytes[0] < 32 || source.x10_bytes[1] < 32 ||
      source.x10_bytes[2] < 32) {
    source.malformed_count += 1;
    return;
  }
  const uint32_t bits = static_cast<uint32_t>(source.x10_bytes[0] - 32);
  const int32_t x = static_cast<int32_t>(source.x10_bytes[1] - 32) - 1;
  const int32_t y = static_cast<int32_t>(source.x10_bytes[2] - 32) - 1;
  emit_mouse_report(source, bits, false, x, y, timestamp_ns, generated);
}

void process_string_byte(Source& source, uint8_t byte, int32_t* generated) {
  (void)generated;
  if (source.parser_state == kStringEscape) {
    if (byte == '\\') {
      source.parser_state = kGround;
      return;
    }
    if (byte == 0x1B) {
      return;
    }
    source.parser_state = kString;
    return;
  }
  if (source.vt_string_is_osc && byte == 0x07) {
    source.parser_state = kGround;
    return;
  }
  if (byte == 0x1B) {
    source.parser_state = kStringEscape;
    return;
  }
  source.vt_string_len += 1;
  if (source.vt_string_len > 4096u) {
    source.malformed_count += 1;
    source.parser_state = kGround;
    source.vt_string_len = 0;
  }
}

}  // namespace

void terminal_reset_parser(Source& source) {
  source.parser_state = kGround;
  utf8_reset(source);
  csi_reset(source);
  source.vt_string_is_osc = false;
  source.vt_string_len = 0;
  source.x10_have = 0;
}

int32_t terminal_feed_locked(Source& source, const uint8_t* data, size_t len,
                             int64_t timestamp_ns) {
  if (data == nullptr && len > 0) return NRQ_INPUT_ERR_INVALID;
  int32_t generated = 0;
  for (size_t index = 0; index < len; ++index) {
    const uint8_t byte = data[index];
    switch (source.parser_state) {
      case kGround:
        process_ground_byte(source, byte, timestamp_ns, &generated);
        break;
      case kEscape:
        process_escape_byte(source, byte, timestamp_ns, &generated);
        break;
      case kCsi:
        process_csi_byte(source, byte, timestamp_ns, &generated);
        break;
      case kSs3:
        process_ss3_byte(source, byte, timestamp_ns, &generated);
        break;
      case kString:
      case kStringEscape:
        process_string_byte(source, byte, &generated);
        break;
      case kX10:
        process_x10_byte(source, byte, timestamp_ns, &generated);
        break;
      default:
        source.parser_state = kGround;
        source.malformed_count += 1;
        break;
    }
  }
  return generated;
}

void terminal_flush_locked(Source& source, int64_t timestamp_ns,
                           int32_t* generated) {
  if (source.parser_state == kEscape) {
    emit_key(source, NRQ_INPUT_EVENT_KEY_DOWN, NRQ_INPUT_KEY_ESCAPE, 0, 0, 1,
             false, 0, timestamp_ns, generated);
    source.parser_state = kGround;
    return;
  }
  if (source.utf8_need > 0) {
    source.malformed_count += 1;
    utf8_reset(source);
    emit_text(source, 0xFFFDu, 0, 1, false, timestamp_ns, generated);
    return;
  }
  if (source.parser_state != kGround) {
    source.malformed_count += 1;
    terminal_reset_parser(source);
  }
}

}  // namespace input

}  // namespace nirq
