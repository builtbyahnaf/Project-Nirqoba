import json
import pathlib
import shutil


def write_json(path, doc):
    p = pathlib.Path(path)
    p.write_bytes((json.dumps(doc, indent=2) + "\n").replace("\n", "\r\n").encode("utf-8"))


fixtures = {
    "positive/attempt_block_drop_walk": (
        "build/t_dropwalk2.nrqba",
        {"mode": "build_and_run", "expect_exit": 0, "expect_stdout": "1\n5\n0\n1\n99\n0\n"},
    ),
    "positive/attempt_block_nested_drop_walk": (
        "build/t_nested_drop.nrqba",
        {"mode": "build_and_run", "expect_exit": 0, "expect_stdout": "1\n2\n1\n7\n5\n0\n"},
    ),
    "negative/attempt_block_missing_prefix": (
        "build/t_noprefix.nrqba",
        {"mode": "check", "expect_exit": 1,
         "expect_stderr_contains": ["inside an attempt block write 'attempt"]},
    ),
    "negative/attempt_block_missing_prefix_statement": (
        "build/t_noprefix2.nrqba",
        {"mode": "check", "expect_exit": 1,
         "expect_stderr_contains": ["inside an attempt block write 'attempt"]},
    ),
    "negative/attempt_block_statement_fallback": (
        "build/t_stmt_fallback.nrqba",
        {"mode": "check", "expect_exit": 1,
         "expect_stderr_contains": ["needs an 'attempt' that produces a value"]},
    ),
    "negative/attempt_block_arm_falls_out": (
        "build/t_arm_fallout.nrqba",
        {"mode": "check", "expect_exit": 1,
         "expect_stderr_contains": ["must leave control"]},
    ),
}

for name, (source, expectation) in fixtures.items():
    directory = pathlib.Path("tests/integration") / name
    directory.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, directory / "main.nrqba")
    write_json(directory / "expect.json", expectation)
print("fixtures written")

# Version bump.
p = pathlib.Path("CMakeLists.txt")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")
assert t.count('set(NIRQOBA_VERSION_LABEL "0.891-beta")') == 1
t = t.replace('set(NIRQOBA_VERSION_LABEL "0.891-beta")',
              'set(NIRQOBA_VERSION_LABEL "0.918-beta")')
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))

entry = """## Version 0.918-beta

### Summary of Changes (since `0.891-beta`)

Release label `0.891-beta` -> `0.918-beta`. Macro Phase 16e finishes the error-handling
contract: a grouped attempt block now has an enforced failure point, a statement form
and an expression form with different obligations, and a failure releases exactly the
locals the block owns before the handler runs. That last part is what replaces stack
unwinding, which Nirqoba does not have.

#### Explicit failure points

- Inside `attempt { ... }`, a call that returns a `Result<T, E>` must be written
  `attempt call(...)`. An unmarked fallible call - in a binding or as a statement - is
  reported where it is written, naming both the call and the `attempt` form to use.
  The block then no longer also complains that its handler is unreachable.

#### Statement and expression forms

- An expression block (one whose `resolve` supplies a value) must let every
  `fetch_error` arm produce that value: falling out of an arm is an error.
- A statement block produces nothing. Its arms may simply finish, and execution
  continues at the statement after the block. `fallback` is rejected there, because
  there is no value for it to yield.
- `return` inside either form still returns from the enclosing function, and `goto`
  still may not cross the block boundary.

#### CDMM drop walk

- Each grouped block records the deferred-cleanup depth it was entered at. When an
  `attempt <expr>` inside it fails, the error is stored and then every cleanup of the
  block's own scope is emitted on that edge before control jumps to the handler: the
  locals initialized before the failure point are released in the same LIFO order the
  ordinary block exit uses, and nothing belonging to the enclosing scopes is touched.
- The success path is unchanged: the block's own scope releases its values at its end,
  so a value is dropped exactly once on every path.

#### Tests

- `attempt_block_drop_walk`: an owned text buffer is live when an inner attempt fails;
  the handler runs, and the live count returns to zero before the statement after the
  block, on the failure path exactly as on the success path.
- `attempt_block_nested_drop_walk`: the inner block's buffer is released by the inner
  failure while the outer buffer survives, and the outer buffer is released at the end
  of the outer block.
- Rejection of a missing `attempt` prefix (binding and statement), of `fallback` in a
  statement block, and of an expression-block arm that does not decide the value.

---

"""
p = pathlib.Path("docs/VERSION_LOG.md")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")
assert t.count("## Version 0.891-beta") == 1
t = t.replace("## Version 0.891-beta", entry + "## Version 0.891-beta")
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))
print("version 0.918-beta")
