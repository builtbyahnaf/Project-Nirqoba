# Runtime Resilience and Fault Tolerance (`1.279-beta`)

The S9 runtime ABI is declared in
`runtime/include/nirqoba/runtime/resilience.h`. It extends the existing
coroutine task scheduler, native cancel tokens and runtime authority layers
rather than adding a parallel task or policy subsystem. Standard-library
bindings and `tmr<T>` are documented in `docs/stdlib/resilience.md`.

S9 is implemented on Windows x64 (qualified). The resilience sources are also
in the Linux runtime source list, but Linux is source-mirrored and unqualified;
no Linux enforcement, timing or interoperability claim is made. Debug builds
are not qualified.

## 1. Common conventions

- All functions use C linkage (`extern "C"`).
- Success is `0` unless a function documents a positive result; failures are
  negative `NRQ_RESILIENCE_ERR_*` values. Authority checks can additionally
  return `-NRQ_RESILIENCE_ERR_*` mapped from S2/S4/S5/S8 state.
- `NRQ_RESILIENCE_ERR_*` values are `INVALID=1`, `UNSUPPORTED=2`, `STATE=3`,
  `EXHAUSTED=4`, `DEADLINE=5`, `CANCELLED=6`, `DEGRADED=7`, `AUDIT=8`,
  `REVOKED=9`, `EXPIRED=10`, `UNAVAILABLE=11`, `NON_IDEMPOTENT=12`,
  `PARTIAL=13` and `LIMIT=14`.
- Handles are opaque pointers to runtime-owned objects. A pointer value alone
  carries no authority beyond live runtime state; scope tokens are borrowed and
  supervisor handles are resolved through a live registry.
- `timeout_ms < 0` is rejected where a non-negative wait is required. `0`
  polls or expires immediately and a positive value bounds the wait. Wait loops
  are cooperative and do not claim real-time latency.
- Struct outputs require `struct_size == sizeof(struct)`; wrong sizes and null
  output pointers return `-INVALID` without partial writes. The stdlib supplies
  the exact sizes.
- `nrq_resilience_available()` returns `1` on Windows and Linux builds; query
  `nrq_resilience_guarantees()` for the mechanism bitmask. Stable diagnostic
  names (`task_state_name`, `category_name`, `cancel_reason_name`) return
  process-lifetime constants or `"unknown"`.
- The monotonic clock is `nrq_resilience_monotonic_ns()` (nanoseconds). All
  deadline arithmetic is absolute, monotonic and overflow-safe.

## 2. Architecture and reuse boundaries

The implementation is split by concern under `runtime/src/`:

- `resilience_deadline.cpp`: monotonic clock bridge, deadline values,
  overflow-safe narrowing/inheritance, stable names and audit emitter bridge.
- `resilience_cancel.cpp`: cancellation scopes over existing cancel tokens.
- `resilience_task.cpp`: task diagnostics and reasoned cancel/deadline wrappers
  over existing scheduler tasks (`scheduler_internal.h` additions).
- `resilience_supervisor.cpp`: observation, containment and bounded idempotent
  restart over live scheduler handles.
- `resilience_admission.cpp`: resource-aware admission and degraded/recovery
  state machine.
- `resilience_queue.cpp`: bounded FIFO backpressure queue.
- `resilience_recovery.cpp`: recovery classification and live authority gates.

Existing scheduler task/cancel/timer state remains authoritative. S9 does not
replace S2 capability leases, S3 secret ownership, S4 crypto/TLS providers, S5
audit storage/verification, S7 process isolation or S8 IPC transport and
authentication. Recovery never upgrades authority: it checks current authority
and asks callers to reacquire/authenticate explicitly.

## 3. Deadlines

`NrqDeadline` is `{ int64_t deadline_ns; uint32_t flags; uint32_t reserved; }`.
Bit 0 of `flags` (`NRQ_RESILIENCE_DEADLINE_FLAG_HAS`) marks a present deadline;
zero flags is the singleton null/none deadline (infinity). `reserved` must be
zero and a present deadline must be non-negative.

