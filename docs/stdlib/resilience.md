# Runtime Resilience (`resilience` and `resource.tmr<T>`)

Nirqoba `1.279-beta` adds the S9 resilience and fault-tolerance standard-library
surface. Runtime ABI contracts, limits, audit integration and platform
qualification are documented in `docs/runtime/resilience.md`.

The S9 stdlib surface has two parts:

- `lib/std/resilience.nrqba` (`import resilience;`) wraps the C ABI in
  `runtime/include/nirqoba/runtime/resilience.h` for deadlines, cancellation
  scopes, task diagnostics, supervision policies, admission control, a bounded
  queue, recovery classification and authority checks.
- `lib/std/resource.nrqba` (`import resource;`) extends the existing `tmr<T>`
  result wrapper with explicit active, completed, failed, cancelled and
  timed-out states, failure categories and cancellation reasons.

The module reuses the existing scheduler tasks, cancel tokens, capability
system, secure memory, crypto/TLS, audit runtime and secure IPC sessions. It
does not introduce a second task system, a policy engine or an automatic
restart facility for arbitrary side-effecting work.

## 1. Contract summary

Read these distinctions before using the API:

- **Cancellation request vs terminal cancelled state.** `task_cancel()`,
  `CancelScope.request()` and `Supervisor.cancel()` record a request and wake
  cooperative work. They do not prove the target has stopped. Observe
  `task_status()` or `tmr_from_task()` for the terminal state. A task that has
  not reached its terminal transition is still active even after its request
  flag is set.
- **Deadline expiry vs operation termination.** A deadline is an absolute
  monotonic bound. Expiry requests cancellation with the `deadline` reason and
  arms a timer, but the operation terminates only through the scheduler's
  terminal transition. A timed-out task is reported as state `4`
  (`timed_out`) while the underlying scheduler task remains cancelled.
- **Recovery plan vs verified recovery.** `recovery_plan()` classifies what is
  safe to attempt next. It does not perform recovery, prove that recovery
  succeeded or restore authority. `recovery_attempted` / a restart counter is
  not evidence of recovery; observe the replacement task or operation state.
- **Authority is reacquired explicitly.** Restarted tasks, retries and new
  tasks never inherit S2 capability leases, S4 key handles, S8 IPC sessions or
  S3 secret ownership from the failed task. Use the recovery flags and
  `authority_check()` helpers before reusing any security-sensitive resource.
- **No hard real-time claim.** Timeouts, poll slices and waits are bounded but
  depend on OS scheduling and cooperative cancellation. There is no guarantee
  that work stops at the exact deadline instant.

Error helpers return the negative S9 ABI error values:
`err_invalid()` (`-1`), `err_unsupported()` (`-2`), `err_state()` (`-3`),
`err_exhausted()` (`-4`), `err_deadline()` (`-5`), `err_cancelled()` (`-6`),
`err_degraded()` (`-7`), `err_audit()` (`-8`), `err_revoked()` (`-9`),
`err_expired()` (`-10`), `err_unavailable()` (`-11`),
`err_non_idempotent()` (`-12`), `err_partial()` (`-13`) and `err_limit()`
(`-14`). Stdlib wrappers also return `-1` for invalid stdlib arguments such as
a null handle.

## 2. Capability and guarantee queries

| Function | Meaning |
| --- | --- |
| `available() -> bool` | `true` when the runtime build has the S9 resilience layer |
| `guarantees() -> uint32` | Bitmask of mechanisms provided by the build |
| `monotonic_ns() -> int64` | Monotonic nanoseconds used by deadlines; negative only on query failure |

Guarantee bits: `1` task lifecycle, `2` cancellation scopes, `4` deadlines,
`8` supervision, `16` admission, `32` bounded queue, `64` recovery policy,
`128` authority gates, `256` audit integration. These describe the runtime
mechanisms, not universal termination, OS scheduling or hard real-time
behavior.

Stable helper constants mirror the C ABI:

- Task states: `task_state_active()` `0`, `task_state_completed()` `1`,
  `task_state_failed()` `2`, `task_state_cancelled()` `3`,
  `task_state_timed_out()` `4`.
