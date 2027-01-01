#include "android_viewport.h"
#include "pk_glass.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int checks, failures;
static const float table_cam[16] = {0,1,0,0, 1,0,0,0, 0,0,1,0, 0,0,0,1};
static short frames[] = {0, 1};
static PkSprite sprites[2] = {
    {.v = {{-164,240},{164,240},{112,-240},{-164,240},{112,-240},{-112,-240}}},
    {.v = {{-164,480},{164,480},{112,0},{-164,480},{112,0},{-112,0}}}
};

static PkGlassSys fixture(void)
{
    PkGlassSys gs = {0};
    gs.n = 3;
    gs.waiting = 1;
    gs.fb[PKG_FB_LOOP] = (PkFlipbook){.fps=1, .nframes=2, .frame=frames, .nspr=2, .spr=sprites};
    for (int i = 0; i < gs.n; ++i) {
        PkGlass *g = &gs.g[i];
        g->alive = 1;
        g->fb = PKG_FB_LOOP;
        g->pos[0] = (float)(i - 1) * 22.5f;
        g->pos[1] = 140.0f;
        g->pos[2] = -9.5f;
    }
    gs.g[1].focused = 1;
    return gs;
}

#ifdef GLASS_TOUCH_LEGACY
int legacy_glass_under(const PkGlassSys *, const float[16], float, float, float);
#endif

static int pick(const PkGlassSys *gs, const float cam[16], float fov, float aspect, float x, float y)
{
#ifdef GLASS_TOUCH_LEGACY
    (void)aspect;
    return legacy_glass_under(gs, cam, fov, x, y);
#else
    return pk_glass_hit_test(gs, cam, fov, aspect, 1920, 1080, x, y);
#endif
}

static void check(const char *label, int actual, int expected)
{
    ++checks;
    if (actual != expected) {
        ++failures;
        fprintf(stderr, "%s: got %d, want %d\n", label, actual, expected);
    }
}

static int device_pick(const PkGlassSys *gs, int width, int height, float x, float y)
{
    AndroidViewport vp;
    float lx, ly;
    if (android_viewport_compute(width, height, 1920, 1080, &vp) ||
        android_viewport_screen_to_virtual(&vp, x, y, &lx, &ly) != 1) return -1;
    return pick(gs, table_cam, 70, (float)vp.vp_w / vp.vp_h, lx, ly);
}

