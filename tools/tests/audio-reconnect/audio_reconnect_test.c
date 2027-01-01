/* Host test for the AAudio reconnect fix.
 * Compiles the real overlay android_audio.c + pk_audio.c against a fake
 * AAudio/lib and synthetic nonzero PCM (440 Hz sine). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <windows.h>

#include "android_audio.h"
#include "pk_audio.h"
#include "pk_iostore.h"
#include "fake_aaudio.h"

static int g_failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); g_failures++; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

static uint64_t now_ms(void) {
    return (uint64_t)GetTickCount64();
}

static void sleep_ms(unsigned ms) {
    Sleep(ms);
}

static int wait_snapshot(int (*pred)(const FakeAAudioSnapshot *, void *), void *ctx, unsigned timeout_ms) {
    uint64_t t0 = now_ms();
    for (;;) {
        FakeAAudioSnapshot s;
        fake_aaudio_snapshot(&s);
        if (pred(&s, ctx)) return 1;
        if (now_ms() - t0 >= timeout_ms) return 0;
        sleep_ms(2);
    }
}

static int wait_record_frames(int rec, uint64_t min_frames, unsigned timeout_ms) {
    uint64_t t0 = now_ms();
    for (;;) {
        FakeAAudioSnapshot s;
        fake_aaudio_snapshot(&s);
        if (rec >= 0 && rec < s.record_count && s.recs[rec].frames >= min_frames) return 1;
        if (now_ms() - t0 >= timeout_ms) return 0;
        sleep_ms(2);
    }
}

typedef struct {
    int min_opens;
    int min_rec;
    uint64_t min_nonzero;
    int want_live;
} WaitCtx;

static int pred_ready(const FakeAAudioSnapshot *s, void *p) {
    WaitCtx *w = (WaitCtx *)p;
    if (s->open_count < w->min_opens) return 0;
    if (w->want_live >= 0 && s->live_count != w->want_live) return 0;
    if (w->min_rec > 0) {
        int i = w->min_rec - 1;
        if (s->record_count <= i) return 0;
        if (s->recs[i].nonzero_frames < w->min_nonzero) return 0;
    }
    return 1;
}

static int pred_opens(const FakeAAudioSnapshot *s, void *p) {
    int min_opens = *(int *)p;
    return s->open_count >= min_opens;
}

static void fill_pcm(int16_t *p, int frames, int channels) {
    for (int i = 0; i < frames; i++) {
        int16_t v = (int16_t)((i & 1) ? 4410 : -4410);
        for (int ch = 0; ch < channels; ch++) p[i * channels + ch] = v;
    }
}

static void test_wrapper_config_and_write(void) {
    printf("== wrapper: config validation + write/disconnect ==\n");
    android_audio_config_t cfg;
    cfg.sample_rate = 48000;
    cfg.channels = 2;

    fake_aaudio_reset();
    fake_aaudio_set_actual_format(44100, 2, AAUDIO_FORMAT_PCM_I16);
    AndroidAudio *h = NULL;
    CHECK(android_audio_open(&h, &cfg) == ANDROID_AUDIO_ERR_UNSUPPORTED,
          "open rejects 44100 Hz actual rate");
    CHECK(h == NULL, "rejected handle is NULL");
    FakeAAudioSnapshot s;
    fake_aaudio_snapshot(&s);
    CHECK(s.live_count == 0 && s.close_count == 1, "mismatched stream closed");

    fake_aaudio_reset();
    fake_aaudio_set_actual_format(48000, 1, AAUDIO_FORMAT_PCM_I16);
    CHECK(android_audio_open(&h, &cfg) == ANDROID_AUDIO_ERR_UNSUPPORTED,
          "open rejects mono actual channels");

    fake_aaudio_reset();
    fake_aaudio_set_actual_format(48000, 2, AAUDIO_FORMAT_PCM_FLOAT);
    CHECK(android_audio_open(&h, &cfg) == ANDROID_AUDIO_ERR_UNSUPPORTED,
          "open rejects non-I16 actual format");

    fake_aaudio_reset();
    CHECK(android_audio_open(&h, &cfg) == ANDROID_AUDIO_OK && h != NULL,
          "open valid 48000/2 PCM_I16");
    uint32_t rate = 0;
    int ch = 0;
    CHECK(android_audio_get_config(h, &rate, &ch) == ANDROID_AUDIO_OK && rate == 48000 && ch == 2,
          "actual config is 48000/2");
    CHECK(android_audio_is_active(h) == 1, "fresh stream is active");

    int16_t pcm[256 * 2];
    fill_pcm(pcm, 256, 2);
    int n = android_audio_write(h, pcm, 256, 50);
    CHECK(n == 256, "write 256 frames with nonzero PCM");
    fake_aaudio_snapshot(&s);
    CHECK(s.record_count == 1 && s.recs[0].frames == 256 &&
          s.recs[0].nonzero_frames == 256 && s.recs[0].peak > 0.01f,
          "captured nonzero PCM peak");

    fake_aaudio_fail_next_write(AAUDIO_ERROR_DISCONNECTED);
    n = android_audio_write(h, pcm, 64, 50);
    CHECK(n == ANDROID_AUDIO_ERR_CLOSED, "DISCONNECTED maps to -6");
    CHECK(android_audio_is_active(h) == 0, "disconnected handle inactive");
    CHECK(android_audio_write(h, pcm, 64, 50) == ANDROID_AUDIO_ERR_CLOSED,
          "closed handle keeps returning -6");
    android_audio_close(h);
    fake_aaudio_snapshot(&s);
    CHECK(s.live_count == 0 && s.double_close == 0, "close frees live stream once");

    fake_aaudio_reset();
    h = NULL;
    CHECK(android_audio_open(&h, &cfg) == ANDROID_AUDIO_OK && h != NULL,
          "reopen after close succeeds");
    CHECK(android_audio_write(h, pcm, 128, 50) == 128, "nonzero PCM after reopen");
    fake_aaudio_disconnect_current();
    CHECK(android_audio_is_active(h) == 0, "external DISCONNECTED state detected");
    CHECK(android_audio_write(h, pcm, 64, 50) == ANDROID_AUDIO_ERR_CLOSED,
          "inactive state maps to -6 before write");
    android_audio_close(h);
}

static void test_wrapper_partial_write(void) {
    printf("== wrapper: partial writes / zero progress ==\n");
    android_audio_config_t cfg;
    cfg.sample_rate = 48000;
    cfg.channels = 2;
    int16_t pcm[512 * 2];
    uint64_t expected_sum = 0;
    uint64_t sum256 = 0;
    for (int i = 0; i < 512 * 2; i++) {
        pcm[i] = (int16_t)(i + 1);
        expected_sum += (uint64_t)(uint16_t)pcm[i];
        if (i < 256 * 2) sum256 += (uint64_t)(uint16_t)pcm[i];
    }

    fake_aaudio_reset();
    AndroidAudio *h = NULL;
    CHECK(android_audio_open(&h, &cfg) == ANDROID_AUDIO_OK && h != NULL,
          "partial: open valid");
    FakeAAudioSnapshot s;
    fake_aaudio_set_max_write_frames(100);
    CHECK(android_audio_write(h, pcm, 512, 50) == 512,
          "partial: 100-frame cap loops to all 512 frames");
    fake_aaudio_snapshot(&s);
    CHECK(s.recs[0].frames == 512 && s.recs[0].sample_sum == expected_sum,
          "partial: frame count and sample order preserved");

    /* Partial progress then WOULD_BLOCK: positive partial return, handle stays usable. */
    fake_aaudio_fail_write_after_frames(50, AAUDIO_ERROR_WOULD_BLOCK);
    int n = android_audio_write(h, pcm, 256, 50);
    CHECK(n == 50, "partial: WOULD_BLOCK after 50 returns 50");
    CHECK(android_audio_is_active(h) == 1, "partial: WOULD_BLOCK keeps stream active");
    CHECK(android_audio_write(h, pcm + 50 * 2, 256 - 50, 50) == 256 - 50,
          "partial: remainder after WOULD_BLOCK completes");
    fake_aaudio_snapshot(&s);
    CHECK(s.recs[0].frames == 512 + 256 && s.recs[0].sample_sum == expected_sum + sum256,
          "partial: WOULD_BLOCK continuation keeps exact order");

    /* Partial progress then TIMEOUT: same partial semantics, no close. */
    fake_aaudio_fail_write_after_frames(40, AAUDIO_ERROR_TIMEOUT);
    n = android_audio_write(h, pcm, 256, 50);
    CHECK(n == 40, "partial: TIMEOUT after 40 returns 40");
    CHECK(android_audio_is_active(h) == 1, "partial: TIMEOUT keeps stream active");
    CHECK(android_audio_write(h, pcm + 40 * 2, 256 - 40, 50) == 256 - 40,
          "partial: remainder after TIMEOUT completes");

    /* Zero-progress AAudio write: wrapper returns 0 without closing. */
    fake_aaudio_stall_next_write();
    CHECK(android_audio_write(h, pcm, 64, 50) == 0, "partial: zero progress returns 0");
    CHECK(android_audio_is_active(h) == 1, "partial: zero progress keeps stream active");
    CHECK(android_audio_write(h, pcm, 64, 50) == 64, "partial: retry after zero progress writes 64");

    /* Disconnect after partial progress: returns partial count, marks handle closed. */
    fake_aaudio_fail_write_after_frames(30, AAUDIO_ERROR_DISCONNECTED);
    n = android_audio_write(h, pcm, 256, 50);
    CHECK(n == 30, "partial: DISCONNECTED after 30 returns 30");
    CHECK(android_audio_is_active(h) == 0, "partial: DISCONNECTED after partial marks handle inactive");
    CHECK(android_audio_write(h, pcm, 64, 50) == ANDROID_AUDIO_ERR_CLOSED,
          "partial: subsequent write after disconnect returns -6");
    android_audio_close(h);
}

