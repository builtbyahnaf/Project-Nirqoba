# Event-driven programming and callback safety examples

Nine independently compilable Nirqoba-only examples for the `1.147-beta`
callback, event, cancellation and timer APIs. Every example uses builtin
runtime APIs and the standard modules only; none requires a TUI framework or
platform-specific FFI declarations.

| Example | Demonstrates |
|---|---|
| `01_callback_register_deregister` | Registering `future.then_ctx` / `cancel.on_cancel_ctx` with an explicit borrowed context and removing the pending registration with `clear_then` / `clear_on_cancel` |
| `02_callback_context_ownership` | `future.then_owned` / `cancel.on_cancel_owned` context ownership transfer and exactly-once release |
| `03_event_wait_timeout` | Manual-set and auto-reset events, `set`/`reset`/`is_set`, timed waits, `wait_any` index and `wait_all` |
| `04_cancel_aware_wait` | Cancellation priority over signaled events/timers without consuming the pending signal, and timeout versus cancellation codes |
| `05_timers_one_shot_periodic` | One-shot timers, drift-aware repeating timers with preserved phase, `deadline`, `cancel` and live-count cleanup |
| `06_task_cancel_join` | Structured `task_scope` cancellation, awaiting the cancelled handle and checking active task count |
| `07_async_error_propagation` | A failing child task records its error code, cancels siblings and reports `task.scope_error` |
| `08_cleanup_outstanding_registrations` | Outstanding owned registrations release their context on clear and destroy even when the callback never runs |
| `09_event_coordination_portable` | Portable event handshake between an async worker and `main` inside a task scope |

Run an example with:

```sh
nirqoba run examples/events_callbacks/03_event_wait_timeout/main.nrqba
```

The matching integration fixtures live under
`tests/integration/positive/event_*`, `timer_*`, `callback_*` and
`task_*join*` / `task_async_error_propagation`. Event/timer fixtures are marked
Windows x64 (`win32`) because that is the only backend validated for
`1.147-beta`; the cancellation-aware and timer behaviour on Linux is tracked in
`../TODO_FOR_LINUX.md`.