- Categories: `category_none()` `0` through `category_supervision()` `12`
  (`cancelled`, `deadline`, `exhausted`, `allocation`, `io`, `ipc`, `task`,
  `unavailable`, `corrupt`, `partial`, `security`, `supervision`).
- Cancellation reasons: `cancel_reason_none()` `0`, `explicit` `1`, `parent`
  `2`, `deadline` `3`, `shutdown` `4`, `failure` `5`, `supervisor` `6`.
- Recovery actions: `recovery_none()` `0`, `recovery_retry()` `1`,
  `recovery_reauthorize()` `2`, `recovery_escalate()` `3`.
- Recovery flags: `recovery_flag_authority()` `1`, `recovery_flag_audit()` `2`,
  `recovery_flag_backoff()` `4`, `recovery_flag_new_task()` `8`.
- Execution progress: `exec_not_started()` `0`, `exec_started()` `1`,
  `exec_partial()` `2`, `exec_completed()` `3`, `exec_unknown()` `4`.
- Authority domains: `domain_capability()` `1`, `domain_crypto_key()` `2`,
  `domain_ipc_session()` `3`, `domain_audit()` `4`, `domain_secret()` `5`,
  `domain_isolation()` `6`.
- Admission states: `admission_normal()` `0`, `admission_degraded()` `1`,
  `admission_recovering()` `2`; flag `admission_flag_pressure()` `1`.
- Supervision flags: `supervise_cancel_siblings()` `1`,
  `supervise_restart_failure()` `2`, `supervise_restart_timeout()` `4`,
  `supervise_restart_cancelled()` `8`, `supervise_restart_idempotent()` `16`.

## 3. Deadlines

`Deadline` is `{ deadline_ns: int64, flags: uint32, reserved: uint32 }`.
`flags` bit 0 (`HAS`) means a deadline is present; zero flags mean no deadline
(infinity). Present deadlines are non-negative monotonic nanoseconds and
saturate at `INT64_MAX` instead of wrapping.

| Function | Behavior |
| --- | --- |
| `deadline_none()` | No deadline |
| `deadline_after_ms(int ms)` | Absolute `now + ms`; negative input returns a cleared/no-deadline value via the safe wrapper |
| `deadline_from_ns(int64 deadline_ns)` | Absolute monotonic timestamp; `0` is already expired |
| `deadline_inherit(Deadline parent)` | Copies the parent bound |
| `deadline_narrow_ms(Deadline parent, int ms)` | Earlier of parent and `now + ms`; never extends parent |
| `deadline_narrow(Deadline parent, Deadline limit)` | Earlier of two bounds; missing bound is infinity |
| `deadline_ms_left(Deadline d)` | `-1` no deadline, `-2` invalid, `0` expired, otherwise ceiling remaining milliseconds |
| `deadline_is_expired(Deadline d)` | `true` when a present deadline is at or past now |

The C ABI additionally accepts a null parent as "no parent bound" in
`nrq_deadline_narrow` and `nrq_deadline_narrow_ms`; the stdlib passes values.
Deadline arithmetic and validation are local, allocation-free checks.

## 4. `tmr<T>` resource results

`tmr<T>` in `lib/std/resource.nrqba` retains its historical status codes
`0..6` and adds explicit state, failure-category, cancellation-reason and
error-code fields:

```nirqoba
public struct tmr<T> {
    public T value;
    public bool ok;
    public int status;
    public int state;
    public int category;
    public int cancel_reason;
    public int error_code;
}
```

States are `0` active, `1` completed, `2` failed, `3` cancelled and `4`
timed out. Status codes are `0` OK, `1` alloc exceeded, `2` heap exceeded,
`3` stack exceeded, `4` exec exceeded, `5` recursion exceeded, `6` deadline
exceeded/timed out, `7` cancelled and `8` failed. `state` distinguishes an
active placeholder from a terminal result and distinguishes cancellation from
deadline expiry, while `status` preserves the existing resource-budget codes.
`tmr_status_cancelled()` and `tmr_status_failed()` expose the new status codes.

