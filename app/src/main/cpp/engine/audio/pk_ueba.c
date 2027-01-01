/* Imported/adapted from Jenova776/pukey-goddess-vita at
 * 363415f6fb0090e865e8eb30593229742457296f (GPL-3.0-or-later).
 * Android: local logging (pk_audio_logf), hardening for NULL/short/broken buffers. */

#include "pk_ueba.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pk_zen.h"
#include "pk_audio_log.h"

#define UEBA_LOG pk_audio_logf

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

int pk_ueba_open(PkUeba *s, PkIoStore *ios, const char *uasset_path)
{
    if (!s) return -1;
    memset(s, 0, sizeof(*s));
    s->ios = ios;
    s->ubulk_idx = s->next_idx = s->want_idx = -1;
    if (!ios || !uasset_path || !uasset_path[0]) {
        UEBA_LOG("ueba: argumentos invalidos");
        return -1;
    }
    int idx = pk_ios_find(ios, uasset_path);
    if (idx < 0) { UEBA_LOG("ueba: nao achei %s", uasset_path); return -1; }
    if (pk_ios_read_all(ios, (uint32_t)idx, &s->pkg, &s->pkg_size) != 0) return -2;

    PkZenPackage z;
    if (pk_zen_parse(&z, s->pkg, s->pkg_size) != 0) { pk_ueba_close(s); return -3; }
    int rc = 0;
    if (z.bulk_count < 2) { rc = -4; goto out; }
    const PkBulkEntry *h = &z.bulk[0];
    int64_t ho = (int64_t)z.header_size + h->offset;
    if ((h->flags & PK_BULK_SEPARATE_FILE) || h->size < 28 || ho < 0 || h->size > (int64_t)s->pkg_size ||
        ho + 28 > (int64_t)s->pkg_size || memcmp(s->pkg + ho, "ABEU", 4) != 0) { rc = -5; goto out; }
    const uint8_t *hp = s->pkg + ho;
    s->channels = hp[5];
    s->rate = (int)rd32(hp + 8);
    s->total_samples = rd32(hp + 12);

    s->chunk_count = (int)z.bulk_count - 1;
    s->chunks = calloc((size_t)s->chunk_count, sizeof(PkUebaChunk));
    if (!s->chunks) { rc = -2; goto out; }
    int need_ubulk = 0;
    for (int i = 0; i < s->chunk_count; i++) {
        const PkBulkEntry *e = &z.bulk[i + 1];
        PkUebaChunk *c = &s->chunks[i];
        if (e->size < 0) { rc = -7; goto out; }
        c->size = e->size;
        if (e->flags & PK_BULK_OPTIONAL) { UEBA_LOG("[UNIMPLEMENTED] ueba: bloco em .uptnl (%s)", uasset_path); rc = -6; goto out; }
        if (e->flags & PK_BULK_SEPARATE_FILE) {
            c->in_ubulk = 1;
            c->offset = e->offset;
            need_ubulk = 1;
        } else {
            c->offset = (int64_t)z.header_size + e->offset;
            if (c->offset < 0 || c->size > (int64_t)s->pkg_size ||
                c->offset + c->size > (int64_t)s->pkg_size) { rc = -7; goto out; }
        }
        if ((size_t)c->size > s->ccap) s->ccap = (size_t)c->size;
    }
    if (need_ubulk) {
        char ub[512];
        size_t pl = strlen(uasset_path);
        if (pl < 7 || pl + 1 > sizeof(ub)) { rc = -8; goto out; }
        snprintf(ub, sizeof(ub), "%.*s.ubulk", (int)(pl - 7), uasset_path);
        s->ubulk_idx = pk_ios_find(ios, ub);
        if (s->ubulk_idx < 0) { UEBA_LOG("ueba: sem .ubulk para %s", uasset_path); rc = -8; goto out; }
    }
    if (pk_binka_init(&s->dec, s->channels, s->rate) < 0) {
        UEBA_LOG("[UNIMPLEMENTED] ueba: %d canais / %d Hz (%s)", s->channels, s->rate, uasset_path);
        rc = -9;
        goto out;
    }
    s->cbuf = malloc(s->ccap ? s->ccap : 1);
    s->nbuf = malloc(s->ccap ? s->ccap : 1);
    s->next_idx = -1;
    s->want_idx = 0;
    s->pcm_cap = s->dec.out_len * 8;
    s->pcm = malloc(sizeof(float) * (size_t)s->pcm_cap * (size_t)s->channels);
    if (!s->cbuf || !s->nbuf || !s->pcm) rc = -2;
out:
    pk_zen_free(&z);
    if (rc < 0) pk_ueba_close(s);
    return rc;
}