static void test_pk_audio_reconnect_chain(void) {
    printf("== pk_audio: disconnect -> backoff reopen -> nonzero PCM ==\n");
    PkIoStore ios;
    memset(&ios, 0, sizeof(ios));
    fake_aaudio_reset();
    CHECK(pk_audio_init(&ios) == 0, "pk_audio_init opens stream");
    FakeAAudioSnapshot s;
    fake_aaudio_snapshot(&s);
    CHECK(s.open_count == 1 && s.live_count == 1 && s.max_live == 1 &&
          s.last_requested_rate == 48000 && s.last_requested_channels == 2 &&
          s.last_requested_format == AAUDIO_FORMAT_PCM_I16,
          "init uses 48000/2/PCM_I16, one live stream");

    int voice = pk_audio_play("test.uasset", 1.0f, 1);
    CHECK(voice > 0, "voice planned");
    WaitCtx w;
    w.min_opens = 1; w.min_rec = 1; w.min_nonzero = 1024; w.want_live = 1;
    CHECK(wait_snapshot(pred_ready, &w, 3000), "real mixer produced nonzero PCM");
    fake_aaudio_snapshot(&s);
    float peak_before = s.recs[0].peak;
    CHECK(peak_before > 0.2f && peak_before < 0.3f, "peak amplitude ~0.25 before reconnect");

    /* 0) Partial wrapper return (WOULD_BLOCK after 300 frames) must keep the
     * pending grain and continue without reopening or losing output. */
    uint64_t frames_before_partial = s.recs[0].frames;
    fake_aaudio_fail_write_after_frames(300, AAUDIO_ERROR_WOULD_BLOCK);
    CHECK(wait_record_frames(0, frames_before_partial + 1024, 3000),
          "partial: mixer continues nonzero PCM after partial return");
    fake_aaudio_snapshot(&s);
    CHECK(s.open_count == 1 && s.live_count == 1 && s.duplicate_open == 0 &&
          s.double_close == 0 && s.recs[0].frames >= frames_before_partial + 1024 &&
          s.recs[0].peak > 0.2f,
          "partial: pending grain kept and no reopen");
    fake_aaudio_fail_write_after_frames(-1, AAUDIO_OK);
    fake_aaudio_set_max_write_frames(0);

    /* 1) Route change: AAudio write returns DISCONNECTED. */
    fake_aaudio_fail_next_write(AAUDIO_ERROR_DISCONNECTED);
    w.min_opens = 2; w.min_rec = 2; w.min_nonzero = 2048; w.want_live = 1;
    CHECK(wait_snapshot(pred_ready, &w, 4000), "reopens and resumes nonzero PCM");
    fake_aaudio_snapshot(&s);
    CHECK(s.open_count == 2 && s.close_count == 1 && s.max_live == 1 &&
          s.duplicate_open == 0 && s.double_close == 0,
          "old stream closed before single new stream");
    CHECK(s.recs[0].live == 0 && s.recs[1].live == 1, "record 0 closed, record 1 live");
    float peak_after = s.recs[1].peak;
    CHECK(peak_after > 0.2f && fabs((double)peak_after - (double)peak_before) < 0.05,
          "volume unchanged across reconnect");
    CHECK(pk_audio_is_playing(voice) != 0 && pk_audio_time(voice) >= 0.0f,
          "looping voice still playing after reconnect");

    /* 2) Invalid state (pre-write state check path). */
    fake_aaudio_disconnect_current();
    w.min_opens = 3; w.min_rec = 3; w.min_nonzero = 1024; w.want_live = 1;
    CHECK(wait_snapshot(pred_ready, &w, 4000), "reopens after externally invalid state");
    fake_aaudio_snapshot(&s);
    CHECK(s.open_count == 3 && s.close_count == 2 && s.max_live == 1 &&
          s.duplicate_open == 0 && s.double_close == 0,
          "no duplicate output after state-triggered reconnect");

    /* 3) Pause during disconnect/reconnect. */
    pk_audio_pause(1);
    fake_aaudio_fail_next_write(AAUDIO_ERROR_DISCONNECTED);
    /* While paused the mixer may emit silence, so only require the new live
     * stream/record here; nonzero PCM is checked after unpause below. */
    w.min_opens = 4; w.min_rec = 4; w.min_nonzero = 0; w.want_live = 1;
    CHECK(wait_snapshot(pred_ready, &w, 4000), "reconnects while paused");
    pk_audio_pause(0);
    w.min_opens = 4; w.min_rec = 4; w.min_nonzero = 1024; w.want_live = 1;
    CHECK(wait_snapshot(pred_ready, &w, 4000), "nonzero PCM resumes after unpause");
    fake_aaudio_snapshot(&s);
    CHECK(s.max_live == 1 && s.duplicate_open == 0 && s.double_close == 0,
          "single output across pause reconnect");

    pk_audio_shutdown();
    fake_aaudio_snapshot(&s);
    CHECK(s.live_count == 0 && s.double_close == 0, "shutdown closes live stream once");
    int opens_at_shutdown = s.open_count;
    pk_audio_shutdown();
    sleep_ms(50);
    fake_aaudio_snapshot(&s);
    CHECK(s.open_count == opens_at_shutdown && s.live_count == 0,
          "shutdown idempotent, no later reopen");
    CHECK(pk_audio_play("test.uasset", 1.0f, 0) < 0, "play after shutdown rejected");
}

