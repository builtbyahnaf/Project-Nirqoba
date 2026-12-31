// runtime/include/nirqoba/runtime/resilience.h
// Runtime resilience and fault-tolerance ABI for Nirqoba S9 (1.279-beta).
//
// S9 extends the existing coroutine task scheduler and native cancel tokens
// instead of introducing a second task abstraction. The ABI adds:
//   - absolute monotonic deadlines and overflow-safe deadline narrowing;
//   - cancellation scopes with sticky, reasoned, idempotent requests;
//   - task diagnostics (identity, terminal state, reason, category, deadline);
//   - explicit supervision policies with bounded restart and backoff;
//   - resource-aware admission and a bounded backpressure queue;
//   - recovery classification (known-not-started vs uncertain side effects)
//     and runtime authority gates for S2/S4/S5/S8 resources.
//
// All functions return 0 (NRQ_RESILIENCE_OK), a positive operation result, or
// a negative NRQ_RESILIENCE_ERR_* value unless documented otherwise.
// S9 does not provide hard real-time guarantees, automatic restart of
// side-effecting operations, or recovery of non-idempotent side effects.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRQ_RESILIENCE_OK 0
#define NRQ_RESILIENCE_ERR_INVALID 1
#define NRQ_RESILIENCE_ERR_UNSUPPORTED 2
#define NRQ_RESILIENCE_ERR_STATE 3
#define NRQ_RESILIENCE_ERR_EXHAUSTED 4
#define NRQ_RESILIENCE_ERR_DEADLINE 5
#define NRQ_RESILIENCE_ERR_CANCELLED 6
#define NRQ_RESILIENCE_ERR_DEGRADED 7
#define NRQ_RESILIENCE_ERR_AUDIT 8
#define NRQ_RESILIENCE_ERR_REVOKED 9
#define NRQ_RESILIENCE_ERR_EXPIRED 10
#define NRQ_RESILIENCE_ERR_UNAVAILABLE 11
#define NRQ_RESILIENCE_ERR_NON_IDEMPOTENT 12
#define NRQ_RESILIENCE_ERR_PARTIAL 13
#define NRQ_RESILIENCE_ERR_LIMIT 14

// Build guarantees returned by nrq_resilience_guarantees(). These describe the
// qualified runtime mechanisms, not a claim about arbitrary code, OS scheduler
// latency or hard real-time behavior.
#define NRQ_RESILIENCE_GUARANTEE_TASK_LIFECYCLE (1u << 0)
#define NRQ_RESILIENCE_GUARANTEE_CANCEL_SCOPES (1u << 1)
#define NRQ_RESILIENCE_GUARANTEE_DEADLINES (1u << 2)
#define NRQ_RESILIENCE_GUARANTEE_SUPERVISION (1u << 3)
#define NRQ_RESILIENCE_GUARANTEE_ADMISSION (1u << 4)
#define NRQ_RESILIENCE_GUARANTEE_BOUNDED_QUEUE (1u << 5)
#define NRQ_RESILIENCE_GUARANTEE_RECOVERY_POLICY (1u << 6)
#define NRQ_RESILIENCE_GUARANTEE_AUTHORITY_GATES (1u << 7)
#define NRQ_RESILIENCE_GUARANTEE_AUDIT (1u << 8)

// Task terminal states reported by nrq_resilience_task_status(). The existing
// scheduler status API keeps its historical 0..3 values; a deadline expiry is
// reported here as TIMED_OUT while the scheduler task remains CANCELLED.
#define NRQ_RESILIENCE_TASK_ACTIVE 0
#define NRQ_RESILIENCE_TASK_COMPLETED 1
#define NRQ_RESILIENCE_TASK_FAILED 2
#define NRQ_RESILIENCE_TASK_CANCELLED 3
#define NRQ_RESILIENCE_TASK_TIMED_OUT 4

