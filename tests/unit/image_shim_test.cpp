#include "test_harness.h"

#include <cstdint>
#include <cstring>
#include <vector>

#include "nirqoba/runtime/image_shim.h"

namespace {

// Constructs a valid uncompressed 2x2 24-bit bottom-up BMP in memory:
//   top row (y=0):    (0,0) = Red (255,0,0), (1,0) = Green (0,255,0)
//   bottom row (y=1): (0,1) = Blue (0,0,255), (1,1) = White (255,255,255)
std::vector<uint8_t> make_2x2_bmp() {
  std::vector<uint8_t> bmp(54 + 16, 0);
  auto put16 = [&](size_t off, uint16_t v) {
    bmp[off] = static_cast<uint8_t>(v & 0xFF);
    bmp[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  };
  auto put32 = [&](size_t off, uint32_t v) {
    bmp[off] = static_cast<uint8_t>(v & 0xFF);
    bmp[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    bmp[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    bmp[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
  };
  bmp[0] = 'B';
  bmp[1] = 'M';
  put32(2, static_cast<uint32_t>(bmp.size()));
  put32(10, 54);
  put32(14, 40);
  put32(18, 2);
  put32(22, 2);  // bottom-up
  put16(26, 1);
  put16(28, 24);
  // Bottom row first (y=1, BGR, padded to 8 bytes): Blue then White
  bmp[54 + 0] = 255; bmp[54 + 1] = 0;   bmp[54 + 2] = 0;
  bmp[54 + 3] = 255; bmp[54 + 4] = 255; bmp[54 + 5] = 255;
  // Top row second (y=0, BGR, padded to 8 bytes): Red then Green
  bmp[62 + 0] = 0;   bmp[62 + 1] = 0;   bmp[62 + 2] = 255;
  bmp[62 + 3] = 0;   bmp[62 + 4] = 255; bmp[62 + 5] = 0;
  return bmp;
}

}  // namespace

TEST(ImageShimTest, DecodesMemoryBmpToRgba8AndRejectsGarbage) {
  const std::vector<uint8_t> bmp = make_2x2_bmp();
  int32_t w = 0, h = 0, ch = 0;
  void* rgba = nullptr;
  void* err = nullptr;
  ASSERT_EQ(nrq_image_load_memory(bmp.data(), static_cast<int32_t>(bmp.size()),
                                  &w, &h, &ch, &rgba, &err),
            int32_t{0});
  ASSERT_EQ(w, int32_t{2});
  ASSERT_EQ(h, int32_t{2});
  ASSERT_EQ(ch, int32_t{4});
  ASSERT_NE(rgba, nullptr);

  // Pixel (0,0) = Red (255, 0, 0, 255)
  ASSERT_EQ(nrq_image_byte_at(rgba, 0), uint8_t{255});
  ASSERT_EQ(nrq_image_byte_at(rgba, 1), uint8_t{0});
  ASSERT_EQ(nrq_image_byte_at(rgba, 2), uint8_t{0});
  ASSERT_EQ(nrq_image_byte_at(rgba, 3), uint8_t{255});
  // Pixel (1,0) = Green (0, 255, 0, 255)
  ASSERT_EQ(nrq_image_byte_at(rgba, 4), uint8_t{0});
  ASSERT_EQ(nrq_image_byte_at(rgba, 5), uint8_t{255});
  ASSERT_EQ(nrq_image_byte_at(rgba, 6), uint8_t{0});
  ASSERT_EQ(nrq_image_byte_at(rgba, 7), uint8_t{255});
  nrq_image_free(rgba);
  nrq_image_free_err(err);

  const uint8_t garbage[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  ASSERT_NE(nrq_image_load_memory(garbage, 8, &w, &h, &ch, &rgba, &err),
            int32_t{0});
  ASSERT_EQ(rgba, nullptr);
  ASSERT_NE(err, nullptr);
  nrq_image_free_err(err);
}
