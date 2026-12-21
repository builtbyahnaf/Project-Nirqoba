#include "test_harness.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "nirqoba/runtime/audio_shim.h"

namespace {

bool write_sine_wav(const std::filesystem::path& path, double freq_hz,
                    uint32_t sample_rate, uint32_t frames) {
  std::vector<uint8_t> wav(44 + frames * 2, 0);
  auto put16 = [&](size_t off, uint16_t v) {
    wav[off] = static_cast<uint8_t>(v & 0xFF);
    wav[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  };
  auto put32 = [&](size_t off, uint32_t v) {
    wav[off] = static_cast<uint8_t>(v & 0xFF);
    wav[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    wav[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    wav[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
  };
  const uint32_t data_bytes = frames * 2;
  wav[0] = 'R'; wav[1] = 'I'; wav[2] = 'F'; wav[3] = 'F';
  put32(4, 36 + data_bytes);
  wav[8] = 'W'; wav[9] = 'A'; wav[10] = 'V'; wav[11] = 'E';
  wav[12] = 'f'; wav[13] = 'm'; wav[14] = 't'; wav[15] = ' ';
  put32(16, 16);
  put16(20, 1);  // PCM
  put16(22, 1);  // mono
  put32(24, sample_rate);
  put32(28, sample_rate * 2);
  put16(32, 2);
  put16(34, 16);
  wav[36] = 'd'; wav[37] = 'a'; wav[38] = 't'; wav[39] = 'a';
  put32(40, data_bytes);
  constexpr double kTwoPi = 6.28318530717958647692;
  for (uint32_t i = 0; i < frames; ++i) {
    const double s = std::sin(kTwoPi * freq_hz * static_cast<double>(i) /
                              static_cast<double>(sample_rate));
    const int16_t pcm = static_cast<int16_t>(s * 16000.0);
    put16(44 + i * 2, static_cast<uint16_t>(pcm));
  }
  FILE* fp = nullptr;
#if defined(_MSC_VER)
  if (fopen_s(&fp, path.string().c_str(), "wb") != 0 || fp == nullptr) {
    return false;
  }
#else
  fp = std::fopen(path.string().c_str(), "wb");
  if (fp == nullptr) return false;
#endif
  const size_t n = std::fwrite(wav.data(), 1, wav.size(), fp);
  std::fclose(fp);
  return n == wav.size();
}

}  // namespace

TEST(AudioShimTest, HeadlessPolyphonicMixerProducesNonZeroStereoPcm) {
  namespace fs = std::filesystem;
  const fs::path wav1 = fs::temp_directory_path() / "nirqoba_unit_tone1.wav";
  const fs::path wav2 = fs::temp_directory_path() / "nirqoba_unit_tone2.wav";
  ASSERT_TRUE(write_sine_wav(wav1, 440.0, 44100, 4410));
  ASSERT_TRUE(write_sine_wav(wav2, 660.0, 44100, 4410));

  void* engine = nullptr;
  void* err = nullptr;
  ASSERT_EQ(nrq_audio_engine_create_headless(44100, 2, &engine, &err),
            int32_t{0});
  ASSERT_NE(engine, nullptr);
  ASSERT_EQ(nrq_audio_engine_channels(engine), uint32_t{2});
  nrq_audio_engine_set_master_volume(engine, 1.0f);

  void* s1 = nullptr;
  void* s2 = nullptr;
  ASSERT_EQ(nrq_audio_sound_load(engine, wav1.string().c_str(), &s1, &err),
            int32_t{0});
  ASSERT_EQ(nrq_audio_sound_load(engine, wav2.string().c_str(), &s2, &err),
            int32_t{0});
  nrq_audio_sound_set_volume(s1, 0.5f);
  nrq_audio_sound_set_pan(s1, -0.5f);
  nrq_audio_sound_set_looping(s1, 1);
  nrq_audio_sound_set_volume(s2, 0.5f);
  nrq_audio_sound_set_pan(s2, 0.5f);
  ASSERT_EQ(nrq_audio_sound_play(s1), int32_t{0});
  ASSERT_EQ(nrq_audio_sound_play(s2), int32_t{0});
  ASSERT_EQ(nrq_audio_sound_is_playing(s1), int32_t{1});

  std::vector<float> pcm(512 * 2, 0.0f);
  uint64_t frames_read = 0;
  ASSERT_EQ(nrq_audio_engine_read_pcm_frames(engine, 512, pcm.data(),
                                             &frames_read),
            int32_t{0});
  ASSERT_EQ(frames_read, uint64_t{512});

  double energy = 0.0;
  for (float sample : pcm) energy += std::fabs(static_cast<double>(sample));
  ASSERT_TRUE(energy > 1.0);

  nrq_audio_sound_stop(s1);
  nrq_audio_sound_stop(s2);
  nrq_audio_sound_destroy(s2);
  nrq_audio_sound_destroy(s1);
  nrq_audio_engine_destroy(engine);
  nrq_audio_free_err(err);
  std::error_code ec;
  fs::remove(wav1, ec);
  fs::remove(wav2, ec);
}
