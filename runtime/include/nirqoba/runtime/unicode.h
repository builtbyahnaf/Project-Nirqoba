// runtime/include/nirqoba/runtime/unicode.h
// Unicode 15.1 text foundations: strict UTF-8, UTF-16, extended grapheme
// clusters (UAX #29) and terminal display width.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Strict UTF-8 validation. Returns 1 for valid UTF-8, 0 for invalid input,
// and -1 for invalid arguments (null data with len > 0, negative len).
int32_t nrq_unicode_utf8_validate(const char* data, int64_t len);

// Decodes one scalar value at byte index `index`.
// Returns bytes consumed (1..4), 0 at end of input, -1 for an invalid
// sequence, -2 for a truncated sequence, or -3 for bad arguments/index.
// Rejects overlong forms, UTF-16 surrogate code points and values above
// U+10FFFF. `out_cp` is written only on success.
int32_t nrq_unicode_utf8_next(const char* data, int64_t len, int64_t index,
                              int32_t* out_cp);

// Number of UTF-8 scalar values in valid input, or -1 for invalid UTF-8.
int64_t nrq_unicode_utf8_count_codepoints(const char* data, int64_t len);

// Encodes one scalar value as UTF-8 into `out` (capacity in bytes).
// Returns 1..4 bytes written, -1 for an invalid scalar, -2 for a short
// buffer, or -3 for invalid arguments.
int32_t nrq_unicode_utf8_encode(uint32_t cp, char* out, int32_t capacity);

// Decodes one UTF-16 code unit sequence at `index` in a buffer of `count`
// code units. Returns 1 for BMP, 2 for a surrogate pair, 0 at end, -1 for an
// unpaired/malformed surrogate, -2 for a truncated high surrogate, -3 for bad
// arguments/index. Writes `out_cp` only on success.
int32_t nrq_unicode_utf16_decode(const uint16_t* data, int64_t count,
                                 int64_t index, int32_t* out_cp);

// Encodes one scalar value as UTF-16 code units. Returns 1 (BMP) or 2
// (surrogate pair) units written, -1 for an invalid scalar, -2 for a short
// buffer, or -3 for invalid arguments.
int32_t nrq_unicode_utf16_encode(uint32_t cp, uint16_t* out, int32_t capacity);

// Number of UTF-16 code units needed to encode valid UTF-8 `data`, or -1 for
// invalid UTF-8.
int64_t nrq_unicode_utf16_length(const char* data, int64_t len);

// Converts valid UTF-8 to UTF-16 little-endian code units. Returns units
// written, -1 for invalid UTF-8, -2 for a short output buffer, -3 for bad
// arguments. No NUL terminator is written.
int32_t nrq_unicode_utf8_to_utf16(const char* data, int64_t len,
                                  uint16_t* out, int32_t capacity);

// Converts UTF-16 code units to UTF-8. Returns bytes written, -1 for an
// unpaired/malformed surrogate, -2 for a short output buffer, or -3 for bad
// arguments. No NUL terminator is written.
int32_t nrq_unicode_utf16_to_utf8(const uint16_t* data, int64_t count,
                                  char* out, int32_t capacity);

// Number of extended grapheme clusters (UAX #29, Unicode 15.1), or -1 for
// invalid UTF-8.
int64_t nrq_unicode_grapheme_count(const char* data, int64_t len);

// Byte offset of the next cluster boundary after the cluster starting at
// `index` (`index` must be 0 or a boundary). Returns the end offset (<= len),
// or -1 for invalid UTF-8/not-a-boundary, -3 for bad arguments/index.
int64_t nrq_unicode_grapheme_next(const char* data, int64_t len, int64_t index);

// Byte offset of the start of cluster `cluster_index` (0..cluster_count; the
// count itself maps to `len`), or -1 for invalid UTF-8/out-of-range index.
int64_t nrq_unicode_grapheme_boundary(const char* data, int64_t len,
                                      int64_t cluster_index);

// Byte offset of the start of code point `codepoint_index`, or -1 for invalid
// UTF-8/out-of-range index.
int64_t nrq_unicode_codepoint_boundary(const char* data, int64_t len,
                                       int64_t codepoint_index);

// Display-column width of the cluster starting at byte offset `index`:
// 0 for combining/zero-width clusters, 1 for narrow text, 2 for wide East
// Asian text and emoji clusters. Returns -1 for invalid UTF-8 or a position
// that is not a cluster boundary, -3 for bad arguments.
int32_t nrq_unicode_grapheme_width(const char* data, int64_t len,
                                   int64_t index);

// Total terminal display-column width of `data` in valid UTF-8. Controls and
// format characters contribute 0; combining marks and zero-width joiners
// contribute 0; wide East Asian and emoji clusters contribute 2. Returns -1
// for invalid UTF-8.
int64_t nrq_unicode_display_width(const char* data, int64_t len);

// Display width of one scalar value: 0 for controls, combining marks, format
// characters, variation selectors, joiners and emoji modifiers; 2 for East
// Asian Wide/Fullwidth and default emoji presentation; 1 for other scalars;
// -1 for a non-scalar value (surrogate or above U+10FFFF).
int32_t nrq_unicode_codepoint_width(uint32_t cp);

#ifdef __cplusplus
}
#endif