| Function | Contract |
| --- | --- |
| `nrq_deadline_none(out)` | Clears to no deadline |
| `nrq_deadline_after_ms(timeout_ms, out)` | Absolute `now + timeout_ms`; negative timeout invalid; saturates at `INT64_MAX` |
| `nrq_deadline_from_ns(ns, out)` | Absolute timestamp; negative invalid; `0` is expired |
| `nrq_deadline_inherit(parent, out)` | Copies parent; null parent yields no deadline |
| `nrq_deadline_narrow_ms(parent, timeout_ms, out)` | Earlier of parent and `now + timeout_ms`; a null or no-deadline parent acts as infinity; never extends |
| `nrq_deadline_narrow(parent, limit, out)` | Earlier of two deadlines; null or no-deadline operands act as infinity |
| `nrq_deadline_remaining_ms(deadline)` | `-1` no deadline, `-2` invalid input, `0` expired, otherwise ceiling milliseconds, saturated |
| `nrq_deadline_expired(deadline)` | `1` present and at/past now, `0` future or no deadline, negative invalid |

Validation rejects wrong flags, non-zero `reserved` and negative present
deadlines. Narrowing never wraps on large millisecond inputs and never lets a
nested operation extend a parent or existing bound.

Task deadlines are armed through the scheduler's monotonic deadline watcher.
`nrq_resilience_task_narrow_deadline_ms` and
`nrq_resilience_task_set_deadline` compute the narrower absolute bound; an
already expired bound arms immediate expiry cancellation. A failed timer arm
or rollback restores the previous deadline and watch, drops temporary
references and returns the failure. If inherited-deadline arming fails while a
nested task is spawned, the task records a `SHUTDOWN` cancellation reason and
requests cancellation rather than running without its inherited bound. A
no-deadline `task_set_deadline` input is a no-op and cannot clear or extend an
existing bound.

Deadline setting emits `runtime.resilience_deadline_set` only when the bound
actually narrows. Successful status queries do not emit events.

## 4. Task lifecycle and diagnostics

S9 adds identity, reasoned cancellation and a terminal snapshot to existing
scheduler tasks:

- `nrq_resilience_task_id(task)` returns a process-unique non-zero ID, or `0`
  for null.
- `nrq_resilience_task_status(task, out)` fills `NrqTaskResilienceStatus` with
  flags, ID, state, category, cancel reason, clamped error code, deadline,
  remaining milliseconds, scalar result bits for completed tasks, transition
  count and cancellation/deadline indicators. Reads are synchronized snapshots
  safe concurrently with completion/cancellation.
- `nrq_resilience_task_cancel(task, reason)` records the first sticky reasoned
  cancellation request and wakes cooperative waiters. It returns `1` when newly
  recorded, `0` when already requested/terminal and negative on invalid input.
  It does not itself transition the task to terminal `CANCELLED`.
- `nrq_resilience_task_result_bits(task, out)` returns the 64-bit scalar result
  only for a completed task; active, failed, cancelled and timed-out tasks
  return `-STATE`.
- Deadline helpers are described in section 3.

S9 task states are `ACTIVE=0`, `COMPLETED=1`, `FAILED=2`, `CANCELLED=3` and
`TIMED_OUT=4`; the historical scheduler status values remain unchanged. Flags
are cancel requested (`1`), terminal (`2`), deadline expired (`4`), completed
(`8`), failed (`16`), cancelled (`32`), timed-out (`64`) and failure propagated
(`128`). Categories are `NONE=0`, `CANCELLED=1`, `DEADLINE=2`, `EXHAUSTED=3`,
`ALLOCATION=4`, `IO=5`, `IPC=6`, `TASK=7`, `UNAVAILABLE=8`, `CORRUPT=9`,
`PARTIAL=10`, `SECURITY=11` and `SUPERVISION=12`.

