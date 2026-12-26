// runtime/src/input_common.cpp
// Shared input event queue, generation-token registry, UTF-16 text helper,
// and platform-independent public C ABI entry points.

#include "input_internal.h"

#include "nirqoba/runtime/time_ops.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <unordered_map>

namespace nirq {

namespace input {

namespace {

std::mutex g_registry_mutex;
std::unordered_map<uint64_t, SourcePtr> g_sources;
std::atomic<uint64_t> g_next_token{1};
thread_local int32_t g_last_error = NRQ_INPUT_OK;

uint64_t token_from_handle(const void* handle) {
  return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
}

int64_t deadline_from_timeout_ms(int32_t timeout_ms) {
  if (timeout_ms < 0) return std::numeric_limits<int64_t>::max();
  const int64_t now = monotonic_ns();
  const int64_t delta = static_cast<int64_t>(timeout_ms) * 1000000LL;
  if (now > std::numeric_limits<int64_t>::max() - delta) {
    return std::numeric_limits<int64_t>::max();
  }
  return now + delta;
}

int32_t remaining_timeout_ms(int64_t deadline) {
  if (deadline == std::numeric_limits<int64_t>::max()) return -1;
  const int64_t now = monotonic_ns();
  if (now >= deadline) return 0;
  const int64_t delta_ns = deadline - now;
  const int64_t ms = (delta_ns + 999999LL) / 1000000LL;
  if (ms > static_cast<int64_t>(INT32_MAX)) return INT32_MAX;
  return static_cast<int32_t>(ms);
}

bool valid_timeout(int32_t timeout_ms) {
  return timeout_ms == -1 || timeout_ms >= 0;
}

}  // namespace

Source::Source(int32_t source_kind) : kind(source_kind) {}

Source::~Source() { input_platform_source_close(*this); }

void set_last_error(int32_t code) { g_last_error = code; }

int64_t live_count() {
  std::lock_guard<std::mutex> lock(g_registry_mutex);
  return static_cast<int64_t>(g_sources.size());
}

uint64_t new_token() {
  for (;;) {
    uint64_t token = g_next_token.fetch_add(1, std::memory_order_relaxed);
    if (token != 0) return token;
  }
}

int32_t acquire(const void* handle, SourcePtr& out, int32_t expected_kind) {
  const uint64_t token = token_from_handle(handle);
  if (token == 0) {
    set_last_error(NRQ_INPUT_ERR_INVALID);
    return NRQ_INPUT_ERR_INVALID;
  }
  std::lock_guard<std::mutex> lock(g_registry_mutex);
  const auto found = g_sources.find(token);
  if (found == g_sources.end()) {
    set_last_error(NRQ_INPUT_ERR_INVALID);
    return NRQ_INPUT_ERR_INVALID;
  }
  if (expected_kind != 0 && found->second->kind != expected_kind) {
    set_last_error(NRQ_INPUT_ERR_INVALID);
    return NRQ_INPUT_ERR_INVALID;
  }
  out = found->second;
  return NRQ_INPUT_OK;
}

void destroy_handle(void* handle) {
  const uint64_t token = token_from_handle(handle);
  if (token == 0) return;
  SourcePtr removed;
  {
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    const auto found = g_sources.find(token);
    if (found == g_sources.end()) return;
    removed = found->second;
    g_sources.erase(found);
  }
  removed.reset();
}

bool emit_locked(Source& source, nrq_input_event event, int64_t timestamp_ns) {
  event.source_kind = source.kind;
  event.timestamp_ns = timestamp_ns;
  event.sequence = source.next_sequence;
  source.next_sequence += 1;
  if (source.count >= kQueueCapacity) {
    source.overflow_count += 1;
    return false;
  }
  const size_t index = (source.head + source.count) % kQueueCapacity;
  source.queue[index] = event;
  source.count += 1;
  return true;
}

int32_t pop_locked(Source& source, nrq_input_event* out, int32_t capacity) {
  if (out == nullptr || capacity <= 0) return 0;
  int32_t popped = 0;
  while (popped < capacity && source.count > 0) {
    out[popped] = source.queue[source.head];
    source.head = (source.head + 1) % kQueueCapacity;
    source.count -= 1;
    popped += 1;
  }
  return popped;
}

int64_t monotonic_ns() { return nrq_monotonic_ns(); }

int32_t normalize_wheel_delta(int16_t delta) {
  if (delta == 0) return 0;
  int32_t steps = static_cast<int32_t>(delta) / 120;
  if (steps == 0) steps = delta > 0 ? 1 : -1;
  return steps;
}

void emit_utf16_unit_locked(Source& source, uint16_t unit, uint32_t modifiers,
                            int32_t repeat_count, bool repeat_flag,
                            int64_t timestamp_ns, int32_t* generated) {
  const int32_t repeat = repeat_count > 0 ? repeat_count : 1;
  const uint32_t flags = repeat_flag ? NRQ_INPUT_FLAG_REPEAT : 0u;
  auto push_text = [&](uint32_t cp, int32_t count) {
    nrq_input_event event{};
    event.kind = NRQ_INPUT_EVENT_TEXT;
    event.codepoint = cp;
    event.modifiers = modifiers;
    event.repeat_count = count > 0 ? count : 1;
    event.flags = flags;
    emit_locked(source, event, timestamp_ns);
    if (generated) *generated += 1;
  };
  if (unit >= 0xD800u && unit <= 0xDBFFu) {
    if (source.pending_high_surrogate != 0) push_text(0xFFFDu, 1);
    source.pending_high_surrogate = unit;
    return;
  }
  if (unit >= 0xDC00u && unit <= 0xDFFFu) {
    if (source.pending_high_surrogate != 0) {
      const uint32_t high = source.pending_high_surrogate;
      source.pending_high_surrogate = 0;
      const uint32_t cp = 0x10000u + ((high - 0xD800u) << 10) +
                          static_cast<uint32_t>(unit - 0xDC00u);
      push_text(cp, repeat);
      return;
    }
    push_text(0xFFFDu, repeat);
    return;
  }
  if (source.pending_high_surrogate != 0) {
    push_text(0xFFFDu, 1);
    source.pending_high_surrogate = 0;
  }
  push_text(unit, repeat);
}

}  // namespace input

}  // namespace nirq

