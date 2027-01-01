/* One production translation unit per executable. No EGL or device resources. */
#include <assert.h>
#include <stdio.h>
#include <KHR/khrplatform.h>
#undef KHRONOS_APICALL
#define KHRONOS_APICALL
#include <GLES3/gl3.h>
#include "pk_log.h"

enum { TEX = 1, FBO, PROGRAM };
static unsigned live[512], next, first, fail_link, fail_expected;
static unsigned create(unsigned kind)
{
    assert(next + 1 < 512);
    live[++next] = kind;
    return next;
}
static void check(unsigned id, unsigned kind)
{
    if (id) assert(id >= first && id <= next && live[id] == kind);
}
static void drop(unsigned id, unsigned kind)
{
    check(id, kind);
    live[id] = 0;
}
void glGenTextures(int n, GLuint *p) { while (n--) *p++ = create(TEX); }
void glGenFramebuffers(int n, GLuint *p) { while (n--) *p++ = create(FBO); }
void glDeleteTextures(int n, const GLuint *p) { while (n--) drop(*p++, TEX); }
void glDeleteFramebuffers(int n, const GLuint *p) { while (n--) drop(*p++, FBO); }
void glDeleteProgram(GLuint id) { assert(id); drop(id, PROGRAM); }
void glUseProgram(GLuint id) { check(id, PROGRAM); }
void glBindFramebuffer(GLenum target, GLuint id) { check(id, FBO); }
void glBindTexture(GLenum target, GLuint id) { check(id, TEX); }
void glFinish(void) {}
GLint glGetUniformLocation(GLuint id, const char *name) { check(id, PROGRAM); return 1; }
GLuint android_gl_link_program(const char *v, const char *f, char *log, size_t n)
{
    if (fail_link && !--fail_link) return 0;
    return create(PROGRAM);
}
void pk_logf(const char *fmt, ...) {}
void pk_shlab_note(unsigned id, const char *name) { check(id, PROGRAM); }
#define glActiveTexture(...) ((void)0)
#define glTexParameteri(...) ((void)0)
#define glTexImage2D(...) ((void)0)
#define glTexSubImage2D(...) ((void)0)
#define glGetIntegerv(...) ((void)0)
#define glCheckFramebufferStatus(...) GL_FRAMEBUFFER_COMPLETE
#define glFramebufferTexture2D(...) ((void)0)
#define glViewport(...) ((void)0)
#define glClear(...) ((void)0)
#define glClearColor(...) ((void)0)
#define glDepthMask(...) ((void)0)
#define glUniform1i(...) ((void)0)

