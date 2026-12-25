// runtime/include/nirqoba/runtime/string_ops.h
// Text operations for the language's two string types.
//
// `string` is a borrowed NUL-terminated byte buffer: the language does not own
// it and never releases it. `string_owned` is a buffer this runtime allocated
// from the deterministic allocator; `nrq_file_text_release` hands it back, and
// the compiler installs that release as the value's destructor.
//
// Every function here that returns a buffer returns a *newly allocated* one, so
// it is a `string_owned` on the language side. Nothing is ever borrowed back out
// of an owned buffer: a caller that wants to keep part of a string gets a copy,
// which is what makes the ownership of the result unambiguous.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Byte length of `text`, treating null as the empty string. Backs `string.length`
// as well as the concatenation sizing below.
int64_t nrq_string_length(const char* text);

// 1 when both strings hold the same bytes, 0 otherwise. A null argument is the
// empty string, so two nulls are equal and null matches "".
int32_t nrq_string_equals(const char* left, const char* right);

// Concatenates two byte strings into a newly allocated buffer. Either argument
// may be null (empty).
char* nrq_string_concat(const char* left, const char* right);

// The `index`th byte of `text` as an unsigned code unit, or 0 when `index` is
// outside the buffer. A NUL-terminated buffer has no separate length word, so
// this is the one place a byte index is checked against the text itself; reading
// the byte directly would run off the end for an out-of-range index.
int32_t nrq_string_byte_at(const char* text, int64_t index);

// Copies `text[start, end)` into a newly allocated buffer. Both bounds are
// clamped to the string's byte length, and a reversed or empty range yields the
// empty string, so no slice can read past the buffer.
char* nrq_string_slice(const char* text, int64_t start, int64_t end);

// Base-10 text of an integer, newly allocated: "-42" for -42.
char* nrq_string_from_int(int64_t value);

// Shortest round-trippable decimal text of a double, newly allocated. An
// infinity or NaN formats by name, so no value is silently rendered as zero.
char* nrq_string_from_float(double value);

// Leading base-10 integer in `text`, skipping leading whitespace. Text with no
// digits is 0, which is the only answer a total function can give.
int64_t nrq_string_to_int(const char* text);

// Leading decimal floating-point value in `text`, skipping leading whitespace.
// Text with no number is 0.0.
double nrq_string_to_float(const char* text);

// 1 when `needle` occurs anywhere in `text`, 0 otherwise. An empty needle occurs
// at byte 0, so it is contained in every string including the empty one.
int32_t nrq_string_contains(const char* text, const char* needle);

// Byte index of the first occurrence of `needle` in `text`, or -1 when it does
// not occur. `nrq_string_contains` is exactly this answer >= 0.
int64_t nrq_string_find(const char* text, const char* needle);

// Copy of `text` with leading and trailing ASCII whitespace removed, newly
// allocated so the language owns it. Text that is all whitespace yields "".
char* nrq_string_trim(const char* text);

// ASCII case fold of `text`, newly allocated. Bytes outside `A`..`Z` / `a`..`z`
// pass through unchanged, so non-ASCII text keeps its bytes: the language does
// not claim Unicode case mapping.
char* nrq_string_to_lower(const char* text);
char* nrq_string_to_upper(const char* text);

// 1 when `text` begins (respectively ends) with `affix`, 0 otherwise. The empty
// affix is a prefix and a suffix of every string, including the empty one.
int32_t nrq_string_starts_with(const char* text, const char* affix);
int32_t nrq_string_ends_with(const char* text, const char* affix);

// Every occurrence of `needle` in `text` replaced by `replacement`, newly
// allocated. The empty needle replaces nothing and yields a copy of `text`: an
// empty string occurs between every two bytes, and replacing each would grow
// without bound.
char* nrq_string_replace(const char* text, const char* needle,
                         const char* replacement);

// The number of parts `text` splits into at `delimiter`: one more than the
// number of non-overlapping occurrences. The empty delimiter yields one part,
// which is the whole text, so a splitter never loops forever.
int64_t nrq_string_split_count(const char* text, const char* delimiter);

// The `index`th element of a `List<string_owned>` as a borrowed view, or the
// empty string for an index outside it. The list's layout is the three-word
// header `{ items, len, cap }` with the element strings stored inline, and the
// answer is not a copy: the list still owns the buffer, so the caller must not
// release it.
const char* nrq_string_list_element(const void* list, int64_t index);

// Joins the strings of a `List<string_owned>` with `separator` between them,
// newly allocated. Reading the list's storage directly means no element is
// moved out of it, so the list can still release every string once.
char* nrq_string_join_list(const void* list, const char* separator);

// The `index`th part of `text` split at `delimiter`, newly allocated, and the
// empty string for an index outside `0 .. count - 1`. Every part is a copy, so
// the result is owned and never aliases the input.
char* nrq_string_split_at(const char* text, const char* delimiter,
                          int64_t index);

// UTF-8 code-point iteration. `nrq_string_code_point_count` counts the
// sequences in `text`, and `nrq_string_code_point_at` decodes the `index`th one
// to its Unicode scalar value. A byte that does not begin a well-formed sequence
// - a stray continuation byte, an overlong or truncated lead - is one U+FFFD, so
// every byte still belongs to exactly one answer and iteration terminates.
int64_t nrq_string_code_point_count(const char* text);
int32_t nrq_string_code_point_at(const char* text, int64_t index);

// Text accumulator for building a string from many pieces without the quadratic
// copying `a + b + c + ...` pays. The working buffer grows geometrically; a build
// copies the accumulated bytes into a newly allocated owned buffer and leaves the
// builder usable, so one builder can produce several values. The language holds a
// builder as an opaque `byte*` handle and releases it with
// `string_builder.free`.
void* nrq_string_builder_new(void);
void nrq_string_builder_append(void* builder, const char* text);
// Appends `length` bytes starting at `start` directly from `text` without
// allocating an intermediate slice. The caller guarantees that the range lies
// within the NUL-terminated bytes of `text`; negative or empty ranges are
// ignored.
void nrq_string_builder_append_range(void* builder, const char* text,
                                     int64_t start, int64_t length);
char* nrq_string_builder_build(void* builder);
void nrq_string_builder_free(void* builder);

#ifdef __cplusplus
}
#endif
