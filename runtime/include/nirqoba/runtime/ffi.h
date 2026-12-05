// runtime/include/nirqoba/runtime/ffi.h
// Release path for storage that a C function handed to Nirqoba.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Releases a buffer that foreign code allocated and transferred to Nirqoba.
//
// The runtime's own releases (nrq_file_text_release, nrq_array_free) hand
// pointers back to the deterministic allocator that issued them and reject
// anything else, so a C allocation must not travel through them. This is the one
// release the language emits for storage it did not allocate, and it is
// deliberately the C allocator's own `free`. Null is a no-op: a C function may
// report failure that way, and the release path never special-cases it.
void nrq_ffi_free(void* ptr);

// A C struct the layout test passes by value: the field order and the padding
// are the C compiler's, and the pair is small enough to be passed in a register.
typedef struct nrq_ffi_sample {
    int32_t number;
    float scale;
} nrq_ffi_sample;

// Returns `number * scale`, read through the C compiler's own layout. A mismatch
// between the language's @repr(C) layout and this one shows up as a wrong value
// rather than as a crash.
float nrq_ffi_sample_scale(nrq_ffi_sample sample);

// A struct whose one field is text this runtime allocated. The language assumes
// ownership of a struct a C function returns, exactly as it would of a value it
// built itself.
typedef struct nrq_ffi_text {
    char* text;
} nrq_ffi_text;

// Hands back a struct containing owned text. The buffer comes from the
// deterministic allocator, so the language's own drop walk releases it.
nrq_ffi_text nrq_ffi_text_make(const char* text);

// Takes ownership of the text it is given and keeps it, returning its byte
// length. Nothing releases it on the way out, so the language must not either.
int32_t nrq_ffi_text_hold(nrq_ffi_text value);

// Releases the held text exactly once; a second call releases nothing.
void nrq_ffi_text_release(void);

#ifdef __cplusplus
}
#endif
