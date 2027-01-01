#ifndef PK_WUNDO_H
#define PK_WUNDO_H

/* [WMUNDO] diagnostico minimo de quadros longos do mundo (Android, overlay only).
 * Loga UMA linha por quadro com mundo >= 80 ms, no maximo 1 vez por segundo e 40 linhas por sessao.
 * Todos os tempos vem de android_time_us() (CLOCK_MONOTONIC, platform/android_platform.c:10-14).
 * Nao faz glFinish, nao le caminhos, nao altera comportamento de jogo. */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PK_WUNDO_LONG_US      80000u   /* limiar do quadro longo (mundo) */
#define PK_WUNDO_MIN_GAP_US  1000000u  /* intervalo minimo entre linhas [WMUNDO] */
#define PK_WUNDO_MAX_LINES   40u       /* limite de linhas por sessao */
#define PK_WUNDO_SLOW_TEX_US  2000u    /* get_tex >= 2 ms conta como lento */
#define PK_WUNDO_LOG_MAX      448

/* acumuladores de um quadro; zerados no inicio de todo pk_android_frame() (pk_wundo_reset) */
typedef struct {
    uint32_t ticks_us;          /* sw_light_tick + sw_glow_tick + sw_post_tick (pk_main) */
    uint32_t world_us;          /* pk_world_draw inteiro (pk_main, parede inclusiva) */
    uint32_t viewport_us;       /* apply_viewport (pk_main) */
    uint32_t mundo_us;          /* t0..depois de apply_viewport (= janela do draw_us_sum) */
    uint32_t init_us;           /* init_progs + consulta GL_VIEWPORT */
    uint32_t vis_frame_us;      /* pk_visdraw_frame (fora da cena) */
    uint32_t vis_sec_us;        /* pk_visdraw_section dentro de draw_pass (aninhado em scene_raw) */
    uint32_t scene_raw_us;      /* pk_post_static_begin/draw_pass + draw_scene (inclui quads e vis_sec) */
    uint32_t post_us;           /* pk_post_begin + pk_post_end */
    uint32_t quads_us;          /* draw_quads (aninhado em scene_raw; inclui get_tex) */
    uint32_t gettex_n;          /* chamadas get_tex no caminho de quad com tex=path e gl_tex=0 */
    uint32_t gettex_slow_n;     /* quantas dessas chamadas passaram de PK_WUNDO_SLOW_TEX_US */
    uint32_t gettex_slow_us;    /* soma so das get_tex lentas */
    uint32_t gettex_slow_max_us;/* pior get_tex lenta do quadro */
} PkWUndo;

typedef struct {
    uint64_t last_log_us;
    uint32_t suppressed;        /* quadros longos omitidos pelo intervalo/limite */
    uint32_t lines;             /* linhas [WMUNDO] ja emitidas */
} PkWUndoLog;

/* visao sem sobreposicao: vis = vis_frame + vis_sec; scene = scene_raw - vis_sec - quads;
 * rest = world - (init + vis + scene + post); quads e vis_sec ficam FORA das outras parcelas. */
typedef struct {
    uint32_t ticks_us, world_us, viewport_us, mundo_us;
    uint32_t init_us, vis_us, scene_us, post_us, quads_us, rest_us;
} PkWUndoView;

static inline void pk_wundo_zero(PkWUndo *u)
{
    if (u) memset(u, 0, sizeof(*u));
}

static inline void pk_wundo_note_gettex(PkWUndo *u, uint32_t us)
{
    if (!u) return;
    u->gettex_n++;
    if (us >= PK_WUNDO_SLOW_TEX_US) {
        u->gettex_slow_n++;
        u->gettex_slow_us += us;
        if (us > u->gettex_slow_max_us) u->gettex_slow_max_us = us;
    }
}

static inline void pk_wundo_view(const PkWUndo *u, PkWUndoView *v)
{
    if (!u || !v) return;
    uint32_t sraw = u->scene_raw_us;
    uint32_t vsec = u->vis_sec_us < sraw ? u->vis_sec_us : sraw;
    uint32_t rem = sraw - vsec;
    uint32_t q = u->quads_us < rem ? u->quads_us : rem;
    uint32_t scene = rem - q;
    uint32_t vis = u->vis_frame_us + vsec;
    uint32_t sub = u->init_us + vis + scene + u->post_us;
    uint32_t world = u->world_us;
    v->ticks_us = u->ticks_us;
    v->world_us = world;
    v->viewport_us = u->viewport_us;
    v->mundo_us = u->mundo_us;
    v->init_us = u->init_us;
    v->vis_us = vis;
    v->scene_us = scene;
    v->post_us = u->post_us;
    v->quads_us = q;
    v->rest_us = world > sub ? world - sub : 0u;
}

static inline int pk_wundo_format(char *buf, int cap, const PkWUndo *u, const PkWUndoLog *st)
{
    if (!buf || cap <= 0 || !u) return 0;
    PkWUndoView v;
    pk_wundo_view(u, &v);
    return snprintf(buf, (size_t)cap,
                    "[WMUNDO] mundo_us=%u ticks_us=%u world_us=%u viewport_us=%u vis_us=%u scene_us=%u post_us=%u "
                    "quads_us=%u rest_us=%u init_us=%u gettex_n=%u gettex_slow_n=%u slow_us=%u slow_max_us=%u sup=%u",
                    (unsigned)v.mundo_us, (unsigned)v.ticks_us, (unsigned)v.world_us, (unsigned)v.viewport_us,
                    (unsigned)v.vis_us, (unsigned)v.scene_us, (unsigned)v.post_us, (unsigned)v.quads_us,
                    (unsigned)v.rest_us, (unsigned)v.init_us, (unsigned)u->gettex_n, (unsigned)u->gettex_slow_n,
                    (unsigned)u->gettex_slow_us, (unsigned)u->gettex_slow_max_us, (unsigned)(st ? st->suppressed : 0u));
}

/* 1 = ha linha para logar (buf preenchido); atualiza sup/intervalo/limite. */
static inline int pk_wundo_take(const PkWUndo *u, PkWUndoLog *st, uint64_t now_us, char *buf, int cap)
{
    if (!u || !st || !buf || cap <= 0) return 0;
    if (u->mundo_us < PK_WUNDO_LONG_US) return 0;
    if (st->lines >= PK_WUNDO_MAX_LINES) return 0;
    if (st->last_log_us && now_us >= st->last_log_us && now_us - st->last_log_us < PK_WUNDO_MIN_GAP_US) {
        st->suppressed++;
        return 0;
    }
    if (pk_wundo_format(buf, cap, u, st) <= 0) return 0;
    st->last_log_us = now_us;
    st->suppressed = 0;
    st->lines++;
    return 1;
}

extern PkWUndo g_wundo;
void pk_wundo_reset(void);       /* zera g_wundo no inicio do quadro (pk_main.c) */
void pk_wundo_maybe_log(void);   /* emite [WMUNDO] se mundo >= 80 ms (pk_world.c) */

#endif /* PK_WUNDO_H */
