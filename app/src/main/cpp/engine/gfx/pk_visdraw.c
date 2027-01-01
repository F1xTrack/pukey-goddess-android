/*
 * Android ARM64 port of upstream src/gfx/pk_visdraw.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f).
 * License: GNU GPL v3 or later (see upstream LICENSE). Authors: Jenova776/pukey-goddess-vita.
 *
 * Port changes (Android GLES 3.2):
 *  - the VitaGL persistent mapped pointer is not portable GLES: indices are gathered into a
 *    CPU shadow buffer (s->p, malloc) and uploaded to the section's IBO (GLES 3.0);
 *  - Vita process timer -> android_time_us() (platform/android_platform.h);
 *  - no Vita SDK includes, no VitaGL header.
 *
 * Troca de celula sem engasgo (2026-12): o envio era um glBufferSubData por secao (ate 355)
 * dentro de um IBO que a GPU ainda lia dos quadros anteriores; em Mali/Adreno o driver
 * sincroniza/copia o buffer inteiro a cada chamada (~2,7 MB x 355 = 195-323 ms no [WMUNDO]).
 * Agora pk_visdraw_prep() junta todas as secoes da celula na sombra da CPU sem tocar no GL e
 * pk_visdraw_commit() faz UM glBufferData com o bloco inteiro (armazenamento novo = orfao, a GPU
 * fica com o antigo). pk_visdraw_section() so consulta a tabela; se aparecer uma secao que nao
 * passou pela preparacao, ela e juntada e enviada na hora (mesmo resultado de antes).
 */
/* Visibilidade por celula no aparelho: ver pk_visdraw.h e pk_vis.h */
#include "pk_visdraw.h"

#include <GLES3/gl3.h>
#include <stdlib.h>
#include <string.h>

#include "android_platform.h"
#include "pk_log.h"
#include "pk_vis.h"

#define SLOTS 4
#define SAFE  4        /* quadros ate a GPU largar um buffer (a biblioteca original libera os dela com a mesma folga) */
#define NONE  0xFFFFFFFFu

typedef struct {
    int       cell;
    uint32_t  used, last;                  /* indices ocupados; ultimo quadro em que foi desenhado */
    GLuint    ibo;
    uint16_t *p;                           /* sombra na CPU (malloc); no Vita era o ponteiro mapeado do buffer */
    uint32_t (*tab)[2];                    /* por secao: inicio (NONE = ainda nao juntada), indices */
} Slot;

struct PkVisDraw {
    PkVis    v;
    uint8_t *map;
    int      map_cell;
    Slot     s[SLOTS], *cur;
    uint32_t cap, frame, built, whole, listed;   /* contagem para o log */
    int      pending;                            /* ha secoes na sombra ainda nao enviadas para a GPU */
};

PkVisDraw *pk_visdraw_create(const char *path, const PkBakeMesh *bm, uint32_t nmesh, uint32_t verts, uint32_t ninst)
{
    uint64_t t0 = android_time_us();
    PkVisDraw *d = calloc(1, sizeof(*d));
    if (!d) return NULL;
    int r = pk_vis_load(&d->v, path, pk_vis_light_key(bm, nmesh, verts), ninst);
    if (r) {
        pk_logf("[VIS] %s: %s; malhas inteiras", path, r == -1 ? "nao existe" : r == -3 ? "feito para outro light.bin" : "nao serve (versao, memoria ou leitura)");
        free(d);
        return NULL;
    }
    d->cap = d->v.h.max_tris * 3;
    d->map = malloc((d->v.h.ngrp + 7) / 8 + 4);
    d->map_cell = -1;
    d->frame = SAFE + 1;
    int ok = d->map != NULL;
    for (int i = 0; i < SLOTS && ok; i++) {
        Slot *s = &d->s[i];
        s->cell = -1;
        s->tab = malloc((size_t)d->v.h.nsec * 8);
        s->p = (uint16_t *)malloc((size_t)d->cap * 2);
        glGenBuffers(1, &s->ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)d->cap * 2, NULL, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        ok = s->tab && s->p;
    }
    if (!ok) {
        pk_logf("[VIS] sem memoria para as listas (%u KB cada); malhas inteiras", (unsigned)(d->cap / 512));
        pk_visdraw_free(d);
        return NULL;
    }
    pk_logf("[VIS] %u celulas, %u grupos, ate %u triangulos; %d buffers de %u KB; carga %u ms", (unsigned)d->v.h.ncell, (unsigned)d->v.h.ngrp, (unsigned)d->v.h.max_tris, SLOTS,
            (unsigned)(d->cap / 512), (unsigned)((android_time_us() - t0) / 1000));
    return d;
}

