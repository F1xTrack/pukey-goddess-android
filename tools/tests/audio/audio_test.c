#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "android_audio.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); failures++; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

int main(void) {
    android_audio_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.sample_rate = 48000;
    cfg.channels = 2;

    AndroidAudio *h = NULL;

    /* invalid args */
    CHECK(android_audio_open(NULL, &cfg) == ANDROID_AUDIO_ERR_INVALID_ARG, "open: null out");
    CHECK(android_audio_open(&h, NULL) == ANDROID_AUDIO_ERR_INVALID_ARG, "open: null cfg");

    android_audio_config_t bad = cfg;
    bad.channels = 3;
    CHECK(android_audio_open(&h, &bad) == ANDROID_AUDIO_ERR_INVALID_ARG, "open: invalid channels");

    bad = cfg;
    bad.sample_rate = 0;
    CHECK(android_audio_open(&h, &bad) == ANDROID_AUDIO_ERR_INVALID_ARG, "open: zero sample rate");

    /* valid open */
    CHECK(android_audio_open(&h, &cfg) == ANDROID_AUDIO_OK, "open: valid");
    CHECK(h != NULL, "open: handle non-null");

    /* invalid write args */
    CHECK(android_audio_write(NULL, NULL, 4, 10) < 0, "write: null handle");
    CHECK(android_audio_write(h, NULL, 4, 10) < 0, "write: null pcm with frames>0");

    /* synthetic zero PCM */
    size_t frames = 1024;
    int16_t *buf = (int16_t *)calloc(frames * cfg.channels, sizeof(int16_t));
    CHECK(buf != NULL, "alloc pcm buffer");

    int written = android_audio_write(h, buf, frames, 1000);
    printf("INFO: first write returned %d (requested %zu)\n", written, frames);
    CHECK(written >= 0, "write: non-negative result");
    CHECK(written <= (int)frames, "write: not more than requested");

    /* zero frames is a no-op success */
    CHECK(android_audio_write(h, buf, 0, 10) == 0, "write: zero frames no-op");

    android_audio_close(h);
    h = NULL;

    /* reopen / close cycle */
    CHECK(android_audio_open(&h, &cfg) == ANDROID_AUDIO_OK, "reopen: valid");
    written = android_audio_write(h, buf, 512, 1000);
    printf("INFO: second write returned %d (requested 512)\n", written);
    CHECK(written >= 0, "reopen: write non-negative");
    CHECK(android_audio_close(h) == ANDROID_AUDIO_OK, "close: valid");
    h = NULL;

    /* close null is safe */
    CHECK(android_audio_close(NULL) == ANDROID_AUDIO_OK, "close: null safe");

    /* strerror sanity */
    CHECK(android_audio_strerror(ANDROID_AUDIO_OK) != NULL, "strerror: ok");
    CHECK(android_audio_strerror(999) != NULL, "strerror: unknown");

    free(buf);

    printf("SUMMARY: failures=%d\n", failures);
    return failures ? 1 : 0;
}