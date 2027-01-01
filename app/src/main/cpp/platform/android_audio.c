#include "android_audio.h"

#include <aaudio/AAudio.h>

#include <stdlib.h>
#include <string.h>
#include <time.h>

struct AndroidAudio {
    AAudioStream *stream;
    uint32_t sample_rate;
    int channels;
    int closed;
};

const char *android_audio_strerror(int code) {
    switch (code) {
        case ANDROID_AUDIO_OK: return "OK";
        case ANDROID_AUDIO_ERR_INVALID_ARG: return "invalid argument";
        case ANDROID_AUDIO_ERR_STATE: return "invalid state";
        case ANDROID_AUDIO_ERR_OPEN: return "failed to open audio stream";
        case ANDROID_AUDIO_ERR_WRITE: return "audio write failed";
        case ANDROID_AUDIO_ERR_TIMEOUT: return "timeout";
        case ANDROID_AUDIO_ERR_CLOSED: return "stream closed/disconnected";
        case ANDROID_AUDIO_ERR_UNSUPPORTED: return "unsupported";
        case ANDROID_AUDIO_ERR_INTERNAL: return "internal error";
        default: return "unknown error";
    }
}

static int add_ms(struct timespec *t, int ms) {
    t->tv_sec += ms / 1000;
    t->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (t->tv_nsec >= 1000000000L) {
        t->tv_sec += t->tv_nsec / 1000000000L;
        t->tv_nsec %= 1000000000L;
    }
    return 0;
}

static long remaining_ns(const struct timespec *deadline) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long sec = deadline->tv_sec - now.tv_sec;
    long nsec = deadline->tv_nsec - now.tv_nsec;
    long total = sec * 1000000000L + nsec;
    return total;
}

static int state_usable(aaudio_stream_state_t st) {
    return st == AAUDIO_STREAM_STATE_STARTING || st == AAUDIO_STREAM_STATE_STARTED;
}

int android_audio_is_active(const AndroidAudio *a) {
    if (!a || a->closed || !a->stream) return 0;
    return state_usable(AAudioStream_getState(a->stream));
}

int android_audio_get_config(const AndroidAudio *a, uint32_t *sample_rate, int *channels) {
    if (!a || a->closed || !a->stream) return ANDROID_AUDIO_ERR_CLOSED;
    if (sample_rate) *sample_rate = (uint32_t)AAudioStream_getSampleRate(a->stream);
    if (channels) *channels = (int)AAudioStream_getChannelCount(a->stream);
    return ANDROID_AUDIO_OK;
}

int android_audio_open(AndroidAudio **out, const android_audio_config_t *cfg) {
    if (!out || !cfg) return ANDROID_AUDIO_ERR_INVALID_ARG;
    if (cfg->channels != 1 && cfg->channels != 2) return ANDROID_AUDIO_ERR_INVALID_ARG;
    if (cfg->sample_rate == 0 || cfg->sample_rate > 192000) return ANDROID_AUDIO_ERR_INVALID_ARG;

    AndroidAudio *a = (AndroidAudio *)calloc(1, sizeof(*a));
    if (!a) return ANDROID_AUDIO_ERR_INTERNAL;
    a->sample_rate = cfg->sample_rate;
    a->channels = cfg->channels;

    AAudioStreamBuilder *builder = NULL;
    aaudio_result_t r = AAudio_createStreamBuilder(&builder);
    if (r != AAUDIO_OK || !builder) {
        free(a);
        return ANDROID_AUDIO_ERR_OPEN;
    }

    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(builder, cfg->channels);
    AAudioStreamBuilder_setSampleRate(builder, (int32_t)cfg->sample_rate);

    AAudioStream *stream = NULL;
    r = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (r != AAUDIO_OK || !stream) {
        free(a);
        return ANDROID_AUDIO_ERR_OPEN;
    }

    /* The mixer always feeds 48 kHz stereo S16. Reject a stream that the
       device opened with a different format/rate instead of playing at the
       wrong speed or mixing channel layouts. */
    if (AAudioStream_getSampleRate(stream) != (int32_t)cfg->sample_rate ||
        AAudioStream_getChannelCount(stream) != (int)cfg->channels ||
        AAudioStream_getFormat(stream) != AAUDIO_FORMAT_PCM_I16) {
        AAudioStream_close(stream);
        free(a);
        return ANDROID_AUDIO_ERR_UNSUPPORTED;
    }

    a->stream = stream;

    r = AAudioStream_requestStart(stream);
    if (r != AAUDIO_OK) {
        AAudioStream_close(stream);
        a->stream = NULL;
        free(a);
        return ANDROID_AUDIO_ERR_OPEN;
    }
    if (!state_usable(AAudioStream_getState(stream))) {
        AAudioStream_close(stream);
        a->stream = NULL;
        free(a);
        return ANDROID_AUDIO_ERR_STATE;
    }

    *out = a;
    return ANDROID_AUDIO_OK;
}

