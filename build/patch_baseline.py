"""Append the 0.761-beta status to the language baseline, on top of the existing
sync sections."""

import sys


def patch(path, edits):
    with open(path, "r", encoding="utf-8", newline="") as handle:
        text = handle.read()
    crlf = "\r\n" in text
    text = text.replace("\r\n", "\n")
    for old, new in edits:
        count = text.count(old)
        if count != 1:
            sys.exit(f"{path}: anchor found {count} times:\n{old[:200]}")
        text = text.replace(old, new)
    if crlf:
        text = text.replace("\n", "\r\n")
    with open(path, "w", encoding="utf-8", newline="") as handle:
        handle.write(text)
    print(f"patched {path} ({len(edits)} edits)")


SECTION = """---

## 0. Status at `0.761-beta`

The audit body is the `0.670-beta` measurement and §0b is the `0.733-beta`
correction. This section is the current answer wherever the three disagree: Phase
10 added declarations, control flow and coroutines, and every row names the
fixture that shows it at `0.761-beta`.

### 0.1 Added by Phase 10 (`0.739-beta` -> `0.761-beta`)

| Feature | Status at `0.761-beta` | Evidence |
|---|---|---|
| `enum` (C-style) | Variants number from zero, `= value` sets a number and the next one continues from it, and `Color.Red` is an integer constant, so a value compares, switches and prints as the number it is | `positive/enum_values` |
| `class` with methods | A class body holds fields and functions. A method leaves the body as `Class_method`, whose first parameter is an implicit `borrow mut self`, so `p.sum()` passes `&p` and the method writes the caller's object rather than a copy | `positive/class_method_call`, `positive/class_method_mutates` |
| Unknown method | Rejected with `NRQ3025` | `negative/class_unknown_method` |
| `trait`, `interface` | Parsed and rejected as reserved for after 1.0 with `NRQ3036`: they are named in a diagnostic, not silently dropped | `negative/trait_reserved`, `negative/interface_reserved` |
| `do { … } while (cond);` | The body is checked and lowered first and the condition after it, so `continue` branches to the condition and `break` leaves the loop | `positive/do_while_basic`, `positive/do_while_break_continue` |
| Labels and `goto` | Function-scoped. A `goto` may branch backward or forward, a forward one not over a declaration | `positive/goto_forward_backward` |
| `goto` diagnostics | `NRQ3035` for an unknown target or one that jumps over a declaration, `NRQ3012` for a duplicate label | `negative/goto_unknown_label`, `negative/goto_over_initialization`, `negative/goto_duplicate_label` |
| `switch` over a closed set | A `bool` or enum subject must name every value or say `default`; an enum arm may be written `case Color.Red:` | `positive/switch_bool_exhaustive`, `positive/enum_switch_exhaustive`, `negative/switch_bool_not_exhaustive`, `negative/enum_switch_missing_variant` (`NRQ3037`) |
| `async` functions | `async <type> function f(…)` is lowered to a class `AsyncState_f` holding the hidden `async_state`, the parameters and the body's own bindings. The declaration itself becomes a factory that builds the machine and returns it by value | `positive/async_state_machine` |
| `await` | A suspension point: the machine stores its number, returns to the caller, and the next `resume()` branches to the label after it. `async_state` reads `0` before the first resume, `k` while suspended at await `k` and `-1` once finished; `async_result` holds what the body returned | `positive/async_state_machine`, `positive/async_sequential_resume`, `positive/async_no_await` |
| `await` diagnostics | `NRQ3038` for an `await` the transform cannot make a suspension point (outside an `async` body, or in value position); `NRQ3039` for a binding the machine cannot hold and for `async` on a class method | `negative/await_outside_async`, `negative/await_not_statement` |

### 0.2 Rows in the body that Phase 10 makes stale

| Body location | Body says | At `0.761-beta` |
|---|---|---|
| §1.2 keywords | `async` and `await` are reserved and reported as a phase gap; `do`, `goto`, `enum`, `class`, `trait`, `interface` do not exist as keywords | All eight are keywords. Only `protected` and `fn` are still reserved-and-reported |
| §3 statements | `do … while` absent, `goto` absent, "no label syntax" | All three land in `0.739-beta`; `break`/`continue` still take no label, the label syntax is a `goto` target |
| §3 `switch` row | integer, `char`, `bool` and `string` subjects | Also enum subjects, and a closed value set must be exhaustive |
| §4.1 declarations | `struct`, functions, `extern` | Also `enum` and `class`; `trait` and `interface` parse and are rejected by name |
| §4.2 functions | no methods | True of structs: a `class` is what declares methods, flattened to `Class_method(self, …)` |
| §0.3 interfaces and traits | out of scope, absent | Out of scope still, but a declared construct rejected with `NRQ3036` |

### 0.3 Deliberate limits of the coroutine lowering

An `await` inside a nested block, an `await` whose value is consumed, `async` on a
class method, cancellation, and any executor or `Future` type are not implemented
at `0.761-beta`: a caller drives `AsyncState_<name>.resume()` itself until
`async_state` is `-1`. A suspension point in a nested block has no safe resumption
target yet - the dispatch `goto` would enter a block it did not start at - so it is
reported as `NRQ3038` rather than lowered.

---

## 0b. Status at `0.733-beta`
"""

patch("docs/LANGUAGE_BASELINE.md", [
    (
        "**Synchronized:** `0.733-beta` (2026-11-27), see §0\n",
        "**Synchronized:** `0.761-beta` (2026-11-28), see §0; the `0.733-beta`\n"
        "correction is kept as §0b\n",
    ),
    (
        """---

## 0. Status at `0.733-beta`
""",
        SECTION,
    ),
    (
        "### 0.1 Implemented, though the audit body lists it absent",
        "### 0b.1 Implemented, though the audit body lists it absent",
    ),
    (
        "### 0.2 Standard library added at `0.733-beta`",
        "### 0b.2 Standard library added at `0.733-beta`",
    ),
    (
        "### 0.3 Out of scope for V1.0",
        "### 0b.3 Out of scope for V1.0",
    ),
])
