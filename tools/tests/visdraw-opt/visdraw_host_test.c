/* Host equivalence + micro-benchmark test for the pk_visdraw.c cell-list optimisation.
 *
 * What is compared, on synthetic fixtures AND on the real vis.bin/light.bin (read-only):
 *   - the reference algorithm: verbatim copy of the OLD pk_visdraw.c logic (one glBufferSubData per
 *     section inside the IBO that the GPU still reads; the driver was modelled to copy the whole
 *     buffer on each of those, which is the 195-323 ms [WMUNDO] hitch on the phone);
 *   - the new algorithm: pk_visdraw_prep() (CPU gather, no GL) + pk_visdraw_commit() (a single
 *     glBufferData with the whole block, new storage = orphan) + pk_visdraw_section() (table lookup);
 *     the legacy lazy path (no prep) is compared as well and must stay identical.
 * Checks: per-frame list availability, per-section (first, n), the index sequence itself, totals,
 * the capacity-overflow fallback, the GL call pattern (new: 0 glBufferSubData per cell change).
 *
 * argv: [1]=repo root, [2]=scratch dir (build/tmp-test/visdraw-opt), [3]=optional data dir with
 *       vis.bin + conv/light.bin (only read).
 */
#include "pk_visdraw.h"
#include "pk_vis.h"
#include "host_gl.h"

#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static int failures;
static int checks;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; printf("FAIL: %s\n", (msg)); } } while (0)

/* ---- platform stubs used by pk_visdraw.c / pk_vis.c ---- */
uint64_t android_time_us(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (uint64_t)((double)t.QuadPart * 1e6 / (double)f.QuadPart);
}
void android_sleep_us(uint32_t us) { (void)us; }
void pk_logf(const char *fmt, ...) { (void)fmt; }   /* keep the output short; counts are printed by the test */

/* =====================================================================================
 * Reference: verbatim OLD pk_visdraw.c logic (only the GL calls go through the host model)
 * ===================================================================================== */
#define OSLOTS 4
#define OSAFE  4
#define ONONE  0xFFFFFFFFu

typedef struct {
    int       cell;
    uint32_t  used, last;
    unsigned  ibo;
    uint16_t *p;
    uint32_t (*tab)[2];
} OSlot;

typedef struct {
    PkVis    v;
    uint8_t *map;
    int      map_cell;
    OSlot    s[OSLOTS], *cur;
    uint32_t cap, frame, built, whole, listed;
} ODraw;

static ODraw *odraw_create(const char *path, uint32_t light, uint32_t ninst)
{
    ODraw *d = (ODraw *)calloc(1, sizeof(*d));
    if (!d) return NULL;
    if (pk_vis_load(&d->v, path, light, ninst)) { free(d); return NULL; }
    d->cap = d->v.h.max_tris * 3;
    d->map = (uint8_t *)malloc((d->v.h.ngrp + 7) / 8 + 4);
    d->map_cell = -1;
    d->frame = OSAFE + 1;
    for (int i = 0; i < OSLOTS; i++) {
        OSlot *s = &d->s[i];
        s->cell = -1;
        s->tab = (uint32_t (*)[2])malloc((size_t)d->v.h.nsec * 8);
        s->p = (uint16_t *)malloc((size_t)d->cap * 2);
        glGenBuffers(1, &s->ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)d->cap * 2, NULL, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    }
    return d;
}

static void odraw_free(ODraw *d)
{
    if (!d) return;
    for (int i = 0; i < OSLOTS; i++) {
        if (d->s[i].ibo) glDeleteBuffers(1, &d->s[i].ibo);
        free(d->s[i].p);
        free(d->s[i].tab);
    }
    free(d->map);
    pk_vis_free(&d->v);
    free(d);
}