A scheduler-cancelled task whose snapshot records deadline reason, deadline
expiry or error `124` is classified as `TIMED_OUT` with category `DEADLINE`.
A failed task with those deadline indicators is `FAILED` with category
`DEADLINE`; other failed tasks use `TASK`. A completed task reports its result
bits; cancelled, failed and timed-out tasks report `0` and expose no result.
A cancellation flag alone does not imply a terminal state; callers must observe
state or status after requesting cancellation.

## 5. Cancellation scopes

`nrq_cancel_scope_create(parent)` creates a scope that owns one existing
runtime cancel token. A non-null parent links the scope under the parent; if the
parent is already requested, the child starts requested with reason `PARENT`.
A null parent creates a root. Scope cleanup is reference-counted across parent
links, child links, propagation operations and active bindings.

- `nrq_cancel_scope_request(scope, reason)` validates reasons `EXPLICIT=1`
  through `SUPERVISOR=6`. It records the first reason, propagates `PARENT` to
  descendants (descendants that already have a reason keep it), cancels the
  scope token and requests cancellation of bound tasks with the scope's reason.
  The root returns `1` when newly requested, `0` when already requested, or a
  negative error when invalid/closing.
- `is_requested`, `reason`, `child_count` query sticky state. The token
  returned by `nrq_cancel_scope_token` is borrowed and valid until destroy.
- `nrq_cancel_scope_bind_task(scope, task)` retains a live task handle, rejects
  duplicates as idempotent `0`, enforces at most 64 bound tasks per scope
  (`-LIMIT`) and immediately cancels the task if the scope is already requested.
  Binding to a requested scope holds an independent temporary task reference
  during cancellation. `unbind_task` releases the binding or returns `-STATE`
  if the task was not bound.
- `nrq_cancel_scope_destroy(scope)` returns `-STATE` without destroying while a
  propagation is active or the scope token has active waiters, leaving the
  scope usable so callers can finish waits and retry. On success it detaches
  live children (they become roots), releases bound task references and
  destroys the owned token. Destroying null returns `0`; destroying an already
  closing scope returns `0`.

A directly requested scope emits `runtime.resilience_scope_cancelled` when that
call newly records its request, with the reason name and scope label. Descendant
propagation and repeated or already-requested calls do not emit additional
scope events. Cancellation is cooperative; a bound task that never reaches a
cancellation point remains active.

## 6. Supervision

`NrqSupervisionPolicy` has `struct_size=32`, flags, `max_children`,
`max_restarts_per_child`, `max_total_restarts`, `backoff_base_ms`,
`backoff_max_ms` and zero `reserved`.

- `max_children` must be `1..256`; `max_restarts_per_child` at most `64`;
  `max_total_restarts` at most `4096`; `backoff_max_ms` at most `600000` and
  `backoff_base_ms <= backoff_max_ms`.
- Flags are `CANCEL_SIBLINGS_ON_FAILURE=1`, `RESTART_ON_FAILURE=2`,
  `RESTART_ON_TIMEOUT=4`, `RESTART_ON_CANCELLED=8` and
  `RESTART_IDEMPOTENT=16`. Any restart flag without `RESTART_IDEMPOTENT` is
  rejected with `-NON_IDEMPOTENT`; unknown flags or malformed fields return
  `-INVALID`.
- Restart configuration requires a non-null `nrq_supervisor_spawn_fn` factory;
  otherwise create returns `-INVALID`. The factory returns a fresh scheduler
  task handle or null. Its context is caller-owned. The runtime never copies
  capabilities, keys, IPC sessions or secrets into a replacement task; the
  factory and replacement must reacquire authority explicitly.