int main(void)
{
    PkGlassSys gs = fixture();
    /* Synthetic camera/frame fitted to RC1 table3.png observations, not captured 3-D poses. */
    check("RC1 body center", device_pick(&gs, 2400, 1080, 1200, 735), 1);
    check("RC1 body bottom", device_pick(&gs, 2400, 1080, 1200, 789), 1);
    check("RC1 rim", device_pick(&gs, 2400, 1080, 1200, 674), 1);
    check("RC1 ? label", device_pick(&gs, 2400, 1080, 1200, 565), 1);
    check("blank above body and below label", device_pick(&gs, 2400, 1080, 1200, 646), -1);
    check("left neighbor", device_pick(&gs, 2400, 1080, 980, 735), 0);
    check("right neighbor", device_pick(&gs, 2400, 1080, 1420, 735), 2);
    check("between neighbors", device_pick(&gs, 2400, 1080, 1090, 720), -1);
    check("pillar box", device_pick(&gs, 2400, 1080, 200, 735), -1);
    check("scaled viewport", device_pick(&gs, 1200, 540, 600, 367.5f), 1);
    check("letterbox", device_pick(&gs, 1600, 1200, 800, 762.5f), 1);
    check("outside letterbox", device_pick(&gs, 1600, 1200, 800, 100), -1);
    check("non-16:9 render aspect", pick(&gs, table_cam, 70, 4.f/3, 960, 686), 1);
    check("different horizontal FOV", pick(&gs, table_cam, 35, 16.f/9, 960, 965), 1);

    const float focal = 960.f / tanf(35.f * 0.01745329252f);
    float edge = 960.f - 4.1f * focal / 140.f;
    float rim = 540.f + 13.5f * focal / 140.f;
    check("triangle edge inclusive", pick(&gs, table_cam, 70, 16.f/9, edge, rim), 1);
    check("beside triangle edge", pick(&gs, table_cam, 70, 16.f/9, edge - 2, rim), -1);
    check("NaN tap", pick(&gs, table_cam, 70, 16.f/9, NAN, 735), -1);
    const float scaled_cam[16] = {0,2,0,0, 3,0,0,0, 0,0,4,0, 0,0,0,1};
    check("normalized camera axes", pick(&gs, scaled_cam, 70, 16.f/9, 960, 735), 1);

    PkGlassQuad drawn[32];
    check("three bodies and three labels drawn", pk_glass_draw_list(&gs, drawn, 32), 6);
    check("focused question-mark slice", drawn[3].slice, 21);
    for (int i = 0; i < 6; ++i) {
        float p[3];
        for (int k = 0; k < 3; ++k)
            p[k] = (drawn[i].xyz[0][k] + drawn[i].xyz[1][k] + drawn[i].xyz[2][k]) / 3;
        check("drawn triangle centroid", pick(&gs, table_cam, 70, 16.f/9,
              960 + focal * p[0] / p[1], 540 - focal * p[2] / p[1]), i / 2);
    }
    gs.g[1].fb_t = 1;
    check("active flipbook frame moved upwards", device_pick(&gs, 2400, 1080, 1200, 650), 1);
    check("old flipbook bottom is not pickable", device_pick(&gs, 2400, 1080, 1200, 780), -1);

    gs = fixture();
    gs.g[0].pos[0] = gs.g[1].pos[0];
    gs.g[0].pos[1] = 130;
    check("overlap selects front glass", device_pick(&gs, 2400, 1080, 1200, 735), 0);
    gs.g[1].pos[1] = 120;
    check("overlap is not array order", device_pick(&gs, 2400, 1080, 1200, 735), 1);
    gs.g[0].pos[1] = 120;
    check("coplanar overlap is ambiguous", device_pick(&gs, 2400, 1080, 1200, 735), -1);
    gs.g[0].pos[1] = 100;
    gs.g[0].locked = 1;
    check("front locked glass blocks the neighbor", device_pick(&gs, 2400, 1080, 1200, 755), -1);
    gs.g[0].locked = 0;
    gs.g[0].selected = 1;
    check("front selected glass blocks the neighbor", device_pick(&gs, 2400, 1080, 1200, 755), -1);
    gs.g[0].hidden = 1;
    check("hidden glass does not block", device_pick(&gs, 2400, 1080, 1200, 755), 1);
    gs.g[1].pos[1] = -140;
    check("negative W", device_pick(&gs, 2400, 1080, 1200, 735), -1);
    gs.g[1].pos[1] = 14;
    gs.g[1].pos[2] = 8;
    check("in front of camera but before near plane", device_pick(&gs, 2400, 1080, 1200, 735), -1);
    gs = fixture();
    gs.sh_active = 1;
    check("shuffle disables touch pick", device_pick(&gs, 2400, 1080, 1200, 565), -1);
    gs.sh_active = 0;
    gs.waiting = 0;
    check("not waiting disables touch pick", device_pick(&gs, 2400, 1080, 1200, 565), -1);
    gs = fixture();
    pk_glass_tap(&gs, device_pick(&gs, 2400, 1080, 1200, 735));
    check("body tap selects player glass through production path", gs.g[1].selected_by, 1);
    check("body tap ends selection", gs.waiting, 0);
    gs = fixture();
    pk_glass_tap(&gs, device_pick(&gs, 2400, 1080, 1200, 565));
    check("label tap selects same glass through production path", gs.picked, 1);
    printf("android-glass-touch: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
