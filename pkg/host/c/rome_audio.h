#ifndef ROME_AUDIO_H
#define ROME_AUDIO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opens an async stereo f32 PCM output stream on a dedicated OS thread via
 * runtime dlopen("libpulse-simple.so.0") — zero hard link dependency on PulseAudio.
 * Returns 0 cleanly if no audio library/daemon is available (headless/CI). */
uint64_t rome_audio_open(uint32_t sample_rate);

/* Stops the audio thread, drains/closes the OS stream, and frees all state. */
void rome_audio_close(uint64_t handle);

/* Returns 1 if the OS playback thread is active, 0 otherwise. */
uint32_t rome_audio_is_live(uint64_t handle);

/* Returns the number of stereo frames currently buffered ahead of playback. */
uint32_t rome_audio_queued_frames(uint64_t handle);

/* Non-blocking lock-free SPSC push of interleaved stereo f32 frames.
 * Returns the number of stereo frames accepted into the ring buffer. */
uint32_t rome_audio_write_f32(uint64_t handle, const float *interleaved_stereo, uint32_t frame_count);

#ifdef __cplusplus
}
#endif

#endif /* ROME_AUDIO_H */