The supervisor keeps a live registry with temporary references for every
operation. Destroy removes the registry entry and drops the caller reference;
the object is freed when the last in-flight operation reference drops.
`nrq_supervisor_add_task` snapshots the task first, rejects duplicate child
handles as `-STATE` before checking the child capacity limit, rejects terminal
tasks with `-STATE`, and enforces `max_children` with `-LIMIT`. The supervisor
retains each child handle until terminal observation, shutdown or replacement.

`nrq_supervisor_poll` processes terminal children once and returns the active
child count. `nrq_supervisor_wait(timeout_ms)` polls with bounded slices until
all children are terminal or the wait deadline elapses, returning `0`,
`-DEADLINE`, `-CANCELLED` after supervisor cancellation, `-AUDIT` when
required audit delivery blocks a restart, or another negative error.
`nrq_supervisor_cancel` requests `SUPERVISOR` cancellation for every active
child, suppresses restart policy and emits
`runtime.resilience_supervisor_cancelled` once. `nrq_supervisor_shutdown`
gathers and cancels every live child even if cancellation was requested
earlier, waits up to `timeout_ms` for terminal state, and emits
`runtime.resilience_supervisor_shutdown` best-effort; terminal cleanup is not
blocked by audit delivery failure. Destroy requires shutdown with no active
children and no pending restart, returning `-STATE` otherwise; destroy of null
returns `0`.

Terminal child classification is `FAILED`/`TIMED_OUT` (counted as failed with
the snapshot category), `CANCELLED`, or `COMPLETED`. With containment enabled,
a failed/timed-out child requests `FAILURE` cancellation of active siblings and
suppresses their restart. Restart eligibility requires the matching state flag
(`failure`, `timeout` or `cancelled`) and idempotency, with supervisor
cancellation/shutdown suppressing all restarts.

Restart limits are per-child and total. Backoff is exponential from
`backoff_base_ms`, doubled per restart and capped at `backoff_max_ms` (maximum
shift 20); zero base schedules an immediate restart that can make progress in
the same poll. When per-child or total budget is exhausted, or the factory
returns null, the supervisor increments refused restarts, sets outcome
`GAVE_UP` and records `-LIMIT` or `-UNAVAILABLE`; budget exhaustion emits
`runtime.resilience_supervisor_gave_up`. A restart emits
`runtime.resilience_supervisor_restart` before invoking the factory. In
required audit mode, failed delivery blocks the factory call, records
`audit_blocked`, sets outcome `GAVE_UP` with `-AUDIT`, emits a best-effort
denial and surfaces `-AUDIT` from wait/poll.

A replacement that is already terminal before the next poll is accepted as the
child's current handle and classified through normal policy rather than being
treated as a factory failure. If cancellation or shutdown races the factory
call, the replacement handle is cancelled with `SUPERVISOR` reason before being
released. Outcome values are `RUNNING=0`, `COMPLETED=1`, `GAVE_UP=2`,
`CANCELLED=3` and `SHUTDOWN=4`. `NrqSupervisorStatus` reports outcome, active
children, total restarts, failed/cancelled children, refused restarts, last
failure category and last error. Restart counters are attempts, not proof of
recovery; observe replacement state separately.

## 7. Admission control

`nrq_admission_create(max_inflight, max_pending, out)` requires
`max_inflight` `1..65536` and `max_pending` `0..65536`; allocation failure
returns `-EXHAUSTED`. Admission limits concurrent inflight work and bounds the
number of waiting callers.

- `nrq_admission_acquire(admission, timeout_ms, cancel_token)` returns `0` on
  grant. A pre-cancelled token is rejected and counted before acquiring.
  Degraded state rejects with `-DEGRADED`. If an inflight slot is available and
  no waiter is pending, the caller acquires immediately. Otherwise, if pending
  slots are full, it returns `-EXHAUSTED`; if pending space exists, it occupies
  a pending slot and waits for a grant, `-CANCELLED`, `-DEGRADED` (degradation
  wakes pending waiters), `-DEADLINE` or closing `-STATE`. Waits use bounded
  10 ms slices and never wait unboundedly.