#if TEST_uiw
#define clock_gettime(...) (-1)
#include "pk_uiw.c"
int pk_post_on(void) { return 1; }
void pk_post_set_screen(unsigned id, int w, int h) { check(id, FBO); }
void pk_texture_free(PkTexture *t) { assert(t->gl_id); drop(t->gl_id, TEX); }
static void start(void)
{
    assert(!g_bl_on && !g_bl_prev && !g_ntex && !g_narr && !g_ios);
    pk_uiw_init((PkIoStore *)live, NULL, NULL);
    PkWDraw d = {0};
    GLuint noise = px_texture(0, &d);
    assert(noise && noise == px_texture(0, &d));
    check(noise, TEX);
    GLuint burn = px_texture(1, &d);
    assert(burn && burn != noise);
    check(burn, TEX);
    d.px_gen++;
    assert(noise != px_texture(0, &d));
    g_bl_seen = 1;
    pk_uiw_frame_begin();
    assert(g_bl_on && g_bl_fbo && g_bl_tex);
    g_ntex = g_narr = g_tex[0].ok = g_arr[0].n = 1;
    g_tex[0].tex.gl_id = create(TEX);
    g_arr[0].sl[0].gl_id = create(TEX);
}
#define stop pk_uiw_shutdown
#elif TEST_world
#include "pk_world.c"
static void start(void)
{
    assert(g_prog_ok == -1 && !g_mips && !g_pf_world && !g_vis && !g_vis_cap);
    assert(init_progs() == !fail_expected);
    assert(next - first + 1 == (fail_expected ? 2 : NPROG));
    GLuint id = white_tex();
    assert(id && white_tex() == id);
    check(id, TEX);
    g_mips = 1;
    g_pf_world = (PkWorld *)live;
    g_vis = malloc(16);
    g_vis_cap = 16;
}
#define stop pk_world_reset_gl
#elif TEST_post
#include "pk_post.c"
static void start(void)
{
    assert(!g_state && !g_scr_fbo && !g_sizes_ok && !g_st_gen && !g_part_bad);
    assert(pk_post_static_begin() == !fail_expected);
    if (fail_expected) assert(next - first + 1 == 2);
    if (!fail_expected) assert(g_depth && g_st_z && g_st_tex && g_st_fbo);
    pk_post_set_screen(501, 320, 240); /* borrowed, not ours to delete */
    g_part_bad = 1;
    pk_post_disable();
}
#define stop pk_post_shutdown
#else
#include "pk_trophyui.c"
struct PkFile { int unused; };
static struct PkFile fake_file;
static unsigned char img[16384];
static int notice_once, close_list;
static void put32(unsigned off, unsigned v)
{
    img[off] = (unsigned char)v; img[off + 1] = (unsigned char)(v >> 8);
    img[off + 2] = (unsigned char)(v >> 16); img[off + 3] = (unsigned char)(v >> 24);
}
PkFile *pk_file_open(const char *p) { return &fake_file; }
void pk_file_close(PkFile *f) {}
int pk_file_read_at(PkFile *f, int64_t off, void *dst, size_t len)
{
    if (off < 0 || off + (int64_t)len > (int64_t)sizeof(img)) return -1;
    memcpy(dst, img + off, len);
    return 0;
}
int android_dxt1_decode_rgba8(const uint8_t *s, size_t n, int w, int h, uint8_t *o, size_t z) { return 0; }
int pk_trophy_notice_pop(void) { if (!notice_once) return 0; notice_once = 0; return 1; }
int pk_trophy_has(int id) { return 0; }
int pk_trophy_total(void) { return 0; }
uint32_t pk_trophy_date(int id) { return 0; }
void pk_ui_begin(void) {}
void pk_ui_end(void) {}
void pk_ui_rect(float x, float y, float w, float h, uint32_t c) {}
float pk_ui_text(const PkUiFamily *f, float px, float x, float y, uint32_t c, const char *s) { return 0; }
float pk_ui_text_width(const PkUiFamily *f, float px, const char *s) { return 10.0f; }
void pk_ui_image(unsigned int t, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                 uint32_t c) { assert(t); check(t, TEX); }
static void start(void)
{
    assert(!g.note && !g.atlas && !g.note_id && !g.open);
    memset(img, 0, sizeof(img));
    memcpy(img, "PKTY", 4);
    put32(4, 1); put32(8, 1); put32(12, 128);
    put32(16, 290); put32(20, 128 * 128 / 2);
    put32(132, 140); put32(136, 75 * 2);
    for (int k = 0; k < 75; k++) img[140 + k * 2] = 'X';
    assert(pk_trophyui_init("app0:trophy.bin") == 0);
    pk_trophyui_set_lang(0);
    assert(pk_trophyui_ready());
    assert(pk_trophyui_open() == 0);
    check(g.atlas, TEX);
    if (close_list) { pk_trophyui_close(); assert(!g.open && !g.atlas); }
    notice_once = 1;
    pk_trophyui_draw(NULL, NULL, 0.016f);
    assert(g.note_id == 1 && g.note && g.open == (g.atlas != 0));
    check(g.note, TEX);
}
#define stop pk_trophyui_shutdown
#endif

int main(void)
{
    stop();
    for (int i = 0; i < 3; i++) {
        first = next + 1;
        fail_expected = i == 1;
        fail_link = fail_expected ? 3 : 0;
#ifdef TEST_trophyui
        close_list = i == 1;
        stop(); /* must also clear the state left by the previous session */
        assert(!g.note && !g.atlas && !g.note_id && !g.open);
#endif
        start();
        stop();
        for (unsigned j = first; j <= next; j++) assert(!live[j]);
        unsigned released = next - first + 1;
        first = next + 1; /* prior IDs now forbidden even if just bound */
        stop();
        printf("session %d: %u names released, repeat shutdown OK\n", i + 1, released);
    }
}
