// The FFI release path and its C ABI companions.
//
// Ownership can cross the boundary in both directions. When it comes back, the
// buffer was produced by the foreign allocator, so only that allocator can
// release it: the runtime's deterministic releases know the provenance of their
// own pointers and abort on anything they did not hand out. Keeping the foreign
// release in one entry point is what lets the language bind it as the destructor
// of a value whose storage it never allocated.
//
// A struct is the same question at a bigger grain. A C function receives a
// struct whose fields the language owns and keeps them, so the caller's drop walk
// must not run when the call returns; a C function that returns such a struct
// hands the language its fields, and the language's own walk releases them.

#include "nirqoba/runtime/ffi.h"

#include <stdlib.h>
#include <string.h>

#include "nirqoba/runtime/file.h"
#include "nirqoba/runtime/string_ops.h"

void nrq_ffi_free(void* ptr) {
    // Null is the documented "no value" from a C producer, and `free` already
    // makes it a no-op, so one release path covers both outcomes.
    free(ptr);
}

float nrq_ffi_sample_scale(nrq_ffi_sample sample) {
    // The multiplication is read field by field through the C layout, so a field
    // order or an offset that disagrees with the language's shows up as a wrong
    // product instead of as a crash.
    return (float)sample.number * sample.scale;
}

// What `nrq_ffi_text_hold` is holding. One static slot is enough: the fixture
// hands over one struct at a time, and a second hold replaces the first.
static nrq_ffi_text g_held_text = {NULL};

nrq_ffi_text nrq_ffi_text_make(const char* text) {
    const int64_t length = text == NULL ? 0 : nrq_string_length(text);
    nrq_ffi_text value;
    value.text = nrq_owned_text_allocate(length + 1);
    if (value.text != NULL) {
        if (length > 0) memcpy(value.text, text, (size_t)length);
        value.text[length] = '\0';
    }
    return value;
}

int32_t nrq_ffi_text_hold(nrq_ffi_text value) {
    g_held_text.text = value.text;
    return g_held_text.text == NULL
        ? 0
        : (int32_t)nrq_string_length(g_held_text.text);
}

void nrq_ffi_text_release(void) {
    // The held slot is cleared before the release so a second call is the
    // documented no-op rather than a second release of the same pointer.
    if (g_held_text.text == NULL) return;
    nrq_file_text_release(g_held_text.text);
    g_held_text.text = NULL;
}