- `nrq_admission_release` releases one inflight slot and increments completed,
  or returns `-STATE` when none is held.
- `nrq_admission_set_state` permits only `NORMAL=0 -> DEGRADED=1 ->
  RECOVERING=2 -> NORMAL=0`, with same-state returning `0`; other transitions
  return `-STATE`. Degraded rejects new acquires. A required audit delivery
  failure on a transition returns `-AUDIT` and leaves the state unchanged.
- `nrq_admission_status` reports state, pressure flag (`inflight >= max` or
  `pending > 0`), limits, inflight, pending, granted, completed and rejection
  counters for exhausted/degraded/cancelled/deadline, plus last error.
- Destroy returns `-STATE` while inflight or pending is non-zero; null returns
  `0`.

Rejections emit `runtime.resilience_admission_rejected` with the
`admission.acquire` operation, hashed resource and reason. Rejections are
counted in the matching counter and returned; if required audit delivery blocks
a rejection or state-transition event, the call returns `-AUDIT` (state remains
unchanged for transitions). Normal successful acquire/release paths emit no
audit event. Admission rejects work when explicitly degraded; it does not infer
pressure or automatically change state from host load.

## 8. Bounded backpressure queue

`nrq_resilience_queue_create(capacity, out)` requires capacity `1..65536` and
creates a FIFO of opaque 64-bit items. Items are caller-owned values; destroy
does not interpret them.

- `nrq_resilience_queue_push(queue, item, timeout_ms, cancel_token)` waits for
  space up to the timeout. A pre-cancelled token is rejected and counted; a
  cancelled wait increments `rejected` and returns `-CANCELLED`. A timed-out
  push increments `rejected`, emits `runtime.resilience_queue_rejected`
  (`queue.push`, reason `backpressure`) and returns `-DEADLINE`, or `-AUDIT` if
  required audit delivery blocks that event. Closing returns `-STATE`.
- `nrq_resilience_queue_pop(queue, out_item, timeout_ms, cancel_token)` waits
  for data and returns an item, `-DEADLINE`, `-CANCELLED` or `-STATE` when
  closing. Pop cancellation/timeout does not increment the queue `rejected`
  counter and does not emit a rejection event.
- `nrq_resilience_queue_status` outputs size, capacity, pushed, popped and
  rejected; all output pointers are optional.
- `nrq_resilience_queue_destroy` returns `-STATE` while any push/pop waiter is
  active; null returns `0`.

Waiters are accounted as pending operations and are balanced on every exit.
Both push and pop use bounded 10 ms coordination slices, so cancellation does
not require an unbounded wait. Push timeout enforces backpressure explicitly
rather than growing the queue without bound.

## 9. Recovery policy classification

`nrq_resilience_recovery_plan(execution_state, failure_category, idempotent,
security_sensitive, out_action, out_flags)` validates execution states
`NOT_STARTED=0`, `STARTED=1`, `PARTIAL=2`, `COMPLETED=3`, `UNKNOWN=4`,
categories `0..12` and boolean flags `0/1`. Invalid/null arguments return
`-INVALID` and leave outputs untouched. Actions are `NONE=0`, `RETRY=1`,
`REAUTHORIZE=2`, `ESCALATE=3`; flags are `REQUIRES_AUTHORITY=1`,
`REQUIRES_AUDIT=2`, `REQUIRES_BACKOFF=4`, `REQUIRES_NEW_TASK=8`.

Decision order:

1. Category `NONE` returns `NONE` with flags `0`.
2. Category `CANCELLED` returns `ESCALATE | REQUIRES_AUDIT` for every
   execution state; `security_sensitive` adds `REQUIRES_AUTHORITY`. Explicit
   cancellation is never retried automatically.