using nirq::input::Source;
using nirq::input::SourcePtr;

extern "C" void* nrq_input_create(int32_t kind) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  if (kind != NRQ_INPUT_SOURCE_TERMINAL && kind != NRQ_INPUT_SOURCE_CONSOLE &&
      kind != NRQ_INPUT_SOURCE_WINDOW) {
    nirq::input::set_last_error(NRQ_INPUT_ERR_INVALID);
    return nullptr;
  }
  auto source = std::make_shared<Source>(kind);
  int32_t error = NRQ_INPUT_OK;
  if (!input_platform_source_init(*source, kind, &error)) {
    nirq::input::set_last_error(error == NRQ_INPUT_OK ? NRQ_INPUT_ERR_IO
                                                      : error);
    return nullptr;
  }
  const uint64_t token = nirq::input::new_token();
  {
    std::lock_guard<std::mutex> lock(nirq::input::g_registry_mutex);
    nirq::input::g_sources.emplace(token, source);
  }
  return reinterpret_cast<void*>(static_cast<uintptr_t>(token));
}

extern "C" void nrq_input_destroy(void* handle) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  nirq::input::destroy_handle(handle);
}

extern "C" int32_t nrq_input_kind(const void* handle) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  SourcePtr source;
  const int32_t status = nirq::input::acquire(handle, source);
  if (status != NRQ_INPUT_OK) return status;
  return source->kind;
}

extern "C" int32_t nrq_input_is_tty(const void* handle) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  SourcePtr source;
  const int32_t status = nirq::input::acquire(handle, source);
  if (status != NRQ_INPUT_OK) return status;
  return input_platform_is_tty(*source);
}

extern "C" int64_t nrq_input_live_count(void) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  return nirq::input::live_count();
}

extern "C" int32_t nrq_input_last_error(void) {
  return nirq::input::g_last_error;
}

