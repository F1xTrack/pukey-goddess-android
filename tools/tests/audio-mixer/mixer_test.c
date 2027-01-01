/* Standalone mixer/UEBA test for the Android audio stage (no game assets).
 * Synthetic silence only; defensive NULL/short/broken buffer checks plus
 * pk_audio_init -> sleep -> pause/volume -> shutdown repeated twice. */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pk_audio.h"
#include "pk_iostore.h"
#include "pk_ueba.h"
#include "pk_voicefx.h"
#include "pk_zen.h"
#include "android_platform.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); failures++; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

/* pk_iostore.c references pk_oodle_decompress; no Oodle data is used here. */
int pk_oodle_decompress(const void *src, size_t src_len, void *dst, size_t dst_len)
{
    (void)src;
    (void)src_len;
    (void)dst;
    (void)dst_len;
    return -1;
}

static void test_zen_defensive(void)
{
    PkZenPackage z;
    uint8_t short_buf[8] = {0};
    uint8_t zero_buf[60];
    memset(zero_buf, 0, sizeof(zero_buf));

    CHECK(pk_zen_parse(NULL, zero_buf, sizeof(zero_buf)) < 0, "zen: null pkg");
    CHECK(pk_zen_parse(&z, NULL, 60) < 0, "zen: null data");
    CHECK(pk_zen_parse(&z, short_buf, sizeof(short_buf)) < 0, "zen: short buffer");
    CHECK(pk_zen_parse(&z, zero_buf, sizeof(zero_buf)) < 0, "zen: zero summary");

    uint8_t versioned[60];
    memset(versioned, 0, sizeof(versioned));
    versioned[0] = 1;   /* bHasVersioningInfo != 0 */
    CHECK(pk_zen_parse(&z, versioned, sizeof(versioned)) == -2, "zen: versioning info rejected");

    uint8_t huge_header[60];
    memset(huge_header, 0, sizeof(huge_header));
    huge_header[4] = 0xE8;
    huge_header[5] = 0x03;   /* header_size = 1000 > 60 */
    CHECK(pk_zen_parse(&z, huge_header, sizeof(huge_header)) == -3, "zen: header_size beyond buffer");

    pk_zen_free(NULL);
    pk_zen_free(&z);
}

static void fill_u8x99(uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) p[i] = 0x99;
}

