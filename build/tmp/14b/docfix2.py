import subprocess

p = "docs/LANGUAGE_BASELINE.md"
subprocess.run(["git", "checkout", "--", p], check=True)

with open(p, newline="", encoding="utf-8") as f:
    s = f.read().replace("\r\n", "\n")

new_b2 = """**B2 — FFI cannot take a struct, and text only crosses inwards.** *The scalar
half is closed in `0.675-beta`: a declared function now outranks a same-named math
builtin, so `extern int function abs(int)` reaches its own ABI, and a `string`
satisfies a `ptr byte` parameter by borrowing its buffer.* What remains is
aggregation: an extern parameter takes its struct's parts or a pointer to its
buffer, never the struct itself, and nothing reads a returned `char*` back as a
`string` yet.
"""

new_b10 = """**B10 — `math` is small.** *Integer `abs` is closed in `0.675-beta`: it keeps its
argument's type and lowers to a compare-and-negate, and a runtime entry point that
wants a float now gets a converted argument instead of a rejected one.* `math` has
six functions and no `min`/`max`/`pow`/`round`.
"""

def replace_between(text, start_marker, end_marker, body):
    start = text.index(start_marker)
    end = text.index(end_marker, start)
    return text[:start] + body + "\n" + text[end:]

s = replace_between(s, "**B2 ", "**B3 ", new_b2)
s = replace_between(s, "**B10 ", "### Secondary defects", new_b10)

old_head = "Ordered by how much they cost a real program, not by how hard they are."
new_head = """Ordered by how much they cost a real program, not by how hard they are. Where
`0.675-beta` closed the release-blocking part of an entry, the closure is recorded
inline (B2, B10)."""
assert old_head in s
s = s.replace(old_head, new_head, 1)

with open(p, "w", newline="", encoding="utf-8") as f:
    f.write(s.replace("\n", "\r\n"))
print("doc rewritten")
