/*
 * Android ARM64 port of upstream src/gfx/pk_post.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f).
 * License: GNU GPL v3 or later (see upstream LICENSE). Authors: Jenova776/pukey-goddess-vita.
 *
 * Port changes (Android GLES 3.0):
 *  - no <vitaGL.h>/<psp2/...>/SceGxmTexture/GL_CG_*: GL through <GLES3/gl3.h> and
 *    platform/android_gles.h;
 *  - the 18 Cg programs (including the generated 8/12-tap DoF variants) live in
 *    android_shaders_post.h and are linked with android_gl_link_program(); every
 *    sampler uniform (uTex, uT1..uT4) is checked and bound to unit 0..4;
 *  - targets are GL_RGBA8 textures; the scene depth and the static-cache depth are
 *    GL_DEPTH_COMPONENT24 textures attached with glFramebufferTexture2D (no VitaGL
 *    surface/GXM hack). P_STATIC samples the cache depth directly: no 32-pixel GXM
 *    pitch padding, so uA.x = 1;
 *  - no fixed 960x544: the frame size is g_fb_w x g_fb_h (pk_post_resize(), default
 *    1920x1080, w/h <= 0 queries GL_VIEWPORT). The scene chain (scene/out, half/dof,
 *    quarter targets, static-cache) scales with it; the small auxiliary targets that
 *    were fixed in the original (64x32 bloom, 96x54 mosaic cells) keep their sizes;
 *  - shader cache/compiler calls replaced by android_gl_link_program(); logging via
 *    pk_logf(); benchmark marks kept.
 */
#include "pk_post.h"

#include <GLES3/gl3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "android_gles.h"
#include "android_shaders_post.h"
#include "pk_bench.h"
#include "pk_log.h"
#include "pk_shlab.h"

/* Cena em textura RGBA8 -> metade (linear) -> desfoque -> composicao na tela.
 * Alfa da cena (escrito pelos shaders do pk_world): 0..127 = saturate(1 - foco/z) * 127; +128 = superficie emissiva.
 * Na UE o bloom e a vinheta entram em linear, antes da curva de tom. So o Event000 faz isso de verdade (P_COMP_EV inverte a
 * curva por canal). APROXIMACAO nos outros: a composicao trabalha na cor de tela, sem inverter a curva T (desvio medido
 * contra T(c + b) e T(c w), c de 0 a 5,2): bloom y + T(b) - y T(b), medio 1,7/255, maximo 19; vinheta y q / (1 - y (1 - q)) com
 * q = w^1,2, medio 0,7/255, maximo 15. */
#define PK_POST_DEFAULT_W 1920
#define PK_POST_DEFAULT_H 1080
#define PK_POST_BL_W 64      /* bloom grosso (T_BS/T_BW), fixo como no original */
#define PK_POST_BL_H 32
#define PK_POST_MOS_W 96     /* cena do mosaico do L4: celulas de 10 px de 960; o shader usa passos de 0,1 texel */
#define PK_POST_MOS_H 54

static int g_low;            /* cena 3D e efeitos em 3/4 do quadro */
static int g_fb_w = PK_POST_DEFAULT_W, g_fb_h = PK_POST_DEFAULT_H;   /* tamanho do quadro (SW x SH) */
static int g_sizes_ok;

enum { T_SCENE = 0, T_OUT, T_OUT2, T_HALF, T_DOF, T_BL0, T_BL1, T_BS0, T_BS1, T_BW0, T_BW1, T_GLOW, T_WAVE, T_LK0, T_LK1, T_MOS, T_COUNT };
static int k_size[T_COUNT][2];
#define RW k_size[T_SCENE][0]
#define RH k_size[T_SCENE][1]

/* A ordem e a de AndroidPostProgram (android_shaders_post.h == enum do pk_post.c). */
_Static_assert(ANDROID_POST_SHADER_COUNT == P_COUNT, "android_shaders_post.h fora de sincronia com o enum P_*");

static GLuint g_tex[T_COUNT], g_fbo[T_COUNT], g_depth, g_prog[P_COUNT];
static GLint  g_u[P_COUNT][3];   /* uA, uB, uC */
/* samplers declarados por programa, na ordem uTex, uT1..: todos tem de existir depois do link */
static const int k_samplers[P_COUNT] = {
    1, /* P_HALF */   1, /* P_DOF */    1, /* P_MASK */   1, /* P_FINE */    1, /* P_SHRINK */ 1, /* P_GAUSS */
    3, /* P_COMP */   2, /* P_DRUNK */  1, /* P_RADIAL */ 1, /* P_NEGA */    5, /* P_COMP_EV */ 1, /* P_COPY */
    3, /* P_GLOW */   3, /* P_WAVE */   4, /* P_COMPW */  1, /* P_DOF12 */   1, /* P_SKILL */   2  /* P_STATIC */
};
static int    g_look_key, g_look_odd;
static int    g_state;           /* 0 nao criado, 1 ok, -1 desligado */

