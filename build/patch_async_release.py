"""Release: 0.761-beta (async/await)."""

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


patch("CMakeLists.txt", [(
    'set(NIRQOBA_VERSION_LABEL "0.747-beta")',
    'set(NIRQOBA_VERSION_LABEL "0.761-beta")',
)])

SECTION = """## Version 0.761-beta

### Summary of Changes (since `0.747-beta`)

Release label `0.747-beta` -> `0.761-beta`. Phase 10 ends with the construct it was
named for: an `async` function is a state machine, and `await` is where it hands
control back. The machine is built from the declarations the earlier micro-phases
added - `class`, methods, `enum`, `switch` and `goto` - so ownership, borrowing and
lowering meet shapes they already check instead of a new one they cannot.

#### `async` functions

`async <type> function name(...)` declares the function it always did, and the
parser lowers it into two ordinary declarations. `AsyncState_<name>` is a class
whose fields are the machine: a hidden `async_state`, the parameters, and every
binding the body declares at its own level. Those bindings are the state a
suspension has to preserve, so a value written before an `await` is the value read
after it. The declared function becomes a factory: it builds the machine with every
field written - a machine is handed back by value, so a partly initialized
aggregate would not do - stores the arguments in it and returns it.

Every name the body used is rewritten to the field that now holds it, so the body
reads and writes the names it was written with, and the machine's `self` is the
ordinary mutable borrow a method already takes.

#### `await`

The body becomes the machine's `resume` method. It opens with a `switch` on
`async_state` and one `goto` per suspension point, so resuming is branching to the
label that follows the suspension it stopped at. `await <expr>` is three statements
and a label: evaluate the expression where it stands, store the suspension number,
`return` to the caller, and name the point the dispatch jumps back to. `async_state`
is zero before the first resume, `k` while suspended at await `k`, and `-1` once
the machine has finished; `async_result` holds what the body returned.

#### Diagnostics

An `await` the transform cannot lower is `NRQ3038` rather than a silently dropped
node: one outside an `async` body, or one written where no resumption label is
reachable, as in `int value = await stage();`. A binding that has to survive a
suspension but has no scalar type to store in the machine, and `async` on a class
method, are `NRQ3039`.

#### Verification

Unit suite `541/541`; integration suite `772/772` - the 767 of `0.747-beta` plus
five coroutine fixtures: `async_state_machine`, `async_sequential_resume` and
`async_no_await` (positive), and `await_outside_async` and `await_not_statement`
(negative). The unit test that used `async` as its example of a keyword reserved
for a later phase now uses `fn`, which still is one.

#### Not in this release

A suspension point inside a nested block, an `await` whose value is consumed,
`async` on a class method, cancellation, and an executor or `Future` type: a caller
drives `AsyncState_<name>.resume()` itself until `async_state` is `-1`.

---

## Version 0.747-beta
"""

patch("docs/VERSION_LOG.md", [(
    "## Version 0.747-beta\n",
    SECTION,
)])
