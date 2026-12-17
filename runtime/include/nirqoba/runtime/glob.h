#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Pure lexical wildcard matching for Windows-style paths. `*` matches zero or
// more characters inside one path component, `?` matches one Unicode code
// point inside one component, and a whole `**` component matches zero or more
// directory components. `/` and `\` are equivalent separators. Matching is
// ASCII case-insensitive for letters; non-ASCII text compares exactly.
// Dot-prefixed components are treated as hidden and are not consumed by `*`,
// `?` or `**` unless the pattern component itself starts with `.`. Explicit
// literal components always compare normally. Returns 1 on match, 0 otherwise
// or for an invalid pattern.
int32_t nrq_glob_match(const char* pattern, const char* path);

// Opaque multi-pattern glob request with a shared directory-listing cache.
// Returns null on allocation failure. Hidden entries (dot-prefixed or carrying
// the Windows hidden attribute) are skipped by wildcard components and by `**`
// unless include_hidden is non-zero or the wildcard component starts with `.`;
// literal components still match explicitly named hidden entries.
void* nrq_glob_request_create(int32_t include_hidden);

// Adds a match pattern or an exclusion pattern. Patterns must be non-empty,
// must not contain `..` components, and may be relative, drive-absolute
// (C:/...), UNC (//server/share/...) or root-relative (/...). Validation
// failures return ERROR_INVALID_PARAMETER (87); allocation failure returns
// ERROR_NOT_ENOUGH_MEMORY (8); success returns 0.
int32_t nrq_glob_request_add_pattern(void* request, const char* pattern);
int32_t nrq_glob_request_add_exclude(void* request, const char* pattern);

// Executes every added pattern through one shared listing cache and stores the
// sorted, duplicate-free results after applying exclusions. Missing roots and
// unreadable directories yield no entries rather than an error. Returns 0,
// ERROR_INVALID_PARAMETER or ERROR_NOT_ENOUGH_MEMORY.
int32_t nrq_glob_request_run(void* request);

int64_t nrq_glob_request_count(const void* request);
// Borrowed UTF-8 result path with `/` separators, valid until the request is
// freed. Out-of-range indices return "".
const char* nrq_glob_request_entry(const void* request, int64_t index);

void nrq_glob_request_free(void* request);

#ifdef __cplusplus
}
#endif