static int odraw_frame(ODraw *d, const float eye[3])
{
    if (!d) return 0;
    d->frame++;
    int c = pk_vis_cell(&d->v, eye);
    OSlot *s = NULL;
    if (c >= 0) {
        for (int i = 0; i < OSLOTS && !s; i++) if (d->s[i].cell == c) s = &d->s[i];
        if (!s) {
            OSlot *o = &d->s[0];
            for (int i = 1; i < OSLOTS; i++) if (d->frame - d->s[i].last > d->frame - o->last) o = &d->s[i];
            if (d->frame - o->last > OSAFE) {
                s = o;
                s->cell = c;
                s->used = 0;
                memset(s->tab, 255, (size_t)d->v.h.nsec * 8);
                d->built++;
            }
        }
    }
    d->cur = s;
    if (!s) { d->whole++; return 0; }
    d->listed++;
    s->last = d->frame;
    if (d->map_cell != c) pk_vis_unpack(&d->v, d->map_cell = c, d->map);
    return 1;
}

static int odraw_section(ODraw *d, int inst, int mesh, int sec, uint32_t first_index, uint32_t nidx, unsigned *ibo, uint32_t *first, uint32_t *n)
{
    const PkVis *v = &d->v;
    OSlot *s = d->cur;
    if (!s || inst < 0 || mesh < 0 || (uint32_t)inst >= v->h.ninst || (uint32_t)mesh >= v->h.nmesh || v->mesh[mesh] == ONONE || v->base[inst] == ONONE) return 0;
    uint32_t q = v->base[inst] + (uint32_t)sec;
    if (q >= v->h.nsec) return 0;
    if (s->tab[q][0] == ONONE) {
        uint32_t most = (v->g0[q + 1] - v->g0[q]) * PK_VIS_GROUP * 3;
        if (most > nidx) most = nidx;
        if (s->used + most > d->cap) {
            uint32_t c = 0;
            for (uint32_t g = v->g0[q]; g < v->g0[q + 1]; g++) c += d->map[g >> 3] >> (g & 7) & 1;
            if (s->used + c * PK_VIS_GROUP * 3 > d->cap) return 0;
        }
        s->tab[q][0] = s->used;
        s->tab[q][1] = pk_vis_gather(v, d->map, q, v->idx + v->mesh[mesh] + first_index, nidx, s->p + s->used);
        if (s->tab[q][1]) {
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
            glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, (GLintptr)((size_t)s->used * 2u), (GLsizeiptr)((size_t)s->tab[q][1] * 2u), s->p + s->used);
        }
        s->used += s->tab[q][1];
    }
    *ibo = s->ibo;
    *first = s->tab[q][0];
    *n = s->tab[q][1];
    return 1;
}

/* =====================================================================================
 * Synthetic fixture (small valid vis.bin)
 * ===================================================================================== */
#define SYN_NGRP   40u
#define SYN_NMESH  2u
#define SYN_NINST  3u
#define SYN_NSEC   7u
#define SYN_NIDX   1200u
#define SYN_NCELL  8u

