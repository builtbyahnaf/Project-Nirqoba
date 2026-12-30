// runtime/include/nirqoba/runtime/audit.h
// Structured security auditing and tamper-evident records for Nirqoba S5
// (1.254-beta).
//
// The audit runtime records evidence about security decisions made by other
// components (runtime capabilities, S3 secret storage, S4 cryptography, NVE
// runtime guard rejections, runtime lifecycle). Compiler catalog entries are
// emitted by the compiler through nrq_audit_emit_compiler_event with origin
// "compiler" when an audit sink is configured; without a sink the call
// reports NRQ_AUDIT_ERR_NOT_CONFIGURED and records no event. The audit runtime
// is not a policy engine: it does not grant, deny, or alter those decisions.
//
// A configured sink writes canonical, versioned JSON Lines records. Each
// record is chained to the previous record with HMAC-SHA256 using a provider
// key. Local HMAC chains prove consistency only under the trust boundary that
// the attacker cannot rewrite both the log and every independently held key
// and checkpoint. Independent checkpoints store the authenticated sequence and
// chain head outside the log so rollback, truncation and complete local log
// replacement are detectable as long as the anchor is not controlled by the
// attacker.
//
// All functions return NRQ_AUDIT_OK (0) or a negative NRQ_AUDIT_ERR_* value.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRQ_AUDIT_OK 0
#define NRQ_AUDIT_ERR_INVALID (-1)
#define NRQ_AUDIT_ERR_UNSUPPORTED (-2)
#define NRQ_AUDIT_ERR_CONFIG (-3)
#define NRQ_AUDIT_ERR_STORAGE (-4)
#define NRQ_AUDIT_ERR_BACKPRESSURE (-5)
#define NRQ_AUDIT_ERR_INTEGRITY (-6)
#define NRQ_AUDIT_ERR_KEY (-7)
#define NRQ_AUDIT_ERR_ROLLBACK (-8)
#define NRQ_AUDIT_ERR_TRUNCATED (-9)
#define NRQ_AUDIT_ERR_CORRUPT (-10)
#define NRQ_AUDIT_ERR_VERSION (-11)
#define NRQ_AUDIT_ERR_CLOSED (-12)
#define NRQ_AUDIT_ERR_NOT_CONFIGURED (-13)
#define NRQ_AUDIT_ERR_LOCKED (-14)
#define NRQ_AUDIT_ERR_READER_DENIED (-15)
#define NRQ_AUDIT_ERR_REDACTED (-16)
#define NRQ_AUDIT_ERR_ENTROPY (-17)

// Event category bit values used by filters and documentation.
#define NRQ_AUDIT_CATEGORY_CAPABILITY (1u << 0)
#define NRQ_AUDIT_CATEGORY_SECRET (1u << 1)
#define NRQ_AUDIT_CATEGORY_CRYPTO (1u << 2)
#define NRQ_AUDIT_CATEGORY_COMPILER (1u << 3)
#define NRQ_AUDIT_CATEGORY_RUNTIME (1u << 4)
#define NRQ_AUDIT_CATEGORY_APPLICATION (1u << 5)
#define NRQ_AUDIT_CATEGORY_ALL 0x0000003fu

// Durability modes accepted by nrq_audit_configure.
// NONE: write through to the OS cache but do not synchronize on every record.
// DURABLE: flush the file (FlushFileBuffers on Windows, fsync on POSIX) before
// reporting persistence success. DURABLE is the default for mandatory events.
#define NRQ_AUDIT_SYNC_NONE 0
#define NRQ_AUDIT_SYNC_DURABLE 1

// Status flags reported by NrqAuditStatus.
#define NRQ_AUDIT_STATUS_CONFIGURED (1u << 0)
#define NRQ_AUDIT_STATUS_REQUIRED (1u << 1)
#define NRQ_AUDIT_STATUS_DEGRADED (1u << 2)
#define NRQ_AUDIT_STATUS_ANCHORED (1u << 3)
#define NRQ_AUDIT_STATUS_UNCONFIGURED_EVENTS (1u << 4)
#define NRQ_AUDIT_STATUS_CLOSED (1u << 5)
#define NRQ_AUDIT_STATUS_RECOVERED_TAIL (1u << 6)