// Failure categories. Categories describe the observed failure, not whether a
// recovery action is safe; use nrq_resilience_recovery_plan for that.
#define NRQ_RESILIENCE_CATEGORY_NONE 0
#define NRQ_RESILIENCE_CATEGORY_CANCELLED 1
#define NRQ_RESILIENCE_CATEGORY_DEADLINE 2
#define NRQ_RESILIENCE_CATEGORY_EXHAUSTED 3
#define NRQ_RESILIENCE_CATEGORY_ALLOCATION 4
#define NRQ_RESILIENCE_CATEGORY_IO 5
#define NRQ_RESILIENCE_CATEGORY_IPC 6
#define NRQ_RESILIENCE_CATEGORY_TASK 7
#define NRQ_RESILIENCE_CATEGORY_UNAVAILABLE 8
#define NRQ_RESILIENCE_CATEGORY_CORRUPT 9
#define NRQ_RESILIENCE_CATEGORY_PARTIAL 10
#define NRQ_RESILIENCE_CATEGORY_SECURITY 11
#define NRQ_RESILIENCE_CATEGORY_SUPERVISION 12

// Cancellation reasons. The first request wins and is sticky; later requests
// are idempotent and never replace the recorded reason.
#define NRQ_CANCEL_REASON_NONE 0
#define NRQ_CANCEL_REASON_EXPLICIT 1
#define NRQ_CANCEL_REASON_PARENT 2
#define NRQ_CANCEL_REASON_DEADLINE 3
#define NRQ_CANCEL_REASON_SHUTDOWN 4
#define NRQ_CANCEL_REASON_FAILURE 5
#define NRQ_CANCEL_REASON_SUPERVISOR 6

// Task status flags returned in NrqTaskResilienceStatus::flags.
#define NRQ_RESILIENCE_TASK_FLAG_CANCEL_REQUESTED (1u << 0)
#define NRQ_RESILIENCE_TASK_FLAG_TERMINAL (1u << 1)
#define NRQ_RESILIENCE_TASK_FLAG_DEADLINE_EXPIRED (1u << 2)
#define NRQ_RESILIENCE_TASK_FLAG_COMPLETED (1u << 3)
#define NRQ_RESILIENCE_TASK_FLAG_FAILED (1u << 4)
#define NRQ_RESILIENCE_TASK_FLAG_CANCELLED (1u << 5)
#define NRQ_RESILIENCE_TASK_FLAG_TIMED_OUT (1u << 6)
#define NRQ_RESILIENCE_TASK_FLAG_FAILURE_PROPAGATED (1u << 7)

// Execution progress used by nrq_resilience_recovery_plan().
#define NRQ_RESILIENCE_EXEC_NOT_STARTED 0
#define NRQ_RESILIENCE_EXEC_STARTED 1
#define NRQ_RESILIENCE_EXEC_PARTIAL 2
#define NRQ_RESILIENCE_EXEC_COMPLETED 3
#define NRQ_RESILIENCE_EXEC_UNKNOWN 4

// Recovery actions returned by nrq_resilience_recovery_plan().
#define NRQ_RESILIENCE_RECOVERY_NONE 0
#define NRQ_RESILIENCE_RECOVERY_RETRY 1
#define NRQ_RESILIENCE_RECOVERY_REAUTHORIZE 2
#define NRQ_RESILIENCE_RECOVERY_ESCALATE 3

// Recovery plan flags.
#define NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY (1u << 0)
#define NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT (1u << 1)
#define NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_BACKOFF (1u << 2)
#define NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_NEW_TASK (1u << 3)

// Authority domains for nrq_resilience_authority_check().
#define NRQ_RESILIENCE_DOMAIN_CAPABILITY 1
#define NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY 2
#define NRQ_RESILIENCE_DOMAIN_IPC_SESSION 3
#define NRQ_RESILIENCE_DOMAIN_AUDIT 4
#define NRQ_RESILIENCE_DOMAIN_SECRET 5
#define NRQ_RESILIENCE_DOMAIN_ISOLATION 6

// Deadline value. flags bit 0 means the deadline is present (HAS); a zero
// flags value is "no deadline" (NRQ_DEADLINE_NONE). A present deadline can be
// at most INT64_MAX; arithmetic saturates instead of wrapping.
#define NRQ_RESILIENCE_DEADLINE_FLAG_HAS 1u
typedef struct NrqDeadline {
  int64_t deadline_ns;
  uint32_t flags;
  uint32_t reserved;
} NrqDeadline;

