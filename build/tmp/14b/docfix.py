p = "docs/LANGUAGE_BASELINE.md"
with open(p, newline="", encoding="utf-8") as f:
    s = f.read().replace("\r\n", "\n")

old_b2 = """**B2 — FFI is declared but cannot be called with scalar arguments.**"""
new_b2 = """**B2 — FFI cannot take a struct or hand back text (closed for scalars).** *Fixed
in `0.675-beta`: a declared function now outranks a same-named math builtin, so an
`extern int function abs(int)` reaches its own ABI, and a `string` satisfies a
`ptr byte` parameter by borrowing its buffer.* What remains is the aggregate half:
an extern parameter takes its struct's parts or a pointer to its buffer, never the
struct itself, and there is no way to read a returned `char*` back as a `string`.
The old text follows, kept for the record:

**B2 — FFI is declared but cannot be called with scalar arguments.**"""

old_b10 = """**B10 — `math` is half-broken.**"""
new_b10 = """**B10 — `math` is small (integer `abs` closed).** *Fixed in `0.675-beta`:
`math.abs` on an integer keeps its argument's type and lowers to a
compare-and-negate, and a runtime entry point that wants a float now gets a
converted argument instead of a rejected one.* `math` still has six functions and
no `min`/`max`/`pow`/`round`.

**B10 — `math` is half-broken.**"""

old_head = "Ordered by how much they cost a real program, not by how hard they are."
new_head = """Ordered by how much they cost a real program, not by how hard they are. Where
`0.675-beta` closed the release-blocking part of an entry, the closure is recorded
inline (B2, B10)."""

for needle in (old_b2, old_b10, old_head):
    assert needle in s, needle
s = s.replace(old_b2, new_b2, 1).replace(old_b10, new_b10, 1).replace(old_head, new_head, 1)

with open(p, "w", newline="", encoding="utf-8") as f:
    f.write(s.replace("\n", "\r\n"))
print("doc updated")