void pk_ueba_open_pcm(PkUeba *s, const PkPcm *p)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->ubulk_idx = s->next_idx = s->want_idx = -1;
    if (!p || !p->data || p->channels < 1 || p->channels > PK_BINKA_MAX_CH || p->rate <= 0 || p->samples == 0)
        return;
    s->mem = p->data;
    s->channels = p->channels;
    s->rate = p->rate;
    s->total_samples = p->samples;
}

int pk_ueba_decode_all(PkIoStore *ios, const char *uasset_path, PkPcm *out)
{
    if (!out) return -1;
    memset(out, 0, sizeof(*out));
    if (!ios || !uasset_path) return -1;
    PkUeba s;
    float b[512 * 2];
    int rc = pk_ueba_open(&s, ios, uasset_path), n = 0;
    if (rc < 0) return rc;
    out->data = malloc(sizeof(int16_t) * (size_t)s.total_samples * (size_t)s.channels);
    if (!out->data) { pk_ueba_close(&s); return -20; }
    while (out->samples < s.total_samples && (n = pk_ueba_read(&s, b, 512)) > 0) {
        int16_t *o = out->data + (size_t)out->samples * (size_t)s.channels;
        for (int i = 0; i < n * s.channels; i++) {
            float f = b[i] * 32767.0f;
            o[i] = (int16_t)(f > 32767.0f ? 32767.0f : f < -32767.0f ? -32767.0f : f < 0.0f ? f - 0.5f : f + 0.5f);
        }
        out->samples += (uint32_t)n;
    }
    out->channels = s.channels;
    out->rate = s.rate;
    pk_ueba_close(&s);
    if (n < 0 || !out->samples) { free(out->data); memset(out, 0, sizeof(*out)); return -21; }
    return 0;
}

static int read_chunk(PkUeba *s, int idx, uint8_t *dst)
{
    if (!s || !s->chunks || !dst || idx < 0 || idx >= s->chunk_count) return -1;
    const PkUebaChunk *c = &s->chunks[idx];
    if (c->size < 0) return -1;
    if (c->in_ubulk)
        return pk_ios_read(s->ios, (uint32_t)s->ubulk_idx, (uint64_t)c->offset, dst, (size_t)c->size) == 0 ? 0 : -1;
    if (!s->pkg || c->offset < 0 || (int64_t)c->size > (int64_t)s->pkg_size ||
        c->offset + c->size > (int64_t)s->pkg_size) return -1;
    memcpy(dst, s->pkg + c->offset, (size_t)c->size);
    return 0;
}

int pk_ueba_prefetch(PkUeba *s)
{
    if (!s || !s->chunks || !s->nbuf) return -1;
    int w = s->want_idx;
    if (w < 0 || w >= s->chunk_count || s->next_idx >= 0) return 0;
    if (read_chunk(s, w, s->nbuf) != 0) return -1;
    s->nlen = (size_t)s->chunks[w].size;
    __sync_synchronize();
    s->next_idx = w;
    return 1;
}

static int load_chunk(PkUeba *s)
{
    if (!s->chunks || !s->cbuf) return -1;
    if (s->cur_chunk >= s->chunk_count) return 0;
    if (s->cur_chunk < 0) return -1;
    int idx = s->cur_chunk++;
    int ready = s->next_idx;
    __sync_synchronize();
    if (ready == idx) {
        uint8_t *t = s->cbuf; s->cbuf = s->nbuf; s->nbuf = t;
        s->clen = s->nlen;
    } else {
        if (read_chunk(s, idx, s->cbuf) != 0) return -1;
        s->clen = (size_t)s->chunks[idx].size;
        s->sync_loads++;
    }
    s->want_idx = s->cur_chunk < s->chunk_count ? s->cur_chunk : (s->loop ? 0 : -1);
    __sync_synchronize();
    s->next_idx = -1;   /* nbuf livre para a thread de prefetch */
    s->cpos = 0;
    if (s->clen >= 15 && memcmp(s->cbuf, "SEEK", 4) == 0) s->cpos = 15 + 2u * rd16(s->cbuf + 11);
    return 1;
}

/* Decodifica o proximo quadro para s->pcm. 1 ok, 0 fim, <0 erro. */
static int next_frame(PkUeba *s)
{
    while (s->cpos + 4 > s->clen) {
        int r = load_chunk(s);
        if (r <= 0) return r;
    }
    if (!s->cbuf || s->cpos + 4 > s->clen) return -1;
    const uint8_t *p = s->cbuf + s->cpos;
    if (rd16(p) != 0x9999) { UEBA_LOG("ueba: marcador ruim no bloco %d+%u", s->cur_chunk - 1, (unsigned)s->cpos); return -1; }
    uint32_t sz = rd16(p + 2), hdr = 4;
    if (sz == 0xFFFF) {
        if (s->cpos + 8 > s->clen) return -1;
        sz = rd16(p + 4);
        hdr = 8;
    }
    if (s->cpos + hdr + sz > s->clen) return -1;
    if (!s->pcm || s->pcm_cap <= 0) return -1;
    int got = pk_binka_decode(&s->dec, p + hdr, (int)sz, s->pcm, s->pcm_cap);
    if (got < 0) return -1;
    s->cpos += hdr + sz;
    s->pcm_len = got;
    s->pcm_pos = 0;
    return 1;
}