// Supervision policy flags.
#define NRQ_RESILIENCE_SUPERVISE_CANCEL_SIBLINGS_ON_FAILURE (1u << 0)
#define NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE (1u << 1)
#define NRQ_RESILIENCE_SUPERVISE_RESTART_ON_TIMEOUT (1u << 2)
#define NRQ_RESILIENCE_SUPERVISE_RESTART_ON_CANCELLED (1u << 3)
// Restart flags require this explicit idempotency declaration. The runtime
// never restarts an operation that may have non-idempotent side effects.
#define NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT (1u << 4)

#define NRQ_RESILIENCE_SUPERVISOR_OUTCOME_RUNNING 0
#define NRQ_RESILIENCE_SUPERVISOR_OUTCOME_COMPLETED 1
#define NRQ_RESILIENCE_SUPERVISOR_OUTCOME_GAVE_UP 2
#define NRQ_RESILIENCE_SUPERVISOR_OUTCOME_CANCELLED 3
#define NRQ_RESILIENCE_SUPERVISOR_OUTCOME_SHUTDOWN 4

typedef void* (*nrq_supervisor_spawn_fn)(void* context);

typedef struct NrqSupervisionPolicy {
  uint32_t struct_size;
  uint32_t flags;
  uint32_t max_children;
  uint32_t max_restarts_per_child;
  uint32_t max_total_restarts;
  uint32_t backoff_base_ms;
  uint32_t backoff_max_ms;
  uint32_t reserved;
} NrqSupervisionPolicy;

typedef struct NrqSupervisorStatus {
  uint32_t struct_size;
  uint32_t outcome;
  uint32_t active_children;
  uint32_t total_restarts;
  uint32_t failed_children;
  uint32_t cancelled_children;
  uint32_t restarts_refused;
  int32_t last_failure_category;
  int32_t last_error;
  uint32_t reserved;
} NrqSupervisorStatus;

// Admission controller states. Pressure is reported by status flags; the
// state machine only moves NORMAL -> DEGRADED -> RECOVERING -> NORMAL.
#define NRQ_RESILIENCE_ADMISSION_NORMAL 0
#define NRQ_RESILIENCE_ADMISSION_DEGRADED 1
#define NRQ_RESILIENCE_ADMISSION_RECOVERING 2
#define NRQ_RESILIENCE_ADMISSION_FLAG_PRESSURE (1u << 0)

typedef struct NrqAdmissionStatus {
  uint32_t struct_size;
  uint32_t state;
  uint32_t flags;
  uint32_t max_inflight;
  uint32_t max_pending;
  uint32_t inflight;
  uint32_t pending;
  uint64_t granted;
  uint64_t completed;
  uint64_t rejected_exhausted;
  uint64_t rejected_degraded;
  uint64_t rejected_cancelled;
  uint64_t rejected_deadline;
  int32_t last_error;
  uint32_t reserved;
} NrqAdmissionStatus;

typedef struct NrqTaskResilienceStatus {
  uint32_t struct_size;
  uint32_t flags;
  uint64_t task_id;
  int32_t state;
  int32_t category;
  int32_t cancel_reason;
  int32_t error_code;
  int64_t deadline_ns;
  int64_t remaining_ms;
  int64_t result_bits;
  uint64_t transitions;
  uint32_t cancel_requested;
  uint32_t deadline_expired;
} NrqTaskResilienceStatus;

// Build capability query. Returns 1 when this runtime build has the S9
// resilience layer; query guarantees separately for the mechanism bits.
int32_t nrq_resilience_available(void);
uint32_t nrq_resilience_guarantees(void);

// Stable diagnostic names. Unknown values return "unknown". Returned strings
// are process-lifetime constants and must not be freed.
const char* nrq_resilience_task_state_name(int32_t state);
const char* nrq_resilience_category_name(int32_t category);
const char* nrq_resilience_cancel_reason_name(int32_t reason);

