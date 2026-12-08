#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// AudioEngine lifecycle (normal OS device or deterministic headless mixer).
int32_t nrq_audio_engine_create(void** out_engine, void** out_err);
int32_t nrq_audio_engine_create_headless(uint32_t sample_rate, uint32_t channels,
                                         void** out_engine, void** out_err);
void nrq_audio_engine_destroy(void* engine);
void nrq_audio_engine_set_master_volume(void* engine, float volume);
uint32_t nrq_audio_engine_channels(void* engine);
int32_t nrq_audio_engine_play_one_shot(void* engine, const char* path,
                                       void** out_err);
int32_t nrq_audio_engine_read_pcm_frames(void* engine, uint32_t frame_count,
                                         float* out_samples,
                                         uint64_t* out_frames_read);

// Sound instance lifecycle & playback controls.
int32_t nrq_audio_sound_load(void* engine, const char* path, void** out_sound,
                             void** out_err);
void nrq_audio_sound_destroy(void* sound);
int32_t nrq_audio_sound_play(void* sound);
int32_t nrq_audio_sound_stop(void* sound);
int32_t nrq_audio_sound_seek(void* sound, uint64_t pcm_frame);
void nrq_audio_sound_set_looping(void* sound, int32_t looping);
void nrq_audio_sound_set_volume(void* sound, float volume);
void nrq_audio_sound_set_pitch(void* sound, float pitch);
void nrq_audio_sound_set_pan(void* sound, float pan);
int32_t nrq_audio_sound_is_playing(void* sound);

// Error string helpers.
const char* nrq_audio_cstr_view(const void* err);
void nrq_audio_free_err(void* err);

#ifdef __cplusplus
}
#endif
