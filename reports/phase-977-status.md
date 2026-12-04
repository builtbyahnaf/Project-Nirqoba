# Phase 0.977-beta — status, not a release

The release label was **not** moved: the compiler still reports
`0.975-beta (Phase 16)`.

## What landed (green tree)

| # | Item | Where |
|---|------|-------|
| 1 | The compiler's own `AsyncState_<name>` struct may hold a pointer or an owned aggregate, where a source aggregate cannot | `Sema/TypeChecker.cpp` |
| 2 | The receiver's borrow kind is kept on the machine field, so teardown does not release it | `TIR/Builder.cpp` |
| 3 | The factory may return the machine even though it holds a borrow | `Sema/TypeChecker.cpp` |
| 4 | `self` inside an `await` operand, and inside the callee of a method call, is rewritten to the machine's field | `Frontend/Parser.cpp` |
| 5 | `launch value.method(...)` looks the class method up instead of failing on the call spelling | `Sema/TypeChecker.cpp` |

Unit suite 596/596 and integration suite 974/974 are green; no existing fixture
changed behaviour.

## What still blocks `async` class methods

A fixture for the release would be:

```nirqoba
class Counter {
    int value;

    int function bump(int step) {
        self.value = self.value + step;
        return self.value;
    }

    async int function step_twice(int step) {
        self.value = self.value + step;
        var int paused = await self.bump(step);
        self.value = self.value + 1;
        return paused + self.value;
    }
}
```

It does not compile yet. Two gaps remain:

1. `self.bump(step)` inside the machine body is still dispatched against the
   machine (`AsyncState_<name>`) instead of the receiver field. The rewrite runs,
   but the indirect call that remains resolves the method on the machine's type.
2. `launch counter.step_twice(5)` still reports that the call is not an async
   function, even after checking the receiver first and looking the method up in
   the class catalog.

## Not started

`join` and `select` are not implemented: no `task.join`, `task.select` or
`lib/std/task.nrqba` exists yet. The scheduler already exposes
`task.__await_prepare_*`, `task.__await_suspend` and `task.__poll_step_status`,
which is where both combinators would be built.

## Verification

- `nirqoba --version`: `0.975-beta (Phase 16)`.
- Unit suite: green (596).
- Integration suite: green (974).
