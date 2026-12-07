p = "docs/LANGUAGE_BASELINE.md"
with open(p, newline="", encoding="utf-8") as f:
    s = f.read().replace("\r\n", "\n")

old_intro = """(`0.675-beta`: B2 scalar half, B10; `0.680-beta`: B2 text half, B3)."""
new_intro = """(`0.675-beta`: B2 scalar half, B10; `0.680-beta`: B2 text half, B3;
`0.682-beta`: B6, B7, B9)."""
assert old_intro in s
s = s.replace(old_intro, new_intro)

start = s.index("**B6 ")
end = s.index("**B8 ")
new_b6_b7 = """**B6 \u2014 String handling is thin but usable.** *The dead end closed in
`0.682-beta`: `+` concatenates any pair of string values into an owned buffer,
`==`/`!=` compare content, `.length` and `s[i]` read the bytes, `string.slice`
copies a range, and `string.from_int`, `string.from_float`, `string.to_int` and
`string.to_float` convert between text and numbers. Concatenation releases the
intermediate of `a + b + c` and any concatenation passed straight to a call, so a
loop that builds text does not leak.* What remains is search and splitting: no
`find`, `contains`, `split`, `trim`, case conversion or pattern formatting, and no
way to walk a string by code point rather than by byte.

**B7 \u2014 Array views are built from any source.** *Closed in `0.682-beta`:
`memory.array_view<T>` and its mutable form take a fixed array, an owned array, a
dynamic array, another view, or a raw element block, spelled `(source, length)` or
`(source, start, length)`. The view borrows and never releases - the dynamic
array live count is unchanged by creating one - and the mutable form still
demands a mutable owner. The entry's multi-element defect (`memory.allocate<T>(n)`
reliable only at element 0) no longer reproduces; the array and view fixtures
write and read every element.* What remains is what a view cannot do: it cannot be
stored in an aggregate or returned past its owner's lifetime, and there is no
builtin to fill, copy into, or search one.

"""
s = s[:start] + new_b6_b7 + s[end:]

old_b9 = """**B9 \u2014 No program arguments.** The runtime builds `argc`/`argv`, but no builtin
exposes them; a Nirqoba program cannot read its command line."""
new_b9 = """**B9 \u2014 Program arguments are readable.** *Closed in `0.682-beta`: `main` may
declare `string[] args`, which receives the tokens after the executable path, and
`env.args()` hands out an `array_view<string>` over the same table from any
function. The accessor borrows process storage, so it copies nothing, releases
nothing and can be read as many times as a program likes, which the owning array a
parameter receives cannot be without a move.* What remains is the parsing a CLI
has to do itself: no flag parser, and no environment-variable access alongside it.
"""
assert old_b9 in s
s = s.replace(old_b9, new_b9)

old_note = """- `argv`-style access exists at the runtime level (`nrq_args_build`,
  `nrq_args_length`, `nrq_args_get`) but is **not exposed** as a language builtin
  \u2014 a program cannot read its own arguments today."""
new_note = """- `string.from_int`, `string.from_float`, `string.to_int`, `string.to_float`,
  `string.slice` \u2014 text construction, parsing and copying; `string.byte_at`
  (internal) reads one byte for `s[i]`.
- `env.args()` \u2014 the process arguments as an `array_view<string>`, borrowed from
  the table the runtime builds at startup."""
assert old_note in s
s = s.replace(old_note, new_note)

with open(p, "w", newline="", encoding="utf-8") as f:
    f.write(s.replace("\n", "\r\n"))

log = "docs/VERSION_LOG.md"
with open(log, newline="", encoding="utf-8") as f:
    entry = f.read().replace("\r\n", "\n")

section = """## Version 0.682-beta

### Summary of Changes (since `0.680-beta`)

Release label `+0.002` (`0.680-beta` -> `0.682-beta`).

#### Micro-phase 14d: string operations, array views and program arguments

- **Text has an operator set.** `+` concatenates any pair of string values into a
  buffer this scope owns, `==`/`!=` compare bytes instead of addresses, `.length`
  asks the runtime how many bytes precede the terminator, and `s[i]` reads one byte
  and widens it to `char`. Indexing used to ask for a 32-bit code unit out of a byte
  buffer, which read four bytes and produced garbage.
- **Owned text cannot leak through a temporary.** A concatenation's intermediate in
  `a + b + c`, and a concatenation passed straight to a call or to `print`, have no
  binding to release them; the expression that consumes them now does. A loop that
  builds one string per iteration holds a constant live-text count.
- **Formatting and parsing between text and numbers.** `string.from_int`,
  `string.from_float`, `string.slice` produce owned buffers from the same counted
  allocator as an owned file read, so the same release applies; `string.to_int` and
  `string.to_float` are total and answer 0 for text with no number.
- **`array_view<T>` is built from any block or container.** The constructor reads
  the data and count words from a fixed array, an owned array, a dynamic array or
  another view, takes a bare pointer as its data, and accepts `(source, length)` for
  the whole range. A view still owns nothing: the dynamic-array live count is
  unchanged by creating one, and the mutable form still requires a mutable owner.
- **Program arguments are readable anywhere.** `main(string[] args)` receives the
  tokens after the executable path, and `env.args()` returns an `array_view<string>`
  over the runtime's process-lifetime table from any function - borrowed, so it can
  be read repeatedly, unlike the owning array a parameter takes.
- 719/719 integration, 537/537 unit.

---

## Version 0.680-beta"""

marker = "## Version 0.680-beta"
assert marker in entry
entry = entry.replace(marker, section, 1)
with open(log, "w", newline="", encoding="utf-8") as f:
    f.write(entry)

cmake = "CMakeLists.txt"
with open(cmake, newline="", encoding="utf-8") as f:
    text = f.read()
assert 'set(NIRQOBA_VERSION_LABEL "0.680-beta")' in text
text = text.replace('set(NIRQOBA_VERSION_LABEL "0.680-beta")',
                    'set(NIRQOBA_VERSION_LABEL "0.682-beta")')
with open(cmake, "w", newline="", encoding="utf-8") as f:
    f.write(text)
print("docs and version updated")