// Monotonic nanosecond clock used for every deadline in this ABI.
int32_t nrq_resilience_monotonic_ns(int64_t* out_ns);

// ---------------------------------------------------------------------------
// Deadlines
// ---------------------------------------------------------------------------

// Sets `out` to no deadline. Output pointers must be non-null.
int32_t nrq_deadline_none(NrqDeadline* out);
// Absolute deadline `now + timeout_ms`. timeout_ms must be >= 0; arithmetic
// saturates at INT64_MAX instead of overflowing. Output is HAS even when
// saturated.
int32_t nrq_deadline_after_ms(int64_t timeout_ms, NrqDeadline* out);
// Absolute deadline from a monotonic timestamp (>= 0). 0 means already expired.
int32_t nrq_deadline_from_ns(int64_t deadline_ns, NrqDeadline* out);
// Copies the parent deadline (child operations inherit the parent bound).
int32_t nrq_deadline_inherit(const NrqDeadline* parent, NrqDeadline* out);
// Computes min(parent, now + timeout_ms). A child deadline can never extend an
// inherited parent deadline. timeout_ms must be >= 0.
int32_t nrq_deadline_narrow_ms(const NrqDeadline* parent, int64_t timeout_ms,
                               NrqDeadline* out);
// Computes the earlier of two deadlines (no deadline is treated as infinity).
int32_t nrq_deadline_narrow(const NrqDeadline* parent,
                            const NrqDeadline* limit, NrqDeadline* out);
// Remaining milliseconds: -1 when there is no deadline, -2 for invalid input
// (bad pointer/fields), 0 when expired, or the ceiling remaining milliseconds.
int64_t nrq_deadline_remaining_ms(const NrqDeadline* deadline);
// 1 when a present deadline is at or past `now`, 0 when it has not elapsed or
// no deadline is present, negative on invalid input.
int32_t nrq_deadline_expired(const NrqDeadline* deadline);

// ---------------------------------------------------------------------------
// Cancellation scopes
// ---------------------------------------------------------------------------

// Creates a cancellation scope. A non-null parent creates a child scope:
// requesting cancellation on any ancestor requests it on every descendant
// with sticky first reason. Returns null on allocation failure or invalid
// (non-zero reserved-free opaque) input is not possible; null parent is root.
void* nrq_cancel_scope_create(void* parent);
// Requests cancellation. Returns 1 when this call changed the scope from not
// requested to requested, 0 when it was already requested (idempotent), or a
// negative error for an invalid/destroyed scope. Requesting cancels the
// scope's token, propagates to child scopes and cancels bound scheduler tasks.
int32_t nrq_cancel_scope_request(void* scope, int32_t reason);
int32_t nrq_cancel_scope_is_requested(void* scope);
int32_t nrq_cancel_scope_reason(void* scope);
// Borrowed cancel token handle (usable with nrq_cancel_token_* and
// nrq_timer_wait_cancel*). Valid until the scope is destroyed. A blocked
// waiter must leave before destroy, matching the existing cancel-token rule.
void* nrq_cancel_scope_token(void* scope);
int32_t nrq_cancel_scope_child_count(void* scope);
// Binds a live scheduler task handle to the scope. The scope retains the task
// handle and cancels it with a propagated reason when cancellation is
// requested; the binding is released on unbind or scope destroy. At most 64
// tasks may be bound to one scope.
int32_t nrq_cancel_scope_bind_task(void* scope, void* task);
int32_t nrq_cancel_scope_unbind_task(void* scope, void* task);
// Destroys a scope and releases its token and bound task references. Child
// scopes are detached and become roots. Returns 0, or -STATE when a consumer
// still observes the token (the existing cancel-token destroy rule is fatal
// for an active waiter, so callers must stop waits first).
int32_t nrq_cancel_scope_destroy(void* scope);

// ---------------------------------------------------------------------------
// Task lifecycle and diagnostics
// ---------------------------------------------------------------------------