static void test_ueba_defensive(void)
{
    PkIoStore ios;
    PkUeba s;
    PkPcm pcm;
    float out[32];
    memset(&ios, 0, sizeof(ios));

    CHECK(pk_ueba_open(NULL, &ios, "a.uasset") < 0, "ueba open: null state");
    CHECK(pk_ueba_open(&s, NULL, "a.uasset") < 0, "ueba open: null ios");
    CHECK(pk_ueba_open(&s, &ios, NULL) < 0, "ueba open: null path");
    CHECK(pk_ueba_open(&s, &ios, "") < 0, "ueba open: empty path");
    CHECK(pk_ueba_open(&s, &ios, "missing.uasset") < 0, "ueba open: missing asset in empty store");

    CHECK(pk_ueba_read(NULL, out, 4) < 0, "ueba read: null state");
    CHECK(pk_ueba_read(&s, NULL, 4) < 0, "ueba read: null out");
    CHECK(pk_ueba_read(&s, out, 0) == 0, "ueba read: zero frames");
    CHECK(pk_ueba_read(&s, out, -1) < 0, "ueba read: negative frames");
    CHECK(pk_ueba_read(&s, out, 4) < 0, "ueba read: empty state (no channels)");

    CHECK(pk_ueba_prefetch(NULL) < 0, "ueba prefetch: null state");
    CHECK(pk_ueba_prefetch(&s) < 0, "ueba prefetch: unopened state");
    CHECK(pk_ueba_seek(NULL, 10) < 0, "ueba seek: null state");
    pk_ueba_rewind(NULL);
    pk_ueba_close(NULL);

    /* broken struct: channels valid, chunks missing */
    PkUeba broken;
    memset(&broken, 0, sizeof(broken));
    broken.ios = &ios;
    broken.ubulk_idx = -1;
    broken.channels = 2;
    broken.rate = 48000;
    broken.total_samples = 100;
    broken.chunk_count = 2;
    broken.next_idx = -1;
    broken.want_idx = 0;
    CHECK(pk_ueba_read(&broken, out, 4) < 0, "ueba read: missing chunks");
    CHECK(pk_ueba_prefetch(&broken) < 0, "ueba prefetch: missing buffers");

    /* short inline chunk (4 bytes, bad frame marker) -> error, no crash */
    uint8_t tiny[4] = {0, 0, 0, 0};
    uint8_t cbuf[8], nbuf[8];
    PkUebaChunk chunk;
    memset(&chunk, 0, sizeof(chunk));
    chunk.offset = 0;
    chunk.size = 4;
    chunk.in_ubulk = 0;
    PkUeba short_s;
    memset(&short_s, 0, sizeof(short_s));
    short_s.ios = &ios;
    short_s.pkg = tiny;
    short_s.pkg_size = sizeof(tiny);
    short_s.ubulk_idx = -1;
    short_s.chunk_count = 1;
    short_s.chunks = &chunk;
    short_s.channels = 2;
    short_s.rate = 48000;
    short_s.total_samples = 8;
    short_s.cbuf = cbuf;
    short_s.nbuf = nbuf;
    short_s.ccap = sizeof(cbuf);
    short_s.next_idx = -1;
    short_s.want_idx = 0;
    short_s.pcm = (float *)out;
    short_s.pcm_cap = 8;
    CHECK(pk_ueba_read(&short_s, out, 4) < 0, "ueba read: short broken chunk");

    /* frame with 0x9999 marker but oversized length */
    uint8_t badframe[10];
    fill_u8x99(badframe, sizeof(badframe));
    badframe[2] = 0xFF;
    badframe[3] = 0xFF;   /* extended size */
    badframe[4] = 0xFF;
    badframe[5] = 0xFF;
    PkUeba frame_s;
    memset(&frame_s, 0, sizeof(frame_s));
    PkUebaChunk fchunk;
    memset(&fchunk, 0, sizeof(fchunk));
    fchunk.size = sizeof(badframe);
    frame_s.ios = &ios;
    frame_s.pkg = badframe;
    frame_s.pkg_size = sizeof(badframe);
    frame_s.ubulk_idx = -1;
    frame_s.chunk_count = 1;
    frame_s.chunks = &fchunk;
    frame_s.channels = 2;
    frame_s.rate = 48000;
    frame_s.total_samples = 16;
    frame_s.cbuf = cbuf;
    frame_s.nbuf = nbuf;
    frame_s.ccap = sizeof(cbuf);
    frame_s.next_idx = -1;
    frame_s.want_idx = 0;
    frame_s.pcm = (float *)out;
    frame_s.pcm_cap = 8;
    CHECK(pk_ueba_read(&frame_s, out, 4) < 0, "ueba read: oversized frame length");

    /* decode_all null/missing */
    CHECK(pk_ueba_decode_all(NULL, "x.uasset", &pcm) < 0, "ueba decode_all: null ios");
    CHECK(pk_ueba_decode_all(&ios, NULL, &pcm) < 0, "ueba decode_all: null path");
    CHECK(pk_ueba_decode_all(&ios, "x.uasset", NULL) < 0, "ueba decode_all: null out");
    CHECK(pk_ueba_decode_all(&ios, "missing.uasset", &pcm) < 0, "ueba decode_all: missing asset");
    CHECK(pcm.data == NULL && pcm.samples == 0, "ueba decode_all: out cleared on failure");

    /* decoded in-memory pcm stream (valid, short, eof, rewind, seek) */
    int16_t samples[8] = { 1000, -1000, 2000, -2000, 3000, -3000, 4000, -4000 };
    PkPcm mempcm;
    mempcm.data = samples;
    mempcm.channels = 2;
    mempcm.rate = 48000;
    mempcm.samples = 4;
    PkUeba mem;
    pk_ueba_open_pcm(&mem, &mempcm);
    int n = pk_ueba_read(&mem, out, 16);
    CHECK(n == 4, "ueba mem: short read limited to total samples");
    CHECK(fabsf(out[0] - (float)1000 / 32767.0f) < 1e-5f, "ueba mem: first sample value");
    CHECK(pk_ueba_read(&mem, out, 16) == 0, "ueba mem: eof returns 0");
    pk_ueba_rewind(&mem);
    CHECK(pk_ueba_read(&mem, out, 2) == 2, "ueba mem: rewind restarts");
    CHECK(pk_ueba_seek(&mem, 2) == 0, "ueba mem: seek inside");
    CHECK(pk_ueba_read(&mem, out, 16) == 2, "ueba mem: read after seek");
    CHECK(fabsf(out[0] - (float)3000 / 32767.0f) < 1e-5f, "ueba mem: seek sample value");
    CHECK(pk_ueba_seek(&mem, 4) < 0, "ueba mem: seek past end rejected");
    CHECK(pk_ueba_seek(&mem, 0) == 0, "ueba mem: seek zero ok");
    pk_ueba_close(&mem);
    CHECK(mem.pkg == NULL && mem.chunks == NULL && mem.total_samples == 0, "ueba close: state cleared");

    /* invalid pcm -> empty stream, no crash */
    PkPcm badpcm;
    memset(&badpcm, 0, sizeof(badpcm));
    PkUeba badmem;
    pk_ueba_open_pcm(&badmem, &badpcm);
    CHECK(pk_ueba_read(&badmem, out, 4) < 0, "ueba open_pcm: invalid pcm yields error read");
    pk_ueba_open_pcm(NULL, &mempcm);
    pk_ueba_close(&badmem);
}