3. `security_sensitive` or category `SECURITY` returns
   `REAUTHORIZE | REQUIRES_AUTHORITY | REQUIRES_AUDIT | REQUIRES_NEW_TASK` for
   `NOT_STARTED`, and `ESCALATE | REQUIRES_AUTHORITY | REQUIRES_AUDIT` for
   any other state. Security-sensitive recovery always requires an explicit
   authority check and never silently restores authority.
4. Any non-`NOT_STARTED` state returns `ESCALATE | REQUIRES_AUDIT` regardless
   of the idempotency declaration; category `IPC` adds `REQUIRES_AUTHORITY`.
   Started, partial, completed and unknown side effects are never retried
   automatically.
5. `NOT_STARTED` non-transient categories (`CORRUPT`, `PARTIAL`,
   `SUPERVISION`) return `ESCALATE | REQUIRES_AUDIT`; `CORRUPT` additionally
   sets `REQUIRES_NEW_TASK`.
6. `NOT_STARTED` transient categories (`DEADLINE`, `EXHAUSTED`, `ALLOCATION`,
   `IO`, `IPC`, `TASK`, `UNAVAILABLE`) return
   `RETRY | REQUIRES_AUDIT | REQUIRES_BACKOFF | REQUIRES_NEW_TASK`; `IPC`
   additionally sets `REQUIRES_AUTHORITY`.

The idempotency flag is caller context for an explicit recovery decision, not
an automatic retry permission. A retry plan requires a fresh task, backoff and
audit, and for IPC a fresh authority check. The plan does not assert that a
failure is recoverable or that recovery succeeded.

## 10. Security-preserving authority gates

`nrq_resilience_authority_check(domain, handle)` checks current live authority
for one of six domains. It returns `0` only when authority is currently active.

| Domain | Source of truth | Mapping |
| --- | --- | --- |
| `CAPABILITY=1` | S2 `nrq_cap_status` | active `0`; revoked/denied `-REVOKED` (reason `revoked`/`denied`); expired `-EXPIRED`; released `-STATE` (`released`); capability `-AUDIT`/`-UNSUPPORTED` pass through without a resilience denial event; other invalid/changed state `-STATE` (`invalid_or_changed`) |
| `CRYPTO_KEY=2` | S4 `nrq_crypto_key_status` | `ACTIVE` `0`; `EXPIRED` `-EXPIRED` (`expired`); `REVOKED` `-REVOKED`; `DESTROYED` `-STATE` (`destroyed`); invalid/other `-INVALID` (`invalid`) |
| `IPC_SESSION=3` | S8 `nrq_ipc_session_status` | status API failure/bad handle `-INVALID`; `REVOKED` `-REVOKED`; `EXPIRED` `-EXPIRED`; closed/peer-closed/failed/not established `-STATE` (`not_established`); status `last_error` alone does not override the flag classification |
| `AUDIT=4` | S5 audit availability/status | unavailable runtime `-UNSUPPORTED` (`unsupported`); status API failure `-UNAVAILABLE` (`unavailable`); unconfigured/closed `-UNAVAILABLE` (`not_configured`); degraded, non-zero dropped mandatory, or non-zero last error `-AUDIT` (`degraded_or_delivery_failed`); healthy configured sink `0` |
| `SECRET=5` | S3 ownership (no runtime authority handle) | denial with reason `no_runtime_handle`, returns `-UNSUPPORTED`; secrets must be acquired explicitly |
| `ISOLATION=6` | S7 process boundary (no auto-restart) | denial with reason `no_auto_restart`, returns `-UNSUPPORTED`; launch a fresh isolated child with a validated policy |

Null handles for capability, crypto key and IPC session, and unknown domains,
return `-INVALID` without emitting an audit event. The audit domain ignores the
handle. Secret and isolation denials, like all resource/state denials, emit
`runtime.resilience_authority_rejected` through the trusted runtime path with
outcome `denied`, operation `recovery.authority`, reason as mapped above,
resource equal to the domain name (hashed by S5) and detail equal to the mapped
negative code.