/* tamanhos derivados de g_fb_w x g_fb_h; em 960x544 reproduzem a tabela do original */
static void compute_sizes(void)
{
#ifdef __ANDROID__
    /* Android: sem downscale 3/4 (Vita) - cena 3D e efeitos em 100% do quadro */
    int w = g_fb_w;
    int h = g_fb_h;
#else
    int w = g_low ? (g_fb_w * 3) / 4 : g_fb_w;
    int h = g_low ? (g_fb_h * 3) / 4 : g_fb_h;
#endif
    int hw = w / 2, hh = h / 2;
    int qw = g_fb_w / 4, qh = g_fb_h / 4;
    if (hw < 1) hw = 1;
    if (hh < 1) hh = 1;
    if (qw < 1) qw = 1;
    if (qh < 1) qh = 1;
    k_size[T_SCENE][0] = w;              k_size[T_SCENE][1] = h;
    k_size[T_OUT][0] = w;                k_size[T_OUT][1] = h;
    k_size[T_OUT2][0] = w;               k_size[T_OUT2][1] = h;
    k_size[T_HALF][0] = hw;              k_size[T_HALF][1] = hh;
    k_size[T_DOF][0] = hw;               k_size[T_DOF][1] = hh;
    k_size[T_BL0][0] = qw;               k_size[T_BL0][1] = qh;
    k_size[T_BL1][0] = qw;               k_size[T_BL1][1] = qh;
    k_size[T_BS0][0] = PK_POST_BL_W;     k_size[T_BS0][1] = PK_POST_BL_H;
    k_size[T_BS1][0] = PK_POST_BL_W;     k_size[T_BS1][1] = PK_POST_BL_H;
    k_size[T_BW0][0] = PK_POST_BL_W;     k_size[T_BW0][1] = PK_POST_BL_H;
    k_size[T_BW1][0] = PK_POST_BL_W;     k_size[T_BW1][1] = PK_POST_BL_H;
    k_size[T_GLOW][0] = qw;              k_size[T_GLOW][1] = qh;
    k_size[T_WAVE][0] = qw;              k_size[T_WAVE][1] = qh;
    k_size[T_LK0][0] = qw;               k_size[T_LK0][1] = qh;
    k_size[T_LK1][0] = qw;               k_size[T_LK1][1] = qh;
    k_size[T_MOS][0] = PK_POST_MOS_W;    k_size[T_MOS][1] = PK_POST_MOS_H;
}

static void ensure_sizes(void)
{
    if (!g_sizes_ok) {
        compute_sizes();
        g_sizes_ok = 1;
    }
}

static void destroy_targets(void)
{
    glDeleteFramebuffers(T_COUNT, g_fbo);
    glDeleteTextures(T_COUNT, g_tex);
    glDeleteTextures(1, &g_depth);
    memset(g_fbo, 0, sizeof(g_fbo));
    memset(g_tex, 0, sizeof(g_tex));
    g_depth = 0;
}

static void make_targets(void)
{
    glGenTextures(T_COUNT, g_tex);
    glGenFramebuffers(T_COUNT, g_fbo);
    g_depth = 0;
    for (int i = 0; i < T_COUNT && g_state > 0; i++) {
        if (k_size[i][0] < 1 || k_size[i][1] < 1) {
            pk_logf("[POST] alvo %d invalido (%dx%d)", i, k_size[i][0], k_size[i][1]);
            g_state = -1;
            break;
        }
        glBindTexture(GL_TEXTURE_2D, g_tex[i]);
        GLint fl = i == T_SCENE || i == T_MOS ? GL_NEAREST : GL_LINEAR;   /* o alfa da cena tem um bit de marca: nunca filtrar */
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, fl);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, fl);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, k_size[i][0], k_size[i][1], 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glBindFramebuffer(GL_FRAMEBUFFER, g_fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_tex[i], 0);
        if (i == T_SCENE) {
            glGenTextures(1, &g_depth);
            glBindTexture(GL_TEXTURE_2D, g_depth);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, RW, RH, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, g_depth, 0);
        }
        GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (st != GL_FRAMEBUFFER_COMPLETE) { pk_logf("[POST] framebuffer %d: 0x%x", i, (unsigned)st); g_state = -1; }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