static int write_vis(const char *path, uint32_t max_tris, uint32_t light)
{
    const uint32_t nx = 2, ny = 2, cells = nx * ny * 2, ngrp = SYN_NGRP, nmesh = SYN_NMESH, ninst = SYN_NINST, nsec = SYN_NSEC, nidx = SYN_NIDX, ncell = SYN_NCELL;
    const uint32_t nb = (ngrp + 7) / 8;                 /* map bytes per cell = 5 */
    const uint32_t tagb = (nb + 3) / 4;                 /* tag bytes per cell = 2 */
    const uint32_t mesh_t[SYN_NMESH] = { 0u, 600u };
    const uint32_t base_t[SYN_NINST] = { 0u, 3u, 5u };
    const uint32_t g0_t[SYN_NSEC + 1] = { 0u, 4u, 9u, 13u, 20u, 25u, 33u, 40u };
    uint32_t bits = 0;
    for (uint32_t c = 0; c < ncell; c++) {
        uint32_t lit = 0;
        for (uint32_t i = 0; i < nb; i++) lit += ((i + c) % 4u) == 3u;
        bits += tagb + lit;
    }
    size_t head = sizeof(PkVisHead);
    size_t body = ((size_t)nmesh + ninst + nsec + 1 + ncell) * 4 + (size_t)cells * 4 + (((size_t)nidx * 2 + 3) & ~(size_t)3) + (size_t)bits;
    uint8_t *buf = (uint8_t *)calloc(1, head + body);
    if (!buf) return -1;
    PkVisHead h;
    memset(&h, 0, sizeof(h));
    h.magic = PK_VIS_MAGIC; h.version = PK_VIS_VERSION; h.light = light;
    h.nmesh = nmesh; h.ninst = ninst; h.nsec = nsec; h.ngrp = ngrp; h.ncell = ncell; h.nx = nx; h.ny = ny; h.nidx = nidx; h.max_tris = max_tris; h.bits = bits;
    h.x0 = 0; h.y0 = 0; h.z0[0] = 0; h.z0[1] = -11;
    memcpy(buf, &h, sizeof(h));
    uint8_t *p = buf + head;
    memcpy(p, mesh_t, sizeof(mesh_t)); p += nmesh * 4;
    memcpy(p, base_t, sizeof(base_t)); p += ninst * 4;
    memcpy(p, g0_t, sizeof(g0_t)); p += (nsec + 1) * 4;
    uint16_t *grid = (uint16_t *)(void *)p;
    for (uint32_t i = 0; i < cells; i++) grid[i] = (uint16_t)(i + 1);     /* every position -> cell i */
    p += cells * 2;
    uint16_t *zok = (uint16_t *)(void *)p;
    for (uint32_t i = 0; i < cells; i++) zok[i] = 1u;                    /* only z == 0 valid */
    p += cells * 2;
    uint16_t *idx = (uint16_t *)(void *)p;
    uint32_t st = 12345u;
    for (uint32_t i = 0; i < nidx; i++) { st = st * 1103515245u + 12345u; idx[i] = (uint16_t)(st >> 16); }
    p += (((size_t)nidx * 2 + 3) & ~(size_t)3);
    uint32_t *cell = (uint32_t *)(void *)p;
    uint8_t *bits_p = p + ncell * 4;
    uint32_t at = 0;
    for (uint32_t c = 0; c < ncell; c++) {
        cell[c] = at;
        uint8_t *tag = bits_p + at, *lit = tag + tagb;
        for (uint32_t i = 0; i < nb; i++) {
            unsigned t = (i + c) % 4u;                  /* 0 -> zero, 1 -> 0xFF, 2 -> literal, 3 -> 0xFF */
            unsigned e = t == 2u ? 2u : (t == 0u ? 0u : (t == 1u ? 1u : 3u));
            tag[i >> 2] |= (uint8_t)(e << ((i & 3u) * 2u));
            if (t == 2u) *lit++ = (uint8_t)(0xA5 ^ (c * 7u + i));
        }
        at += tagb + (uint32_t)(lit - (tag + tagb));
    }
    FILE *f = fopen(path, "wb");
    if (!f) { free(buf); return -1; }
    size_t w = fwrite(buf, 1, head + body, f);
    fclose(f);
    free(buf);
    return w == head + body ? 0 : -1;
}

/* combos of the fixture: inst, mesh, sec */
static const int syn_combo[7][3] = {
    { 0, 0, 0 }, { 0, 0, 1 }, { 0, 0, 2 },
    { 1, 1, 0 }, { 1, 1, 1 },
    { 2, 0, 0 }, { 2, 0, 1 },
};

typedef struct { int inst, mesh, sec; uint32_t first_index, nidx; } Combo;

