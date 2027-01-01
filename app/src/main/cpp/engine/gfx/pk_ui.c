/*
 * Android ARM64/GLES 3.2 port of upstream src/gfx/pk_ui.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f).
 * License: GNU GPL v3 or later (GPL-3.0-or-later).
 * Changes: VitaSDK/vitaGL/GXM removed; Cg shaders replaced by GLSL ES 3.00 from
 * android_shaders_ui.h via android_gl_link_program; glyph atlas is GL_R8 with
 * luminance swizzle (R,G,B = RED, A = ONE) and explicit sub-rect uploads;
 * fixed 960x544 replaced by dynamic framebuffer/viewport dimensions.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "pk_ui.h"

#include <GLES3/gl3.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "android_gles.h"
#include "android_shaders_ui.h"
#include "pk_glyph.h"
#include "pk_log.h"

#define ATLAS     PK_GLYPH_ATLAS
#define MAX_QUADS 2048
#define LAYOUT_W  1920.0f     /* a UI da UE e desenhada em 1920x1080 (escala por DPI) */
#define LAYOUT_H  1080.0f
#define FB_FALLBACK_W 1920    /* alvo nativo quando GL_VIEWPORT ainda nao esta valido */
#define FB_FALLBACK_H 1080

static int      g_sw, g_sh, g_inited;
static int      g_out_x, g_out_y, g_out_w, g_out_h, g_out_ok;
static PkGlyphCache *g_gc;               /* os pixels do atlas sao copia CPU, enviada em sub-retangulos para o GL */
static uint64_t g_now;
#define NPROG 5
static GLuint   g_tex, g_prog[NPROG], g_pat;   /* g_pat = padrao da queima */
static GLint    g_uproj[NPROG];
static GLint    g_utex[NPROG];
static GLint    g_upat = -1;
static GLuint   g_batch_tex;              /* 0 = atlas de glifos (alfa do canal R); senao textura RGBA */
static int      g_batch_mode;             /* 0 atlas, 1 RGBA, 2 video com chroma key verde, 3 queima, 4 RGBA opaca (sem mistura) */
static float    g_vtx[MAX_QUADS * 6][9];   /* x y u v r g b a w */
static int      g_nvtx;

static uint64_t ui_now_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)(ts.tv_nsec / 1000);
}

static int gl_viewport_size(int *w, int *h)
{
    GLint vp[4] = { 0, 0, 0, 0 };
    glGetIntegerv(GL_VIEWPORT, vp);
    if (vp[2] > 0 && vp[3] > 0) {
        *w = (int)vp[2];
        *h = (int)vp[3];
        return 1;
    }
    return 0;
}

/* Envia um retangulo do atlas R8. O shader de texto le .r; o swizzle R,G,B=RED/A=ONE
 * reproduz a leitura de luminancia (r,r,r,1) do G8/LUMINANCE de origem no programa de imagem (modo 4). */
static void upload_atlas_rect(int x, int y, int w, int h)
{
    GLint prev_tex = 0, prev_align = 4, prev_row = 0;
    if (!g_tex || !g_gc || !g_gc->pix || w <= 0 || h <= 0) return;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_align);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &prev_row);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, ATLAS);
    glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, w, h, GL_RED, GL_UNSIGNED_BYTE,
                    g_gc->pix + (size_t)y * ATLAS + x);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, prev_row);
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_align);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
}

/* Textura G8 linear em GL_R8: os pixels do atlas sao copia CPU e sobem por glTexSubImage2D
 * quando um glifo novo e rasterizado (ou no reset/clear do atlas). */
static int atlas_texture(void)
{
    g_gc = (PkGlyphCache *)calloc(1, sizeof(*g_gc));
    uint8_t *pix = (uint8_t *)malloc((size_t)ATLAS * ATLAS);
    if (!g_gc || !pix) {
        free(pix);
        free(g_gc);
        g_gc = NULL;
        return -1;
    }
    g_tex = android_gl_create_texture_2d(ATLAS, ATLAS, 1, NULL, 1, 1);
    if (!g_tex) {
        free(pix);
        free(g_gc);
        g_gc = NULL;
        return -2;
    }
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_RED);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_RED);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
    g_gc->pix = pix;
    pk_glyph_reset(g_gc);
    upload_atlas_rect(0, 0, ATLAS, ATLAS);
    return 0;
}

static void atlas_restart(void)
{
    pk_ui_end();
    glFinish();
    pk_glyph_clear(g_gc);
    upload_atlas_rect(0, 0, ATLAS, ATLAS);
}