static void static_free(void);

static int init(void)
{
    if (g_state) return g_state > 0;
    g_state = 1;
    ensure_sizes();
    FILE *f = fopen("ux0:data/pukey/post_off", "rb");
    if (f) { fclose(f); g_state = -1; pk_logf("[POST] desligado (post_off)"); return 0; }
    static const char *const names[5] = { "uTex", "uT1", "uT2", "uT3", "uT4" };
    for (int i = 0; i < P_COUNT && g_state > 0; i++) {
        const AndroidPostShader *sh = &kAndroidPostShaders[i];
        char log[512] = "";
        g_prog[i] = android_gl_link_program(sh->vs, sh->fs, log, sizeof(log));
        if (!g_prog[i]) {
            pk_logf("[POST] shader %d (%s) nao compilou: %s", i, sh->name, log);
            g_state = -1;
            break;
        }
        g_u[i][0] = glGetUniformLocation(g_prog[i], "uA");
        g_u[i][1] = glGetUniformLocation(g_prog[i], "uB");
        glUseProgram(g_prog[i]);
        for (int k = 0; k < 5; k++) {
            GLint l = glGetUniformLocation(g_prog[i], names[k]);
            if (l >= 0) glUniform1i(l, k);
            if (k < k_samplers[i] && l < 0) {
                pk_logf("[POST] %s: sampler %s ausente no programa ligado", sh->name, names[k]);
                g_state = -1;
            }
        }
        pk_shlab_note(g_prog[i], sh->name);
    }
    glUseProgram(0);
    if (g_state < 0) return 0;
    make_targets();
    if (g_state < 0) { destroy_targets(); return 0; }
    pk_logf("[POST] pronto (%dx%d, %d programas)", g_fb_w, g_fb_h, (int)P_COUNT);
    return 1;
}

static GLuint g_scr_fbo;            /* destino do ultimo passe (0 = tela), ver pk_uiw_frame_begin */
static int    g_scr_w, g_scr_h;     /* 0 = dimensoes do quadro atual (g_fb_w x g_fb_h) */
static int    g_out_x, g_out_y, g_out_w, g_out_h;   /* viewport 16:9 centrado no FBO 0 (pk_post_set_viewport) */

void pk_post_set_viewport(int x, int y, int w, int h)
{
    g_out_x = x;
    g_out_y = y;
    g_out_w = w > 0 ? w : 0;
    g_out_h = h > 0 ? h : 0;
}

/* Viewport do passe final: FBO 0 usa o retangulo centrado; FBO menor (fundo dos menus) usa o tamanho dele. */
static void screen_viewport(void)
{
    if (g_scr_fbo != 0) {
        int w = g_scr_w > 0 ? g_scr_w : g_fb_w;
        int h = g_scr_h > 0 ? g_scr_h : g_fb_h;
        glViewport(0, 0, w, h);
    } else {
        int w = g_out_w > 0 ? g_out_w : g_fb_w;
        int h = g_out_h > 0 ? g_out_h : g_fb_h;
        glViewport(g_out_x, g_out_y, w, h);
    }
}

/* Define o quadro: w/h <= 0 consultam GL_VIEWPORT. Recria os alvos se o post ja estiver ativo. */
int pk_post_resize(int w, int h)
{
    if (w <= 0 || h <= 0) {
        GLint vp[4] = { 0, 0, 0, 0 };
        glGetIntegerv(GL_VIEWPORT, vp);
        w = vp[2] > 0 ? (int)vp[2] : PK_POST_DEFAULT_W;
        h = vp[3] > 0 ? (int)vp[3] : PK_POST_DEFAULT_H;
    }
    if (w < 16 || h < 16) return 0;
    if (g_sizes_ok && w == g_fb_w && h == g_fb_h) return g_state >= 0;
    if (g_state > 0) {
        glFinish();
        static_free();
        destroy_targets();
    }
    g_fb_w = w;
    g_fb_h = h;
    compute_sizes();
    g_sizes_ok = 1;
    g_look_key = 0;
    if (g_state > 0) {
        make_targets();
        if (g_state < 0) { destroy_targets(); return 0; }
        return 1;
    }
    return g_state == 0;
}

void pk_post_set_low(int low)
{
#ifdef __ANDROID__
    low = 0;   /* Android roda em 100% (1080p), sem downscale 3/4 */
#endif
    low = low != 0;
    if (low == g_low) return;
    g_low = low;
    if (g_state > 0) {
        glFinish();
        static_free();
        destroy_targets();
    }
    compute_sizes();
    g_sizes_ok = 1;
    g_look_key = 0;
    if (g_state > 0) make_targets();
    pk_logf("[POST] cena 3D em %dx%d", RW, RH);
}

