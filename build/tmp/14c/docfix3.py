p = "docs/LANGUAGE_BASELINE.md"
with open(p, newline="", encoding="utf-8") as f:
    s = f.read().replace("\r\n", "\n")

old_intro = """Ordered by how much they cost a real program, not by how hard they are. Where
`0.675-beta` closed the release-blocking part of an entry, the closure is recorded
inline (B2, B10)."""
new_intro = """Ordered by how much they cost a real program, not by how hard they are. Where a
release closed the release-blocking part of an entry, the closure is recorded inline
(`0.675-beta`: B2 scalar half, B10; `0.680-beta`: B2 text half, B3)."""

new_b2 = """**B2 - FFI cannot take a struct by value.** *The scalar half closed in
`0.675-beta` (a declared function outranks a same-named math builtin, and a `string`
satisfies a `ptr byte` parameter) and the text half in `0.680-beta`: a byte-pointer
result of an external function binds or coerces to a borrowed `string`, with no copy
and no release registered, so `strchr` and `getenv` reach the language.* What remains
is aggregation: an extern parameter takes its struct's parts or a pointer to its
buffer, never the struct itself.
"""

new_b3 = """**B3 - Recursive data builds and reclaims, but is awkward to walk.** *Closed in
`0.680-beta` for `owned ptr` and `shared ptr` fields: `(*a).next = b` stores through
a pointer, `nullptr` initializes a field of any pointer kind, and a payload whose
fields own storage is destroyed field by field - a drop generated per payload type
that calls itself for the child each node names, so a list or a tree returns every
block it owns exactly once from the outermost owner. Clearing a shared field releases
the count it held, which is how a cycle is broken from source.* What remains is the
ergonomics and two gaps: there is no borrow of a field (`&` of a struct-typed value or
of a `*pointer` is still rejected), so a chain is walked by projecting through links
or by moving each link into a binding rather than with a cursor loop; a payload mixing
pointer fields with text, arrays or resource handles still keeps the literal-driven
field walk instead of the recursive drop; and a `shared ptr` cycle is refcounted, not
collectable - the collector reclaims a cycle of `managed` references, while a shared
one stays alive until its count is broken.
"""

old_b2_start = s.index("**B2 ")
old_b3_start = s.index("**B3 ")
old_b4_start = s.index("**B4 ")
s = s[:old_b2_start] + new_b2 + "\n" + new_b3 + "\n" + s[old_b4_start:]

assert old_intro in s
s = s.replace(old_intro, new_intro)

with open(p, "w", newline="", encoding="utf-8") as f:
    f.write(s.replace("\n", "\r\n"))

log = "docs/VERSION_LOG.md"
with open(log, newline="", encoding="utf-8") as f:
    entry = f.read().replace("\r\n", "\n")

section = """## Version 0.680-beta

### Summary of Changes (since `0.675-beta`)

Release label `+0.005` (`0.675-beta` -> `0.680-beta`).

#### Micro-phase 14c: recursive aggregate pointers and returned C strings

- **`owned ptr` and `shared ptr` struct fields are usable after construction.**
  `(*node).next = child` used to fail because a store through a pointer never reached
  the aggregate field paths; it now does, for self-referential and mutually recursive
  types alike. `nullptr` initializes a field of any pointer kind, and the fields raw
  allocation hands back are recorded as uninitialized so the first store into one is
  an initialization rather than an overwrite of bytes that were never a value.
- **A payload that owns fields is destroyed field by field.** `memory.deallocate` on
  such a payload emits a drop generated per payload type (`nrq_drop_payload_<Type>`),
  which releases the fields it finds and calls itself for the child each one names.
  A three-node chain therefore returns three blocks from one owning pointer, in one
  helper, instead of leaking everything past the head. Explicit allocations of such
  payloads are accepted for the same reason; the kinds the walk cannot describe -
  text, arrays, containers, resource handles - stay rejected there.
- **Clearing a shared field drops the count it held.** A store into a field that
  holds a reference count now releases the previous value even when the new value is
  `nullptr`, which is what a shared field's own type cannot announce. Breaking a
  two-node cycle from source returns each node to one reference.
- **A C byte pointer is readable as a borrowed `string`.** An external function
  returning `ptr u8` can initialize or coerce to a `string`: the bytes are already the
  representation a string uses, so nothing is copied and no release is registered -
  the buffer belongs to C.
- 711/711 integration, 537/537 unit.

---

## Version 0.675-beta"""

marker = "## Version 0.675-beta"
assert marker in entry
entry = entry.replace(marker, section, 1)
with open(log, "w", newline="", encoding="utf-8") as f:
    f.write(entry)

cmake = "CMakeLists.txt"
with open(cmake, newline="", encoding="utf-8") as f:
    text = f.read()
assert 'set(NIRQOBA_VERSION_LABEL "0.675-beta")' in text
text = text.replace('set(NIRQOBA_VERSION_LABEL "0.675-beta")',
                    'set(NIRQOBA_VERSION_LABEL "0.680-beta")')
with open(cmake, "w", newline="", encoding="utf-8") as f:
    f.write(text)
print("docs and version updated")
