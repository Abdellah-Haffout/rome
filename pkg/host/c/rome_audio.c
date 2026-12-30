#include "rome_audio.h"

#include <dlfcn.h>
#include <pthread.h>
#include <pulse/simple.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Power-of-two stereo frame ring buffer (16384 frames ~= 341 ms @ 48 kHz, 128 KiB). */
#define ROME_AUDIO_RING_FRAMES 16384u
#define ROME_AUDIO_RING_MASK (ROME_AUDIO_RING_FRAMES - 1u)
#define ROME_AUDIO_CHUNK_FRAMES 256u

typedef pa_simple *(*rome_pa_new_fn)(
    const char *server,
    const char *name,
    pa_stream_direction_t dir,
    const char *dev,
    const char *stream_name,
    const pa_sample_spec *ss,
    const pa_channel_map *map,
    const pa_buffer_attr *attr,
    int *error);
typedef int (*rome_pa_write_fn)(pa_simple *s, const void *data, size_t bytes, int *error);
typedef void (*rome_pa_free_fn)(pa_simple *s);

typedef struct RomeAudioCtx {
    void *dl_handle;
    pa_simple *pa;
    rome_pa_write_fn pa_write;
    rome_pa_free_fn pa_free;
    pthread_t thread;
    int thread_started;
    uint32_t sample_rate;
    _Atomic uint32_t stop;
    _Atomic uint32_t write_pos;
    _Atomic uint32_t read_pos;
    float ring[ROME_AUDIO_RING_FRAMES * 2u];
} RomeAudioCtx;

static void rome_sleep_ms(uint32_t ms) {
    struct timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = (long)ms * 1000000L;
    nanosleep(&ts, NULL);
}

static void *rome_audio_thread_main(void *arg) {
    RomeAudioCtx *ctx = (RomeAudioCtx *)arg;
    float chunk[ROME_AUDIO_CHUNK_FRAMES * 2u];

    while (atomic_load_explicit(&ctx->stop, memory_order_acquire) == 0u) {
        uint32_t r = atomic_load_explicit(&ctx->read_pos, memory_order_relaxed);
        uint32_t w = atomic_load_explicit(&ctx->write_pos, memory_order_acquire);
        uint32_t avail = w - r;
        uint32_t copy_n = avail < ROME_AUDIO_CHUNK_FRAMES ? avail : ROME_AUDIO_CHUNK_FRAMES;

        for (uint32_t i = 0u; i < copy_n; ++i) {
            uint32_t slot = (r + i) & ROME_AUDIO_RING_MASK;
            chunk[i * 2u] = ctx->ring[slot * 2u];
            chunk[i * 2u + 1u] = ctx->ring[slot * 2u + 1u];
        }
        if (copy_n > 0u) {
            atomic_store_explicit(&ctx->read_pos, r + copy_n, memory_order_release);
        }
        if (copy_n < ROME_AUDIO_CHUNK_FRAMES) {
            memset(
                &chunk[copy_n * 2u],
                0,
                (size_t)(ROME_AUDIO_CHUNK_FRAMES - copy_n) * 2u * sizeof(float));
        }

        int err = 0;
        if (ctx->pa_write(ctx->pa, chunk, sizeof(chunk), &err) < 0) {
            rome_sleep_ms(2u);
        }
    }
    return NULL;
}

