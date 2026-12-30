// runtime/src/audit_internal.h
// Internal trusted-event bridge used by runtime components (capability, secret
// storage, crypto, runtime lifecycle). The Compiler component is reserved for
// catalog validation and has no emitter in this milestone. These functions are
// intentionally not part of the public C ABI: application code cannot select
// the runtime origin, reserved components, reserved categories or catalog
// event names.
#pragma once

#include <cstdint>

namespace nirq::audit {

enum class Component {
  Capability,
  Secret,
  Crypto,
  Compiler,
  Runtime,
};

// Emits one trusted runtime event through the process audit sink. `resource` is
// hashed before persistence; `authority` and `correlation` must already be safe
// opaque identifiers (for example "cap-12" or "key-4"). Returns NRQ_AUDIT_OK
// when persisted or when auditing is not configured (the undelivered counter
// is incremented, so the condition is observable through status). Returns an
// error when a configured sink rejects the event.
int32_t emit_trusted(Component component, const char* event,
                     const char* outcome, const char* reason,
                     const char* operation, const char* resource,
                     const char* authority, const char* correlation,
                     int64_t detail = 0);

// Emits a lifecycle event while the audit runtime is initializing. It bypasses
// recursion guards for audit-init failures but still uses the configured sink
// when available. Returns OK on success or the sink error.
int32_t emit_audit_lifecycle(const char* event, const char* outcome,
                             const char* reason, int64_t detail = 0);

// Called by nrq_runtime_shutdown before other native resources retire. Flushes
// and closes the configured sink; no-op when auditing is not configured.
void shutdown();

// Internal raw log read used only by the S2 capability-mediated audit reader.
// The returned buffer is freed with free_read_buffer.
int32_t read_log_file(const char* log_path, char** out_text, size_t* out_len);
void free_read_buffer(void* pointer);

// True when the emit failure must fail the calling protected operation: the
// sink is configured in required mode and delivery failed. Unconfigured
// auditing (where the event was not expected to persist) returns false.
bool delivery_required_failure(int32_t emit_status);

}  // namespace nirq::audit