extern "C" int32_t nrq_input_console_raw(void* handle, int32_t enable) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  SourcePtr source;
  const int32_t status = nirq::input::acquire(
      handle, source, NRQ_INPUT_SOURCE_CONSOLE);
  if (status != NRQ_INPUT_OK) return status;
  const int32_t result =
      input_platform_console_raw(*source, enable != 0);
  if (result < 0) nirq::input::set_last_error(result);
  return result;
}

extern "C" int32_t nrq_input_console_is_raw(const void* handle) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  SourcePtr source;
  const int32_t status = nirq::input::acquire(
      handle, source, NRQ_INPUT_SOURCE_CONSOLE);
  if (status != NRQ_INPUT_OK) return status;
  return input_platform_console_is_raw(*source);
}

extern "C" int32_t nrq_input_wait(void* handle, int32_t timeout_ms) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  if (!nirq::input::valid_timeout(timeout_ms)) {
    nirq::input::set_last_error(NRQ_INPUT_ERR_INVALID);
    return NRQ_INPUT_ERR_INVALID;
  }
  SourcePtr source;
  const int32_t status = nirq::input::acquire(handle, source);
  if (status != NRQ_INPUT_OK) return status;

  if (source->kind != NRQ_INPUT_SOURCE_CONSOLE) {
    std::lock_guard<std::mutex> lock(source->mutex);
    return source->count > 0 ? 1 : 0;
  }

  const int64_t deadline = nirq::input::deadline_from_timeout_ms(timeout_ms);
  for (;;) {
    {
      std::lock_guard<std::mutex> lock(source->mutex);
      if (source->count > 0) return 1;
    }
    const int32_t remaining = nirq::input::remaining_timeout_ms(deadline);
    bool ready = false;
    const int32_t wait_status =
        input_platform_console_wait(*source, remaining, &ready);
    if (wait_status != NRQ_INPUT_OK) {
      nirq::input::set_last_error(wait_status);
      return wait_status;
    }
    if (ready) {
      const int64_t now = nirq::input::monotonic_ns();
      const int32_t pump_status =
          input_platform_console_pump(*source, now);
      if (pump_status != NRQ_INPUT_OK) {
        nirq::input::set_last_error(pump_status);
        return pump_status;
      }
      {
        std::lock_guard<std::mutex> lock(source->mutex);
        if (source->count > 0) return 1;
      }
    }
    if (nirq::input::remaining_timeout_ms(deadline) == 0) return 0;
    if (ready) nrq_time_sleep_ms(1);
  }
}

extern "C" int32_t nrq_input_read(void* handle, nrq_input_event* out,
                                  int32_t capacity, int32_t timeout_ms) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  if (!nirq::input::valid_timeout(timeout_ms) || capacity < 0 ||
      (capacity > 0 && out == nullptr)) {
    nirq::input::set_last_error(NRQ_INPUT_ERR_INVALID);
    return NRQ_INPUT_ERR_INVALID;
  }
  if (capacity == 0) return 0;
  SourcePtr source;
  const int32_t status = nirq::input::acquire(handle, source);
  if (status != NRQ_INPUT_OK) return status;

  if (source->kind != NRQ_INPUT_SOURCE_CONSOLE) {
    std::lock_guard<std::mutex> lock(source->mutex);
    return nirq::input::pop_locked(*source, out, capacity);
  }

  const int64_t deadline = nirq::input::deadline_from_timeout_ms(timeout_ms);
  for (;;) {
    {
      std::lock_guard<std::mutex> lock(source->mutex);
      if (source->count > 0) {
        return nirq::input::pop_locked(*source, out, capacity);
      }
    }
    const int32_t remaining = nirq::input::remaining_timeout_ms(deadline);
    bool ready = false;
    const int32_t wait_status =
        input_platform_console_wait(*source, remaining, &ready);
    if (wait_status != NRQ_INPUT_OK) {
      nirq::input::set_last_error(wait_status);
      return wait_status;
    }
    if (ready) {
      const int64_t now = nirq::input::monotonic_ns();
      const int32_t pump_status =
          input_platform_console_pump(*source, now);
      if (pump_status != NRQ_INPUT_OK) {
        nirq::input::set_last_error(pump_status);
        return pump_status;
      }
      std::lock_guard<std::mutex> lock(source->mutex);
      if (source->count > 0) {
        return nirq::input::pop_locked(*source, out, capacity);
      }
    }
    if (nirq::input::remaining_timeout_ms(deadline) == 0) return 0;
    if (ready) nrq_time_sleep_ms(1);
  }
}