static int write_error_result(AndroidAudio *a, aaudio_result_t wr, size_t total) {
    if (wr == AAUDIO_ERROR_WOULD_BLOCK) {
        return (int)total;
    }
    if (wr == AAUDIO_ERROR_TIMEOUT) {
        return (int)total;
    }
    if (wr == AAUDIO_ERROR_DISCONNECTED || wr == AAUDIO_ERROR_INVALID_STATE ||
        wr == AAUDIO_ERROR_INVALID_HANDLE) {
        a->closed = 1;
        return total > 0 ? (int)total : ANDROID_AUDIO_ERR_CLOSED;
    }
    if (!state_usable(AAudioStream_getState(a->stream))) {
        a->closed = 1;
        return total > 0 ? (int)total : ANDROID_AUDIO_ERR_CLOSED;
    }
    return total > 0 ? (int)total : ANDROID_AUDIO_ERR_WRITE;
}

int android_audio_write(AndroidAudio *a, const int16_t *pcm, size_t frames, int timeout_ms) {
    if (!a || (frames > 0 && !pcm)) return ANDROID_AUDIO_ERR_INVALID_ARG;
    if (timeout_ms < 0) return ANDROID_AUDIO_ERR_INVALID_ARG;
    if (a->closed || !a->stream) return ANDROID_AUDIO_ERR_CLOSED;
    if (!state_usable(AAudioStream_getState(a->stream))) {
        a->closed = 1;
        return ANDROID_AUDIO_ERR_CLOSED;
    }
    if (frames == 0) return 0;

    size_t total = 0;
    struct timespec deadline;
    int has_deadline = (timeout_ms > 0);
    if (has_deadline) {
        clock_gettime(CLOCK_MONOTONIC, &deadline);
        add_ms(&deadline, timeout_ms);
    }

    while (total < frames) {
        if (!state_usable(AAudioStream_getState(a->stream))) {
            a->closed = 1;
            return total > 0 ? (int)total : ANDROID_AUDIO_ERR_CLOSED;
        }
        size_t remaining = frames - total;

        int64_t to_nanos = 0;
        if (has_deadline) {
            long rn = remaining_ns(&deadline);
            if (rn <= 0) {
                /* timeout: report partial progress (possibly 0) */
                return (int)total;
            }
            to_nanos = (int64_t)rn;
        }

        /* cap a single native write to a reasonable burst */
        int32_t chunk = (int32_t)remaining;
        if (chunk > 4096) chunk = 4096;

        aaudio_result_t wr = AAudioStream_write(a->stream,
                pcm + total * (size_t)a->channels,
                chunk, to_nanos);

        if (wr > 0) {
            total += (size_t)wr;
        } else if (wr == 0) {
            /* no progress: let the owner retry/sleep instead of spinning */
            return (int)total;
        } else {
            return write_error_result(a, wr, total);
        }
    }

    return (int)total;
}

int android_audio_close(AndroidAudio *a) {
    if (!a) return ANDROID_AUDIO_OK;
    if (a->stream) {
        AAudioStream_requestStop(a->stream);
        AAudioStream_close(a->stream);
        a->stream = NULL;
    }
    a->closed = 1;
    free(a);
    return ANDROID_AUDIO_OK;
}