#include "fake_aaudio.h"

#include <windows.h>
#include <stdlib.h>
#include <string.h>

struct AAudioStreamBuilder {
    int32_t direction;
    int32_t performance_mode;
    int32_t sharing_mode;
    int32_t format;
    int32_t channels;
    int32_t rate;
};

struct AAudioStream {
    int id;
    int rec;
    int live;
    aaudio_stream_state_t state;
    int32_t rate;
    int32_t channels;
    aaudio_format_t format;
};

static CRITICAL_SECTION g_mu;
static LONG g_mu_init = 0;

static void ensure_mu(void) {
    if (InterlockedCompareExchange(&g_mu_init, 1, 0) == 0) {
        InitializeCriticalSection(&g_mu);
        InterlockedExchange(&g_mu_init, 2);
    }
    while (InterlockedCompareExchange(&g_mu_init, 2, 2) != 2) {
        Sleep(0);
    }
}

static FakeStreamRecord g_recs[FAKE_AAUDIO_MAX_RECORDS];
static AAudioStream *g_by_rec[FAKE_AAUDIO_MAX_RECORDS];
static int g_open_attempts;
static int g_open_count;
static int g_close_count;
static int g_start_count;
static int g_stop_count;
static int g_live_count;
static int g_max_live;
static int g_duplicate_open;
static int g_double_close;
static int g_rec_count;
static int g_next_id;
static int g_last_req_rate;
static int g_last_req_channels;
static int g_last_req_format;
static int32_t g_override_rate;
static int32_t g_override_channels;
static int32_t g_override_format;
static int g_fail_open_count;
static int g_fail_open_always;
static aaudio_result_t g_fail_open_code;
static aaudio_result_t g_fail_write_next;
static int32_t g_max_write_frames;
static int32_t g_fail_write_after_frames = -1;
static aaudio_result_t g_fail_write_after_code;
static int g_stall_write_next;

static void record_stream_locked(AAudioStream *s) {
    FakeStreamRecord *r = &g_recs[s->rec];
    r->id = s->id;
    r->live = s->live;
    r->state = s->state;
    r->rate = s->rate;
    r->channels = s->channels;
    r->format = s->format;
}

extern "C" {

void fake_aaudio_reset(void) {
    ensure_mu();
    EnterCriticalSection(&g_mu);
    memset(g_recs, 0, sizeof(g_recs));
    memset(g_by_rec, 0, sizeof(g_by_rec));
    g_open_attempts = g_open_count = g_close_count = g_start_count = g_stop_count = 0;
    g_live_count = g_max_live = g_duplicate_open = g_double_close = 0;
    g_rec_count = 0;
    g_next_id = 1;
    g_last_req_rate = g_last_req_channels = g_last_req_format = 0;
    g_override_rate = g_override_channels = g_override_format = 0;
    g_fail_open_count = g_fail_open_always = 0;
    g_fail_open_code = AAUDIO_ERROR_UNAVAILABLE;
    g_fail_write_next = 0;
    g_max_write_frames = 0;
    g_fail_write_after_frames = -1;
    g_fail_write_after_code = AAUDIO_OK;
    g_stall_write_next = 0;
    LeaveCriticalSection(&g_mu);
}

void fake_aaudio_set_actual_format(int32_t rate, int32_t channels, int32_t format) {
    ensure_mu();
    EnterCriticalSection(&g_mu);
    g_override_rate = rate;
    g_override_channels = channels;
    g_override_format = format;
    LeaveCriticalSection(&g_mu);
}

void fake_aaudio_fail_opens(int count, aaudio_result_t code) {
    ensure_mu();
    EnterCriticalSection(&g_mu);
    g_fail_open_always = count < 0 ? 1 : 0;
    g_fail_open_count = count > 0 ? count : 0;
    g_fail_open_code = code;
    LeaveCriticalSection(&g_mu);
}

void fake_aaudio_fail_next_write(aaudio_result_t code) {
    ensure_mu();
    EnterCriticalSection(&g_mu);
    g_fail_write_next = code;
    LeaveCriticalSection(&g_mu);
}

void fake_aaudio_set_max_write_frames(int32_t max_frames) {
    ensure_mu();
    EnterCriticalSection(&g_mu);
    g_max_write_frames = max_frames > 0 ? max_frames : 0;
    LeaveCriticalSection(&g_mu);
}

void fake_aaudio_fail_write_after_frames(int32_t frames, aaudio_result_t code) {
    ensure_mu();
    EnterCriticalSection(&g_mu);
    g_fail_write_after_frames = frames >= 0 ? frames : -1;
    g_fail_write_after_code = code;
    LeaveCriticalSection(&g_mu);
}

void fake_aaudio_stall_next_write(void) {
    ensure_mu();
    EnterCriticalSection(&g_mu);
    g_stall_write_next = 1;
    LeaveCriticalSection(&g_mu);
}

void fake_aaudio_disconnect_current(void) {
    ensure_mu();
    EnterCriticalSection(&g_mu);
    /* Only records with live state still attached to a stream are reachable
     * through the live array; iterate records and mark live states. */
    for (int i = 0; i < g_rec_count; i++) {
        if (g_recs[i].live) {
            g_recs[i].state = AAUDIO_STREAM_STATE_DISCONNECTED;
            if (g_by_rec[i]) g_by_rec[i]->state = AAUDIO_STREAM_STATE_DISCONNECTED;
        }
    }
    LeaveCriticalSection(&g_mu);
}

void fake_aaudio_snapshot(FakeAAudioSnapshot *out) {
    if (!out) return;
    ensure_mu();
    EnterCriticalSection(&g_mu);
    out->open_attempts = g_open_attempts;
    out->open_count = g_open_count;
    out->close_count = g_close_count;
    out->start_count = g_start_count;
    out->stop_count = g_stop_count;
    out->live_count = g_live_count;
    out->max_live = g_max_live;
    out->duplicate_open = g_duplicate_open;
    out->double_close = g_double_close;
    out->last_requested_rate = g_last_req_rate;
    out->last_requested_channels = g_last_req_channels;
    out->last_requested_format = g_last_req_format;
    out->record_count = g_rec_count;
    memcpy(out->recs, g_recs, sizeof(g_recs));
    LeaveCriticalSection(&g_mu);
}

aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder **builder) {
    if (!builder) return AAUDIO_ERROR_NULL;
    AAudioStreamBuilder *b = (AAudioStreamBuilder *)calloc(1, sizeof(*b));
    if (!b) return AAUDIO_ERROR_NO_MEMORY;
    *builder = b;
    return AAUDIO_OK;
}