Constructors:

| Function | Result |
| --- | --- |
| `tmr_ok<T>(T value)` | Completed (`state=1`, `status=0`, `ok=true`) |
| `tmr_exhausted<T>(int status)` | Failed/exhausted (`state=2`); category deadline when status `6`, otherwise exhausted; `error_code=status` |
| `tmr_active<T>()` | Active placeholder (`state=0`, `ok=false`) |
| `tmr_cancelled<T>(int reason)` | Terminal cancelled (`state=3`, `status=7`, category cancelled, supplied reason) |
| `tmr_timed_out<T>()` | Terminal timed-out (`state=4`, `status=6`, category deadline, reason `3`) |
| `tmr_failed<T>(int status, int category, int error_code)` | Terminal failed (`state=2`, `ok=false`, supplied category/code) |
| `tmr_from_task<T>(int task_state, int task_category, int task_cancel_reason, int task_error_code, T value)` | Maps runtime task state: `0` active, `1` completed (only this state exposes `value`), `3` cancelled, `4` timed out, other values failed with supplied category/code |

Predicates and accessors: `tmr_is_ok`, `tmr_status`, `tmr_state`,
`tmr_is_terminal`, `tmr_is_active`, `tmr_completed`, `tmr_failed_result`,
`tmr_is_cancelled`, `tmr_timed_out_result`, `tmr_category`,
`tmr_cancel_reason`, `tmr_error_code`, `tmr_unwrap_or(r, fallback)` and
`tmr_propagate(first, second)`. `tmr_propagate` returns the first non-success
result unchanged, preserving failure, cancellation and timeout in deterministic
composition. `tmr_unwrap_or` returns the fallback whenever `ok` is false, so
cancelled/failed/timeout results never leak a successful value.

`tmr_from_task` is the bridge from `TaskStatusView`. For a timed-out task the
underlying reason is `deadline` and category is `deadline`; for an explicit
cancellation the runtime reason (parent, shutdown, supervisor, failure or
explicit) is preserved.

## 5. Cancellation scopes

`CancelScope` owns a runtime cancel scope and a borrowed existing cancel
token. `Drop` destroys the scope.

| Method | Behavior |
| --- | --- |
| `CancelScope.create() -> Result<CancelScope, int>` | Creates a root scope |
| `CancelScope.child(borrow ptr CancelScope parent)` | Creates a child; if the parent is already requested, the child starts requested with reason `parent` |
| `scope.request(int reason)` | Returns `Ok(true)` when newly requested, `Ok(false)` when already requested; first reason is sticky; propagates to descendants and bound tasks |
| `scope.is_requested() -> bool` | Whether a request was recorded |
| `scope.reason() -> int` | Sticky first reason or `0` |
| `scope.token() -> ptr void` | Borrowed token for `nrq_timer_wait_cancel*` or token-aware waits; valid until destroy |
| `scope.child_count() -> int` | Live child scope count |
| `scope.bind_task(ptr void task)` | Retains and binds a live scheduler task; max 64 tasks per scope; duplicate binding is idempotent; binding to a requested scope immediately requests task cancellation with the scope reason |
| `scope.unbind_task(ptr void task)` | Removes a binding; missing binding returns `-state` |
| `scope.runtime_handle() -> ptr void` | Opaque native handle for bridging |

Propagation order is parent-first with sticky first reason. Descendants receive
the `parent` reason while a directly requested descendant keeps its own earlier
reason. Destroying a parent detaches live children so they become roots, releases
the scope token and bound task references, and returns `-state` (without
destroying) while a cancellation propagation is active or a consumer still
waits on the borrowed token. Do not drop a `CancelScope` while a blocked token
waiter is still active; stop waits first. Cancellation scopes emit
`runtime.resilience_scope_cancelled` on a newly recorded request.

## 6. Task lifecycle integration

Tasks remain ordinary scheduler task handles (`ptr void`). These helpers add
diagnostics and reasoned cancellation without changing task ownership:

| Function | Behavior |
| --- | --- |
| `task_status(ptr void task) -> TaskStatusView` | Snapshot of `task_id`, `flags`, `state`, `category`, `cancel_reason`, `error_code`, `deadline_ns`, `remaining_ms`, `result_bits`, `transitions`, `cancel_requested`, `deadline_expired` and an `error` field |
| `task_cancel(ptr void task, int reason) -> int` | Records a reasoned cancellation request; returns `1` newly recorded, `0` already requested or terminal, negative on invalid input; does not itself make the task terminal |
| `task_narrow_deadline_ms(ptr void task, int timeout_ms) -> int` | Sets/narrows deadline to `now + timeout_ms`; never extends; expired deadlines request cancellation with `deadline` reason |
| `task_set_deadline(ptr void task, Deadline deadline) -> int` | Sets/narrows to an absolute deadline; a no-deadline value is a no-op that preserves the current bound |
| `task_deadline_ns(ptr void task) -> int64` | Current deadline nanoseconds, `0` when no deadline is set, `-1` for an invalid handle |
| `task_result_bits(ptr void task) -> Result<int64, int>` | Reads the 64-bit scalar result only after completed terminal state; `-state` while active or failed/cancelled/timed out |

`TaskStatusView.flags` mirrors the C flags: cancel requested (`1`), terminal
(`2`), deadline expired (`4`), completed (`8`), failed (`16`), cancelled (`32`),
timed out (`64`) and failure propagated (`128`). A failed task whose snapshot
has deadline reason/expired/error `124` is classified with category `deadline`;
a cancelled task with deadline reason/expired is reported as `timed_out` state
with category `deadline`. Reading status is safe while the task is running.
Newly narrowed deadlines emit `runtime.resilience_deadline_set`; newly recorded
task cancellation emits `runtime.resilience_task_cancelled`.

## 7. Supervision

`SupervisionPolicy` is `{ struct_size, flags, max_children,
max_restarts_per_child, max_total_restarts, backoff_base_ms, backoff_max_ms,
reserved }` with `struct_size` `32`.

- `policy_observe(max_children)` creates no-restart observation policy (flags
  `0`).
- `policy_contain(max_children)` adds sibling cancellation on failure (flags
  `1`).
- `policy_restart_idempotent(max_children, max_restarts, max_total,
  backoff_base_ms, backoff_max_ms)` creates a failure-restart policy with
  explicit idempotency (flags `18` = failure restart `2` + idempotency `16`).
- `policy_validate(policy)` returns `0` or a negative error. `max_children`
  must be `1..256`; `max_restarts_per_child <= 64`; `max_total_restarts <=
  4096`; `backoff_max_ms <= 600000` and `backoff_base_ms <= backoff_max_ms`.
  Any restart flag without `supervise_restart_idempotent` is rejected with
  `-non_idempotent`. Unknown flags, non-zero `reserved` or wrong `struct_size`
  are invalid.

`Supervisor` methods: `create(policy)`, `add_task(task)`, `wait(timeout_ms)`,
`poll()`, `cancel()`, `shutdown(timeout_ms)`, `status()` and
`runtime_handle()`. `add_task` accepts a live task, rejects duplicates and
terminal tasks, and enforces `max_children`. `Supervisor.create` in the stdlib
passes a null spawn factory, so it supports observation and containment only;
restart policies require the C ABI `nrq_supervisor_create` with a caller-owned
factory and a genuinely idempotent task. A replacement task receives no copied
authority or secrets and must reacquire them explicitly.

`wait` observes children until all are terminal or the bounded timeout elapses;
it applies containment and bounded restart/backoff policy. `poll` processes
terminal children once without blocking and returns the active child count.
`cancel` requests `supervisor` cancellation of all active children and stops
restart policy; it is idempotent and emits
`runtime.resilience_supervisor_cancelled` once. `shutdown` cancels all live
children, waits up to the timeout for terminal state, and emits
`runtime.resilience_supervisor_shutdown` best-effort; cleanup proceeds even
when required audit delivery fails. `Destroy`/`Drop` requires a shutdown
supervisor with no active children or pending restarts; `Drop` calls
`cancel`, a bounded `shutdown(100)` and then destroy.