// Stable process-unique non-zero task identity. Returns 0 for null handles.
uint64_t nrq_resilience_task_id(const void* task);
// Fills a status snapshot. `out->struct_size` must equal sizeof(*out).
// Reads are safe concurrently with completion/cancellation. The result value
// is reported only after a completed terminal state; cancelled/failed tasks
// report 0 and no aggregate/owned result is transferred.
int32_t nrq_resilience_task_status(const void* task,
                                   NrqTaskResilienceStatus* out);
// Reasoned, idempotent cancellation request. Answers 1 when the request was
// newly recorded, 0 when cancel was already requested or the task was already
// terminal, or negative on invalid input. Terminal state is not changed here;
// a task reaches CANCELLED only through the scheduler's terminal transition.
int32_t nrq_resilience_task_cancel(void* task, int32_t reason);
// Narrows the task deadline to min(current, now + timeout_ms). A deadline can
// never be extended or reset by a nested operation. timeout_ms must be >= 0.
// Expired deadlines cancel the task with DEADLINE reason.
int32_t nrq_resilience_task_narrow_deadline_ms(void* task, int64_t timeout_ms);
// Sets/narrows a task to an absolute deadline using the same no-extension rule.
int32_t nrq_resilience_task_set_deadline(void* task, const NrqDeadline* deadline);
int64_t nrq_resilience_task_deadline_ns(const void* task);
// Observes a completed task's 64-bit scalar result. Returns -STATE while
// active or when the task ended failed/cancelled/timed out; observe only after
// a terminal state is visible through status.
int32_t nrq_resilience_task_result_bits(const void* task, int64_t* out_bits);

// ---------------------------------------------------------------------------
// Supervision
// ---------------------------------------------------------------------------

// Validates a supervision policy. Conservative default is no restart:
// restart flags are rejected with -NON_IDEMPOTENT unless RESTART_IDEMPOTENT is
// set. max_children must be 1..256; restart limits and backoff are bounded.
int32_t nrq_supervisor_policy_validate(const NrqSupervisionPolicy* policy);
// Creates a supervisor. A non-null factory is required when any restart flag
// is set; it returns a fresh scheduler task handle (or null on failure). The
// runtime never copies authority or secrets into a restarted task: the factory
// context is caller-owned and the new task must reacquire anything it needs.
int32_t nrq_supervisor_create(const NrqSupervisionPolicy* policy,
                              nrq_supervisor_spawn_fn factory, void* context,
                              void** out_supervisor);
// Adds a live task handle. Enforces max_children and rejects duplicate or
// terminal handles. The supervisor retains the handle until shutdown or
// restart replacement.
int32_t nrq_supervisor_add_task(void* supervisor, void* task);
// Observes children until all are terminal (applying cancellation containment
// and bounded restart policy) or timeout_ms elapses. timeout_ms >= 0 required.
// Returns 0 when all children are terminal, -DEADLINE on wait deadline,
// -CANCELLED when supervisor cancellation was requested, -AUDIT when a
// required audit failure blocked a restart, or another negative error.
// wait/poll loops use a short bounded poll slice; no real-time latency claim.
int32_t nrq_supervisor_wait(void* supervisor, int64_t timeout_ms);
// Processes terminal children once without blocking. Answers active children
// (>= 0) or a negative error.
int32_t nrq_supervisor_poll(void* supervisor);
// Requests cancellation of all active children with SUPERVISOR reason and
// stops restart policy. Idempotent.
int32_t nrq_supervisor_cancel(void* supervisor);
// Cancels all children and waits up to timeout_ms for terminal state. Even
// when audit delivery fails, cancellation and cleanup still run; the return
// value reports the bounded wait result (0 terminal, -DEADLINE still active).
int32_t nrq_supervisor_shutdown(void* supervisor, int64_t timeout_ms);
int32_t nrq_supervisor_status(void* supervisor, NrqSupervisorStatus* out);
// Releases a shutdown supervisor with no active children. Returns -STATE if
// children are still active. Safe on null.
int32_t nrq_supervisor_destroy(void* supervisor);