void pk_ui_fonts_changed(void)
{
    if (!g_inited) return;
    glFinish();
    pk_glyph_reset(g_gc);
    upload_atlas_rect(0, 0, ATLAS, ATLAS);
}

static int make_prog(int i)
{
    char err[512] = "";
    GLint prev = 0;

    if (i < 0 || i >= NPROG) return -1;
    GLuint p = android_gl_link_program(kAndroidUiShaders[i].vs, kAndroidUiShaders[i].fs, err, sizeof(err));
    if (!p) {
        pk_logf("[UI] shader '%s' nao linkou: %s", kAndroidUiShaders[i].name, err[0] ? err : "(sem log)");
        return -1;
    }
    g_prog[i] = p;
    g_uproj[i] = glGetUniformLocation(p, "uProj");
    g_utex[i] = glGetUniformLocation(p, "uTex");
    if (i == 3) g_upat = glGetUniformLocation(p, "uPat");

    glGetIntegerv(GL_CURRENT_PROGRAM, &prev);
    glUseProgram(p);
    if (g_utex[i] >= 0) glUniform1i(g_utex[i], 0);       /* uTex -> unidade 0 (TEXUNIT0) */
    if (i == 3 && g_upat >= 0) glUniform1i(g_upat, 1);   /* uPat -> unidade 1 (TEXUNIT1) */
    glUseProgram((GLuint)prev);
    return 0;
}

int pk_ui_init(int screen_w, int screen_h)
{
    if (g_inited) return 0;
    if (screen_w <= 0 || screen_h <= 0) {
        if (g_sw > 0 && g_sh > 0) {
            screen_w = g_sw;
            screen_h = g_sh;
        } else if (!gl_viewport_size(&screen_w, &screen_h)) {
            screen_w = FB_FALLBACK_W;
            screen_h = FB_FALLBACK_H;
        }
    }
    g_sw = screen_w;
    g_sh = screen_h;
    int at = atlas_texture();
    if (at != 0) { pk_logf("[UI] sem memoria para o atlas (%d)", at); return -1; }
    static const int initial[] = { 0, 1, 2, 4 };
    int ok = 1;
    for (size_t k = 0; k < sizeof(initial) / sizeof(initial[0]); k++) {
        if (make_prog(initial[k]) != 0) { ok = 0; break; }
    }
    if (!ok) {
        for (int i = 0; i < NPROG; i++) {
            if (g_prog[i]) { glDeleteProgram(g_prog[i]); g_prog[i] = 0; }
        }
        if (g_tex) { glDeleteTextures(1, &g_tex); g_tex = 0; }
        if (g_gc) { free(g_gc->pix); free(g_gc); g_gc = NULL; }
        g_upat = -1;
        return -1;
    }
    g_inited = 1;
    pk_logf("[UI] pronto: atlas %dx%d, tela %dx%d, escala do layout %.4f", ATLAS, ATLAS, g_sw, g_sh,
            (double)pk_ui_layout_scale());
    return 0;
}

void pk_ui_shutdown(void)
{
    if (!g_inited) return;
    for (int i = 0; i < NPROG; i++) {
        if (g_prog[i]) { glDeleteProgram(g_prog[i]); g_prog[i] = 0; }
    }
    if (g_tex) { glDeleteTextures(1, &g_tex); g_tex = 0; }
    if (g_gc) { free(g_gc->pix); free(g_gc); g_gc = NULL; }
    g_pat = 0;
    g_upat = -1;
    g_nvtx = 0;
    g_inited = 0;
}

void pk_ui_set_viewport(int w, int h)
{
    if (w <= 0 || h <= 0) {
        if (!gl_viewport_size(&w, &h)) return;
    }
    if (w == g_sw && h == g_sh) return;
    pk_ui_end();   /* fecha o lote pendente com a projecao antiga antes de trocar o tamanho */
    g_sw = w;
    g_sh = h;
}

void pk_ui_set_output_rect(int x, int y, int w, int h)
{
    g_out_x = x;
    g_out_y = y;
    g_out_w = w > 0 ? w : 0;
    g_out_h = h > 0 ? h : 0;
    g_out_ok = 1;
}

float pk_ui_layout_scale(void)
{
    if (g_sw <= 0 || g_sh <= 0) return 1.0f;
    float sx = (float)g_sw / LAYOUT_W, sy = (float)g_sh / LAYOUT_H;
    return sx < sy ? sx : sy;
}