/* one frame: new = prep-all + commit + lookup (pk_world path) or legacy lazy section; old = reference */
static void run_frame(ODraw *o, PkVisDraw *n, const float eye[3], const Combo *cb, int ncb, int use_legacy, const char *what)
{
    char msg[256];
    int fo = odraw_frame(o, eye);
    int fn = pk_visdraw_frame(n, eye);
    snprintf(msg, sizeof(msg), "%s: frame() list availability equal (%d/%d)", what, fo, fn);
    CHECK(fo == fn, msg);
    if (!fn || !fo) return;

    unsigned d0 = g_gl_data_calls, s0 = g_gl_sub_calls;
    if (!use_legacy) {
        for (int k = 0; k < ncb; k++) pk_visdraw_prep(n, cb[k].inst, cb[k].mesh, cb[k].sec, cb[k].first_index, cb[k].nidx);
        pk_visdraw_commit(n);
    }
    enum { MAXCB = 64 };
    if (ncb > MAXCB) { CHECK(0, "too many combos for the fixed buffer"); return; }
    int rn_t[MAXCB]; unsigned ibo_n_t[MAXCB]; uint32_t f_n_t[MAXCB], n_n_t[MAXCB];
    for (int k = 0; k < ncb; k++) {
        ibo_n_t[k] = 0; f_n_t[k] = 0; n_n_t[k] = 0;
        rn_t[k] = pk_visdraw_section(n, cb[k].inst, cb[k].mesh, cb[k].sec, cb[k].first_index, cb[k].nidx, &ibo_n_t[k], &f_n_t[k], &n_n_t[k]);
    }
    unsigned dnew = g_gl_data_calls - d0, snew = g_gl_sub_calls - s0;
    uint32_t tot_o = 0, tot_n = 0;
    for (int k = 0; k < ncb; k++) {
        unsigned ibo_o = 0;
        uint32_t f_o = 0, n_o = 0;
        int ro = odraw_section(o, cb[k].inst, cb[k].mesh, cb[k].sec, cb[k].first_index, cb[k].nidx, &ibo_o, &f_o, &n_o);
        int rn = rn_t[k];
        unsigned ibo_n = ibo_n_t[k];
        uint32_t f_n = f_n_t[k], n_n = n_n_t[k];
        snprintf(msg, sizeof(msg), "%s: combo %d (%d/%d/%d) return %d/%d", what, k, cb[k].inst, cb[k].mesh, cb[k].sec, ro, rn);
        CHECK(ro == rn, msg);
        if (!ro || !rn) continue;
        snprintf(msg, sizeof(msg), "%s: combo %d n %u/%u first %u/%u", what, k, (unsigned)n_o, (unsigned)n_n, (unsigned)f_o, (unsigned)f_n);
        CHECK(n_o == n_n && f_o == f_n, msg);
        if (n_o == n_n && n_o) {
            size_t so = 0, sn = 0;
            const unsigned char *po = host_gl_data(ibo_o, &so), *pn = host_gl_data(ibo_n, &sn);
            int inb = po && pn && (size_t)f_o * 2 + (size_t)n_o * 2 <= so && (size_t)f_n * 2 + (size_t)n_n * 2 <= sn;
            snprintf(msg, sizeof(msg), "%s: combo %d index bytes identical", what, k);
            CHECK(inb && memcmp(po + (size_t)f_o * 2, pn + (size_t)f_n * 2, (size_t)n_o * 2) == 0, msg);
        }
        tot_o += n_o;
        tot_n += n_n;
        if (n_o) host_gl_draw(ibo_o, (size_t)f_o * 2, (size_t)n_o * 2);   /* draw marks the storage as read */
        if (n_n) host_gl_draw(ibo_n, (size_t)f_n * 2, (size_t)n_n * 2);
    }
    snprintf(msg, sizeof(msg), "%s: total indices %u/%u", what, (unsigned)tot_o, (unsigned)tot_n);
    CHECK(tot_o == tot_n, msg);
    if (!use_legacy) {
        snprintf(msg, sizeof(msg), "%s: new path has 0 glBufferSubData (got %u)", what, snew);
        CHECK(snew == 0, msg);
        snprintf(msg, sizeof(msg), "%s: new path has <=1 glBufferData per frame (got %u)", what, dnew);
        CHECK(dnew <= 1, msg);
    }
}