void AAudioStreamBuilder_delete(AAudioStreamBuilder *builder) {
    free(builder);
}

void AAudioStreamBuilder_setDirection(AAudioStreamBuilder *b, aaudio_direction_t direction) {
    if (b) b->direction = direction;
}

void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder *b, aaudio_performance_mode_t mode) {
    if (b) b->performance_mode = mode;
}

void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder *b, aaudio_sharing_mode_t mode) {
    if (b) b->sharing_mode = mode;
}

void AAudioStreamBuilder_setFormat(AAudioStreamBuilder *b, aaudio_format_t format) {
    if (b) b->format = format;
}

void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder *b, int32_t channelCount) {
    if (b) b->channels = channelCount;
}

void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder *b, int32_t sampleRate) {
    if (b) b->rate = sampleRate;
}

aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder *b, AAudioStream **stream) {
    if (!b || !stream) return AAUDIO_ERROR_NULL;
    *stream = NULL;
    ensure_mu();
    EnterCriticalSection(&g_mu);
    g_last_req_rate = b->rate;
    g_last_req_channels = b->channels;
    g_last_req_format = b->format;
    g_open_attempts++;
    if (g_fail_open_always || g_fail_open_count > 0) {
        if (g_fail_open_count > 0) g_fail_open_count--;
        aaudio_result_t err = g_fail_open_code;
        LeaveCriticalSection(&g_mu);
        return err;
    }
    AAudioStream *s = (AAudioStream *)calloc(1, sizeof(*s));
    if (!s) {
        LeaveCriticalSection(&g_mu);
        return AAUDIO_ERROR_NO_MEMORY;
    }
    s->id = g_next_id++;
    s->live = 1;
    s->state = AAUDIO_STREAM_STATE_OPEN;
    s->rate = g_override_rate ? g_override_rate : (b->rate ? b->rate : 48000);
    s->channels = g_override_channels ? g_override_channels : (b->channels ? b->channels : 2);
    s->format = g_override_format ? g_override_format
                                  : (b->format ? b->format : AAUDIO_FORMAT_PCM_I16);
    if (g_live_count > 0) g_duplicate_open++;
    if (g_rec_count < FAKE_AAUDIO_MAX_RECORDS) {
        s->rec = g_rec_count++;
    } else {
        s->rec = FAKE_AAUDIO_MAX_RECORDS - 1;
    }
    g_by_rec[s->rec] = s;
    g_recs[s->rec].id = s->id;
    g_recs[s->rec].live = 1;
    g_recs[s->rec].state = s->state;
    g_recs[s->rec].rate = s->rate;
    g_recs[s->rec].channels = s->channels;
    g_recs[s->rec].format = s->format;
    g_open_count++;
    g_live_count++;
    if (g_live_count > g_max_live) g_max_live = g_live_count;
    LeaveCriticalSection(&g_mu);
    *stream = s;
    return AAUDIO_OK;
}

aaudio_result_t AAudioStream_requestStart(AAudioStream *s) {
    if (!s) return AAUDIO_ERROR_NULL;
    ensure_mu();
    EnterCriticalSection(&g_mu);
    if (s->live) {
        s->state = AAUDIO_STREAM_STATE_STARTED;
        g_start_count++;
        record_stream_locked(s);
    }
    LeaveCriticalSection(&g_mu);
    return AAUDIO_OK;
}

