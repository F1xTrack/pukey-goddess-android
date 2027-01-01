#include "pk_ueba.h"

#include <math.h>
#include <string.h>

/* Synthesises a nonzero 440 Hz stereo sine (48 kHz) for the host mixer test. */
int pk_ios_find(const PkIoStore *ios, const char *path) {
    (void)ios;
    return (path && path[0]) ? 0 : -1;
}

int pk_ueba_open(PkUeba *s, PkIoStore *ios, const char *uasset_path) {
    if (!s || !ios || !uasset_path || !uasset_path[0]) return -1;
    memset(s, 0, sizeof(*s));
    s->ios = ios;
    s->ubulk_idx = -1;
    s->next_idx = -1;
    s->want_idx = -1;
    s->channels = 2;
    s->rate = 48000;
    s->total_samples = 48000u * 60u;
    return 0;
}

void pk_ueba_open_pcm(PkUeba *s, const PkPcm *p) {
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->ubulk_idx = s->next_idx = s->want_idx = -1;
    if (!p || !p->data) return;
    s->mem = p->data;
    s->channels = p->channels;
    s->rate = p->rate;
    s->total_samples = p->samples;
}

int pk_ueba_decode_all(PkIoStore *ios, const char *uasset_path, PkPcm *out) {
    (void)ios;
    (void)uasset_path;
    if (out) memset(out, 0, sizeof(*out));
    return -1;
}

int pk_ueba_read(PkUeba *s, float *out, int frames) {
    if (!s || !out || frames <= 0) return -1;
    if (s->channels < 1 || s->rate <= 0 || s->total_samples == 0) return -1;
    if (s->produced >= s->total_samples) return 0;
    int n = frames;
    if ((uint32_t)n > s->total_samples - s->produced) n = (int)(s->total_samples - s->produced);
    for (int i = 0; i < n; i++) {
        double t = (double)(s->produced + (uint32_t)i) / (double)s->rate;
        float v = (float)(0.25 * sin(2.0 * 3.14159265358979323846 * 440.0 * t));
        for (int ch = 0; ch < s->channels; ch++) out[i * s->channels + ch] = v;
    }
    s->produced += (uint32_t)n;
    return n;
}

void pk_ueba_rewind(PkUeba *s) {
    if (s) s->produced = 0;
}

int pk_ueba_seek(PkUeba *s, uint32_t sample) {
    if (!s || sample > s->total_samples) return -1;
    s->produced = sample;
    return 0;
}

int pk_ueba_prefetch(PkUeba *s) {
    (void)s;
    return 0;
}

void pk_ueba_close(PkUeba *s) {
    if (s) memset(s, 0, sizeof(*s));
}
