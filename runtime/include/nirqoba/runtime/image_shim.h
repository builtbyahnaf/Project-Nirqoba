#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Decodes an image file (PNG, JPEG, BMP, TGA, GIF, etc.) to 4-channel RGBA8.
// Returns 0 on success (`out_rgba` freed via `nrq_image_free`) or non-zero on
// failure (`out_err` freed via `nrq_image_free_err`).
int32_t nrq_image_load_file(const char* path, int32_t* out_w, int32_t* out_h,
                            int32_t* out_channels, void** out_rgba,
                            void** out_err);

// Decodes an in-memory encoded image buffer to 4-channel RGBA8.
int32_t nrq_image_load_memory(const void* data, int32_t byte_len,
                              int32_t* out_w, int32_t* out_h,
                              int32_t* out_channels, void** out_rgba,
                              void** out_err);

uint8_t nrq_image_byte_at(const void* rgba, int64_t index);
void nrq_image_free(void* rgba);
const char* nrq_image_cstr_view(const void* err);
void nrq_image_free_err(void* err);

#ifdef __cplusplus
}
#endif