float pk_ui_points_to_px(float points) { return points * (96.0f / 72.0f) * pk_ui_layout_scale(); }

static const PkGlyphSlot *glyph_get_upload(const PkFont *face, uint32_t gi, int px4)
{
    int before = g_gc->rasters;
    const PkGlyphSlot *g = pk_glyph_get(g_gc, face, gi, px4);
    if (g && g->ok && g_gc->rasters != before) upload_atlas_rect(g->x, g->y, g->w, g->h);
    return g;
}

static const PkGlyphSlot *get_glyph(const PkFont *face, uint32_t gi, int px4)
{
    const PkGlyphSlot *g = glyph_get_upload(face, gi, px4);
    if (g) return g;
    /* cheio (atlas ou tabela): descarrega o que ja foi enfileirado com o atlas atual e recomeca */
    atlas_restart();
    g_gc->rebuilds++;
    pk_logf("[UI] atlas de glifos cheio: reconstruindo (%d)", g_gc->rebuilds);
    return glyph_get_upload(face, gi, px4);
}

static void use_tex_mode(GLuint tex, int mode)
{
    if (g_batch_tex == tex && g_batch_mode == mode) return;
    pk_ui_end();
    g_batch_tex = tex;
    g_batch_mode = mode;
}

static void use_tex(GLuint tex) { use_tex_mode(tex, tex ? 1 : 0); }

static int   g_has_rot;
static float g_rot[6];

void pk_ui_set_rotation(const float rot[4])
{
    if (!rot) { g_has_rot = 0; return; }
    const float m[6] = { rot[0], rot[1], rot[2], rot[3], -rot[1], rot[0] };
    pk_ui_set_affine(m);
}

void pk_ui_set_affine(const float m[6])
{
    g_has_rot = m != NULL;
    if (m) memcpy(g_rot, m, sizeof(g_rot));
}

static int   g_has_persp;
static float g_lens;
static float g_persp[9];

void pk_ui_set_persp(const float h[9])
{
    g_has_persp = h != NULL;
    if (h) memcpy(g_persp, h, sizeof(g_persp));
}

void pk_ui_set_lens(float k) { g_lens = k; }

/* a lente do pos-processo le a cena em q = p (1 + k |p|2) (uv a partir do centro): um ponto que estava em q aparece no p que
 * resolve a conta. Usa as dimensoes fisicas atuais do framebuffer. */
static void lens_point(float *x, float *y, float w)
{
    if (g_sw <= 0 || g_sh <= 0) return;
    float qx = *x / (w * (float)g_sw) - 0.5f, qy = *y / (w * (float)g_sh) - 0.5f;
    float q = sqrtf(qx * qx + qy * qy), p = q;
    if (q < 1e-4f) return;
    for (int i = 0; i < 4; i++) p -= (p + g_lens * p * p * p - q) / (1.0f + 3.0f * g_lens * p * p);
    *x = (qx * p / q + 0.5f) * w * (float)g_sw;
    *y = (qy * p / q + 0.5f) * w * (float)g_sh;
}

static void push_quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t rgba)
{
    if (g_nvtx + 6 > MAX_QUADS * 6) { GLuint t = g_batch_tex; int m = g_batch_mode; pk_ui_end(); g_batch_tex = t; g_batch_mode = m; }
    float r = (float)(rgba >> 24) / 255.0f, gg = (float)((rgba >> 16) & 255) / 255.0f;
    float b = (float)((rgba >> 8) & 255) / 255.0f, a = (float)(rgba & 255) / 255.0f;
    const float q[6][4] = { { x0, y0, u0, v0 }, { x1, y0, u1, v0 }, { x1, y1, u1, v1 },
                            { x0, y0, u0, v0 }, { x1, y1, u1, v1 }, { x0, y1, u0, v1 } };
    for (int i = 0; i < 6; i++) {
        float *v = g_vtx[g_nvtx++];
        v[0] = q[i][0]; v[1] = q[i][1]; v[2] = q[i][2]; v[3] = q[i][3];
        if (g_has_rot) {
            v[0] = g_rot[0] * q[i][0] + g_rot[4] * q[i][1] + g_rot[2];
            v[1] = g_rot[1] * q[i][0] + g_rot[5] * q[i][1] + g_rot[3];
        }
        v[4] = r; v[5] = gg; v[6] = b; v[7] = a;
        v[8] = 1.0f;
        if (g_has_persp) {   /* x, y e w: a GPU divide e recorta o que passa atras da camera */
            float x = v[0], y = v[1];
            v[0] = g_persp[0] * x + g_persp[3] * y + g_persp[6];
            v[1] = g_persp[1] * x + g_persp[4] * y + g_persp[7];
            v[8] = g_persp[2] * x + g_persp[5] * y + g_persp[8];
            if (g_lens > 0.0f && v[8] > 1.0f) lens_point(&v[0], &v[1], v[8]);
        }
    }
}

