#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Font lifecycle (`nrq_font_destroy` releases the internal .ttf byte buffer).
int32_t nrq_font_load_file(const char* path, void** out_font, void** out_err);
int32_t nrq_font_load_memory(const void* data, int64_t byte_len,
                             void** out_font, void** out_err);
void nrq_font_destroy(void* font);

// Scaled vertical line metrics and single-line text measurement.
int32_t nrq_font_line_metrics(void* font, float pixel_height,
                              float* out_ascent, float* out_descent,
                              float* out_line_gap, float* out_line_height);
int32_t nrq_font_measure_text(void* font, const char* text, float pixel_height,
                              float* out_width, float* out_height);

// Single-glyph 8-bit alpha coverage rasterization.
int32_t nrq_font_rasterize_glyph(void* font, int32_t codepoint,
                                 float pixel_height, int32_t* out_w,
                                 int32_t* out_h, int32_t* out_xoff,
                                 int32_t* out_yoff, float* out_advance,
                                 void** out_alpha);

// Bakes printable ASCII (32..127, 96 glyphs) into an `atlas_w * atlas_h` 8-bit
// alpha bitmap and writes 96 * 9 floats:
//   [u0, v0, u1, v1, width, height, x_offset, y_offset, advance_x].
int32_t nrq_font_bake_ascii_atlas(void* font, float pixel_height,
                                  int32_t atlas_w, int32_t atlas_h,
                                  void** out_alpha, float* out_quads_96x9,
                                  void** out_err);

// Renders a single-line colored HUD string directly to 4-channel RGBA8.
int32_t nrq_font_render_text_rgba(void* font, const char* text,
                                  float pixel_height, uint8_t r, uint8_t g,
                                  uint8_t b, uint8_t a, int32_t* out_w,
                                  int32_t* out_h, void** out_rgba);

uint8_t nrq_font_byte_at(const void* buf, int64_t index);
const char* nrq_font_cstr_view(const void* err);
void nrq_font_free_buf(void* buf);

#ifdef __cplusplus
}
#endif
