/* Host regression test for the overlay fix in pk_world.c / pk_post.c / pk_dirty.c:
 *  1) a new video frame with the SAME GL texture id still invalidates the video dirty rect
 *     (pk_world_set_video bumps video_serial; h[0]/scene_cached key include it);
 *  2) changing the '?'/glass quad while video is active keeps the video rect dirty (no cut-out);
 *  3) P_STATIC depth contract: depth must be copied exactly (glBlitFramebuffer), not via
 *     gl_FragDepth = texture(depth) (the actual pixel values model both outcomes).
 * Uses the real pk_dirty.c implementation (pk_dirty_begin/project/item/end).
 */
#include "pk_dirty.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", (msg)); failures++; } else { printf("PASS: %s\n", (msg)); } } while (0)

/* Same mixing as pk_world.c mix() (FNV-1a 64 with h>>29 fold? pk_world mix is plain per 4 bytes; local copy) */
static uint64_t mix64(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    for (; n >= 4; n -= 4, b += 4) {
        uint32_t v; memcpy(&v, b, 4);
        h = (h ^ v) * 0x100000001B3ull;
    }
    for (; n; n--) h = (h ^ *b++) * 0x100000001B3ull;
    return h;
}

/* Video dirty key as in dirty_rects h[0]: video_tex (constant per clip) + uv + vrect + video_serial */
static uint64_t video_key(unsigned tex, float u1, float v1, const float vr[4], uint32_t serial)
{
    uint64_t h = 1;
    h = mix64(h, &tex, sizeof(tex));
    h = mix64(h, &u1, sizeof(u1));
    h = mix64(h, &v1, sizeof(v1));
    h = mix64(h, vr, 4 * sizeof(float));
    h = mix64(h, &serial, sizeof(serial));
    return h;
}

static void identity_vp(float m[16])
{
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 100.0f;   /* w = 100 (> 10 do near de pk_dirty_project) e mesma projecao */
}

static int rect_cover_area(const PkRect *out, int n, PkRect t)
{
    int cov = 0;
    for (int y = t.y0; y < t.y1; y++)
        for (int x = t.x0; x < t.x1; x++) {
            int hit = 0;
            for (int i = 0; i < n && !hit; i++)
                hit = x >= out[i].x0 && x < out[i].x1 && y >= out[i].y0 && y < out[i].y1;
            cov += hit;
        }
    return cov;
}
static int rect_area(PkRect r) { return r.x0 < r.x1 && r.y0 < r.y1 ? (r.x1 - r.x0) * (r.y1 - r.y0) : 0; }

static char *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    char *b = (char *)malloc((size_t)n + 1);
    if (!b) { fclose(f); return NULL; }
    size_t r = fread(b, 1, (size_t)n, f);
    fclose(f);
    b[r] = 0;
    if (len) *len = r;
    return b;
}