int pk_ueba_read(PkUeba *s, float *out, int frames)
{
    if (!s || !out) return -1;
    if (frames <= 0) return frames < 0 ? -1 : 0;
    if (s->error) return -1;
    if (s->channels < 1 || s->channels > PK_BINKA_MAX_CH) return -1;
    if (s->mem) {
        if (s->produced >= s->total_samples) return 0;
        uint32_t rem = s->total_samples - s->produced;
        int n = rem < (uint32_t)frames ? (int)rem : frames;
        const int16_t *p = s->mem + (size_t)s->produced * (size_t)s->channels;
        for (int i = 0; i < n * s->channels; i++) out[i] = (float)p[i] * (1.0f / 32767.0f);
        s->produced += (uint32_t)n;
        return n;
    }
    int done = 0;
    while (done < frames && s->produced < s->total_samples) {
        if (s->pcm_pos >= s->pcm_len) {
            int r = next_frame(s);
            if (r < 0) { s->error = 1; return done ? done : -1; }
            if (r == 0) break;
        }
        int n = s->pcm_len - s->pcm_pos;
        if (n > frames - done) n = frames - done;
        if ((uint32_t)n > s->total_samples - s->produced) n = (int)(s->total_samples - s->produced);
        memcpy(out + (size_t)done * s->channels, s->pcm + (size_t)s->pcm_pos * s->channels,
               sizeof(float) * (size_t)n * (size_t)s->channels);
        s->pcm_pos += n;
        done += n;
        s->produced += (uint32_t)n;
    }
    return done;
}

void pk_ueba_rewind(PkUeba *s)
{
    if (!s) return;
    if (s->mem) { s->produced = 0; return; }
    s->cur_chunk = 0;
    s->clen = s->cpos = 0;
    s->pcm_len = s->pcm_pos = 0;
    s->produced = 0;
    s->error = 0;
    s->want_idx = 0;
    pk_binka_reset(&s->dec);
}

/* Tabela SEEK do bloco: u16 amostras/quadro em +5, u32 amostra inicial em +7, u16 n em +11. Os blocos tem tamanhos parecidos:
 * chute proporcional e depois um de cada vez. */
int pk_ueba_seek(PkUeba *s, uint32_t sample)
{
    if (!s) return -1;
    pk_ueba_rewind(s);
    if (sample == 0 || sample >= s->total_samples) return sample ? -1 : 0;
    if (s->mem) { s->produced = sample; return 0; }
    if (!s->chunks || s->chunk_count <= 0) return -1;
    int i = (int)((uint64_t)sample * (uint64_t)s->chunk_count / s->total_samples), up = 0;
    for (int tries = 0; tries < 2 * s->chunk_count + 2; tries++) {
        s->cur_chunk = i;
        s->next_idx = -1;
        if (load_chunk(s) != 1 || s->clen < 15 || memcmp(s->cbuf, "SEEK", 4)) break;
        const uint8_t *h = s->cbuf;
        uint32_t spf = rd16(h + 5), first = rd16(h + 7) | (uint32_t)rd16(h + 9) << 16, n = rd16(h + 11);
        if (sample < first && i > 0 && !up) { i--; continue; }
        if (n && spf && sample >= first + n * spf && i + 1 < s->chunk_count) { i++; up = 1; continue; }
        uint32_t f = sample > first && spf ? (sample - first) / spf : 0;
        for (uint32_t k = 0; k < f && s->cpos + 4 <= s->clen; k++) {
            const uint8_t *p = s->cbuf + s->cpos;
            uint32_t sz = rd16(p + 2), hdr = 4;
            if (rd16(p) != 0x9999) { pk_ueba_rewind(s); return -2; }
            if (sz == 0xFFFF) { sz = rd16(p + 4); hdr = 8; }
            if (s->cpos + hdr + sz > s->clen) { pk_ueba_rewind(s); return -2; }
            s->cpos += hdr + sz;
            first += spf;
        }
        s->produced = first;
        s->sync_loads = 0;
        return 0;
    }
    pk_ueba_rewind(s);
    return -1;
}

void pk_ueba_close(PkUeba *s)
{
    if (!s) return;
    pk_binka_free(&s->dec);
    free(s->pkg);
    free(s->chunks);
    free(s->cbuf);
    free(s->nbuf);
    free(s->pcm);
    memset(s, 0, sizeof(*s));
    s->ubulk_idx = s->next_idx = s->want_idx = -1;
}