void pk_visdraw_free(PkVisDraw *d)
{
    if (!d) return;
    for (int i = 0; i < SLOTS; i++) {
        if (d->s[i].ibo) glDeleteBuffers(1, &d->s[i].ibo);
        free(d->s[i].p);
        free(d->s[i].tab);
    }
    free(d->map);
    pk_vis_free(&d->v);
    free(d);
}

int pk_visdraw_frame(PkVisDraw *d, const float eye[3])
{
    if (!d) return 0;
    d->frame++;
    d->pending = 0;
    if (d->whole + d->listed >= 3600) {
        pk_logf("[VIS] 3600 quadros: %u com lista, %u com a malha inteira; %u trocas de celula", (unsigned)d->listed, (unsigned)d->whole, (unsigned)d->built);
        d->whole = d->listed = d->built = 0;
    }
    int c = pk_vis_cell(&d->v, eye);
    Slot *s = NULL;
    if (c >= 0) {
        for (int i = 0; i < SLOTS && !s; i++) if (d->s[i].cell == c) s = &d->s[i];
        if (!s) {   /* a mais antiga, se a GPU ja largou */
            Slot *o = &d->s[0];
            for (int i = 1; i < SLOTS; i++) if (d->frame - d->s[i].last > d->frame - o->last) o = &d->s[i];
            if (d->frame - o->last > SAFE) {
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

/* secoes validas da instancia (mesmas guardas de pk_visdraw_section) */
static uint32_t sec_of(const PkVisDraw *d, int inst, int mesh, int sec)
{
    const PkVis *v = &d->v;
    if (!d->cur || inst < 0 || mesh < 0 || (uint32_t)inst >= v->h.ninst || (uint32_t)mesh >= v->h.nmesh || v->mesh[mesh] == NONE || v->base[inst] == NONE)
        return NONE;
    uint32_t q = v->base[inst] + (uint32_t)sec;
    return q < v->h.nsec ? q : NONE;
}

/* junta os indices visiveis da secao na sombra da CPU (nenhuma chamada GL); 1 = juntada (tab preenchida) */
static int sec_build(PkVisDraw *d, Slot *s, uint32_t q, const uint16_t *src, uint32_t nidx)
{
    const PkVis *v = &d->v;
    uint32_t most = (v->g0[q + 1] - v->g0[q]) * PK_VIS_GROUP * 3;
    if (most > nidx) most = nidx;
    if (s->used + most > d->cap) {   /* pode nao caber: conta antes de escrever */
        uint32_t c = 0;
        for (uint32_t g = v->g0[q]; g < v->g0[q + 1]; g++) c += d->map[g >> 3] >> (g & 7) & 1;
        if (s->used + c * PK_VIS_GROUP * 3 > d->cap) return 0;
    }
    s->tab[q][0] = s->used;
    s->tab[q][1] = pk_vis_gather(v, d->map, q, src, nidx, s->p + s->used);
    s->used += s->tab[q][1];
    d->pending = 1;
    return 1;
}

void pk_visdraw_prep(PkVisDraw *d, int inst, int mesh, int sec, uint32_t first_index, uint32_t nidx)
{
    if (!d) return;
    uint32_t q = sec_of(d, inst, mesh, sec);
    if (q == NONE) return;
    Slot *s = d->cur;
    if (s->tab[q][0] != NONE) return;
    sec_build(d, s, q, d->v.idx + d->v.mesh[mesh] + first_index, nidx);
}

void pk_visdraw_commit(PkVisDraw *d)
{
    if (!d || !d->pending) return;
    d->pending = 0;
    Slot *s = d->cur;
    if (!s || !s->used) return;
    /* um unico envio do bloco [0, used): glBufferData aloca armazenamento novo (a GPU continua com o
     * antigo, sem sincronizar) e leva a sombra inteira. Antes era um glBufferSubData por secao nesse
     * mesmo IBO ainda em uso (o driver copiava ~2,7 MB a cada um: 195-323 ms por troca de celula). */
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)((size_t)s->used * 2u), s->p, GL_DYNAMIC_DRAW);
}

int pk_visdraw_section(PkVisDraw *d, int inst, int mesh, int sec, uint32_t first_index, uint32_t nidx, unsigned *ibo, uint32_t *first, uint32_t *n)
{
    Slot *s = d->cur;
    uint32_t q = sec_of(d, inst, mesh, sec);
    if (q == NONE) return 0;
    if (s->tab[q][0] == NONE) {
        if (!sec_build(d, s, q, d->v.idx + d->v.mesh[mesh] + first_index, nidx)) return 0;
        pk_visdraw_commit(d);   /* secao fora da preparacao da celula: envia na hora */
    }
    *ibo = s->ibo;
    *first = s->tab[q][0];
    *n = s->tab[q][1];
    return 1;
}