// Verification flags reported by NrqAuditVerification.
#define NRQ_AUDIT_VERIFY_ANCHORED (1u << 0)
#define NRQ_AUDIT_VERIFY_UNANCHORED (1u << 1)
#define NRQ_AUDIT_VERIFY_ANCHOR_AHEAD (1u << 2)
#define NRQ_AUDIT_VERIFY_TAIL_AFTER_ANCHOR (1u << 3)

typedef struct NrqAuditStatus {
  uint32_t struct_size;
  uint32_t flags;
  uint64_t records;
  uint64_t seq;
  uint64_t dropped_mandatory;
  uint64_t dropped_optional;
  int32_t last_error;
  uint32_t reserved;
  char active_key_id[33];
  uint64_t anchor_seq;
  char anchor_mac[65];
  uint32_t rotation_count;
  uint32_t reserved2;
  char log_id[33];
} NrqAuditStatus;

typedef struct NrqAuditVerification {
  uint32_t struct_size;
  int32_t status;
  uint64_t records;
  uint64_t first_seq;
  uint64_t last_seq;
  uint64_t failure_seq;
  uint32_t flags;
  uint32_t reserved;
  char last_mac[65];
  char key_id[33];
  char failure_reason[64];
} NrqAuditVerification;

typedef struct NrqAuditCheckpointInfo {
  uint32_t struct_size;
  int32_t status;
  uint64_t seq;
  uint64_t created_unix_ms;
  uint32_t flags;
  uint32_t reserved;
  char last_mac[65];
  char key_id[33];
  char log_id[33];
  char anchor_id[33];
} NrqAuditCheckpointInfo;

// 1 when this runtime build supports structured auditing. The S5 runtime uses
// the compile-time selected S4 provider for SHA-256, HMAC-SHA256 and CSPRNG.
int32_t nrq_audit_available(void);

// Configures the process audit sink. `log_path` must be non-empty UTF-8.
// `record_key` / `anchor_key` are 16..64 byte HMAC-SHA256 keys; the anchor key
// is required only when `anchor_path` is non-empty. Keys are copied into
// runtime memory and never written to stdout, diagnostics or the log.
//
// `max_records` 0 means no record limit. A positive limit applies
// backpressure when no archive slot is configured. When `max_archives` > 0
// and max_records is positive, the active file rotates to `<log>.1` and older
// archives shift upward; archives above the limit are deleted (retention).
// `sync_mode` is NRQ_AUDIT_SYNC_NONE or NRQ_AUDIT_SYNC_DURABLE.
// `required_mode` nonzero makes failed mandatory audit delivery fail the
// calling mediated operation and sets the degraded state.
//
// Existing logs are verified and recovered before appending. A verified
// external anchor that is ahead of local history or disagrees with it fails
// configuration with NRQ_AUDIT_ERR_ROLLBACK or NRQ_AUDIT_ERR_INTEGRITY.
int32_t nrq_audit_configure(const char* log_path, const uint8_t* record_key,
                            size_t record_key_len, const uint8_t* anchor_key,
                            size_t anchor_key_len, const char* anchor_path,
                            int64_t max_records, int32_t max_archives,
                            int32_t sync_mode, int32_t required_mode);

// Emits an ordinary application event. The origin is fixed to "application",
// component/category are fixed to "application", and the event name must start
// with "app.". Runtime-originated events cannot be emitted through this API.
// `resource` is hashed with SHA-256 before serialization; raw paths or values
// are never stored in the record.
int32_t nrq_audit_emit_application(const char* event, const char* outcome,
                                   const char* reason, const char* operation,
                                   const char* resource,
                                   const char* correlation);

// Emits a compiler security-decision event (S6). The origin, component and
// category are fixed to "compiler"; `event` must be an exact catalog
// `compiler.*` entry. `resource` is hashed with SHA-256 before serialization
// and the raw value is never stored. Returns NRQ_AUDIT_OK only when a
// configured sink accepted the record; configured delivery failures return
// their error, an unconfigured sink returns NRQ_AUDIT_ERR_NOT_CONFIGURED, and
// a closed sink returns NRQ_AUDIT_ERR_CLOSED. Invalid arguments return
// NRQ_AUDIT_ERR_INVALID without mutating the log or chain.
int32_t nrq_audit_emit_compiler_event(const char* event, const char* outcome,
                                      const char* reason,
                                      const char* operation,
                                      const char* resource,
                                      const char* correlation, int64_t detail);

