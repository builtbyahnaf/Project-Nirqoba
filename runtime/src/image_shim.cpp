// runtime/src/image_shim.cpp
// Opt-in stb_image C ABI shim (`nirqoba_image`). Pure CRT allocation only.

#include "nirqoba/runtime/image_shim.h"

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

void* dup_cstr(const char* msg) {
  if (msg == nullptr) msg = "image decode failed";
  const size_t len = std::strlen(msg);
  auto* copy = static_cast<char*>(std::malloc(len + 1));
  if (copy == nullptr) return nullptr;
  if (len > 0) std::memcpy(copy, msg, len);
  copy[len] = '\0';
  return copy;
}

}  // namespace

extern "C" {

int32_t nrq_image_load_file(const char* path, int32_t* out_w, int32_t* out_h,
                            int32_t* out_channels, void** out_rgba,
                            void** out_err) {
  if (out_w != nullptr) *out_w = 0;
  if (out_h != nullptr) *out_h = 0;
  if (out_channels != nullptr) *out_channels = 0;
  if (out_rgba != nullptr) *out_rgba = nullptr;
  if (out_err != nullptr) *out_err = nullptr;
  if (path == nullptr || out_w == nullptr || out_h == nullptr ||
      out_rgba == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("invalid null image argument");
    return 1;
  }

  int w = 0;
  int h = 0;
  int src_channels = 0;
  stbi_uc* pixels = stbi_load(path, &w, &h, &src_channels, STBI_rgb_alpha);
  if (pixels == nullptr || w <= 0 || h <= 0) {
    if (pixels != nullptr) stbi_image_free(pixels);
    if (out_err != nullptr) *out_err = dup_cstr(stbi_failure_reason());
    return 2;
  }

  *out_w = static_cast<int32_t>(w);
  *out_h = static_cast<int32_t>(h);
  if (out_channels != nullptr) *out_channels = 4;
  *out_rgba = pixels;
  return 0;
}

int32_t nrq_image_load_memory(const void* data, int32_t byte_len,
                              int32_t* out_w, int32_t* out_h,
                              int32_t* out_channels, void** out_rgba,
                              void** out_err) {
  if (out_w != nullptr) *out_w = 0;
  if (out_h != nullptr) *out_h = 0;
  if (out_channels != nullptr) *out_channels = 0;
  if (out_rgba != nullptr) *out_rgba = nullptr;
  if (out_err != nullptr) *out_err = nullptr;
  if (data == nullptr || byte_len <= 0 || out_w == nullptr ||
      out_h == nullptr || out_rgba == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("empty or null image buffer");
    return 1;
  }

  int w = 0;
  int h = 0;
  int src_channels = 0;
  stbi_uc* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(data),
                                          byte_len, &w, &h, &src_channels,
                                          STBI_rgb_alpha);
  if (pixels == nullptr || w <= 0 || h <= 0) {
    if (pixels != nullptr) stbi_image_free(pixels);
    if (out_err != nullptr) *out_err = dup_cstr(stbi_failure_reason());
    return 2;
  }

  *out_w = static_cast<int32_t>(w);
  *out_h = static_cast<int32_t>(h);
  if (out_channels != nullptr) *out_channels = 4;
  *out_rgba = pixels;
  return 0;
}

uint8_t nrq_image_byte_at(const void* rgba, int64_t index) {
  if (rgba == nullptr || index < 0) return 0;
  return static_cast<const uint8_t*>(rgba)[static_cast<size_t>(index)];
}

void nrq_image_free(void* rgba) {
  if (rgba != nullptr) stbi_image_free(rgba);
}

const char* nrq_image_cstr_view(const void* err) {
  return (err != nullptr) ? static_cast<const char*>(err) : "";
}

void nrq_image_free_err(void* err) {
  if (err != nullptr) std::free(err);
}

}  // extern "C"