void pk_post_disable(void) { g_state = -1; }

void pk_post_set_screen(unsigned fbo, int w, int h)
{
    g_scr_fbo = fbo;
    g_scr_w = w > 0 ? w : 0;
    g_scr_h = h > 0 ? h : 0;
}

int pk_post_on(void) { return g_state >= 0; }

void pk_post_skipped(void) { g_look_key = 0; }

int pk_post_begin(void)
{
    if (!init()) return 0;
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo[T_SCENE]);
    glViewport(0, 0, RW, RH);
    glClearColor(0.05f, 0.03f, 0.06f, 0.498f);
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return 1;
}

/* ---- cena fixa guardada ----
 * Com a camera e as malhas paradas so o que se mexe (Fam em video, copos, liquido, translucidos) precisa ser desenhado de novo:
 * as malhas opacas ficam numa textura de cor mais a propria textura de profundidade dela. Quem decide se vale e o pk_world.c;
 * aqui so os alvos. No Android a profundidade e uma textura GL_DEPTH_COMPONENT24 comum (sem o pitch de 32 px do GXM). */
static GLuint g_st_tex, g_st_fbo, g_st_z;
static int    g_st_gen;   /* muda quando os alvos sao refeitos (o conteudo se perdeu) */

static void static_free(void)
{
    g_st_gen++;
    if (!g_st_tex && !g_st_fbo && !g_st_z) return;
    glDeleteFramebuffers(1, &g_st_fbo);
    glDeleteTextures(1, &g_st_tex);
    glDeleteTextures(1, &g_st_z);
    g_st_tex = g_st_fbo = g_st_z = 0;
}

int pk_post_static_gen(void) { return g_st_gen; }
void pk_post_size(int *w, int *h)
{
    ensure_sizes();
    if (w) *w = RW;
    if (h) *h = RH;
}

int pk_post_static_begin(void)
{
    if (!init()) return 0;
    if (!g_st_tex) {
        glGenTextures(1, &g_st_tex);
        glBindTexture(GL_TEXTURE_2D, g_st_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, RW, RH, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glGenTextures(1, &g_st_z);
        glBindTexture(GL_TEXTURE_2D, g_st_z);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, RW, RH, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
        glGenFramebuffers(1, &g_st_fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, g_st_fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_st_tex, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, g_st_z, 0);
        GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (st != GL_FRAMEBUFFER_COMPLETE) {
            pk_logf("[POST] cena fixa: framebuffer 0x%x", (unsigned)st);
            static_free();
            return 0;
        }
        pk_logf("[POST] cena fixa: %dx%d (cor RGBA8 + profundidade 24 bits em textura)", RW, RH);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, g_st_fbo);
    glViewport(0, 0, RW, RH);
    glClearColor(0.05f, 0.03f, 0.06f, 0.498f);
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return 1;
}

static void bind(int unit, GLuint t);

/* passes so numa parte do alvo: retangulos (pixels da cena / div, com folga) no lugar do triangulo de tela inteira */
static float g_rv[PK_DIRTY_MAX * 12];
static int   g_rn;   /* vertices; 0 = tela inteira */
static void set_rects(const PkRect *r, int n, int t, int div, int grow)
{
    g_rn = 0;
    for (int i = 0; i < n && i < PK_DIRTY_MAX; i++) {
        float v[4] = { (float)(r[i].x0 / div - grow), (float)(r[i].y0 / div - grow), (float)(r[i].x1 / div + grow), (float)(r[i].y1 / div + grow) };
        for (int k = 0; k < 4; k++) {
            float s = (float)k_size[t][k & 1];
            v[k] = (v[k] < 0.0f ? 0.0f : v[k] > s ? s : v[k]) / s * 2.0f - 1.0f;
        }
        const float q[12] = { v[0], v[1], v[2], v[1], v[2], v[3], v[0], v[1], v[2], v[3], v[0], v[3] };
        memcpy(g_rv + g_rn * 2, q, sizeof(q));
        g_rn += 6;
    }
}

/* comeca a cena do quadro (no lugar do pk_post_begin) com a copia da cena fixa. So retangulos: a cor do quadro anterior fica fora
 * deles, e a profundidade 0 (plano proximo) la faz todo desenho seguinte ser recusado antes do shader */
void pk_post_static_use(const PkRect *r, int n)
{
    static const float tri[6] = { -1, -1, 3, -1, -1, 3 };
    ensure_sizes();
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo[T_SCENE]);
    glViewport(0, 0, RW, RH);
    glDisable(GL_SCISSOR_TEST);
    if (n > 0) {
        glDepthMask(GL_TRUE);
        glClearDepthf(0.0f);
        glClear(GL_DEPTH_BUFFER_BIT);      /* fora dos retangulos: nada mais desenha */
        glClearDepthf(1.0f);
        set_rects(r, n, T_SCENE, 1, 0);
    }
    /* Profundidade exata do cache: copia direta do anexo de depth (glBlitFramebuffer, NEAREST) em vez de
     * gl_FragDepth + amostragem de textura de depth (nao verificado no Android e suspeito de nao gravar a
     * profundidade correta: o video em MI_Fam_Movie era recusado dentro dos dirty rects). Formatos iguais
     * (GL_DEPTH_COMPONENT24) nos dois FBOs, sem MSAA -> blit de depth valido no GLES 3.0. */
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_st_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_fbo[T_SCENE]);
    if (n > 0) {
        for (int i = 0; i < n && i < PK_DIRTY_MAX; i++) {
            const PkRect *q = &r[i];
            if (q->x0 >= q->x1 || q->y0 >= q->y1) continue;
            glBlitFramebuffer(q->x0, q->y0, q->x1, q->y1, q->x0, q->y0, q->x1, q->y1, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        }
    } else {
        glBlitFramebuffer(0, 0, RW, RH, 0, 0, RW, RH, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo[T_SCENE]);
    glViewport(0, 0, RW, RH);
    /* cor do cache: passe sem profundidade (o depth ja veio pelo blit acima) */
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_FALSE);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glUseProgram(g_prog[P_STATIC]);
    bind(0, g_st_tex);
    if (g_u[P_STATIC][0] >= 0) glUniform4fv(g_u[P_STATIC][0], 1, (float[4]){ 1.0f, 0.0f, 0.0f, 0.0f });
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, n > 0 ? g_rv : tri);
    glDrawArrays(GL_TRIANGLES, 0, n > 0 ? g_rn : 3);
    g_rn = 0;
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