// Adds a historical record HMAC key to the verification key ring. Returns OK
// when the key is valid; the key identifier is derived from SHA-256(key).
int32_t nrq_audit_register_key(const uint8_t* key, size_t key_len);

// Installs a new active record HMAC key. Existing keys stay in the verification
// ring so records written before rotation remain verifiable. New records use
// the new key_id; the record chain continues without restarting.
int32_t nrq_audit_rotate_key(const uint8_t* new_key, size_t key_len);

// Installs a historical anchor verification key.
int32_t nrq_audit_register_anchor_key(const uint8_t* key, size_t key_len);

// Installs a new active anchor signing key and keeps previous anchor keys for
// verifying older checkpoints. New checkpoints are signed with the new key.
int32_t nrq_audit_rotate_anchor_key(const uint8_t* new_key, size_t key_len);

// Verifies the complete configured log (retained archives oldest to newest,
// then the active file): canonical encoding, schema version, record chain,
// HMACs, unique event identifiers, key availability and the external anchor
// when one is configured. Returns OK only when every present record verifies
// and the anchor agrees with the present history. The verification output has
// no secret values or record payloads beyond the chain head and key ID.
int32_t nrq_audit_verify(NrqAuditVerification* out);

// Creates or updates the configured external checkpoint with the current
// chain head. Returns NRQ_AUDIT_ERR_CONFIG when no anchor path/key is
// configured. Writes use temporary file + atomic replace + durability sync.
int32_t nrq_audit_checkpoint(void);

// Exports the current chain head as a signed checkpoint to `out_path` without
// changing the configured anchor. Useful for an independently stored copy or
// offline verification.
int32_t nrq_audit_export_checkpoint(const char* out_path);

// Verifies a checkpoint file without touching the configured log. The output
// reports the authenticated chain head and key identifier.
int32_t nrq_audit_verify_checkpoint(const char* checkpoint_path,
                                    const uint8_t* anchor_key,
                                    size_t anchor_key_len,
                                    NrqAuditCheckpointInfo* out);

// Reads the configured checkpoint if present and reports its authenticated
// contents. Returns NRQ_AUDIT_ERR_NOT_CONFIGURED when no anchor is configured.
int32_t nrq_audit_checkpoint_info(NrqAuditCheckpointInfo* out);

// Explicitly rotates the active log to `<log>.1`, shifting retained archives.
// New records continue the same global sequence and MAC chain.
int32_t nrq_audit_rotate_log(void);

// Best-effort zeroizes and discards every record and anchor key held by the
// audit runtime (active keys, historical verification rings and pending keys).
// Configuration and the output path remain, but later emits fail with
// NRQ_AUDIT_ERR_KEY and verification reports unknown_key until keys are
// re-registered or the sink is reconfigured. Intended for deterministic
// process teardown; it does not erase copies held by callers or the OS.
int32_t nrq_audit_forget_keys(void);

// Scalar status summary for language bindings that do not mirror C structs.
// All out pointers are optional. Returns NRQ_AUDIT_OK or NRQ_AUDIT_ERR_INVALID.
int32_t nrq_audit_status_scalars(uint32_t* flags, uint64_t* records,
                                 uint64_t* dropped_mandatory,
                                 uint64_t* dropped_optional,
                                 int32_t* last_error, uint64_t* anchor_seq,
                                 uint32_t* rotation_count);

// Fills the current status, including explicit counters for mandatory events
// that could not be delivered because auditing was unconfigured, degraded, or
// the sink rejected the write. A successful operation status never implies
// successful auditing when these counters are nonzero.
int32_t nrq_audit_status(NrqAuditStatus* out);

// Flushes, emits a best-effort shutdown record when configured, and closes the
// sink. Safe to call more than once. After shutdown, emits fail with
// NRQ_AUDIT_ERR_CLOSED and configure may start a fresh sink.
int32_t nrq_audit_shutdown(void);

#ifdef __cplusplus
}
#endif
