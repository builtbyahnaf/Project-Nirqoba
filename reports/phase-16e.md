# Macro Phase 16e — Grouped Attempt Blocks & Drop-Walk Injection

**Version:** `0.891-beta` -> `0.918-beta`
**Baseline:** `12963146` (Phase 16d)
**Date:** 30 November 2026

## 1. Scope delivered

| Step | Deliverable | Status |
|---|---|---|
| 1 | `attempt { ... } fetch_error { ... }` as statement and expression | Delivered in 16c, obligations split here |
| 1 | `resolve <expr>;` | Delivered in 16c |
| 1 | Explicit failure points: every fallible call inside the block is `attempt`-prefixed | Delivered |
| 1 | Expression form: `resolve`/`fallback` agree, arms must decide the value | Delivered |
| 1 | Statement form: `fallback` forbidden, handler falls through | Delivered |
| 1 | `goto` boundary rejection, `return` leaving the function | Delivered in 16c |
| 2 | Failure routes to the block's dispatch label, not the function | Delivered in 16c |
| 2 | CDMM drop walk injected before the jump | **Delivered here** |
| 2 | `resolve`/`fallback` store one slot and branch to the merge | Delivered in 16c |
| 3 | Fixtures, version bump, report | Delivered |

## 2. What this phase adds

Phases 16b and 16c built the engine: inline `attempt`/`fetch_error`, grouped blocks, the
`resolve` keyword, bubbling and the `goto` guards. This phase closes the three gaps the
specification leaves open once the engine exists.

### Explicit failure points

Inside a grouped body a fallible call is a failure point whether or not it is written as
one. `let int v = step();` and a bare `step();` are now rejected with the call named and
the correction spelled out:

```
error[NRQ3015]: 'step' returns 'Result<int, E1>'; inside an attempt block write
                'attempt step(...)' so its failure reaches the 'fetch_error' block
```

The ordinary "cannot initialize" diagnostic is suppressed for that call (it described
the same mistake less usefully), and a block whose body reported one of these no longer
also claims its `fetch_error` can never run.

### Statement and expression obligations

* An expression block - one with a `resolve` - must have every arm decide its value:
  an arm that merely falls out is rejected.
* A statement block produces nothing: its arms may finish, execution continues after
  the block, and `fallback` is rejected because there is no value to yield.

### The drop walk

`ErrorRoute` now carries the deferred-cleanup depth recorded when the block was entered.
When an `attempt <expr>` inside the block fails, lowering stores the error, then emits
`emit_deferred_from(route.deferred_depth)` and only then branches to the dispatch label.
The effect is the static replacement for stack unwinding:

* the error payload is already stored, so releasing the block's own values cannot
  disturb the value being carried out;
* the walk covers exactly the block's own scope - enclosing scopes are untouched,
  because the handler runs inside them;
* the success path is unchanged: the block's scope releases its values at the block
  end, so each value is dropped once on every path.

## 3. Tests

`attempt_block_drop_walk` - an owned text buffer is live when an inner `attempt` fails;
the handler prints, and the live count is back to zero before the statement after the
block, on the failure path exactly as on the success path (`1 5 0 1 99 0`).

`attempt_block_nested_drop_walk` - an outer buffer and an inner buffer are live; the
inner failure releases only the inner one (`1 2 1`), the inner handler supplies a value,
and the outer buffer is released at the end of the outer block (`0`).

Negatives: `attempt_block_missing_prefix` (binding), `attempt_block_missing_prefix_statement`
(bare call), `attempt_block_statement_fallback`, `attempt_block_arm_falls_out`.

The 16c fixtures (`grouped_attempt_resolve`, `grouped_attempt_nested`,
`grouped_attempt_statement`, `grouped_attempt_arm_resolve`) and the boundary negatives
still pass unchanged.

## 4. Known boundaries

* The drop walk covers the block's own lexical scope. A value moved into a construct
  that owns it (a shipped array, a returned aggregate) is released by that owner, not by
  the walk, exactly as on the success path.
* `defer` calls inside the block run in the walk too, in the same LIFO order as the
  block's normal exit.
* A fallible call reached through an expression that does not name it directly (for
  example as an argument to another call) is still caught by the ordinary type rule
  rather than by the explicit-failure-point diagnostic.