void pk_post_warm(void) { init(); }

/* linhas espalhadas da cena do quadro, para conferir a cena guardada contra a desenhada inteira */
static int read_rows(int t, unsigned char *px, int rows, int y0, int y1)
{
    int w = k_size[t][0], h = k_size[t][1];
    y0 = y0 < 0 ? 0 : y0;
    y1 = y1 > h || y1 <= y0 ? h : y1;
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo[t]);
    glFinish();
    for (int i = 0; i < rows; i++)
        glReadPixels(0, y0 + (2 * i + 1) * (y1 - y0) / (2 * rows), w, 1, GL_RGBA, GL_UNSIGNED_BYTE, px + i * w * 4);
    return w * rows * 4;
}

int pk_post_read_scene(unsigned char *px, int rows, const PkRect *in)
{
    ensure_sizes();
    return read_rows(T_SCENE, px, rows, in ? in->y0 : 0, in ? in->y1 : RH);
}

int pk_post_diff(const unsigned char *a, const unsigned char *b, int n, int tol, int *max)
{
    int d = 0;
    *max = 0;
    for (int i = 0; i < n; i++) {
        int e = a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
        if (e > *max) *max = e;
        d += e > tol;
    }
    return d;
}

static void bind(int unit, GLuint t)
{
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, t);
    glActiveTexture(GL_TEXTURE0);
}