`SupervisorStatusView` reports `outcome` (`0` running, `1` completed, `2` gave
up, `3` cancelled, `4` shutdown), active children, total restarts, failed and
cancelled child counts, refused restarts, last failure category, last error and
a wrapper error. Restart budget exhaustion or a null factory result sets
`gave_up`; a replacement that terminates before the next poll is accepted as
the child's current handle and classified by the normal poll policy. A blocked
required-audit restart returns `-audit`; `wait`/`poll` surface that failure.

## 8. Admission control and bounded queue

### `Admission`

`Admission.create(max_inflight, max_pending)` requires `max_inflight` in
`1..65536` and `max_pending` in `0..65536`. Methods:

- `acquire(timeout_ms)` / `acquire_cancel(timeout_ms, cancel_token)` wait at
  most `timeout_ms` for an inflight slot. They return `Ok(true)` on grant or
  `Err(code)`: `-degraded` when the controller is explicitly degraded,
  `-exhausted` when inflight is full and pending is full, `-deadline` on wait
  timeout, `-cancelled` for a pre-cancelled or cancelled token, `-state` while
  closing, `-audit` when required audit delivery fails for a rejection.
- `release()` releases one inflight slot; `-state` when none is held.
- `set_state(state)` follows only `normal -> degraded -> recovering -> normal`
  (same-state is a no-op); other transitions return `-state`. Degraded rejects
  new acquires and wakes pending waiters with `-degraded`. A required-audit
  failure returns `-audit` and leaves state unchanged.
- `state()` and `status()` report state and counters. `AdmissionStatusView`
  includes `flags` (pressure bit `1` when inflight is at capacity or pending is
  non-zero), limits, inflight/pending, granted/completed and per-reason
  rejection counters, last error and wrapper error.
- `Drop` destroys the controller; destroy returns `-state` while inflight or
  pending counts are non-zero.

Waiting uses bounded cooperative slices (10 ms) so cancellation is observed
without a busy spin. Rejections and state transitions emit
`runtime.resilience_admission_rejected`, `runtime.resilience_degraded`,
`runtime.resilience_recovering` or `runtime.resilience_recovered`; successful
acquires/releases do not.

### `Queue`

`Queue.create(capacity)` requires capacity `1..65536` and provides a bounded
FIFO of opaque 64-bit items. `push`/`push_cancel` wait for space and
`pop`/`pop_cancel` wait for data; `timeout_ms >= 0` bounds the wait and a cancel
token cooperatively interrupts it. `push` returns `-deadline` when the wait
expires (emitting `runtime.resilience_queue_rejected`, or `-audit` if required
delivery fails) and `-cancelled` for token cancellation. `pop` returns
`-deadline` or `-cancelled` without emitting a rejection event. Cancelled
pushes and timed-out pushes increment `rejected`; pop cancellation/timeout does
not. `status()` returns `QueueStatusView` (`size`, `capacity`, `pushed`,
`popped`, `rejected`, wrapper `error`). `Drop` destroys the queue; destroy
returns `-state` while any push/pop waiter is still active.

## 9. Recovery classification and authority checks

`recovery_plan(execution_state, failure_category, idempotent,
security_sensitive) -> RecoveryPlan` returns `{ ok, action, flags, error }`. It
only classifies safe next steps:

| Condition (checked in this order) | Action | Flags |
| --- | --- | --- |
| Category `none` | `none` | `0` |
| Category `cancelled` | `escalate` | `audit`, plus `authority` when security-sensitive |
| Security-sensitive or category `security` | `reauthorize` when not started, else `escalate` | `authority` + `audit`; `new_task` only in the not-started case |
| Execution started, partial, completed or unknown (non-security, non-cancelled) | `escalate` | `audit`, plus `authority` for category `ipc` |
| Not started, non-transient category (`corrupt`, `partial`, `supervision`) | `escalate` | `audit`; `new_task` for `corrupt` |
| Not started, transient category (`deadline`, `exhausted`, `allocation`, `io`, `ipc`, `task`, `unavailable`) | `retry` | `audit` + `backoff` + `new_task`, plus `authority` for `ipc` |