Successful authority checks emit no audit event. A denial's audit record never
contains raw handles, keys, secrets or session data. If required audit delivery
fails while recording a denial, the denial is converted to `-AUDIT`
(fail-closed). Authority checks never grant, extend, restore or bypass an
existing capability, key, session or audit requirement.

## 11. Audit integration and data minimization

S9 adds 16 `runtime.resilience_*` catalog names. Fourteen have runtime
emitters in `1.279-beta`:

| Event | Emitter / trigger |
| --- | --- |
| `runtime.resilience_task_cancelled` | Newly recorded reasoned cancellation through `nrq_resilience_task_cancel` |
| `runtime.resilience_task_timed_out` | Scheduler deadline watcher reaching a task deadline before cancellation |
| `runtime.resilience_deadline_set` | Task deadline actually narrowed through the resilience task wrapper |
| `runtime.resilience_scope_cancelled` | Newly recorded request on a scope via `nrq_cancel_scope_request` |
| `runtime.resilience_supervisor_restart` | Due bounded restart before factory invocation |
| `runtime.resilience_supervisor_gave_up` | Restart budget exhausted or required-audit blocked restart |
| `runtime.resilience_supervisor_cancelled` | First supervisor cancellation request |
| `runtime.resilience_supervisor_shutdown` | Supervisor shutdown completion/pending summary |
| `runtime.resilience_admission_rejected` | Admission rejection (exhausted, degraded, cancelled, deadline) |
| `runtime.resilience_degraded` | Explicit NORMAL -> DEGRADED transition |
| `runtime.resilience_recovering` | Explicit DEGRADED -> RECOVERING transition |
| `runtime.resilience_recovered` | Explicit RECOVERING -> NORMAL transition |
| `runtime.resilience_queue_rejected` | Bounded queue push timeout/backpressure |
| `runtime.resilience_authority_rejected` | Denied resilience authority check |

Two names are reserved catalog-only and intentionally have no fake emitter in
S9: `runtime.resilience_corruption_detected` and
`runtime.resilience_cleanup`. S9 has no durable resilience state corruption
detection or separate cleanup subsystem; documented runtime/subsystem cleanup
continues through existing authority-specific paths. Their presence in the
schema catalog is not a claim of instrumentation.

Resilience events use the trusted S5 runtime emitter, the runtime
origin/component/category, stable operation names (`task.cancel`,
`task.deadline`, `cancel.scope`, `supervisor.restart`, `supervisor.cancel`,
`supervisor.shutdown`, `admission.acquire`, `admission.state`, `queue.push`,
`recovery.authority`) and opaque labels (`task-<id>`, `sup-<id>`,
`scope-<id>`, `admission`, `queue`, or domain name) as resources, which S5
hashes with SHA-256. They never include task payloads, item values, secrets,
keys, capability handles or raw domain resources. Optional errors from
emitting success/transition/cleanup events do not replace the operation's
primary return; protected rejection/transition/restart paths fail closed with
`-AUDIT` in required audit mode as documented above. Audit is evidence only and
never grants authority.

## 12. Concurrency, ownership and lifecycle rules

- **Scheduler state:** task handle ownership stays with the scheduler; S9
  wrappers retain temporary references only for cross-thread observation,
  propagation or cancellation and release them on every path. Scheduler tasks
  must still be resolved/cancelled and released by their owning callers, and
  scheduler shutdown must run in tests/programs that start the scheduler.
- **Scopes:** parent/child links and bindings are reference-counted. Destroy
  fails with `-STATE` while propagation is active or token waiters remain.
  Bound tasks are retained until unbind/destroy; at most 64 per scope. Do not
  destroy a scope underneath a blocked token wait.
