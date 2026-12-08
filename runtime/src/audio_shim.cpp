// runtime/src/audio_shim.cpp
// Opt-in miniaudio C ABI shim (`nirqoba_audio`) supporting WAV/MP3/FLAC
// polyphonic playback and headless offline PCM mixing. Pure CRT allocation.

#include "nirqoba/runtime/audio_shim.h"

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

void* dup_cstr(const char* msg) {
  if (msg == nullptr) msg = "audio error";
  const size_t len = std::strlen(msg);
  auto* copy = static_cast<char*>(std::malloc(len + 1));
  if (copy == nullptr) return nullptr;
  if (len > 0) std::memcpy(copy, msg, len);
  copy[len] = '\0';
  return copy;
}

void set_ma_err(ma_result res, void** out_err) {
  if (out_err != nullptr) {
    *out_err = dup_cstr(ma_result_description(res));
  }
}

struct NrqAudioEngine {
  ma_engine engine;
  uint32_t channels;
};

struct NrqAudioSound {
  ma_sound sound;
};

}  // namespace

extern "C" {

int32_t nrq_audio_engine_create(void** out_engine, void** out_err) {
  if (out_engine != nullptr) *out_engine = nullptr;
  if (out_err != nullptr) *out_err = nullptr;
  if (out_engine == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("null out_engine pointer");
    return MA_INVALID_ARGS;
  }
  auto* handle =
      static_cast<NrqAudioEngine*>(std::calloc(1, sizeof(NrqAudioEngine)));
  if (handle == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("out of memory");
    return MA_OUT_OF_MEMORY;
  }
  const ma_result rc = ma_engine_init(nullptr, &handle->engine);
  if (rc != MA_SUCCESS) {
    set_ma_err(rc, out_err);
    std::free(handle);
    return static_cast<int32_t>(rc);
  }
  handle->channels = ma_engine_get_channels(&handle->engine);
  if (handle->channels == 0) handle->channels = 2;
  *out_engine = handle;
  return MA_SUCCESS;
}

int32_t nrq_audio_engine_create_headless(uint32_t sample_rate,
                                         uint32_t channels, void** out_engine,
                                         void** out_err) {
  if (out_engine != nullptr) *out_engine = nullptr;
  if (out_err != nullptr) *out_err = nullptr;
  if (out_engine == nullptr || sample_rate == 0 || channels == 0) {
    if (out_err != nullptr) {
      *out_err = dup_cstr("invalid headless audio engine configuration");
    }
    return MA_INVALID_ARGS;
  }
  auto* handle =
      static_cast<NrqAudioEngine*>(std::calloc(1, sizeof(NrqAudioEngine)));
  if (handle == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("out of memory");
    return MA_OUT_OF_MEMORY;
  }
  ma_engine_config cfg = ma_engine_config_init();
  cfg.noDevice = MA_TRUE;
  cfg.sampleRate = sample_rate;
  cfg.channels = channels;
  const ma_result rc = ma_engine_init(&cfg, &handle->engine);
  if (rc != MA_SUCCESS) {
    set_ma_err(rc, out_err);
    std::free(handle);
    return static_cast<int32_t>(rc);
  }
  handle->channels = channels;
  *out_engine = handle;
  return MA_SUCCESS;
}

void nrq_audio_engine_destroy(void* engine_ptr) {
  if (engine_ptr == nullptr) return;
  auto* handle = static_cast<NrqAudioEngine*>(engine_ptr);
  ma_engine_uninit(&handle->engine);
  std::free(handle);
}

void nrq_audio_engine_set_master_volume(void* engine_ptr, float volume) {
  if (engine_ptr == nullptr) return;
  auto* handle = static_cast<NrqAudioEngine*>(engine_ptr);
  ma_engine_set_volume(&handle->engine, volume);
}

uint32_t nrq_audio_engine_channels(void* engine_ptr) {
  if (engine_ptr == nullptr) return 0;
  return static_cast<NrqAudioEngine*>(engine_ptr)->channels;
}

int32_t nrq_audio_engine_play_one_shot(void* engine_ptr, const char* path,
                                       void** out_err) {
  if (out_err != nullptr) *out_err = nullptr;
  if (engine_ptr == nullptr || path == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("invalid engine or path");
    return MA_INVALID_ARGS;
  }
  auto* handle = static_cast<NrqAudioEngine*>(engine_ptr);
  const ma_result rc = ma_engine_play_sound(&handle->engine, path, nullptr);
  if (rc != MA_SUCCESS) set_ma_err(rc, out_err);
  return static_cast<int32_t>(rc);
}

int32_t nrq_audio_engine_read_pcm_frames(void* engine_ptr, uint32_t frame_count,
                                         float* out_samples,
                                         uint64_t* out_frames_read) {
  if (out_frames_read != nullptr) *out_frames_read = 0;
  if (engine_ptr == nullptr || frame_count == 0 || out_samples == nullptr) {
    return MA_INVALID_ARGS;
  }
  auto* handle = static_cast<NrqAudioEngine*>(engine_ptr);
  ma_uint64 read_count = 0;
  const ma_result rc = ma_engine_read_pcm_frames(
      &handle->engine, out_samples, static_cast<ma_uint64>(frame_count),
      &read_count);
  if (out_frames_read != nullptr) {
    *out_frames_read = static_cast<uint64_t>(read_count);
  }
  return static_cast<int32_t>(rc);
}

int32_t nrq_audio_sound_load(void* engine_ptr, const char* path,
                             void** out_sound, void** out_err) {
  if (out_sound != nullptr) *out_sound = nullptr;
  if (out_err != nullptr) *out_err = nullptr;
  if (engine_ptr == nullptr || path == nullptr || out_sound == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("invalid sound load argument");
    return MA_INVALID_ARGS;
  }
  auto* eng = static_cast<NrqAudioEngine*>(engine_ptr);
  auto* snd =
      static_cast<NrqAudioSound*>(std::calloc(1, sizeof(NrqAudioSound)));
  if (snd == nullptr) {
    if (out_err != nullptr) *out_err = dup_cstr("out of memory");
    return MA_OUT_OF_MEMORY;
  }
  const ma_result rc = ma_sound_init_from_file(
      &eng->engine, path, MA_SOUND_FLAG_DECODE, nullptr, nullptr, &snd->sound);
  if (rc != MA_SUCCESS) {
    set_ma_err(rc, out_err);
    std::free(snd);
    return static_cast<int32_t>(rc);
  }
  *out_sound = snd;
  return MA_SUCCESS;
}

void nrq_audio_sound_destroy(void* sound_ptr) {
  if (sound_ptr == nullptr) return;
  auto* snd = static_cast<NrqAudioSound*>(sound_ptr);
  ma_sound_uninit(&snd->sound);
  std::free(snd);
}

int32_t nrq_audio_sound_play(void* sound_ptr) {
  if (sound_ptr == nullptr) return MA_INVALID_ARGS;
  return static_cast<int32_t>(
      ma_sound_start(&static_cast<NrqAudioSound*>(sound_ptr)->sound));
}

int32_t nrq_audio_sound_stop(void* sound_ptr) {
  if (sound_ptr == nullptr) return MA_INVALID_ARGS;
  return static_cast<int32_t>(
      ma_sound_stop(&static_cast<NrqAudioSound*>(sound_ptr)->sound));
}

int32_t nrq_audio_sound_seek(void* sound_ptr, uint64_t pcm_frame) {
  if (sound_ptr == nullptr) return MA_INVALID_ARGS;
  return static_cast<int32_t>(ma_sound_seek_to_pcm_frame(
      &static_cast<NrqAudioSound*>(sound_ptr)->sound,
      static_cast<ma_uint64>(pcm_frame)));
}

void nrq_audio_sound_set_looping(void* sound_ptr, int32_t looping) {
  if (sound_ptr == nullptr) return;
  ma_sound_set_looping(&static_cast<NrqAudioSound*>(sound_ptr)->sound,
                       looping != 0 ? MA_TRUE : MA_FALSE);
}

void nrq_audio_sound_set_volume(void* sound_ptr, float volume) {
  if (sound_ptr == nullptr) return;
  ma_sound_set_volume(&static_cast<NrqAudioSound*>(sound_ptr)->sound, volume);
}

void nrq_audio_sound_set_pitch(void* sound_ptr, float pitch) {
  if (sound_ptr == nullptr) return;
  ma_sound_set_pitch(&static_cast<NrqAudioSound*>(sound_ptr)->sound, pitch);
}

void nrq_audio_sound_set_pan(void* sound_ptr, float pan) {
  if (sound_ptr == nullptr) return;
  ma_sound_set_pan(&static_cast<NrqAudioSound*>(sound_ptr)->sound, pan);
}

int32_t nrq_audio_sound_is_playing(void* sound_ptr) {
  if (sound_ptr == nullptr) return 0;
  return ma_sound_is_playing(&static_cast<NrqAudioSound*>(sound_ptr)->sound) !=
                 MA_FALSE
             ? 1
             : 0;
}

const char* nrq_audio_cstr_view(const void* err) {
  return (err != nullptr) ? static_cast<const char*>(err) : "";
}

void nrq_audio_free_err(void* err) {
  if (err != nullptr) std::free(err);
}

}  // extern "C"