`idempotent` is caller context only: it never authorizes automatic retry of a
started, partial, completed or unknown execution, and explicit cancellation is
never retried. Invalid arguments return `ok=false` with `error=-invalid`.

Authority helpers check current, live authority and return `0` only when
active:

- `capability_active(handle)`: S2 capability active. Denied/revoked maps to
  `-revoked`, expired to `-expired`, released to `-state`.
- `crypto_key_active(handle)`: S4 key active. Expired/revoked map to
  `-expired`/`-revoked`, destroyed to `-state`, invalid to `-invalid`.
- `ipc_session_active(handle)`: S8 session established/active. Revoked maps to
  `-revoked`, expired to `-expired`, closed/peer-closed/failed/not established
  to `-state`, invalid handle to `-invalid`.
- `audit_active()`: audit runtime available, configured and healthy. Required
  delivery failure/degradation maps to `-audit`; unconfigured/closed maps to
  `-unavailable`; unavailable runtime maps to `-unsupported`.
- `secret_active()`: returns `-unsupported` because S3 secret ownership has no
  runtime authority handle to restore; reacquire secrets explicitly.
- `isolation_active()`: returns `-unsupported` because S7 isolated processes are
  never auto-restarted; launch a fresh isolated child with a validated policy.
- `authority_check(domain, handle)` exposes the raw domain dispatch.

Successful authority checks emit no audit event. Denials emit
`runtime.resilience_authority_rejected` with the domain name hashed by S5 and no
secret/payload data. In required audit mode a failed denial-record delivery
converts the denial result to `-audit`. Unknown domains return `-invalid`
without an audit event; capability/crypto/IPC null handles are invalid.

## 10. Minimal example

```nirqoba
import resilience;
import resource;
import result;

int function main() {
    let parent = deadline_after_ms(500);
    let child = deadline_narrow_ms(parent, 100);
    if (deadline_is_expired(child)) {
        return 1;
    }

    switch (CancelScope.create()) {
        case Result.Ok(CancelScope scope): {
            switch (scope.request(cancel_reason_explicit())) {
                case Result.Ok(bool changed): {
                    if (!changed) { return 2; }
                }
                case Result.Err(int code): { return 3; }
            }
        }
        case Result.Err(int code): { return 4; }
    }

    let plan = recovery_plan(
        exec_not_started(), category_ipc(), true, false
    );
    if (!plan.ok || plan.action != recovery_retry() ||
        (plan.flags & recovery_flag_authority()) == (0 as uint32)) {
        return 5;
    }

    let result = tmr_cancelled<int>(cancel_reason_parent());
    return tmr_is_cancelled<int>(result) ? 0 : 6;
}
```

The checked-in `tests/integration/positive/nve_resilience_tmr` fixture
exercises the stdlib wrappers, `tmr<T>` states and the supported OS build on
Windows x64.

## 11. Limits and non-claims

- The stdlib is a thin binding over the runtime ABI; limits, struct sizes and
  exact C return codes are authoritative in `docs/runtime/resilience.md`.
- Cancellation is cooperative. A task or operation that never reaches a
  cancellation point or terminal transition may remain active after a request.
- Deadlines do not preempt arbitrary code, threads or FFI calls; timer
  delivery and observation follow runtime scheduling.
- Recovery plans are classification only. Restarted tasks must reauthenticate,
  reacquire capabilities/keys/sessions, and validate results explicitly. No
  automatic retry is offered for non-idempotent or uncertain side effects.
- Audit is evidence, not authorization. Required-mode delivery failure blocks
  documented protected operations; an unconfigured sink does not persist
  events.
- Only Windows x64 `RelWithDebInfo` is qualified for S9. The Linux runtime
  sources are source-mirrored and unqualified; Debug is not qualified. No
  hard real-time, universal termination, distributed orchestration or
  application-state recovery guarantee is claimed.
