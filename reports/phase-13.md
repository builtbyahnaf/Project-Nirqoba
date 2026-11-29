# Macro Phase 13 — Typed Channels, Streams, Coroutine Locks, and Timeouts

**Version:** `0.784-beta`
**Baseline:** `0.777-beta` (Macro Phase 12 — coroutine runtime and structured concurrency)
**Date:** 29 November 2026

## 1. Scope

Phase 12 gave Nirqoba a coroutine runtime, `Task<T>` handles, `launch`, non-blocking
`await` continuation lowering, `task_scope`, and cooperative cancellation. Phase 13
adds the coordination surface that coroutines need in order to talk to each other:

| Deliverable | Where it lives | Status |
|---|---|---|
| Typed channels with bounded capacity and backpressure | `runtime/src/channel.cpp`, `TypeKind::Channel`, `channel.*` builtins | Done |
| Asynchronous streams with a hand-off slot and `await for` | `runtime/src/channel.cpp`, `TypeKind::Stream`, `stream.*`, `StreamForStmt` | Done |
| Coroutine-safe mutex and semaphore | `runtime/src/async_sync.cpp`, `TypeKind::AsyncMutex`, `TypeKind::AsyncSemaphore` | Done |
| Timeout regions with the `124` error code | `nrq_timeout_enter/exit`, `TimeoutStmt`, `with_timeout` | Done |
| Verification | 16 unit tests, 10 integration fixtures | Done |
| Documentation | this report, `docs/VERSION_LOG.md`, `docs/LANGUAGE_BASELINE.md`, `docs/architecture/06-runtime.md`, `README.md` | Done |

## 2. Design decision: one word per message, one token per operation

Every asynchronous channel, stream, mutex and semaphore operation returns a
**pending completion token** whose Sema type is `Task<bool>` (or `Task<int>` for the
counting queries). That is the single most important decision in this phase: `await`
already knows how to suspend a machine, park it on a token, resume it, guard it
against cancellation and release it, so none of the new builtins needed a new
awaiting path. The runtime side registers a suspended token with the existing
reactor/scheduler and resolves it when the operation can proceed.

Messages travel as a single `i64` word. Element types are restricted to
`Type::is_message_element` — integer, `bool`, float and pointer-shaped types — and
`channel.create<T>`, `stream.create<T>` reject anything else (`NRQ3015`,
`negative/channel_create_bad_element`). Receive writes through an `&` slot with an
element-size argument, which reuses the address-of rules from Phase 11:

```nirqoba
var ch = channel.create<int>(2);
defer channel.release(ch);
bool got = await channel.receive(ch, &value);
```

Handles released automatically: `channel.create` → `channel.release`,
`stream.create` → `stream.release`, `Mutex.create` → `mutex.release`,
`Semaphore.create` → `semaphore.destroy`, so a `defer` is a safety net rather than a
requirement.

## 3. Channels

`Channel<T>` is a bounded FIFO with three states: open, full and closed.

- `channel.send` suspends while the buffer is full and resolves `false` once the
  channel is closed, so a producer learns about a closed reader instead of blocking
  forever.
- `channel.receive` suspends while the buffer is empty and resolves `false` at
  close; a closed channel still drains what is buffered.
- `try_send` / `try_receive` never suspend and report their outcome as `int`
  (`1` delivered, `0` would block, `-1` closed).
- `channel.length`, `channel.is_closed`, `channel.close`, `channel.release`.

Backpressure is the buffer: `async_channel_backpressure` fills a capacity-2 channel
from a coroutine while the main task is still suspended, then drains it.

## 4. Streams and `await for`

A `Stream<T>` is the single-consumer, generator-shaped counterpart of a channel. It
has a one-element hand-off slot, so a producer can push one value ahead of the
consumer without a buffer, and the completion protocol carries failure:

- `stream.push` suspends until the value is accepted.
- `stream.ready` suspends until a value is available (or the stream closed) and
  resolves `true`/`false`.
- `stream.take_value` removes the ready value and returns it as the element type.
- `stream.close` finishes the stream normally; `stream.fail(code)` finishes it with
  an error visible through `stream.error`; `stream.is_closed`, `stream.length`.

`await for item in stream { … }` is the sugar over that protocol. The asynchronous
desugaring rewrites it into a machine-field flag, a `while` loop over
`await stream.ready(s)`, and a `let item = stream.take_value(s)` guarded by the flag:

```
self.__stream_more_1 = true;
while (self.__stream_more_1) {
    self.__stream_more_1 = await stream.ready(self.s);
    if (self.__stream_more_1) {
        let item = stream.take_value(self.s);
        <body>
    }
}
```

The loop flag lives in the state machine, so a coroutine that suspends inside
`stream.ready` still resumes with a valid loop state on any worker thread. The
stream operand must be a name (`'await for' iterates a stream variable; bind the
stream to a local first`), and the body may not itself `await` — the item binding is
an ordinary block local, exactly like a `for … in` body over an array.

## 5. Coroutine-safe mutex and semaphore

The native `mutex.*` block is a blocking OS lock: correct for synchronous code, fatal
for a coroutine parked on a worker. The async variants therefore live behind
capitalised constructors (`Mutex.create()`, `Semaphore.create(n)`) but keep the
`mutex.*` / `semaphore.*` spelling; Sema dispatches on the handle type
(`Type::is_async_mutex()` / `is_async_semaphore()`) before the native blocking block:

- `mutex.lock` suspends until ownership is free; `mutex.try_lock` never suspends;
  `mutex.unlock`, `mutex.is_locked`, `mutex.release`.
- `semaphore.acquire` suspends while the count is zero; `semaphore.try_acquire`,
  `semaphore.release`, `semaphore.count`, `semaphore.destroy`.

Neither blocks a worker thread: a contended lock parks the coroutine on a pending
token and the reactor resumes it when the holder releases. `async_mutex_semaphore`
covers the uncontended path, the held-lock report and two coroutines hand-off over a
single-slot semaphore.

## 6. Timeout regions and the `124` error code

`with_timeout(milliseconds) { … }` opens a child scope with a deadline:

1. The region is a `TaskScope` child scope, so expiry uses the existing cancellation
   tree instead of a new mechanism.
2. `nrq_timeout_enter(ms)` arms a timer task on the reactor and returns a region
   handle; the handle is stored in a **machine field** by the asynchronous
   expansion, because a coroutine that suspends in the region may resume on another
   worker and a stack value would not survive.
3. When the deadline passes, the reactor marks the region expired, cancels the
   region scope with `NRQ_TIMEOUT_ERROR` (`124`), and cancels the region's owning
   task so the coroutine parked in it resumes and unwinds at its current suspension
   point instead of waiting out the work it was supposed to bound.
4. `nrq_timeout_exit` disarms the timer, closes the scope, and lets
   `nrq_scope_exit` propagate `124`: `tls_step_status` becomes `FAILED`, the scope
   error reaches `task.scope_error()` (`124` in `async_timeout_region`) and the
   enclosing scope is cancelled, which is the structured-concurrency answer to
   "the enclosed work did not finish in time".

`with_timeout` also lowers in synchronous code through `task.__timeout_enter` /
`task.__timeout_exit`, where the handle cannot cross a suspension and therefore stays
a stack value. A non-integer duration is `NRQ3015` (`negative/with_timeout_non_integer`).

## 7. Bugs found and fixed along the way

- **Zero-sized handle fields.** `DataLayout.cpp` keeps its own size/alignment tables
  separate from `Type::byte_size()`, and the new handle kinds were missing from them.
  A `Channel<int>` field therefore had size 0 and alignment 1, which re-ordered the
  fields of `AsyncState_<fn>` by alignment while member access still used declaration
  order: the factory wrote the channel at index 4 and `resume` read index 1. The
  symptom was a garbage handle (`nrq_channel_send` reporting a closed channel). Fixed
  by giving `Task`, `Channel`, `Stream`, `AsyncMutex` and `AsyncSemaphore`
  pointer size and pointer alignment in both tables. This was a latent Phase 12 bug
  for any mixed-alignment state machine.
- **Degenerate deadlines left the work running.** Cancelling only the region's *scope*
  did not wake the coroutine parked on an awaited task, so the region unwound only
  after the work finished (`async_timeout_region` printed the slow value before
  `124`). Fixed by cancelling the region's owning task as well.
- **`channel.try_receive` returned `bool`** in the first cut while reporting `1`/`0`/
  `-1`; it now returns `int` consistently with `try_send` and the stream queries.

## 8. Verification

| Suite | Result |
|---|---|
| Unit tests | `565/565` (16 new: 8 channel/stream, 8 async mutex/semaphore) |
| Integration tests | `814/814` (10 new fixtures) |
| Runtime check parity | `171/171` |

New positive fixtures:

| Fixture | Covers |
|---|---|
| `async_channel_fifo_close` | FIFO order, `send` on a closed channel, closed `receive` |
| `async_channel_backpressure` | Capacity-2 buffer filling while the consumer sleeps, then draining |
| `async_stream_await_for` | `stream.push` from a producer, `await for` accumulation, `stream.close` |
| `async_mutex_semaphore` | Lock state, single-slot semaphore hand-off between two coroutines |
| `async_timeout_region` | Expired region (`124`, no late output) and a region that finishes |

New negative fixtures: `channel_wrong_element`, `channel_create_bad_element`,
`channel_receive_slot` (receive needs an `&` local), `with_timeout_non_integer`,
`await_for_outside_async`.

## 9. Deliberate limits

- Messages are one word wide. Aggregates cross a channel only as a pointer
  (`channel.create<pointer<Msg>>`), which the caller owns.
- `await for` binds the stream to a name, forbids an `await` in its body, and must
  appear in an `async` function.
- A `with_timeout` region that is exited early by `return`/`break` closes through the
  machine's release path; the timeout handle is nulled after the first close, so a
  second exit is a no-op.
- Abandoned region scopes are closed by the enclosing `task_scope`; the runtime does
  not scan for orphaned regions.

## 10. Commits

| Commit | Subject |
|---|---|
| `044e464c` | `feat(runtime): add channel, stream, and coroutine-safe sync queues` |
| `2774b107` | `fix(runtime): abandon a timed region at its deadline` |
| `7faa311a` | `feat(compiler): add channel, stream, and coroutine-safe sync builtins` |
| `20e9707b` | `test(integration): cover async channels, streams, locks, and timeouts` |

## 11. Tree state for Phase 14

The tree is green: `565/565` unit, `814/814` integration, `171/171` parity,
`nirqoba --version` reports `0.784-beta`. The coroutine layer now owns typed queues,
generators, locks and deadlines; Phase 14 can build the C/C++ FFI layer on top of a
scheduler that no longer needs to be touched for ordinary coordination.