void pk_ui_begin(void)
{
    /* UI sempre vai para o retangulo 16:9 centrado quando o alvo e o framebuffer padrao;
     * desenho em FBO (ex.: BackgroundBlur) mantem o viewport definido pelo chamador. */
    if (g_out_ok) {
        GLint fbo = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
        if (fbo == 0) {
            int ow = g_out_w > 0 ? g_out_w : g_sw;
            int oh = g_out_h > 0 ? g_out_h : g_sh;
            if (ow > 0 && oh > 0) glViewport(g_out_x, g_out_y, ow, oh);
        }
    }
    g_nvtx = 0;
    g_batch_tex = 0;
    g_batch_mode = 0;
    g_now = ui_now_us();
}

void pk_ui_rect(float x, float y, float w, float h, uint32_t rgba)
{
    const float c = 2.0f / ATLAS;   /* centro do bloco branco */
    /* cheio e grande (fundo preto dos quadrinhos, fade fechado): sem mistura; o atlas lido como imagem da (r, r, r, 1) */
    use_tex_mode(0, (rgba & 255) == 255 && w * h >= 15000.0f ? 4 : 0);
    push_quad(x, y, x + w, y + h, c, c, c, c, rgba);
}

void pk_ui_image(unsigned int tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                 uint32_t rgba)
{
    if (!tex) return;
    use_tex(tex);
    push_quad(x, y, x + w, y + h, u0, v0, u1, v1, rgba);
}

void pk_ui_image_opaque(unsigned int tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1)
{
    if (!tex) return;
    use_tex_mode(tex, 4);
    push_quad(x, y, x + w, y + h, u0, v0, u1, v1, 0xFFFFFFFFu);
}

void pk_ui_image_chroma(unsigned int tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                        uint32_t rgba)
{
    if (!tex) return;
    use_tex_mode(tex, 2);
    push_quad(x, y, x + w, y + h, u0, v0, u1, v1, rgba);
}

/* largura do texto; com draw desenha a partir da linha de base (x, y) */
void pk_ui_burn_warm(void)
{
    if (!g_inited || g_prog[3]) return;
    pk_ui_end();
    if (make_prog(3) != 0) g_upat = -1;
}

void pk_ui_burn_prepare(unsigned int pattern)
{
    g_pat = pattern;
    pk_ui_burn_warm();
}

void pk_ui_image_burn(unsigned int tex, float x, float y, float w, float h, const float burn[3], float alpha)
{
    if (!tex || !g_prog[3]) return;
    use_tex_mode(tex, 3);
    push_quad(x, y, x + w, y + h, 0, 0, 1, 1, 0xffffffffu);
    for (int i = g_nvtx - 6; i < g_nvtx; i++) {
        memcpy(&g_vtx[i][4], burn, 3 * sizeof(float));
        g_vtx[i][7] = alpha;
    }
}

static float g_ls;
void pk_ui_set_letter(float px) { g_ls = px; }