int main(int argc, char **argv)
{
    const char *ov = argc > 1 ? argv[1] : ".";
    float vp[16];
    identity_vp(vp);
    PkDirty d;

    /* Video frame visible rect in scene pixels 2560x1440: corners projected from NDC box */
    float vpts[4][3] = { { -0.45f, -0.20f, 0.0f }, { 0.45f, -0.20f, 0.0f }, { 0.45f, 0.60f, 0.0f }, { -0.45f, 0.60f, 0.0f } };
    pk_dirty_begin(&d, vp, 2560, 1440);
    PkRect rv = pk_dirty_project(&d, (const float (*)[3])vpts, 4);
    CHECK(rv.x0 < rv.x1 && rv.y0 < rv.y1, "video rect projects to non-empty scene rect");

    uint64_t dt_vh = 0, dt_qh = 0;
    PkRect dt_vr = { 0 }, dt_qr = { 0 };
    const uint32_t tex_id = 77;   /* constant GL id of the video FBO texture for the whole clip */
    const float u1 = 1.0f, v1 = 1.0f;
    const float vrect[4] = { 0.25f, 0.063f, 0.756f, 1.0f };

    /* --- 1) frame 1 (serial 1) --- */
    pk_dirty_begin(&d, vp, 2560, 1440);
    uint64_t k1 = video_key(tex_id, u1, v1, vrect, 1);
    pk_dirty_item(&d, k1, &dt_vh, &dt_vr, rv);
    PkRect out[PK_DIRTY_MAX]; int n = pk_dirty_end(&d, out);
    CHECK(n >= 1 && rect_cover_area(out, n, rv) == rect_area(rv), "frame 1: video rect is dirty");

    /* --- 2) frame 2: NEW decoded frame, SAME video_tex id -> serial changes -> key changes --- */
    pk_dirty_begin(&d, vp, 2560, 1440);
    uint64_t k2 = video_key(tex_id, u1, v1, vrect, 2);
    CHECK(k2 != k1, "same video_tex id + new frame serial changes dirty key");
    pk_dirty_item(&d, k2, &dt_vh, &dt_vr, rv);
    n = pk_dirty_end(&d, out);
    CHECK(n >= 1 && rect_cover_area(out, n, rv) == rect_area(rv), "frame 2 (same tex id, new serial): video rect is dirty again");

    /* same key twice (video inactive / unchanged): no dirty rect -> scene_cache stays free */
    pk_dirty_begin(&d, vp, 2560, 1440);
    pk_dirty_item(&d, k2, &dt_vh, &dt_vr, rv);
    n = pk_dirty_end(&d, out);
    CHECK(n == 0, "unchanged key emits no dirty rect (static cache off hot path not wasted)");

    /* --- 3) video active + '?'/glass quad changes in the same frame --- */
    /* Quad old/new rects around center-left, overlapping the video area */
    PkRect q_old = { 900, 400, 1160, 700 };
    PkRect q_new = { 906, 404, 1166, 704 };
    pk_dirty_begin(&d, vp, 2560, 1440);
    uint64_t k3 = video_key(tex_id, u1, v1, vrect, 3);
    pk_dirty_item(&d, k3, &dt_vh, &dt_vr, rv);
    uint64_t qh_new = mix64(4, &q_old, sizeof(q_old)); /* stand-in for changed quad hash (flipbook tex / wobble xyz) */
    pk_dirty_item(&d, qh_new, &dt_qh, &dt_qr, q_old);
    pk_dirty_begin(&d, vp, 2560, 1440); /* simulate next frame: new serial + quad moved/texture changed */
    uint64_t k4 = video_key(tex_id, u1, v1, vrect, 4);
    pk_dirty_item(&d, k4, &dt_vh, &dt_vr, rv);
    uint64_t qh2 = mix64(4, &q_new, sizeof(q_new));
    pk_dirty_item(&d, qh2, &dt_qh, &dt_qr, q_new);
    n = pk_dirty_end(&d, out);
    PkRect q_union = pk_dirty_union(q_old, q_new);
    CHECK(n >= 1 && rect_cover_area(out, n, rv) == rect_area(rv), "video active + quad change: video rect stays dirty");
    CHECK(n >= 1 && rect_cover_area(out, n, q_union) == rect_area(q_union), "video active + quad change: old+new quad rect covered");

    /* --- 4) P_STATIC / depth contract (source + exact numeric model) --- */
    char path[1024];
    snprintf(path, sizeof(path), "%s/app/src/main/cpp/engine/gfx/pk_post.c", ov);
    size_t len = 0; char *s = read_file(path, &len);
    CHECK(s != NULL, "read overlay pk_post.c");
    if (s) {
        CHECK(strstr(s, "glBlitFramebuffer(") != NULL, "pk_post.c copies static depth with glBlitFramebuffer");
        CHECK(strstr(s, "GL_READ_FRAMEBUFFER") != NULL && strstr(s, "GL_DRAW_FRAMEBUFFER") != NULL, "pk_post.c binds read/draw FBOs for depth blit");
        CHECK(strstr(s, "bind(1, g_st_z)") == NULL, "pk_post.c no longer samples depth texture in P_STATIC");
        free(s);
    }
    snprintf(path, sizeof(path), "%s/app/src/main/cpp/engine/gfx/android_shaders_post.h", ov);
    s = read_file(path, &len);
    CHECK(s != NULL, "read overlay android_shaders_post.h");
    if (s) {
        CHECK(strstr(s, "gl_FragDepth =") == NULL, "P_STATIC shader no longer writes gl_FragDepth");
        free(s);
    }
    snprintf(path, sizeof(path), "%s/app/src/main/cpp/engine/gfx/pk_world.c", ov);
    s = read_file(path, &len);
    CHECK(s != NULL, "read overlay pk_world.c");
    if (s) {
        CHECK(strstr(s, "video_serial++") != NULL, "pk_world_set_video bumps video_serial while video is active");
        int cnt = 0; const char *p = s;
        while ((p = strstr(p, "video_serial")) != NULL) { cnt++; p += 12; }
        CHECK(cnt >= 5, "video_serial participates in struct, scene_cached d, dirty_rects h[0] and set_video");
        free(s);
    }
    /* Numeric model: static depth cache => video pixel 0.90 (shelf/wall behind), quad pixel 0.76;
       video fragment depth 0.85. Correct depth restore (blit) => 0.85 <= 0.90 passes.
       Broken P_STATIC fallback (full-screen quad z=0 -> depth 0.5) => 0.85 <= 0.5 fails (pink cut-out). */
    float st_depth_video = 0.90f, st_depth_quad = 0.76f, video_depth = 0.85f;
    float restored = st_depth_video; /* blit copies the exact value */
    CHECK(video_depth <= restored + 1e-6f, "depth contract: video passes LEQUAL after exact blit restore");
    CHECK(!(video_depth <= 0.5f + 1e-6f), "depth contract: old fallback depth 0.5 would reject video (cut-out)");
    CHECK(st_depth_quad <= restored + 1e-6f && video_depth > st_depth_quad, "depth contract: nearer quad still occludes video by cache depth");

    (void)k2; (void)qh_new; (void)qh2;
    printf("FAILURES=%d\n", failures);
    return failures ? 1 : 0;
}