// ---------------------------------------------------------------------------
// Admission control and bounded queue
// ---------------------------------------------------------------------------

// Creates an admission controller. max_inflight must be 1..65536 and
// max_pending 0..65536. Acquires take an inflight slot; waiting callers occupy
// a bounded pending slot.
int32_t nrq_admission_create(uint32_t max_inflight, uint32_t max_pending,
                             void** out_admission);
// Tries to acquire an inflight slot, waiting at most timeout_ms (>= 0). A
// cancel_token (or null) is checked cooperatively. Returns 0 when granted,
// -EXHAUSTED when capacity/pending bounds are full, -DEADLINE when the wait
// bounded by timeout_ms ends, -CANCELLED for token cancellation, -DEGRADED
// when explicit degradation rejects new work, or -AUDIT when required audit
// delivery fails.
int32_t nrq_admission_acquire(void* admission, int64_t timeout_ms,
                              void* cancel_token);
// Releases one inflight slot. Returns 0 or -STATE when none is held.
int32_t nrq_admission_release(void* admission);
// Explicit state transition NORMAL -> DEGRADED -> RECOVERING -> NORMAL.
// Invalid transitions return -STATE. Degraded rejects new acquires. Audit
// delivery failure in required mode returns -AUDIT and leaves state unchanged.
int32_t nrq_admission_set_state(void* admission, int32_t state);
int32_t nrq_admission_get_state(void* admission);
int32_t nrq_admission_status(void* admission, NrqAdmissionStatus* out);
int32_t nrq_admission_destroy(void* admission);

// Creates a bounded FIFO queue of opaque 64-bit items (capacity 1..65536).
int32_t nrq_resilience_queue_create(uint32_t capacity, void** out_queue);
// Pushes an item, waiting at most timeout_ms (>= 0) for space; returns
// -DEADLINE on timeout, -CANCELLED on token cancellation, -AUDIT when required
// audit delivery fails for a bounded rejection.
int32_t nrq_resilience_queue_push(void* queue, uint64_t item,
                                  int64_t timeout_ms, void* cancel_token);
// Pops an item, waiting at most timeout_ms (>= 0) for data; returns
// -DEADLINE on timeout or -CANCELLED on token cancellation.
int32_t nrq_resilience_queue_pop(void* queue, uint64_t* out_item,
                                 int64_t timeout_ms, void* cancel_token);
int32_t nrq_resilience_queue_status(void* queue, uint32_t* out_size,
                                    uint32_t* out_capacity,
                                    uint64_t* out_pushed,
                                    uint64_t* out_popped,
                                    uint64_t* out_rejected);
int32_t nrq_resilience_queue_destroy(void* queue);

// ---------------------------------------------------------------------------
// Recovery policy and security-preserving authority gates
// ---------------------------------------------------------------------------

// Classifies a possible recovery action. Retry is returned only for a failure
// known not to have started and only for transient classes. Partial,
// completed or uncertain executions are never retried automatically. A
// security-sensitive failure requires reauthorization; explicit cancellation
// is never retried automatically.
int32_t nrq_resilience_recovery_plan(int32_t execution_state,
                                     int32_t failure_category,
                                     int32_t idempotent,
                                     int32_t security_sensitive,
                                     int32_t* out_action,
                                     uint32_t* out_flags);
// Checks current runtime authority for a security domain. Returns 0 only when
// the authority is currently active: S2 capability status, S4 key status, S8
// session status/expiry, or healthy configured/required audit. Returns
// -REVOKED, -EXPIRED, -STATE, -UNAVAILABLE, -UNSUPPORTED, -INVALID, or -AUDIT
// when required audit delivery fails while recording a denial. Successful
// checks emit no audit event; denials emit runtime.resilience_authority_rejected
// with only the domain name (hashed by audit) and mapped code.
// S3 secret ownership and S7 isolation boundaries are compile-time/process
// constructs with no runtime authority handle: those domains return
// -UNSUPPORTED and recovery must reacquire them explicitly.
int32_t nrq_resilience_authority_check(int32_t domain, const void* handle);

#ifdef __cplusplus
}
#endif
