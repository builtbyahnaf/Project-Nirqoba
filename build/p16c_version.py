import pathlib


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:90])
    return t.replace(old, new)


p = pathlib.Path("CMakeLists.txt")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")
t = sub(t, 'set(NIRQOBA_VERSION_LABEL "0.872-beta")', 'set(NIRQOBA_VERSION_LABEL "0.883-beta")')
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))
print("CMakeLists.txt")

entry = """## Version 0.883-beta

### Summary of Changes (since `0.872-beta`)

Release label `0.872-beta` -> `0.883-beta`. Macro Phase 16c delivers grouped attempt
blocks: one `fetch_error` handler for a whole scope of fallible operations, the
`resolve` keyword that yields a block's value, nested blocks with their own boundaries,
and `goto` rejection at those boundaries.

#### Grouped `attempt { ... } fetch_error { ... }`

- `attempt { ... } fetch_error { ... }` groups fallible operations. Inside the block,
  `attempt <expr>;` unwraps on success and, on failure, stores the error and jumps to
  the block's handler; no per-line `fetch_error` is written.
- The block's error type is the error type of its `attempt` statements: all of them must
  agree. Arms are then checked against that type with the same exhaustiveness,
  `OR` routing, `default` arm and implicit `error` binding as the inline form.
- An arm of a grouped block may end by falling out of the handler: a statement group
  continues at the statement after the block, which is what distinguishes it from the
  inline form, whose arms must produce the assigned value.

#### `resolve`

- `resolve <expr>;` yields the enclosing grouped block's value. It is to a block what
  `return` is to a function: it ends the path it is on.
- Every `resolve` in one block must produce the same type, which becomes the block's
  type; a block with no `resolve` is a statement group and produces nothing.
- `resolve` outside a grouped block is rejected.

#### Lowering

- The block allocates one result slot, one error slot, a dispatch label and a merge
  label. An `attempt <expr>` inside it emits a tag check, stores the error payload on
  the failing edge and branches to the dispatch label; its success edge unwraps the
  payload.
- `resolve` and `fallback` both store into the result slot and branch to the merge, so
  the value the block produces is fully initialized on every path.
- The variant chain and arm bodies are shared with the inline form
  (`lower_attempt_routing`), so `A OR B`, `default` and per-enum-value routing behave
  identically in both.

#### Control-flow guardrails

- `goto` may not leave an attempt body (`NRQ3035`), and a `goto` outside a block may not
  target a label inside one. A jump within a block is rejected too: it would skip the
  routing the block builds.

#### Tests

- Grouped block success through `resolve`, a `fallback` recovery and a propagating
  `return`, all from one block.
- Nested blocks: the inner handler recovers for one variant and returns for another,
  and the outer block keeps running in between.
- Statement group: the handler falls through and execution continues after the block.
- `goto` boundary rejection and `resolve` outside a block.

---

"""
p = pathlib.Path("docs/VERSION_LOG.md")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")
t = sub(t, "## Version 0.872-beta", entry + "## Version 0.872-beta")
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))
print("docs/VERSION_LOG.md")