static void test_voicefx_defensive(void)
{
    PkVoiceFx *f = pk_voicefx_new();
    CHECK(f != NULL, "voicefx: new");
    CHECK(pk_voicefx_busy(NULL) == 0, "voicefx: busy null");
    pk_voicefx_set(NULL, 1, 0.0f);
    float buf[128];
    memset(buf, 0, sizeof(buf));
    pk_voicefx_run(NULL, buf, 64);
    pk_voicefx_run(f, NULL, 64);
    CHECK(pk_voicefx_busy(f) == 0, "voicefx: idle after new");
    pk_voicefx_set(f, 1, 0.0f);
    CHECK(pk_voicefx_busy(f) != 0, "voicefx: busy after enable");
    pk_voicefx_run(f, buf, 64);
    pk_voicefx_free(f);
    pk_voicefx_free(NULL);

    float gain = 1.0f, mix[4] = { 2.0f, 2.0f, 2.0f, 2.0f };
    pk_limiter_run(&gain, mix, 2);
    CHECK(gain < 1.0f, "limiter: gain reduced above full scale");
    pk_limiter_run(NULL, mix, 2);
    pk_limiter_run(&gain, NULL, 2);
}

static void test_audio_cycle(void)
{
    PkIoStore ios;
    memset(&ios, 0, sizeof(ios));

    pk_audio_shutdown();   /* safe before init */
    CHECK(pk_audio_play("missing.uasset", 1.0f, 0) < 0, "audio: play before init rejected");

    for (int cycle = 1; cycle <= 2; cycle++) {
        int r = pk_audio_init(&ios);
        char label[64];
        snprintf(label, sizeof(label), "audio init cycle %d", cycle);
        CHECK(r == 0, label);
        if (r != 0) break;

        android_sleep_us(50 * 1000);

        CHECK(pk_audio_play(NULL, 1.0f, 0) < 0, "audio play: null path");
        CHECK(pk_audio_play("missing.uasset", 1.0f, 0) < 0, "audio play: missing asset in store");
        CHECK(pk_audio_play_bus("missing.uasset", 1.0f, 0, 99) < 0, "audio play_bus: invalid bus/missing asset");
        CHECK(pk_audio_play_from("missing.uasset", 1.0f, 1, PK_AUDIO_BUS_BGM, -1) < 0, "audio play_from: missing asset");

        pk_audio_pause(1);
        android_sleep_us(10 * 1000);
        pk_audio_pause(0);

        pk_audio_set_bus_gain(PK_AUDIO_BUS_MASTER, 0.5f);
        pk_audio_set_bus_gain(PK_AUDIO_BUS_BGM, 0.5f);
        pk_audio_set_bus_gain(PK_AUDIO_BUS_SE, 0.25f);
        pk_audio_set_bus_gain(PK_AUDIO_BUS_VOICE, 0.75f);
        pk_audio_set_bus_gain(-1, 1.0f);
        pk_audio_set_bus_gain(PK_AUDIO_BUS_COUNT, 1.0f);
        android_sleep_us(10 * 1000);
        pk_audio_set_bus_gain(PK_AUDIO_BUS_MASTER, 1.0f);
        pk_audio_set_bus_gain(PK_AUDIO_BUS_BGM, 1.0f);
        pk_audio_set_bus_gain(PK_AUDIO_BUS_SE, 1.0f);
        pk_audio_set_bus_gain(PK_AUDIO_BUS_VOICE, 1.0f);

        pk_audio_set_volume(1, 0.5f);
        pk_audio_set_volume(-1, 0.5f);
        pk_audio_set_volume(999, 0.5f);
        CHECK(pk_audio_is_playing(1) == 0, "audio: unopened voice not playing");
        CHECK(pk_audio_time(1) < 0.0f, "audio: time of idle voice is -1");

        pk_audio_stop(1);
        pk_audio_stop(999);

        pk_audio_voice_effect(1, 0.0f);
        android_sleep_us(10 * 1000);
        pk_audio_voice_effect(0, 0.0f);

        pk_audio_keep_pcm(NULL);
        pk_audio_keep_pcm("missing.uasset");
        android_sleep_us(20 * 1000);

        unsigned avg = pk_audio_avg_mix_us();
        unsigned worst = pk_audio_worst_mix_us();
        unsigned recent = pk_audio_recent_mix_us();
        printf("INFO: cycle %d mixer avg=%u us worst=%u us recent=%u us\n", cycle, avg, worst, recent);
        CHECK(pk_audio_avg_mix_us() <= pk_audio_worst_mix_us() || pk_audio_worst_mix_us() == 0,
              "audio: avg mix not above worst");

        pk_audio_shutdown();
        pk_audio_shutdown();   /* idempotent */
        CHECK(pk_audio_play("missing.uasset", 1.0f, 0) < 0, "audio: play after shutdown rejected");
    }
}

int main(void)
{
    test_zen_defensive();
    test_ueba_defensive();
    test_voicefx_defensive();
    test_audio_cycle();

    printf("SUMMARY: failures=%d\n", failures);
    return failures ? 1 : 0;
}
