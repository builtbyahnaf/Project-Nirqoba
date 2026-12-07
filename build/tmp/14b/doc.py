p = "docs/LANGUAGE_BASELINE.md"
with open(p, newline="") as f:
    s = f.read().replace("\r\n", "\n")

old_b2 = """**B2 — FFI is declared but cannot be called with scalar arguments.** `extern`
parses and typechecks; the moment a call carries an `int` the lowering fails with
`'llvm.call' op operand type mismatch for operand 0: 'i64' != 'f64'` (`NRQ5004`).
Strings cannot cross the boundary either, because there is no `string` → `u8*`
conversion. A language that cannot call a C function with an integer argument
cannot claim a runtime boundary at all. This is a codegen defect, not a missing
feature."""

new_b2 = """**B2 — FFI cannot take a struct or return text (closed for scalars).** *Fixed in
`0.675-beta`: a declared function now outranks a same-named math builtin, so an
`extern int function abs(int)` reaches its own ABI, and a `string` satisfies a
`ptr byte` parameter by borrowing its buffer.* What remains is the aggregate half:
an extern parameter takes its struct's parts or a pointer to its buffer, never the
struct itself, and there is no way to read a returned `char*` back as a `string`."""

old_b10 = """**B10 — `math` is half-broken.** `math.abs` on an integer fails to lower; only the
float overload works. `math` has six functions and no `min`/`max`/`pow`/`round`."""

new_b10 = """**B10 — `math` is small (integer `abs` closed).** *Fixed in `0.675-beta`:
`math.abs` on an integer keeps its argument's type and lowers to a
compare-and-negate, and a runtime entry point that wants a float now gets a
converted argument instead of a rejected one.* `math` still has six functions and
no `min`/`max`/`pow`/`round`."""

assert old_b2 in s and old_b10 in s
s = s.replace(old_b2, new_b2).replace(old_b10, new_b10)

old_head = """Ordered by how much they cost a real program, not by how hard they are."""
new_head = """Ordered by how much they cost a real program, not by how hard they are. Entries
whose remaining work is narrower than their original statement say so inline; two
of them (B2, B10) lost their release-blocking part in `0.675-beta`."""
assert old_head in s
s = s.replace(old_head, new_head)

with open(p, "w", newline="") as f:
    f.write(s.replace("\n", "\r\n"))
print("doc updated")