static void test_retry_backoff_and_shutdown_mid_retry(void) {
    printf("== pk_audio: repeated failure backoff, no busy loop, shutdown ==\n");
    PkIoStore ios;
    memset(&ios, 0, sizeof(ios));
    fake_aaudio_reset();
    CHECK(pk_audio_init(&ios) == 0, "init for retry scenario");
    int voice = pk_audio_play("test.uasset", 1.0f, 1);
    CHECK(voice > 0, "voice planned for retry scenario");
    WaitCtx w;
    w.min_opens = 1; w.min_rec = 1; w.min_nonzero = 1024; w.want_live = 1;
    CHECK(wait_snapshot(pred_ready, &w, 3000), "PCM flowing before failures");

    fake_aaudio_fail_opens(2, AAUDIO_ERROR_UNAVAILABLE);
    uint64_t t0 = now_ms();
    fake_aaudio_fail_next_write(AAUDIO_ERROR_DISCONNECTED);
    w.min_opens = 2; w.min_rec = 2; w.min_nonzero = 1024; w.want_live = 1;
    int got = wait_snapshot(pred_ready, &w, 6000);
    FakeAAudioSnapshot s;
    fake_aaudio_snapshot(&s);
    if (!got) {
        printf("INFO: timeout attempts=%d opens=%d rec_count=%d live=%d max_live=%d\n",
               s.open_attempts, s.open_count, s.record_count, s.live_count, s.max_live);
        if (s.record_count > 0) {
            int i = s.record_count - 1;
            printf("INFO: last rec live=%d state=%d frames=%u nz=%u\n",
                   s.recs[i].live, (int)s.recs[i].state,
                   (unsigned)s.recs[i].frames, (unsigned)s.recs[i].nonzero_frames);
        }
    }
    CHECK(got, "recovers after 2 failed opens");
    uint64_t elapsed = now_ms() - t0;
    CHECK(s.open_attempts == 4 && s.open_count == 2 && s.max_live == 1 &&
          s.duplicate_open == 0 && s.double_close == 0,
          "2 failed attempts + 1 successful reopen, one live output");
    CHECK(elapsed >= 250, "backoff delay observed (not busy loop)");
    int last = s.record_count - 1;
    CHECK(last >= 1 && s.recs[last].peak > 0.2f && s.recs[last].nonzero_frames >= 1024,
          "nonzero PCM after repeated failures");

    /* Now keep failing opens forever; count bounded attempts, then shutdown. */
    int attempts_before = s.open_attempts;
    fake_aaudio_fail_opens(-1, AAUDIO_ERROR_UNAVAILABLE);
    fake_aaudio_fail_next_write(AAUDIO_ERROR_DISCONNECTED);
    sleep_ms(700);
    fake_aaudio_snapshot(&s);
    int attempts = s.open_attempts - attempts_before;
    printf("INFO: open attempts in 700 ms while failing = %d\n", attempts);
    CHECK(attempts >= 2 && attempts <= 4, "retry attempts bounded by backoff");
    CHECK(s.live_count == 0, "no live stream while opens fail");

    int attempts_pre_shutdown;
    fake_aaudio_snapshot(&s);
    attempts_pre_shutdown = s.open_attempts;
    uint64_t ts = now_ms();
    pk_audio_shutdown();
    uint64_t shutdown_ms = now_ms() - ts;
    printf("INFO: shutdown during retry took %u ms\n", (unsigned)shutdown_ms);
    CHECK(shutdown_ms < 500, "shutdown responsive during retry wait");
    sleep_ms(150);
    fake_aaudio_snapshot(&s);
    CHECK(s.open_attempts == attempts_pre_shutdown, "no reopen after shutdown");
    CHECK(s.live_count == 0 && s.double_close == 0, "no leaked/double-closed stream");
    CHECK(pk_audio_play("test.uasset", 1.0f, 0) < 0, "play after shutdown rejected");
    fake_aaudio_fail_opens(0, AAUDIO_OK);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("AUDIO_RECONNECT_HOST_TEST\n");
    test_wrapper_config_and_write();
    test_wrapper_partial_write();
    test_pk_audio_reconnect_chain();
    test_retry_backoff_and_shutdown_mid_retry();
    printf("SUMMARY: failures=%d\n", g_failures);
    return g_failures ? 1 : 0;
}