static void scene_filter(GLint f)
{
    glBindTexture(GL_TEXTURE_2D, g_tex[T_SCENE]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
}

/* desenha o programa em dst (-1 = tela) lendo a textura */
static void pass_tex(int prog, GLuint tex, int dst, const float a[4], const float b[4])
{
    static const float tri[6] = { -1, -1, 3, -1, -1, 3 };
    glBindFramebuffer(GL_FRAMEBUFFER, dst < 0 ? g_scr_fbo : g_fbo[dst]);
    if (dst < 0) {
        screen_viewport();
    } else {
        glViewport(0, 0, k_size[dst][0], k_size[dst][1]);
    }
    glUseProgram(g_prog[prog]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    if (a && g_u[prog][0] >= 0) glUniform4fv(g_u[prog][0], 1, a);
    if (b && g_u[prog][1] >= 0) glUniform4fv(g_u[prog][1], 1, b);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, g_rn ? g_rv : tri);
    glDrawArrays(GL_TRIANGLES, 0, g_rn ? g_rn : 3);
    pk_bench_mark(1 + (prog == P_COMPW ? P_COMP : prog == P_WAVE ? P_DRUNK : prog == P_GLOW ? P_GAUSS : prog == P_DOF12 ? P_DOF : prog));
}

static void pass(int prog, int src, int dst, const float a[4], const float b[4]) { pass_tex(prog, g_tex[src], dst, a, b); }

static void gauss(int src, int tmp, int dst, float sigma)   /* sigma em fracao da largura */
{
    float s = sigma * 0.5f;
    pass(P_GAUSS, src, tmp, (float[4]){ s, 0, 0, 0 }, NULL);
    pass(P_GAUSS, tmp, dst, (float[4]){ 0, s * (float)g_fb_w / (float)g_fb_h, 0, 0 }, NULL);
}

static int blur_on(const PkPostParams *p) { return !(g_bench.flags & BF_NODOF) && p->focal > 0.0f && p->coc * (float)g_fb_w >= 0.5f; }
static int bloom_on(const PkPostParams *p) { return !(g_bench.flags & BF_NOBLOOM) && p->emi[0] + p->emi[1] + p->emi[2] > 0.0f; }

/* metade + desfoque (so nos retangulos, com o raio do desfoque de folga) e brilho */
static void soft_passes(const PkPostParams *p, int part)
{
    if (blur_on(p)) {
        if (part) set_rects(p->rect, p->nrect, T_HALF, 2, 0);
        pass(P_HALF, T_SCENE, T_HALF, (float[4]){ 0.5f / RW, 0.5f / RH, 0, 0 }, NULL);
        if (part) set_rects(p->rect, p->nrect, T_DOF, 2, (int)ceilf(p->coc * (float)k_size[T_DOF][0]) + 2);
        pass(p->coc * (float)g_fb_w > 9.5f ? P_DOF12 : P_DOF, T_HALF, T_DOF, (float[4]){ p->coc, p->coc * (float)g_fb_w / (float)g_fb_h, p->coc * (float)g_fb_w, 0 }, NULL);
        g_rn = 0;
    }
    if (bloom_on(p) && !(part && p->bloom_same)) {
        int div = RW / k_size[T_BL0][0];   /* 3 ou 4, exato nos dois lados */
        if (part) set_rects(p->rect, p->nrect, T_BL0, div, 2);
        pass(P_MASK, T_SCENE, T_BL0, (float[4]){ 0.5f / g_fb_w, 0.5f / g_fb_h, 0, 0 }, NULL);
        if (part) set_rects(p->rect, p->nrect, T_BL1, div, 5);
        pass(P_FINE, T_BL0, T_BL1, (float[4]){ 1.5f / (float)k_size[T_BL0][0], 1.5f / (float)k_size[T_BL0][1], 0, 0 }, NULL);
        g_rn = 0;
        pass(P_SHRINK, T_BL0, T_BS0, (float[4]){ 0.25f / (float)k_size[T_BS0][0], 0.25f / (float)k_size[T_BS0][1], 0, 0 }, NULL);
        /* sigma da UE = tamanho x 4 % x 0,5 / sqrt(33,4): 10 -> 3,46 % da largura; 30 e 64 -> 10,4 e 22,1 (juntas: 16,1) */
        gauss(T_BS0, T_BS1, T_BW0, 0.0346f);
        gauss(T_BW0, T_BS1, T_BW1, 0.157f);   /* 0,161 menos o que ja tem */
    }
}

static void glow_pass(const PkPostParams *p, const float emi[4])
{
    const float ar = (float)g_fb_h / (float)g_fb_w, sc = sqrtf(2.0f) / sqrtf(1.0f + ar * ar) * p->vignette;
    bind(1, g_tex[T_BW0]); bind(2, g_tex[T_BW1]);
    pass(P_GLOW, T_BL1, T_GLOW, (float[4]){ sc, sc * ar, 0, 0 }, emi);
}

static int g_part_bad;

void pk_post_shutdown(void)
{
    /* A failed link or a disabled effect can still own programs and targets. */
    pk_post_set_screen(0, 0, 0);
    pk_post_set_viewport(0, 0, 0, 0);
    static_free();
    if (g_state) destroy_targets();
    for (int i = 0; i < P_COUNT; i++)
        if (g_prog[i]) glDeleteProgram(g_prog[i]);
    memset(g_prog, 0, sizeof(g_prog));
    memset(g_u, 0, sizeof(g_u));
    memset(k_size, 0, sizeof(k_size));
    g_fb_w = PK_POST_DEFAULT_W;
    g_fb_h = PK_POST_DEFAULT_H;
    g_low = g_sizes_ok = g_look_key = g_look_odd = 0;
    g_st_gen = g_rn = g_part_bad = g_state = 0;
}
int pk_post_verify_bad(void) { return g_part_bad; }

/* os passes parciais tem de deixar o mesmo que os inteiros: compara linhas das texturas de desfoque e de brilho */
static void soft_verify(const PkPostParams *p, const float emi[4])
{
    enum { ROWS = 12 };
    static const char *const nm[3] = { "desfoque", "brilho fino", "brilho" };
    static const int t[3] = { T_DOF, T_BL1, T_GLOW };
    size_t sz[3], off[3], total = 0;
    for (int i = 0; i < 3; i++) {
        sz[i] = (size_t)k_size[t[i]][0] * 4u * (size_t)ROWS;
        off[i] = total;
        total += 2u * sz[i];
    }
    unsigned char *a = malloc(total);
    if (!a) return;
    int n[3], y0 = p->rect[0].y0 / 2 - 8, y1 = p->rect[0].y1 / 2 + 8;
    for (int i = 0; i < 3; i++) n[i] = read_rows(t[i], a + off[i], ROWS, i ? 0 : y0, i ? k_size[t[i]][1] : y1);
    soft_passes(p, 0);
    if (!p->event000) glow_pass(p, emi);
    for (int i = 0; i < 3; i++) {
        read_rows(t[i], a + off[i] + sz[i], ROWS, i ? 0 : y0, i ? k_size[t[i]][1] : y1);
        int max, d = pk_post_diff(a + off[i], a + off[i] + sz[i], n[i], 1, &max);
        g_part_bad |= d > n[i] / 1000;
        pk_logf("[POST] parcial x inteiro, %s: maior diferenca %d, %d de %d acima de 1%s", nm[i], max, d, n[i], i && p->bloom_same ? " (nao refeito)" : "");
    }
    free(a);
}

/* visual do nivel 4: programa sem mosaico x programa completo com peso 0 */
static void look_verify(PkPostParams p, unsigned src, int dst, const unsigned ax[3])
{
    enum { ROWS = 24 };
    size_t sz = (size_t)RW * 4u * (size_t)ROWS;
    unsigned char *a = malloc(3u * sz), *b = a ? a + sz : NULL, *c = a ? b + sz : NULL;
    if (!a) return;
    int n = read_rows(dst, c, ROWS, 0, RH), m1, m2;   /* c = o quadro como estava (com mosaico) */
    p.mosaic = 0;
    glViewport(0, 0, RW, RH);
    pk_look_draw(&p, 0, src, g_tex[T_SCENE], ax);
    read_rows(dst, a, ROWS, 0, RH);
    pk_look_all = 1;
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo[T_LK0]);
    glViewport(0, 0, k_size[T_LK0][0], k_size[T_LK0][1]);
    pk_look_draw(&p, 1, src, g_tex[T_SCENE], ax);
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo[dst]);
    glViewport(0, 0, RW, RH);
    pk_look_draw(&p, 0, src, g_tex[T_SCENE], ax);
    pk_look_all = 0;
    read_rows(dst, b, ROWS, 0, RH);
    int d = pk_post_diff(a, b, n, 0, &m1), e = pk_post_diff(c, b, n, 0, &m2);
    pk_logf("[LOOK] nivel 4 sem mosaico, programa curto x completo: %d de %d diferentes (maior %d); com x sem mosaico: %d (maior %d)", d, n, m1, e, m2);
    free(a);
}

