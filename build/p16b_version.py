import pathlib


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:90])
    return t.replace(old, new)


# CMakeLists
p = pathlib.Path("CMakeLists.txt")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")
t = sub(t, 'set(NIRQOBA_VERSION_LABEL "0.861-beta")', 'set(NIRQOBA_VERSION_LABEL "0.872-beta")')
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))
print("CMakeLists.txt")

# VERSION_LOG
entry = """## Version 0.872-beta

### Summary of Changes (since `0.861-beta`)

Release label `0.861-beta` -> `0.872-beta`. Macro Phase 16b delivers the value-based
error handling engine: the `is` operator for proving an ADT variant, and
`attempt`/`fetch_error` with `error_type` arms, `OR` routing and `fallback`.

#### The `is` Operator

- `if (value is Option.Some(Config conf)) { ... }` tests a discriminator and binds the
  payload for the true branch only. The binding is declared in a branch scope, so a use
  after the branch is an undeclared-variable error rather than a read of absent storage.
- The written variant is checked against the tested type: a variant of another enum, or
  one carrying a different payload arity, is a type error.
- Lowering is a `tir.adt_tag` comparison; the true edge projects the payload with
  `tir.adt_project` into a slot of that branch's scope.

#### `attempt` / `fetch_error`

- `let Config res = attempt file.read(path) fetch_error { ... };` resolves a
  `Result<T, E>` where it is written. The expression produces `T`, so the assignment is
  complete by construction.
- Arms are `error_type A OR B: <statement>` or `error_type A { ... }`. Each arm sees the
  error value as the implicit `error` binding, with the `E` type.
- Exhaustiveness: every variant of `E` must be named, or the block needs an
  `error_type default`. Duplicate arms and unknown variants are rejected.
- Terminality: every arm must leave control through `fallback <value>;`, `return`, or
  `panic(...)`.
- Lowering allocates one result slot, branches on the `Ok` discriminator, routes the
  error by its own discriminator (a payload-carrying error reads `tir.adt_tag`, a
  payload-free enum compares the value itself), and merges every `fallback` at one label.

#### Tests

- `is` payload extraction, a `None` path, and a payload-free variant test.
- `is` binding out of scope, and a variant that does not belong to the tested type.
- Exhaustive `attempt` with an `OR` arm, non-exhaustive rejection, an arm that falls
  through, and `fallback` outside a `fetch_error` arm.

---

"""
p = pathlib.Path("docs/VERSION_LOG.md")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")
t = sub(t, "## Version 0.861-beta", entry + "## Version 0.861-beta")
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))
print("docs/VERSION_LOG.md")
