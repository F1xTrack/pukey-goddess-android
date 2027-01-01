#include "pk_audio.h"
#include "pk_ueba.h"
#include "android_audio.h"
#include "android_platform.h"

#include <assert.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <time.h>

struct AndroidAudio { int open; };
static AndroidAudio stream;
static atomic_int pcm_writes;
static atomic_int *workers_active;
static int opens, closes;

void android_sleep_us(uint32_t us)
{
    struct timespec delay = { us / 1000000, (us % 1000000) * 1000L };
    while (nanosleep(&delay, &delay) && errno == EINTR) {}
}

int android_audio_open(AndroidAudio **out, const android_audio_config_t *cfg)
{
    assert(!stream.open && cfg->sample_rate == PK_AUDIO_RATE && cfg->channels == 2);
    stream.open = 1;
    opens++;
    *out = &stream;
    return ANDROID_AUDIO_OK;
}

int android_audio_close(AndroidAudio *audio)
{
    assert(audio == &stream && audio->open && atomic_load(workers_active) == 0);
    stream.open = 0;
    closes++;
    return ANDROID_AUDIO_OK;
}

int android_audio_get_config(const AndroidAudio *audio, uint32_t *rate, int *channels)
{
    assert(audio == &stream && audio->open);
    *rate = PK_AUDIO_RATE;
    *channels = 2;
    return ANDROID_AUDIO_OK;
}

int android_audio_is_active(const AndroidAudio *audio) { return audio == &stream && audio->open; }
const char *android_audio_strerror(int code) { (void)code; return "synthetic audio"; }

int android_audio_write(AndroidAudio *audio, const int16_t *pcm, size_t frames, int timeout_ms)
{
    assert(audio == &stream && audio->open && frames == PK_AUDIO_GRAIN && timeout_ms > 0);
    for (size_t i = 0; i < frames * 2; i++) assert(pcm[i] == 0);
    atomic_fetch_add(&pcm_writes, 1);
    android_sleep_us(1000);
    return (int)frames;
}

/* No assets are submitted; touching a decoder or store here is a fixture error. */
int pk_ios_find(const PkIoStore *ios, const char *path) { (void)ios; (void)path; assert(0); return -1; }
int pk_ueba_prefetch(PkUeba *s) { (void)s; assert(0); return -1; }
int pk_ueba_seek(PkUeba *s, uint32_t sample) { (void)s; (void)sample; assert(0); return -1; }
void pk_ueba_close(PkUeba *s) { (void)s; assert(0); }
void pk_ueba_rewind(PkUeba *s) { (void)s; assert(0); }
void pk_ueba_open_pcm(PkUeba *s, const PkPcm *p) { (void)s; (void)p; assert(0); }
int pk_ueba_read(PkUeba *s, float *out, int frames)
{
    (void)s; (void)out; (void)frames; assert(0); return -1;
}
int pk_ueba_open(PkUeba *s, PkIoStore *ios, const char *path)
{
    (void)s; (void)ios; (void)path; assert(0); return -1;
}
int pk_ueba_decode_all(PkIoStore *ios, const char *path, PkPcm *out)
{
    (void)ios; (void)path; (void)out; assert(0); return -1;
}

void test_audio_restart(atomic_int *active_threads, atomic_int *create_failure)
{
    workers_active = active_threads;
    pk_audio_shutdown();
    atomic_store(create_failure, 2);
    assert(pk_audio_init(NULL) == -3);
    assert(opens == 1 && closes == 1 && atomic_load(active_threads) == 0);
    for (int i = 0; i < 3; i++) {
        int before = atomic_load(&pcm_writes);
        assert(pk_audio_init(NULL) == 0);
        assert(pk_audio_init(NULL) == -1);
        while (atomic_load(&pcm_writes) == before || atomic_load(active_threads) != 3)
            android_sleep_us(1000);
        pk_audio_shutdown();
        pk_audio_shutdown();
        assert(opens == i + 2 && closes == opens && atomic_load(active_threads) == 0);
    }
    puts("audio: partial init unwinds; 3 PCM sessions join all workers before close");
}