aaudio_result_t AAudioStream_requestStop(AAudioStream *s) {
    if (!s) return AAUDIO_ERROR_NULL;
    ensure_mu();
    EnterCriticalSection(&g_mu);
    if (s->live && s->state != AAUDIO_STREAM_STATE_CLOSED) {
        s->state = AAUDIO_STREAM_STATE_STOPPED;
        g_stop_count++;
        record_stream_locked(s);
    }
    LeaveCriticalSection(&g_mu);
    return AAUDIO_OK;
}

aaudio_result_t AAudioStream_close(AAudioStream *s) {
    if (!s) return AAUDIO_ERROR_NULL;
    ensure_mu();
    EnterCriticalSection(&g_mu);
    if (!s->live) g_double_close++;
    else {
        s->live = 0;
        s->state = AAUDIO_STREAM_STATE_CLOSED;
        g_close_count++;
        if (g_live_count > 0) g_live_count--;
        else g_double_close++;
        record_stream_locked(s);
        if (s->rec >= 0 && s->rec < FAKE_AAUDIO_MAX_RECORDS) g_by_rec[s->rec] = NULL;
    }
    LeaveCriticalSection(&g_mu);
    free(s);
    return AAUDIO_OK;
}

aaudio_result_t AAudioStream_write(AAudioStream *s, const void *buffer, int32_t numFrames,
                                   int64_t timeoutNanoseconds) {
    (void)timeoutNanoseconds;
    if (!s || !buffer || numFrames < 0) return AAUDIO_ERROR_ILLEGAL_ARGUMENT;
    ensure_mu();
    EnterCriticalSection(&g_mu);
    if (!s->live) {
        LeaveCriticalSection(&g_mu);
        return AAUDIO_ERROR_INVALID_HANDLE;
    }
    if (s->state != AAUDIO_STREAM_STATE_STARTED) {
        LeaveCriticalSection(&g_mu);
        return AAUDIO_ERROR_INVALID_STATE;
    }
    if (g_fail_write_next != 0) {
        aaudio_result_t code = g_fail_write_next;
        g_fail_write_next = 0;
        if (code == AAUDIO_ERROR_DISCONNECTED || code == AAUDIO_ERROR_INVALID_STATE) {
            s->state = AAUDIO_STREAM_STATE_DISCONNECTED;
            record_stream_locked(s);
        }
        LeaveCriticalSection(&g_mu);
        return code;
    }
    if (g_stall_write_next) {
        g_stall_write_next = 0;
        LeaveCriticalSection(&g_mu);
        return 0;
    }
    if (g_fail_write_after_frames == 0) {
        aaudio_result_t code = g_fail_write_after_code;
        g_fail_write_after_frames = -1;
        if (code == AAUDIO_ERROR_DISCONNECTED || code == AAUDIO_ERROR_INVALID_STATE) {
            s->state = AAUDIO_STREAM_STATE_DISCONNECTED;
            record_stream_locked(s);
        }
        LeaveCriticalSection(&g_mu);
        return code;
    }
    if (numFrames == 0) {
        LeaveCriticalSection(&g_mu);
        return 0;
    }
    int32_t n = numFrames;
    if (g_max_write_frames > 0 && n > g_max_write_frames) n = g_max_write_frames;
    if (g_fail_write_after_frames > 0 && n > g_fail_write_after_frames) {
        n = g_fail_write_after_frames;
    }
    if (n <= 0) {
        LeaveCriticalSection(&g_mu);
        return 0;
    }
    if (g_fail_write_after_frames > 0) {
        g_fail_write_after_frames -= n;
    }
    if (s->channels < 1) s->channels = 1;
    const int16_t *pcm = (const int16_t *)buffer;
    FakeStreamRecord *r = &g_recs[s->rec];
    int frame_nonzero = 0;
    for (int32_t f = 0; f < n; f++) {
        int nz = 0;
        for (int32_t ch = 0; ch < s->channels; ch++) {
            int16_t v = pcm[f * s->channels + ch];
            if (v != 0) nz = 1;
            r->sample_sum += (uint64_t)(uint16_t)v;
            float a = (float)(v < 0 ? -(int)v : (int)v) / 32768.0f;
            if (a > r->peak) r->peak = a;
        }
        if (nz) frame_nonzero++;
    }
    r->frames += (uint64_t)n;
    r->nonzero_frames += (uint64_t)frame_nonzero;
    LeaveCriticalSection(&g_mu);
    return n;
}

aaudio_stream_state_t AAudioStream_getState(AAudioStream *s) {
    if (!s) return AAUDIO_STREAM_STATE_UNKNOWN;
    ensure_mu();
    EnterCriticalSection(&g_mu);
    aaudio_stream_state_t st = s->live ? s->state : AAUDIO_STREAM_STATE_CLOSED;
    LeaveCriticalSection(&g_mu);
    return st;
}

int32_t AAudioStream_getSampleRate(AAudioStream *s) {
    return s ? s->rate : 0;
}

int32_t AAudioStream_getChannelCount(AAudioStream *s) {
    return s ? s->channels : 0;
}

aaudio_format_t AAudioStream_getFormat(AAudioStream *s) {
    return s ? s->format : AAUDIO_FORMAT_UNSPECIFIED;
}

}