uint64_t rome_audio_open(uint32_t sample_rate) {
    uint32_t sr = sample_rate == 0u ? 48000u : sample_rate;
    void *dl = dlopen("libpulse-simple.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!dl) {
        return 0u;
    }

    rome_pa_new_fn pa_new = (rome_pa_new_fn)dlsym(dl, "pa_simple_new");
    rome_pa_write_fn pa_write = (rome_pa_write_fn)dlsym(dl, "pa_simple_write");
    rome_pa_free_fn pa_free = (rome_pa_free_fn)dlsym(dl, "pa_simple_free");
    if (!pa_new || !pa_write || !pa_free) {
        dlclose(dl);
        return 0u;
    }

    pa_sample_spec ss;
    ss.format = PA_SAMPLE_FLOAT32LE;
    ss.rate = sr;
    ss.channels = 2;

    pa_buffer_attr attr;
    attr.maxlength = (uint32_t)-1;
    attr.tlength = sr * 2u * (uint32_t)sizeof(float) / 25u; /* ~40 ms target latency */
    attr.prebuf = (uint32_t)-1;
    attr.minreq = (uint32_t)-1;
    attr.fragsize = (uint32_t)-1;

    int err = 0;
    pa_simple *pa = pa_new(NULL, "RomeEngine", PA_STREAM_PLAYBACK, NULL, "GameAudio", &ss, NULL, &attr, &err);
    if (!pa) {
        dlclose(dl);
        return 0u;
    }

    RomeAudioCtx *ctx = (RomeAudioCtx *)calloc(1u, sizeof(RomeAudioCtx));
    if (!ctx) {
        pa_free(pa);
        dlclose(dl);
        return 0u;
    }
    ctx->dl_handle = dl;
    ctx->pa = pa;
    ctx->pa_write = pa_write;
    ctx->pa_free = pa_free;
    ctx->sample_rate = sr;
    atomic_init(&ctx->stop, 0u);
    atomic_init(&ctx->write_pos, 0u);
    atomic_init(&ctx->read_pos, 0u);

    if (pthread_create(&ctx->thread, NULL, rome_audio_thread_main, ctx) != 0) {
        pa_free(pa);
        dlclose(dl);
        free(ctx);
        return 0u;
    }
    ctx->thread_started = 1;
    return (uint64_t)(uintptr_t)ctx;
}

void rome_audio_close(uint64_t handle) {
    if (handle == 0u) {
        return;
    }
    RomeAudioCtx *ctx = (RomeAudioCtx *)(uintptr_t)handle;
    atomic_store_explicit(&ctx->stop, 1u, memory_order_release);
    if (ctx->thread_started) {
        pthread_join(ctx->thread, NULL);
    }
    if (ctx->pa && ctx->pa_free) {
        ctx->pa_free(ctx->pa);
    }
    if (ctx->dl_handle) {
        dlclose(ctx->dl_handle);
    }
    free(ctx);
}

uint32_t rome_audio_is_live(uint64_t handle) {
    if (handle == 0u) {
        return 0u;
    }
    const RomeAudioCtx *ctx = (const RomeAudioCtx *)(uintptr_t)handle;
    return (ctx->thread_started && atomic_load_explicit(&ctx->stop, memory_order_acquire) == 0u) ? 1u : 0u;
}

uint32_t rome_audio_queued_frames(uint64_t handle) {
    if (handle == 0u) {
        return 0u;
    }
    const RomeAudioCtx *ctx = (const RomeAudioCtx *)(uintptr_t)handle;
    uint32_t w = atomic_load_explicit(&ctx->write_pos, memory_order_acquire);
    uint32_t r = atomic_load_explicit(&ctx->read_pos, memory_order_acquire);
    return w - r;
}

uint32_t rome_audio_write_f32(uint64_t handle, const float *interleaved_stereo, uint32_t frame_count) {
    if (handle == 0u || !interleaved_stereo || frame_count == 0u) {
        return 0u;
    }
    RomeAudioCtx *ctx = (RomeAudioCtx *)(uintptr_t)handle;
    uint32_t w = atomic_load_explicit(&ctx->write_pos, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&ctx->read_pos, memory_order_acquire);
    uint32_t used = w - r;
    if (used >= ROME_AUDIO_RING_FRAMES) {
        return 0u;
    }
    uint32_t space = ROME_AUDIO_RING_FRAMES - used;
    uint32_t n = frame_count < space ? frame_count : space;
    for (uint32_t i = 0u; i < n; ++i) {
        uint32_t slot = (w + i) & ROME_AUDIO_RING_MASK;
        ctx->ring[slot * 2u] = interleaved_stereo[i * 2u];
        ctx->ring[slot * 2u + 1u] = interleaved_stereo[i * 2u + 1u];
    }
    atomic_store_explicit(&ctx->write_pos, w + n, memory_order_release);
    return n;
}