static float run_text(const PkUiFamily *fam, float px, float x, float y, uint32_t rgba, const char *s, int draw, int native)
{
    float x0 = x, pt = px * 72.0f / 96.0f, fsc = 0.0f;
    uint32_t prev = 0;
    const PkFont *face = NULL;
    int px4 = draw ? pk_glyph_raster_size(g_gc, px, native, g_now) : 0;
    /* Tamanho exato (px4 == px*4): o glifo e rasterizado em 1:1 e o canto cai em pixel inteiro
     * (snap), nitido. A legenda inclinada (SkewAmount = g_has_rot sem perspectiva) tambem
     * encaixa na grade: a inclinacao vem da matriz do quad em push_quad, nao do avanco; a
     * largura/quebra de linha continuam medidas pelo avanco da fonte (draw=0), entao nao mudam.
     * So texto escalado (px4 em degraus, k != 1) ou em perspectiva fica na posicao fracionaria. */
    int exact = draw && px4 == (int)(px * 4.0f + 0.5f);
    int snap = exact && !g_has_persp;
    float k = exact ? 1.0f : (draw ? px * 4.0f / (float)px4 : 1.0f);
    PkThai th = { 0, 0, 0 };
    while (*s) {
        uint32_t cp = pk_thai_shape(&th, pk_utf8_next(&s), s);
        if (cp == '\n' || cp == '\r') break;
        const PkGlyphMetr *m = pk_glyph_metric(g_gc, fam, cp);
        if (!m->face) {
            static uint32_t s_warned[64];   /* avisa uma vez por codepoint (o texto e redesenhado a cada quadro) */
            static int s_nw;
            int seen = 0;
            for (int i = 0; i < s_nw; i++) seen |= s_warned[i] == cp;
            if (!seen && s_nw < 64) {
                s_warned[s_nw++] = cp;
                pk_logf("[UNIMPLEMENTED] glifo U+%04X sem face carregada (sub-fonte da UE)", cp);
            }
            prev = 0;
            continue;
        }
        if (m->face != face) {
            face = m->face;
            fsc = pk_font_scale_for_points(face, pt);
            prev = 0;
        }
        if (prev) x += pk_glyph_kern(g_gc, face, prev, m->gi) * fsc;
        const PkGlyphSlot *g = draw ? get_glyph(face, m->gi, px4) : NULL;
        if (g && g->ok) {
            use_tex(0);
            float gx, gy;
            if (snap) { gx = floorf(x + 0.5f) + g->xoff; gy = floorf(y + 0.5f) + g->yoff; }
            else { gx = x + g->xoff * k; gy = y + g->yoff * k; }
            const float inv = 1.0f / ATLAS;
            push_quad(gx, gy, gx + g->w * k, gy + g->h * k, g->x * inv, g->y * inv, (g->x + g->w) * inv, (g->y + g->h) * inv, rgba);
        }
        x += m->adv * fsc + (draw ? g_ls : 0.0f);
        prev = m->gi;
    }
    return x - x0;
}

float pk_ui_text_ex(const PkUiFamily *fam, float px, float x, float y, uint32_t rgba, const char *utf8, int native)
{
    return run_text(fam, px, x, y, rgba, utf8, 1, native);
}

float pk_ui_text(const PkUiFamily *fam, float px, float x, float y, uint32_t rgba, const char *utf8)
{
    return run_text(fam, px, x, y, rgba, utf8, 1, 1);
}

float pk_ui_text_width(const PkUiFamily *fam, float px, const char *utf8)
{
    return run_text(fam, px, 0, 0, 0, utf8, 0, 1);
}

void pk_ui_metrics(const PkUiFamily *fam, float px, float *ascent, float *descent)
{
    const PkFont *f = fam->faces[fam->metric];
    float sc = f ? pk_font_scale_for_points(f, px * 72.0f / 96.0f) : 0.0f;
    if (ascent) *ascent = f ? f->ascent * sc : 0.0f;
    if (descent) *descent = f ? f->descent * sc : 0.0f;
}

void pk_ui_end(void)
{
    if (!g_inited || g_nvtx == 0) return;
    /* projecao ortografica (coluna-maior, sem transpor: no Cg fica mul(v, M)) */
    float m[16] = { 0 };
    m[0] = 2.0f / (float)g_sw;
    m[5] = -2.0f / (float)g_sh;
    m[10] = -1.0f;
    m[12] = -1.0f;
    m[13] = 1.0f;
    m[15] = 1.0f;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    int pi = g_batch_mode < 0 || g_batch_mode >= NPROG ? 0 : (int)g_batch_mode;
    if (pi == 4) glDisable(GL_BLEND);
    else {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    if (pi == 3) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, g_pat);
    }
    glUseProgram(g_prog[pi]);
    glUniformMatrix4fv(g_uproj[pi], 1, GL_FALSE, m);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_batch_tex ? g_batch_tex : g_tex);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(g_vtx[0]), &g_vtx[0][0]);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(g_vtx[0]), &g_vtx[0][2]);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(g_vtx[0]), &g_vtx[0][4]);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(g_vtx[0]), &g_vtx[0][8]);
    glDrawArrays(GL_TRIANGLES, 0, g_nvtx);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glDisableVertexAttribArray(3);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    g_nvtx = 0;
}

void pk_ui_stats(int *glyphs, int *rebuilds)
{
    if (glyphs) *glyphs = g_gc ? g_gc->nglyphs : 0;
    if (rebuilds) *rebuilds = g_gc ? g_gc->rebuilds : 0;
}
