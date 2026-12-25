# Unicode Text Foundations (`import unicode;`)

**Status:** implemented in `1.143-beta`. Unicode data version **15.1.0**.
Validated on Windows x64; native Linux validation is deferred in
`TODO_FOR_LINUX.md`.

The Unicode module is reusable text infrastructure, independent of terminal
rendering. It does not parse ANSI escapes, lay out cells, normalize text, or
apply locale tailoring.

## 1. Architecture

| Layer | File |
|---|---|
| Public Nirqoba API | `lib/std/unicode.nrqba` |
| Runtime C ABI | `runtime/include/nirqoba/runtime/unicode.h` |
| Portable implementation | `runtime/src/unicode.cpp` |
| Generated property tables | `runtime/src/unicode_tables.inc` |
| Reproducible table generator | `scripts/generate_unicode_tables.py` |
| Official conformance fixture | `tests/unicode/GraphemeBreakTest-15.1.0.txt` |
| Runtime unit tests | `tests/unit/unicode_test.cpp` |

The runtime is compiled into both the Windows and Linux runtime libraries. No
compiler-side Unicode tables were added, and no platform terminal types are
used by the Unicode implementation.

### Unicode data sources

The committed tables were generated from the official Unicode 15.1.0 UCD
files:

- `https://www.unicode.org/Public/15.1.0/ucd/auxiliary/GraphemeBreakProperty.txt`
- `https://www.unicode.org/Public/15.1.0/ucd/emoji/emoji-data.txt`
- `https://www.unicode.org/Public/15.1.0/ucd/DerivedCoreProperties.txt` (InCB
  Consonant/Linker/Extend properties)
- `https://www.unicode.org/Public/15.1.0/ucd/EastAsianWidth.txt`

Regenerate deterministically with:

```sh
python scripts/generate_unicode_tables.py <ucd-dir> runtime/src/unicode_tables.inc
```

The tables use sorted interval ranges and binary search. They are generated
data, not hand-written character guesses. Python's bundled `unicodedata` was
not used because it was version 15.0.0 on the build machine.

## 2. API and distinct metrics

`import unicode;` exports (all unqualified under the normal import rules):

| Function | Result | Meaning |
|---|---|---|
| `byte_length(text)` | `int` | UTF-8 encoded byte count (`text.length`) |
| `utf8_valid(text)` | `bool` | Strict UTF-8 validity |
| `codepoint_count(text)` | `int` | UTF-8 scalar count, or `-1` if invalid |
| `decode_utf8_at(text, byte_index)` | `Utf8Decode` | Decode one scalar with explicit status |
| `encode_utf8_into(scalar, buffer, capacity)` | `int` | Encode 1–4 bytes into caller buffer |
| `utf16_length(text)` | `int` | UTF-16 code units needed, or `-1` if invalid |
| `encode_utf16_into(scalar, buffer, capacity_units)` | `int` | Encode 1 unit or a surrogate pair |
| `decode_utf16_at(units, unit_count, index)` | `Utf16Decode` | Decode BMP or surrogate pair |
| `utf8_to_utf16(text, out_units, capacity_units)` | `int` | Convert UTF-8 text into UTF-16 buffer |
| `utf16_to_utf8(units, unit_count, out_bytes, capacity_bytes)` | `int` | Convert UTF-16 units into UTF-8 buffer |
| `grapheme_count(text)` | `int` | Extended grapheme clusters, or `-1` if invalid |
| `grapheme_boundary(text, cluster_index)` | `int` | Byte offset of cluster start (`count` maps to `length`) |
| `grapheme_next(text, byte_index)` | `int` | End byte offset of cluster starting at a boundary |
| `grapheme_width_at(text, byte_index)` | `int` | Columns for one cluster |
| `grapheme_info(text, cluster_index)` | `GraphemeInfo` | `valid`, `start_byte`, `end_byte`, `width` |
| `codepoint_boundary(text, codepoint_index)` | `int` | Byte offset of code-point boundary |
| `display_width(text)` | `int` | Total terminal columns, or `-1` if invalid |
| `codepoint_width(scalar)` | `int` | Columns for one scalar (`0`, `1`, `2`, or `-1` invalid) |
| `slice_codepoints(text, start, end)` | `Result<string_owned, int>` | Safe code-point slicing |
| `slice_graphemes(text, start, end)` | `Result<string_owned, int>` | Safe grapheme slicing |

`public const string UNICODE_VERSION = "15.1.0";` records the data version.

The four measurements are distinct and must not be substituted for one
another:

```nirqoba
import unicode;

int function main() {
    let string text = "Aé中😀";
    print(byte_length(text));     // 10
    print(codepoint_count(text)); // 4
    print(grapheme_count(text));  // 4
    print(display_width(text));   // 6
    return 0;
}
```

For `"e\xCC\x81"` (e + combining acute), byte length is 3, code-point count
is 2, grapheme count is 1, and display width is 1.

## 3. Strict UTF-8 and UTF-16 behavior

### UTF-8

`decode_utf8_at` returns `Utf8Decode { status, codepoint, next_index,
byte_length }`:

| Status | Meaning |
|---:|---|
| `0` | Decoded a scalar |
| `1` | End of text (`byte_index == byte_length`) |
| `-1` | Invalid sequence |
| `-2` | Truncated sequence |
| `-3` | Bad argument/index |