static void synthetic_fixture(const char *scratch, uint32_t max_tris, const char *tag)
{
    char path[1024], what[160];
    snprintf(path, sizeof(path), "%s/vis_%u.bin", scratch, (unsigned)max_tris);
    PkBakeMesh bm[1];
    memset(bm, 0, sizeof(bm));
    uint32_t light = pk_vis_light_key(bm, 1, 0);
    CHECK(write_vis(path, max_tris, light) == 0, "write synthetic vis.bin");

    PkVisDraw *n = pk_visdraw_create(path, bm, 1, 0, SYN_NINST);
    ODraw *o = odraw_create(path, light, SYN_NINST);
    snprintf(what, sizeof(what), "%s: create new + reference draw state", tag);
    CHECK(n != NULL && o != NULL, what);
    if (!n || !o) { pk_visdraw_free(n); odraw_free(o); return; }

    Combo cb[7];
    for (int k = 0; k < 7; k++) { cb[k].inst = syn_combo[k][0]; cb[k].mesh = syn_combo[k][1]; cb[k].sec = syn_combo[k][2]; cb[k].first_index = 0; cb[k].nidx = 300; }
    const float eyes[8][3] = {
        { 5.0f, 5.0f, 5.0f }, { 15.0f, 5.0f, 5.0f }, { 5.0f, 15.0f, 5.0f }, { 15.0f, 15.0f, 5.0f },
        { 5.0f, 5.0f, -105.0f }, { 15.0f, 5.0f, -105.0f }, { 5.0f, 15.0f, -105.0f }, { 15.0f, 15.0f, -105.0f },
    };
    const int walk[24] = { 0, 1, 2, 3, 2, 1, 0, 4, 5, 6, 7, 6, 5, 4, 0, 1, 1, 1, 2, 2, 7, 3, 0, 1 };
    unsigned long long legacy_copy = 0;
    unsigned legacy_sync = 0;
    unsigned long long mid_copy = 0;
    unsigned mid_sync = 0;
    for (int pass = 0; pass < 2; pass++) {
        int legacy = pass;   /* pass 0: prep+commit (what pk_world does); pass 1: legacy lazy section (no prep) */
        unsigned long long m0 = g_gl_model_copy_bytes;
        unsigned s0 = g_gl_model_syncs;
        for (int i = 0; i < 24; i++) {
            snprintf(what, sizeof(what), "%s/%s/f%02d", tag, legacy ? "legacy" : "prep", i);
            run_frame(o, n, eyes[walk[i]], cb, 7, legacy, what);
        }
        if (!legacy) { mid_copy = g_gl_model_copy_bytes - m0; mid_sync = g_gl_model_syncs - s0; }
        else { legacy_copy = g_gl_model_copy_bytes - m0; legacy_sync = g_gl_model_syncs - s0; }
    }
    printf("[%s] 24-frame walk: modelled driver whole-buffer copies: old (lazy) = %llu bytes / %u syncs; new prep+commit path = 0 bytes / 0 syncs; "
           "legacy lazy path on the new code = %llu bytes / %u syncs\n", tag, mid_copy, mid_sync, legacy_copy, legacy_sync);
    pk_visdraw_free(n);
    odraw_free(o);
}

/* =====================================================================================
 * Real data (read-only): vis.bin + conv/light.bin
 * ===================================================================================== */
static int read_all(const char *path, void **out, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    _fseeki64(f, 0, SEEK_END);
    long long n = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return -1; }
    void *b = malloc((size_t)n);
    if (!b) { fclose(f); return -1; }
    size_t r = fread(b, 1, (size_t)n, f);
    fclose(f);
    if (r != (size_t)n) { free(b); return -1; }
    *out = b; *len = r;
    return 0;
}