void pk_post_end(const PkPostParams *p)
{
    ensure_sizes();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glActiveTexture(GL_TEXTURE0);
    int dof = blur_on(p), bloom = bloom_on(p), part = !p->same && p->nrect > 0;
    if (!p->same) soft_passes(p, part);
    const float ar = (float)g_fb_h / (float)g_fb_w, sc = sqrtf(2.0f) / sqrtf(1.0f + ar * ar) * p->vignette;
    const float e = bloom ? 0.2f / 6.0f : 0.0f, px = dof ? p->coc * (float)g_fb_w : 0.0f;
    const float emi[4] = { p->emi[0] * e, p->emi[1] * e, p->emi[2] * e, px };
    const PkDrunkMat *dm = g_bench.flags & BF_NODRUNK ? NULL : p->drunk;
    int radial = p->radial > 0.0f, look = p->look && p->look_a > 0.0f;
    int nega = p->nega > 0.0f || p->zoom > 0.0f || p->shift > 0.0f;
    if (dm) {
        bind(1, p->tex_mask);
        bind(2, p->tex_dark ? p->tex_dark : p->tex_mask);
        pass_tex(P_WAVE, p->tex_wave, T_WAVE, (float[4]){ p->drunk_uv, 0, dm->full, dm->bright },
                 (float[4]){ dm->vig, p->tex_dark ? p->dark_add : 2.0f, p->tex_dark ? p->dark_mul : 1.0f, 0 });
    }
    int after = p->event000 && dm;   /* ondas num passe proprio */
    int left = after + radial + look + nega + (g_low || p->lens > 0.0f), cur = T_OUT;   /* passes depois da composicao: alternam T_OUT e T_OUT2 */
#define NEXT (--left ? (cur == T_OUT ? T_OUT2 : T_OUT) : -1)
    int first = left ? T_OUT : -1;
    if (p->event000) {
        bind(1, g_tex[T_DOF]); bind(2, g_tex[T_BL1]); bind(3, g_tex[T_BW0]); bind(4, g_tex[T_BW1]);
        pass(P_COMP_EV, T_SCENE, first, (float[4]){ sc, sc * ar, px, 0 }, emi);
        if (after) {
            int d = NEXT;
            bind(1, g_tex[T_WAVE]);
            pass(P_DRUNK, cur, d, (float[4]){ dm->wave * 2.0f, 0, 0, 0 }, NULL);
            cur = d;
        }
    } else {
        if (!p->same && !(part && p->bloom_same)) {
            glow_pass(p, emi);
        }
        bind(1, g_tex[T_DOF]); bind(2, g_tex[T_GLOW]);
        if (dm) {   /* leitura deslocada: a cena precisa de filtro (o bit de marca do alfa se mistura so na borda dos emissivos) */
            bind(3, g_tex[T_WAVE]);
            scene_filter(GL_LINEAR);
            pass(P_COMPW, T_SCENE, first, (float[4]){ dm->wave * 2.0f, 0, 0, 0 }, emi);
            scene_filter(GL_NEAREST);
        } else pass(P_COMP, T_SCENE, first, (float[4]){ 0, 0, 0, 0 }, emi);
    }
    if (radial) {
        int d = NEXT;
        pass(P_RADIAL, cur, d, (float[4]){ p->center[0], 1.0f - p->center[1], p->radial * 0.25f / 15.0f, 0 }, NULL);
        cur = d;
    }
    if (look) {
        /* partes suaves em 1/4 do quadro, uma por quadro (as duas quando o visual acabou de entrar ou mudar), depois o passe final */
        const unsigned ax[3] = { g_tex[T_LK0], g_tex[T_LK1], g_tex[T_MOS] };
        int key = p->look * 4 + p->look_mode, all = key != g_look_key;
        g_look_key = key;
        g_look_odd ^= 1;
        if (p->look == 4 && p->look_mode == 1 && p->mosaic) pass(P_COPY, cur, T_MOS, (float[4]){ 0, 0, 0, 0 }, NULL);
        glViewport(0, 0, k_size[T_LK0][0], k_size[T_LK0][1]);
        for (int n = 1; n <= 2; n++) {
            if (!pk_look_has(p, n) || (!all && n - 1 != g_look_odd && pk_look_has(p, 3 - n))) continue;
            glBindFramebuffer(GL_FRAMEBUFFER, g_fbo[T_LK0 + n - 1]);
            pk_look_draw(p, n, g_tex[cur], g_tex[T_SCENE], ax);
        }
        int d = NEXT;
        glBindFramebuffer(GL_FRAMEBUFFER, d < 0 ? g_scr_fbo : g_fbo[d]);
        if (d < 0) screen_viewport();
        else glViewport(0, 0, RW, RH);
        pk_look_draw(p, 0, g_tex[cur], g_tex[T_SCENE], ax);
        pk_bench_mark(13);
        if (p->verify > 1 && d >= 0 && p->look == 4 && p->look_mode == 1) look_verify(*p, g_tex[cur], d, ax);
        cur = d;
    } else g_look_key = 0;
    if (nega) {
        int d = NEXT;
        pass(P_NEGA, cur, d, (float[4]){ p->nega, p->zoom, p->shift, 0 }, NULL);
        cur = d;
    }
    if (p->lens > 0.0f) pass(P_SKILL, cur, -1, (float[4]){ p->lens * 4.0f, 0, 0, 0 }, NULL);
    else if (g_low) pass(P_COPY, cur, -1, (float[4]){ 0, 0, 0, 0 }, NULL);
#undef NEXT
    if (part && p->verify) {
        glEnableVertexAttribArray(0);
        soft_verify(p, emi);
        glBindFramebuffer(GL_FRAMEBUFFER, g_scr_fbo);
        screen_viewport();
    }
    glDisableVertexAttribArray(0);
    glUseProgram(0);
}