Strict validation rejects overlong encodings (`C0 AF`, `E0 80 AF`, `F0 80 80
AF`), UTF-16 surrogate code points (`ED A0 80`), values above `U+10FFFF`
(`F4 90 80 80`, `F5 ...`), stray continuation bytes, and malformed lead bytes.
`utf8_valid` is true only when every byte decodes strictly. Invalid UTF-8 is
never silently replaced in `codepoint_count`, `grapheme_count`, `display_width`
or slicing; those return `-1` or `Err(1)`.

`encode_utf8_into` accepts only scalar values `U+0000..U+D7FF` and
`U+E000..U+10FFFF`. It returns the byte count, `-1` for a non-scalar scalar
value, `-2` for a short buffer, or `-3` for invalid arguments. No NUL is
appended.

### UTF-16

`decode_utf16_at` and `encode_utf16_into` handle little-endian UTF-16
code-unit buffers, including surrogate pairs:

- High surrogate `D800..DBFF` followed by low surrogate `DC00..DFFF` decodes to
  `0x10000 + ((high - D800) << 10) + (low - DC00)` and consumes 2 units.
- BMP units decode to 1 unit.
- A lone low surrogate or a high surrogate followed by a non-low unit returns
  `-1` (malformed); a trailing high surrogate returns `-2` (truncated).
- `encode_utf16_into` returns 1 or 2 units, `-1` for a non-scalar, and `-2`
  for a short buffer.
- `utf8_to_utf16` and `utf16_to_utf8` return the written unit/byte count,
  `-1` for invalid input, `-2` for a short output buffer, and `-3` for bad
  arguments. They do not write NUL terminators; initialize a caller buffer to
  zero when a Win32 API needs a NUL-terminated odd-length UTF-16 string.

## 4. Extended grapheme clusters (UAX #29)

`grapheme_count`, `grapheme_boundary`, `grapheme_next`, `grapheme_width_at`
and `grapheme_info` implement Unicode 15.1 extended grapheme cluster
segmentation rules GB3–GB13 and GB999:

- CRLF is one cluster (GB3); controls split (GB4/GB5).
- Hangul syllable sequences follow GB6–GB8.
- Extend, ZWJ, SpacingMark and Prepend rules follow GB9/GB9a/GB9b.
- Indic conjunct clusters use GB9c (InCB Consonant, Linker, Extend).
- Emoji ZWJ sequences use GB11 (Extended_Pictographic Extend* ZWJ ×
  Extended_Pictographic).
- Regional indicator pairs use GB12/GB13 (RI pairs group; a third RI starts a
  new cluster).

Combining marks, emoji modifiers, variation selectors, regional indicator
pairs and ZWJ sequences therefore stay together as single clusters.

### Conformance fixture

`tests/unicode/GraphemeBreakTest-15.1.0.txt` is the unmodified official
Unicode 15.1.0 `GraphemeBreakTest.txt`. `tests/unit/unicode_test.cpp` runs all
**1187** test lines, checking `grapheme_count`, every `grapheme_boundary`, and
the iterative `grapheme_next` chain. The header comment line containing the
÷/× legend is not a test case.

### Safe slicing

`slice_codepoints` and `slice_graphemes` compute byte offsets on boundaries
and return `Result<string_owned, int>`:

- `Err(1)` for invalid UTF-8.
- `Err(2)` for an out-of-range or reversed index pair.
- `Ok(string_owned)` otherwise, never splitting a scalar or cluster.

## 5. Display-column width

Widths are terminal-oriented display columns, not code-point counts:

- Controls (C0/C1/DEL and GCB CR/LF/Control), combining marks (GCB Extend),
  ZWJ, SpacingMark, Prepend, variation selectors and emoji modifiers contribute
  `0`.
- Scalars with `Emoji_Presentation` or East Asian Width `W`/`F` contribute `2`.
- Other scalars contribute `1`.
- A cluster containing an emoji-presentation scalar, or an Extended_Pictographic
  scalar with VS16 (`U+FE0F`) or ZWJ, or a regional-indicator pair, has cluster
  width `2`; otherwise the maximum scalar width in the cluster is used.
- The total `display_width` is the sum of cluster widths.

Examples: `"中"` = 2, `"e\xCC\x81"` = 1, `"😀"` = 2, `"©\xEF\xB8\x8F"` = 2,
`"🇺🇸"` = 2, `"👍🏽"` = 2, `"👨‍👩‍👧"` = 2, and `"a👨‍👩‍👧b"` = 4.

## 6. Validation and limitations

Validated on Windows x64:

- `nirqoba_unit_tests UnicodeTest`: **4/4** passed, including strict UTF-8
  invalid/truncated cases, scalar encode/decode, UTF-16 surrogate pairs and
  malformed surrogates, grapheme examples, width examples and all 1187 official
  grapheme test lines.
- Integration probes `examples/nirqotui/01`–`04` exercise UTF-8/UTF-16 round
  trips, surrogate pairs, segmentation and width from Nirqoba code.

Limitations and deferred work:

- No Unicode normalization (NFC/NFD/NFKC/NFKD), case folding/mapping, word or
  sentence segmentation, bidi reordering, line-breaking, or locale tailoring.
- Width is a terminal-column model based on Unicode data; it cannot know a
  particular terminal font, ambiguous-width setting, or emoji-rendering
  behavior. Terminals may disagree on Ambiguous-width characters.
- Grapheme segmentation has no tailoring for locale or legacy terminals.
- The Unicode tables are version 15.1.0; newer Unicode releases require
  regenerating the tables and updating the fixture version.
- Native Linux execution is deferred in `TODO_FOR_LINUX.md`.
