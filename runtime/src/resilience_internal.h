// runtime/src/resilience_internal.h
// Internal helpers shared by the S9 resilience runtime sources.
#pragma once

#include <cstdint>
#include <string>

#include "audit_internal.h"
#include "nirqoba/runtime/resilience.h"

namespace nirq::resilience {

// Emits one trusted runtime resilience event through S5. Resources are hashed
// by the audit runtime; callers pass only opaque identifiers or stable names,
// never payloads, keys, raw capability tokens or application data.
int32_t emit_event(const char* event, const char* outcome, const char* reason,
                   const char* operation, const char* resource,
                   int64_t detail = 0);

// True when a configured required-mode audit delivery failure must block the
// calling protected operation.
bool audit_blocks(int32_t emit_status);

inline std::string task_label(uint64_t task_id) {
  return "task-" + std::to_string(task_id);
}

inline std::string supervisor_label(uint64_t supervisor_id) {
  return "sup-" + std::to_string(supervisor_id);
}

}  // namespace nirq::resilience
