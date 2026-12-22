#include "test_harness.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "nirqoba/runtime/font_shim.h"

namespace {

std::string find_system_ttf() {
  const char* candidates[] = {
#if defined(_WIN32)
      "C:\\Windows\\Fonts\\consola.ttf",
      "C:\\Windows\\Fonts\\arial.ttf",
      "C:\\Windows\\Fonts\\lucon.ttf",
#else
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
      "/usr/share/fonts/truetype/inter-zorin-os/Inter-Regular.ttf",
      "/usr/share/fonts/truetype/springald-zorin-os/Springald-Regular.ttf",
#endif
  };
  for (const char* path : candidates) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) return path;
  }
  return {};
}

}  // namespace

TEST(FontShimTest, LoadsMetricsRasterizesGlyphBakesAtlasAndRendersRgba) {
  const std::string font_path = find_system_ttf();
  ASSERT_TRUE(!font_path.empty());

  void* font = nullptr;
  void* err = nullptr;
  ASSERT_EQ(nrq_font_load_file(font_path.c_str(), &font, &err), int32_t{0});
  ASSERT_NE(font, nullptr);

  float ascent = 0.0f, descent = 0.0f, line_gap = 0.0f, line_h = 0.0f;
  ASSERT_EQ(nrq_font_line_metrics(font, 24.0f, &ascent, &descent, &line_gap,
                                  &line_h),
            int32_t{0});
  ASSERT_TRUE(ascent > 0.0f);
  ASSERT_TRUE(line_h > 0.0f);

  float tw = 0.0f, th = 0.0f;
  ASSERT_EQ(nrq_font_measure_text(font, "Nirqoba 0.997", 24.0f, &tw, &th),
            int32_t{0});
  ASSERT_TRUE(tw > 20.0f);
  ASSERT_TRUE(th > 10.0f);

  int32_t gw = 0, gh = 0, gx = 0, gy = 0;
  float adv = 0.0f;
  void* galpha = nullptr;
  ASSERT_EQ(nrq_font_rasterize_glyph(font, 'A', 32.0f, &gw, &gh, &gx, &gy, &adv,
                                     &galpha),
            int32_t{0});
  ASSERT_TRUE(gw > 0 && gh > 0);
  ASSERT_NE(galpha, nullptr);
  int non_zero = 0;
  for (int64_t i = 0; i < static_cast<int64_t>(gw) * gh; ++i) {
    if (nrq_font_byte_at(galpha, i) > 0) ++non_zero;
  }
  ASSERT_TRUE(non_zero > 10);
  nrq_font_free_buf(galpha);

  void* atlas_alpha = nullptr;
  std::vector<float> quads(96 * 9, 0.0f);
  ASSERT_EQ(nrq_font_bake_ascii_atlas(font, 20.0f, 512, 512, &atlas_alpha,
                                      quads.data(), &err),
            int32_t{0});
  ASSERT_NE(atlas_alpha, nullptr);
  // Glyph 'A' is index 65 - 32 = 33.
  ASSERT_TRUE(quads[33 * 9 + 4] > 0.0f);
  ASSERT_TRUE(quads[33 * 9 + 8] > 0.0f);
  nrq_font_free_buf(atlas_alpha);

  int32_t rw = 0, rh = 0;
  void* rgba = nullptr;
  ASSERT_EQ(nrq_font_render_text_rgba(font, "HUD", 24.0f, 255, 220, 80, 255,
                                      &rw, &rh, &rgba),
            int32_t{0});
  ASSERT_TRUE(rw > 0 && rh > 0);
  ASSERT_NE(rgba, nullptr);
  int lit_pixels = 0;
  for (int64_t i = 0; i < static_cast<int64_t>(rw) * rh; ++i) {
    if (nrq_font_byte_at(rgba, i * 4 + 3) > 0) ++lit_pixels;
  }
  ASSERT_TRUE(lit_pixels > 10);
  nrq_font_free_buf(rgba);

  nrq_font_destroy(font);
  nrq_font_free_buf(err);
}