extern "C" int32_t nrq_input_feed_bytes(void* handle, const uint8_t* data,
                                        int32_t len) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  if (len < 0 || (len > 0 && data == nullptr)) {
    nirq::input::set_last_error(NRQ_INPUT_ERR_INVALID);
    return NRQ_INPUT_ERR_INVALID;
  }
  SourcePtr source;
  const int32_t status = nirq::input::acquire(
      handle, source, NRQ_INPUT_SOURCE_TERMINAL);
  if (status != NRQ_INPUT_OK) return status;
  if (len == 0) return 0;
  const int64_t now = nirq::input::monotonic_ns();
  std::lock_guard<std::mutex> lock(source->mutex);
  return nirq::input::terminal_feed_locked(*source, data,
                                           static_cast<size_t>(len), now);
}

extern "C" int32_t nrq_input_terminal_flush(void* handle) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  SourcePtr source;
  const int32_t status = nirq::input::acquire(
      handle, source, NRQ_INPUT_SOURCE_TERMINAL);
  if (status != NRQ_INPUT_OK) return status;
  const int64_t now = nirq::input::monotonic_ns();
  int32_t generated = 0;
  std::lock_guard<std::mutex> lock(source->mutex);
  nirq::input::terminal_flush_locked(*source, now, &generated);
  return generated;
}

extern "C" int32_t nrq_input_window_feed(void* handle, void* hwnd,
                                         uint32_t msg, uint64_t wparam,
                                         int64_t lparam) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  SourcePtr source;
  const int32_t status = nirq::input::acquire(
      handle, source, NRQ_INPUT_SOURCE_WINDOW);
  if (status != NRQ_INPUT_OK) return status;
  const int64_t now = nirq::input::monotonic_ns();
  const int32_t result =
      input_platform_window_feed(*source, hwnd, msg, wparam, lparam, now);
  if (result < 0) nirq::input::set_last_error(result);
  return result;
}

extern "C" int64_t nrq_input_overflow_count(const void* handle) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  SourcePtr source;
  const int32_t status = nirq::input::acquire(handle, source);
  if (status != NRQ_INPUT_OK) return status;
  std::lock_guard<std::mutex> lock(source->mutex);
  return source->overflow_count;
}

extern "C" int64_t nrq_input_malformed_count(const void* handle) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  SourcePtr source;
  const int32_t status = nirq::input::acquire(handle, source);
  if (status != NRQ_INPUT_OK) return status;
  std::lock_guard<std::mutex> lock(source->mutex);
  return source->malformed_count;
}

extern "C" uint64_t nrq_input_last_sequence(const void* handle) {
  nirq::input::set_last_error(NRQ_INPUT_OK);
  SourcePtr source;
  const int32_t status = nirq::input::acquire(handle, source);
  if (status != NRQ_INPUT_OK) return 0;
  std::lock_guard<std::mutex> lock(source->mutex);
  return source->next_sequence > 1 ? source->next_sequence - 1 : 0;
}

namespace nirq::runtime {

void release_input_resources(bool wait) noexcept {
  std::unordered_map<uint64_t, nirq::input::SourcePtr> retired;
  try {
    if (wait) {
      std::lock_guard<std::mutex> lock(nirq::input::g_registry_mutex);
      retired.swap(nirq::input::g_sources);
    } else {
      std::unique_lock<std::mutex> lock(nirq::input::g_registry_mutex,
                                        std::try_to_lock);
      if (!lock.owns_lock()) return;
      retired.swap(nirq::input::g_sources);
    }
  } catch (...) {
    return;
  }
  retired.clear();
}

}  // namespace nirq::runtime
