// runtime/src/font_shim.cpp
// Opt-in stb_truetype C ABI shim (`nirqoba_font`). Pure CRT allocation only.

#include "nirqoba/runtime/font_shim.h"

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void* dup_cstr(const char* msg) {
  if (msg == nullptr) msg = "font error";
  const size_t len = std::strlen(msg);
  auto* copy = static_cast<char*>(std::malloc(len + 1));
  if (copy == nullptr) return nullptr;
  if (len > 0) std::memcpy(copy, msg, len);
  copy[len] = '\0';
  return copy;
}

struct NrqFontHandle {
  uint8_t* data;
  size_t size;
  stbtt_fontinfo info;
};

int32_t decode_next_utf8(const char* text, size_t len, size_t* pos) {
  if (*pos >= len) return 0;
  const uint8_t b0 = static_cast<uint8_t>(text[*pos]);
  if ((b0 & 0x80u) == 0) {
    (*pos) += 1;
    return static_cast<int32_t>(b0);
  }
  if ((b0 & 0xE0u) == 0xC0u && *pos + 1 < len) {
    const uint8_t b1 = static_cast<uint8_t>(text[*pos + 1]);
    (*pos) += 2;
    return static_cast<int32_t>(((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu));
  }
  if ((b0 & 0xF0u) == 0xE0u && *pos + 2 < len) {
    const uint8_t b1 = static_cast<uint8_t>(text[*pos + 1]);
    const uint8_t b2 = static_cast<uint8_t>(text[*pos + 2]);
    (*pos) += 3;
    return static_cast<int32_t>(((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) |
                                (b2 & 0x3Fu));
  }
  if ((b0 & 0xF8u) == 0xF0u && *pos + 3 < len) {
    const uint8_t b1 = static_cast<uint8_t>(text[*pos + 1]);
    const uint8_t b2 = static_cast<uint8_t>(text[*pos + 2]);
    const uint8_t b3 = static_cast<uint8_t>(text[*pos + 3]);
    (*pos) += 4;
    return static_cast<int32_t>(((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) |
                                ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu));
  }
  (*pos) += 1;
  return 0xFFFD;
}

}  // namespace

extern "C" {

int32_t nrq_font_load_memory(const void* data, int64_t byte_len,
                             void** out_font, void** out_err) {
  if (out_font != nullptr) *out_font = nullptr;
  if (out_err != nullptr) *out_err = nullptr;
  if (data == nullptr || byte_len <= 0 || out_font == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("empty or null font buffer");
    return 1;
  }
  auto* handle =
      static_cast<NrqFontHandle*>(std::calloc(1, sizeof(NrqFontHandle)));
  if (handle == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("out of memory");
    return 2;
  }
  handle->data = static_cast<uint8_t*>(std::malloc(static_cast<size_t>(byte_len)));
  if (handle->data == nullptr) {
    std::free(handle);
    if (out_err != nullptr) *out_err = dup_cstr("out of memory");
    return 2;
  }
  std::memcpy(handle->data, data, static_cast<size_t>(byte_len));
  handle->size = static_cast<size_t>(byte_len);

  const int offset = stbtt_GetFontOffsetForIndex(handle->data, 0);
  if (offset < 0 || !stbtt_InitFont(&handle->info, handle->data, offset)) {
    std::free(handle->data);
    std::free(handle);
    if (out_err != nullptr) {
      *out_err = dup_cstr("invalid TrueType/OpenType font data");
    }
    return 3;
  }
  *out_font = handle;
  return 0;
}

int32_t nrq_font_load_file(const char* path, void** out_font, void** out_err) {
  if (out_font != nullptr) *out_font = nullptr;
  if (out_err != nullptr) *out_err = nullptr;
  if (path == nullptr || out_font == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("invalid null font path");
    return 1;
  }
  FILE* fp = nullptr;
#ifdef _WIN32
  if (fopen_s(&fp, path, "rb") != 0 || fp == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("cannot open font file");
    return 1;
  }
  _fseeki64(fp, 0, SEEK_END);
  const int64_t size = static_cast<int64_t>(_ftelli64(fp));
  _fseeki64(fp, 0, SEEK_SET);
#else
  fp = std::fopen(path, "rb");
  if (fp == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("cannot open font file");
    return 1;
  }
  std::fseek(fp, 0, SEEK_END);
  const int64_t size = static_cast<int64_t>(std::ftell(fp));
  std::fseek(fp, 0, SEEK_SET);
#endif
  if (size <= 0) {
    std::fclose(fp);
    if (out_err != nullptr) *out_err = dup_cstr("empty font file");
    return 1;
  }
  void* tmp = std::malloc(static_cast<size_t>(size));
  if (tmp == nullptr) {
    std::fclose(fp);
    if (out_err != nullptr) *out_err = dup_cstr("out of memory");
    return 2;
  }
  const size_t read_n = std::fread(tmp, 1, static_cast<size_t>(size), fp);
  std::fclose(fp);
  if (read_n != static_cast<size_t>(size)) {
    std::free(tmp);
    if (out_err != nullptr) *out_err = dup_cstr("failed to read font file");
    return 2;
  }
  const int32_t rc = nrq_font_load_memory(tmp, size, out_font, out_err);
  std::free(tmp);
  return rc;
}

void nrq_font_destroy(void* font_ptr) {
  if (font_ptr == nullptr) return;
  auto* h = static_cast<NrqFontHandle*>(font_ptr);
  std::free(h->data);
  std::free(h);
}

int32_t nrq_font_line_metrics(void* font_ptr, float pixel_height,
                              float* out_ascent, float* out_descent,
                              float* out_line_gap, float* out_line_height) {
  if (font_ptr == nullptr || pixel_height <= 0.0f) return 1;
  auto* h = static_cast<NrqFontHandle*>(font_ptr);
  const float scale = stbtt_ScaleForPixelHeight(&h->info, pixel_height);
  int ascent = 0;
  int descent = 0;
  int line_gap = 0;
  stbtt_GetFontVMetrics(&h->info, &ascent, &descent, &line_gap);
  const float a = static_cast<float>(ascent) * scale;
  const float d = static_cast<float>(descent) * scale;
  const float g = static_cast<float>(line_gap) * scale;
  if (out_ascent != nullptr) *out_ascent = a;
  if (out_descent != nullptr) *out_descent = d;
  if (out_line_gap != nullptr) *out_line_gap = g;
  if (out_line_height != nullptr) *out_line_height = (a - d) + g;
  return 0;
}

int32_t nrq_font_measure_text(void* font_ptr, const char* text,
                              float pixel_height, float* out_width,
                              float* out_height) {
  if (out_width != nullptr) *out_width = 0.0f;
  if (out_height != nullptr) *out_height = 0.0f;
  if (font_ptr == nullptr || pixel_height <= 0.0f) return 1;
  auto* h = static_cast<NrqFontHandle*>(font_ptr);
  const float scale = stbtt_ScaleForPixelHeight(&h->info, pixel_height);
  int ascent = 0;
  int descent = 0;
  int line_gap = 0;
  stbtt_GetFontVMetrics(&h->info, &ascent, &descent, &line_gap);
  const float line_h = static_cast<float>(ascent - descent + line_gap) * scale;
  if (text == nullptr || text[0] == '\0') {
    if (out_height != nullptr) *out_height = line_h;
    return 0;
  }

  const size_t len = std::strlen(text);
  size_t pos = 0;
  float x = 0.0f;
  int32_t prev_cp = 0;
  while (pos < len) {
    const int32_t cp = decode_next_utf8(text, len, &pos);
    if (prev_cp != 0) {
      x += static_cast<float>(
               stbtt_GetCodepointKernAdvance(&h->info, prev_cp, cp)) *
           scale;
    }
    int adv = 0;
    int lsb = 0;
    stbtt_GetCodepointHMetrics(&h->info, cp, &adv, &lsb);
    x += static_cast<float>(adv) * scale;
    prev_cp = cp;
  }
  if (out_width != nullptr) *out_width = x;
  if (out_height != nullptr) *out_height = line_h;
  return 0;
}

int32_t nrq_font_rasterize_glyph(void* font_ptr, int32_t codepoint,
                                 float pixel_height, int32_t* out_w,
                                 int32_t* out_h, int32_t* out_xoff,
                                 int32_t* out_yoff, float* out_advance,
                                 void** out_alpha) {
  if (out_w != nullptr) *out_w = 0;
  if (out_h != nullptr) *out_h = 0;
  if (out_xoff != nullptr) *out_xoff = 0;
  if (out_yoff != nullptr) *out_yoff = 0;
  if (out_advance != nullptr) *out_advance = 0.0f;
  if (out_alpha != nullptr) *out_alpha = nullptr;
  if (font_ptr == nullptr || pixel_height <= 0.0f) return 1;

  auto* h = static_cast<NrqFontHandle*>(font_ptr);
  const float scale = stbtt_ScaleForPixelHeight(&h->info, pixel_height);
  int adv = 0;
  int lsb = 0;
  stbtt_GetCodepointHMetrics(&h->info, codepoint, &adv, &lsb);
  if (out_advance != nullptr) *out_advance = static_cast<float>(adv) * scale;

  int w = 0;
  int bh = 0;
  int xoff = 0;
  int yoff = 0;
  unsigned char* bmp =
      stbtt_GetCodepointBitmap(&h->info, 0.0f, scale, codepoint, &w, &bh, &xoff,
                               &yoff);
  if (out_xoff != nullptr) *out_xoff = static_cast<int32_t>(xoff);
  if (out_yoff != nullptr) *out_yoff = static_cast<int32_t>(yoff);
  if (bmp == nullptr || w <= 0 || bh <= 0) {
    if (bmp != nullptr) stbtt_FreeBitmap(bmp, nullptr);
    return 0;
  }
  const size_t nbytes = static_cast<size_t>(w) * static_cast<size_t>(bh);
  auto* copy = static_cast<uint8_t*>(std::malloc(nbytes));
  if (copy != nullptr) {
    std::memcpy(copy, bmp, nbytes);
  }
  stbtt_FreeBitmap(bmp, nullptr);
  if (copy == nullptr) return 2;
  if (out_w != nullptr) *out_w = static_cast<int32_t>(w);
  if (out_h != nullptr) *out_h = static_cast<int32_t>(bh);
  if (out_alpha != nullptr) *out_alpha = copy;
  return 0;
}

}  // extern "C"