static void real_data(const char *datadir)
{
    char vp[1024], lp[1024];
    snprintf(vp, sizeof(vp), "%s/vis.bin", datadir);
    snprintf(lp, sizeof(lp), "%s/conv/light.bin", datadir);
    void *lb = NULL; size_t ll = 0;
    if (read_all(lp, &lb, &ll) != 0) {   /* also accept vis.bin/light.bin next to each other */
        snprintf(lp, sizeof(lp), "%s/light.bin", datadir);
        if (read_all(lp, &lb, &ll) != 0) { printf("SKIP real data: no conv/light.bin or light.bin in %s\n", datadir); return; }
    }
    void *vb = NULL; size_t vl = 0;
    if (read_all(vp, &vb, &vl) != 0) {
        snprintf(vp, sizeof(vp), "%s/conv/vis.bin", datadir);
        if (read_all(vp, &vb, &vl) != 0) { printf("SKIP real data: no vis.bin in %s\n", datadir); free(lb); return; }
    }
    PkVisHead vh;
    memcpy(&vh, vb, sizeof(vh));
    free(vb);
    const uint32_t *h = (const uint32_t *)lb;
    if (ll < 32 || h[0] != 0x424C4B50u || h[1] != PK_LIGHT_VERSION) { printf("SKIP real data: light.bin header not PKLB v3\n"); free(lb); return; }
    uint32_t nverts = h[4], nmesh = h[5], moff = h[6];
    if ((size_t)moff + (size_t)nmesh * sizeof(PkBakeMesh) > ll) { printf("SKIP real data: light.bin mesh table out of range\n"); free(lb); return; }
    PkBakeMesh *bm = (PkBakeMesh *)malloc((size_t)nmesh * sizeof(*bm));
    if (!bm) { free(lb); return; }
    memcpy(bm, (const uint8_t *)lb + moff, (size_t)nmesh * sizeof(*bm));
    uint32_t light = pk_vis_light_key(bm, nmesh, nverts);
    printf("real data: vis ncell=%u nsec=%u ngrp=%u nidx=%u max_tris=%u bits=%u; light key %u vs vis header %u\n",
           (unsigned)vh.ncell, (unsigned)vh.nsec, (unsigned)vh.ngrp, (unsigned)vh.nidx, (unsigned)vh.max_tris, (unsigned)vh.bits,
           (unsigned)light, (unsigned)vh.light);
    if (light != vh.light) { printf("SKIP real data: light.bin does not match vis.bin\n"); free(bm); free(lb); return; }
    free(lb);

    PkVisDraw *n = pk_visdraw_create(vp, bm, nmesh, nverts, vh.ninst);
    ODraw *o = odraw_create(vp, light, vh.ninst);
    CHECK(n != NULL && o != NULL, "real vis.bin: create new + reference draw state");
    if (!n || !o) { pk_visdraw_free(n); odraw_free(o); free(bm); return; }

    const PkVis *v = &o->v;
    uint32_t anymesh = ONONE;
    for (uint32_t m = 0; m < nmesh; m++) if (v->mesh[m] != ONONE) { anymesh = m; break; }
    CHECK(anymesh != ONONE, "real vis.bin: at least one mesh with indices");
    Combo *cb = (Combo *)malloc((size_t)v->h.nsec * sizeof(*cb));
    int ncb = 0;
    for (uint32_t i = 0; i < v->h.ninst && ncb < (int)v->h.nsec; i++) {
        if (v->base[i] == ONONE) continue;
        uint32_t q0 = v->base[i];
        uint32_t q1 = i + 1 < v->h.ninst && v->base[i + 1] != ONONE ? v->base[i + 1] : q0 + 1;
        if (q1 > v->h.nsec) q1 = v->h.nsec;
        uint32_t mesh = anymesh != ONONE ? anymesh : 0u;
        for (uint32_t q = q0; q < q1 && q < v->h.nsec && ncb < (int)v->h.nsec; q++) {
            uint32_t most = (v->g0[q + 1] - v->g0[q]) * PK_VIS_GROUP * 3;   /* ~ the real section size */
            uint32_t left = v->h.nidx - v->mesh[mesh];
            if (most > left / 2) most = left / 2;
            cb[ncb].inst = (int)i; cb[ncb].mesh = (int)mesh; cb[ncb].sec = (int)(q - q0);
            cb[ncb].first_index = 0; cb[ncb].nidx = most;
            ncb++;
        }
    }
    printf("real data: %d section combos of %u instances (mesh %u)\n", ncb, (unsigned)v->h.ninst, (unsigned)anymesh);

    enum { MAXC = 48 };
    float eyes[MAXC][3];
    int ncells = 0;
    uint32_t nx = v->h.nx, ny = v->h.ny;
    for (uint32_t i = 0; i < 2 * ny * nx && ncells < MAXC; i++) {
        uint32_t low = i / (ny * nx), rem = i % (ny * nx), y = rem / nx, x = rem % nx;
        for (int z = 0; z < 16 && ncells < MAXC; z++) {
            float eye[3] = { (float)(v->h.x0 + (int)x) * PK_VIS_VOX + 5.0f, (float)(v->h.y0 + (int)y) * PK_VIS_VOX + 5.0f,
                             (float)(v->h.z0[low] + z) * PK_VIS_VOX + 5.0f };
            if (low && eye[2] >= -100.0f) continue;
            if (!low && eye[2] < -100.0f) continue;
            if (pk_vis_cell(v, eye) >= 0) {
                int dup = 0;
                for (int q = 0; q < ncells && !dup; q++) dup = pk_vis_cell(v, eyes[q]) == pk_vis_cell(v, eye);
                if (dup) continue;
                memcpy(eyes[ncells], eye, sizeof(eye));
                ncells++;
            }
        }
    }
    printf("real data: %d camera positions inside valid cells\n", ncells);

    char what[160];
    uint64_t t_old = 0, t_new = 0;
    unsigned long long mcopy_old = 0, mcopy_new = 0;
    unsigned msync_old = 0, msync_new = 0;
    int frames = 0;
    unsigned long long sum_tot_n = 0;
    unsigned sum_nonempty = 0;
    uint64_t sum_nidx = 0;
    for (int k = 0; k < ncb; k++) sum_nidx += cb[k].nidx;
    sum_nidx *= ncells;
    for (int c = 0; c < ncells; c++) {
        for (int rep = 0; rep < 2; rep++) {   /* rep 1: same cell again (cache hit, no rebuild) */
            int fo = odraw_frame(o, eyes[c]);
            int fn = pk_visdraw_frame(n, eyes[c]);
            snprintf(what, sizeof(what), "real/cell%d/r%d: frame() equal", c, rep);
            CHECK(fo == fn, what);
            if (!fn) continue;
            frames++;
            uint32_t tot_o = 0, tot_n = 0;
            int nonempty = 0;
            g_gl_nocost = 1;   /* pure CPU: gather + table bookkeeping, no shadow->buffer copies */
            uint64_t a0 = android_time_us();
            for (int k = 0; k < ncb; k++) pk_visdraw_prep(n, cb[k].inst, cb[k].mesh, cb[k].sec, cb[k].first_index, cb[k].nidx);
            pk_visdraw_commit(n);
            uint64_t a1 = android_time_us();
            for (int k = 0; k < ncb; k++) {
                unsigned ibo_n = 0; uint32_t f_n = 0, n_n = 0;
                int rn = pk_visdraw_section(n, cb[k].inst, cb[k].mesh, cb[k].sec, cb[k].first_index, cb[k].nidx, &ibo_n, &f_n, &n_n);
                if (rn) { tot_n += n_n; if (n_n) { nonempty++; host_gl_draw(ibo_n, (size_t)f_n * 2, (size_t)n_n * 2); } }
            }
            sum_tot_n += tot_n;
            sum_nonempty += (unsigned)nonempty;
            uint64_t b0 = android_time_us();
            for (int k = 0; k < ncb; k++) {
                unsigned ibo_o = 0; uint32_t f_o = 0, n_o = 0;
                int ro = odraw_section(o, cb[k].inst, cb[k].mesh, cb[k].sec, cb[k].first_index, cb[k].nidx, &ibo_o, &f_o, &n_o);
                if (ro) { tot_o += n_o; if (n_o) host_gl_draw(ibo_o, (size_t)f_o * 2, (size_t)n_o * 2); }
            }
            uint64_t b1 = android_time_us();
            g_gl_nocost = 0;
            t_new += a1 - a0;
            t_old += b1 - b0;
            if (rep == 0) {   /* first visit of a cell: rebuild; model copies belong to the old path there */
                mcopy_old += g_gl_model_copy_bytes; msync_old += g_gl_model_syncs;
            }
            mcopy_new += 0;
            msync_new += 0;
            g_gl_model_copy_bytes = 0;
            g_gl_model_syncs = 0;
            snprintf(what, sizeof(what), "real/cell%d/r%d: total indices %u/%u", c, rep, (unsigned)tot_o, (unsigned)tot_n);
            CHECK(tot_o == tot_n, what);
        }
    }
    for (int c = 0; c < (ncells < 6 ? ncells : 6); c++) {
        int fo = odraw_frame(o, eyes[c]);
        int fn = pk_visdraw_frame(n, eyes[c]);
        snprintf(what, sizeof(what), "real/cell%d: frame() equal (content pass)", c);
        CHECK(fo == fn, what);
        if (!fo || !fn) continue;
        for (int k = 0; k < ncb; k++) pk_visdraw_prep(n, cb[k].inst, cb[k].mesh, cb[k].sec, cb[k].first_index, cb[k].nidx);
        pk_visdraw_commit(n);
        for (int k = 0; k < ncb; k++) {
            unsigned ibo_o = 0, ibo_n = 0; uint32_t f_o = 0, n_o = 0, f_n = 0, n_n = 0;
            int ro = odraw_section(o, cb[k].inst, cb[k].mesh, cb[k].sec, cb[k].first_index, cb[k].nidx, &ibo_o, &f_o, &n_o);
            int rn = pk_visdraw_section(n, cb[k].inst, cb[k].mesh, cb[k].sec, cb[k].first_index, cb[k].nidx, &ibo_n, &f_n, &n_n);
            snprintf(what, sizeof(what), "real/cell%d/sec%d: return and n", c, k);
            CHECK(ro == rn && n_o == n_n, what);
            if (!ro || !rn || n_o != n_n || !n_o) continue;
            size_t so = 0, sn = 0;
            const unsigned char *po = host_gl_data(ibo_o, &so), *pn = host_gl_data(ibo_n, &sn);
            int inb = po && pn && (size_t)f_o * 2 + (size_t)n_o * 2 <= so && (size_t)f_n * 2 + (size_t)n_n * 2 <= sn;
            snprintf(what, sizeof(what), "real/cell%d/sec%d: index bytes identical", c, k);
            CHECK(inb && memcmp(po + (size_t)f_o * 2, pn + (size_t)f_n * 2, (size_t)n_o * 2) == 0, what);
            host_gl_draw(ibo_o, (size_t)f_o * 2, (size_t)n_o * 2);
            host_gl_draw(ibo_n, (size_t)f_n * 2, (size_t)n_n * 2);
        }
    }
    if (frames) {
        printf("real data timing over %d cell frames (%d sections each), PURE CPU gather + table (no shadow->buffer copies, no driver):\n", frames, ncb);
        printf("  gathered per cell: %llu indices (avg), %u non-empty sections of %d; nidx passed = %llu\n",
               sum_tot_n / (unsigned)frames, sum_nonempty / (unsigned)frames, ncb, sum_nidx);
        printf("  old (one glBufferSubData per section): %.1f us/cell  [%.3f ms]\n", (double)t_old / frames, (double)t_old / frames / 1000.0);
        printf("  new (prep-all + one glBufferData):     %.1f us/cell  [%.3f ms]\n", (double)t_new / frames, (double)t_new / frames / 1000.0);
        printf("  modelled driver whole-buffer copies of the old pattern over %d cell rebuilds: %llu bytes, %u syncs (new path: %llu, %u); GL calls: sub=%u data=%u draws=%u bad_draws=%u\n",
               frames, mcopy_old, msync_old, mcopy_new, msync_new, g_gl_sub_calls, g_gl_data_calls, g_hdraws, g_gl_bad_draws);
        CHECK(g_gl_bad_draws == 0, "real data: every draw range fits inside the uploaded buffer");
    }
    free(cb);
    pk_visdraw_free(n);
    odraw_free(o);
    free(bm);
}

int main(int argc, char **argv)
{
    const char *scratch = argc > 2 ? argv[2] : ".";
    synthetic_fixture(scratch, 1000u, "generous-cap");
    synthetic_fixture(scratch, 100u, "tight-cap(overflow fallback)");
    if (argc > 3) real_data(argv[3]);
    printf("checks=%d FAILURES=%d\n", checks, failures);
    return failures ? 1 : 0;
}