- **Supervisors:** every operation resolves the handle through the live
  registry and holds a temporary reference. Destroy drops the registry/caller
  reference; concurrent operations finish safely on their own reference. Child
  handles are retained by the supervisor and released on terminal observation,
  replacement or shutdown cleanup. Shutdown cancels gathered live children
  even if a prior cancel call raced.
- **Admission/queue:** destroy is refused while inflight/pending or waiters are
  non-zero. Waiters are balanced on all exit paths. Both use synchronized
  counters and bounded 10 ms slices.
- **Status output:** callers must initialize `struct_size`; status calls do not
  take ownership of task handles or return owned buffers.
- **Audit and required mode:** configure audit before protected operations.
  Required-mode audit failure blocks documented protected rejections,
  transitions and restarts; cleanup/cancellation still runs on shutdown and
  fail-safe paths. Reconfigure/shutdown state is process-wide and cumulative
  counters are not reset per call.

## 13. Build integration and platform qualification

`runtime/CMakeLists.txt` builds all seven `resilience_*.cpp` sources on Windows
and Linux. `resilience_internal.h` provides the shared trusted audit emitter
bridge and stable labels. The public ABI is header-only for callers; the
Windows driver links the same runtime library used by tests and compiled
programs.

- **Qualified:** Windows x86_64 `RelWithDebInfo`, covering deadline arithmetic
  and inheritance, task lifecycle/deadline arming and races, cancellation
  scopes, supervision policies/restarts/containment/shutdown, admission
  degradation/recovery, bounded queue backpressure, recovery classification,
  authority gates across S2/S4/S5/S8, audit integration/required-mode behavior,
  stdlib wrappers and the `nve_resilience_tmr` integration fixture.
- **Unqualified:** Linux x86_64 sources are mirrored in the build list but were
  not compiled or run on a Linux host for this milestone. No Linux timing,
  enforcement or interoperability claim is made.
- **Debug:** not qualified for S9.

## 14. Limits and non-claims

- S9 provides cooperative cancellation, bounded waits, explicit admission,
  bounded queues, bounded idempotent restart, failure classification and live
  authority rechecks. It does not provide hard real-time guarantees, OS-level
  preemption of arbitrary code, automatic recovery of side effects, universal
  termination or liveness guarantees.
- Restarting or retrying never copies or restores authority or secrets.
  Security-sensitive failures require explicit authority reacquisition; S3
  secret and S7 isolation domains report unsupported because they have no
  runtime authority handle/auto-restart contract. Authority checks verify
  current M2/S4/S5/S8 state only and cannot protect against a compromised host,
  key, process memory or runtime binary.
- Recovery plans classify safe next actions only. `RETRY` is returned only for
  known-not-started transient failures; uncertainty or partial/completed
  execution escalates. A restart/retry count is not verified recovery.
- Audit records are evidence and may be unavailable when unconfigured. In
  required mode documented operations fail closed; non-required audit delivery
  failures do not grant/deny beyond the specific documented mappings.
- Admission and queue limits are per-instance and finite (`65536` slots max,
  queue capacity max `65536`, supervisor `256` children, `64` restarts per
  child, `4096` total, `600000` ms backoff max, `64` bound tasks per scope).
  Memory exhaustion from unrelated allocations is not bounded by these
  controls.
- S9 does not add update/deployment systems, authorization redesign,
  application state persistence/recovery, distributed orchestration, shared
  memory/zero-copy or replacements for S7/S8.

## 15. S12 hardening (`1.289-beta`)

- Concurrent supervisor `poll`/`wait` calls for the same child cannot start
  two factory restarts: restart scheduling marks the child in progress and
  clears the awaiting state, and every restart exit path clears the progress
  marker. This prevents a leaked duplicate replacement handle; restart counts,
  backoff and authority recheck limits are unchanged.
- The guarantee remains bounded, cooperative and non-automatic: recovery plans
  classify next actions, restarts never copy or restore authority or secrets,
  and a restart count is not verified recovery. No new benchmark was added.
