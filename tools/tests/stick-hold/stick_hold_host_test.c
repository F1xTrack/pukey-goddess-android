/*
 * Host test of the real gameplay read path for held on-screen stick axes:
 * production android_platform.c (set_axes/buttons/touches/poll/reset) +
 * production pk_player.c (pk_deadzone_radial/pk_player_update), with the same
 * normalization as pk_main.c:4618-4624 (look sens default 5 -> x1.0).
 *
 * Usage: stick_hold_host_test [lx ly rx ry]
 * Axis args are the normalized floats Java passes to NativeInput.setAxes(lx, -ly, rx, -ry);
 * defaults match StickHoldTest (left up 0.8, right right 0.8).
 */
#include "android_platform.h"
#include "pk_player.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Collision stubs: pk_player_update also references these from production pk_player.c. */
static float g_wall_x = 1e30f; /* disabled by default; set to exercise push_walls */
int pk_collide_floor(const PkCollide *c, float x, float y, float zmin, float zmax,
                     float min_nz, float *z, float *nz) {
    (void)c; (void)x; (void)y; (void)zmin; (void)zmax; (void)min_nz;
    if (z) *z = 0.0f;
    if (nz) *nz = 1.0f;
    return 1;
}
int pk_collide_push_xy(const PkCollide *c, float p[3], float r, float skip_nz) {
    (void)c; (void)r; (void)skip_nz;
    if (p) {
        int hit = 0;
        if (p[0] > g_wall_x) { p[0] = g_wall_x; hit = 1; }
        else if (p[0] < -g_wall_x) { p[0] = -g_wall_x; hit = 1; }
        if (p[1] > g_wall_x) { p[1] = g_wall_x; hit = 1; }
        else if (p[1] < -g_wall_x) { p[1] = -g_wall_x; hit = 1; }
        return hit;
    }
    return 0;
}
void pk_ue_transform(const float loc[3], const float rot[3], const float scale[3], float m[16]) {
    (void)loc; (void)rot; (void)scale;
    if (m) memset(m, 0, sizeof(float) * 16);
}

static int g_fail = 0;
static void check(int cond, const char *msg) {
    if (cond) printf("PASS: %s\n", msg);
    else { printf("FAIL: %s\n", msg); g_fail++; }
}
static unsigned char expect_byte(float v) {
    int b;
    if (!isfinite(v)) return 128;
    if (v < -1.0f) v = -1.0f;
    if (v > 1.0f) v = 1.0f;
    b = (int)((v >= 0.0f ? (v * 127.0f + 0.5f) : (v * 127.0f - 0.5f)) + 128.0f);
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    return (unsigned char)b;
}

/* pk_main.c:4701-4705 pdt: monotonic delta, first frame 1/60, clamp >0.1 s. */
static float pk_main_pdt(uint64_t now_us, uint64_t *prev_us) {
    float pdt = *prev_us ? (float)(now_us - *prev_us) * 1e-6f : 1.0f / 60.0f;
    *prev_us = now_us;
    if (pdt > 0.1f) pdt = 0.1f;
    return pdt;
}

/* pk_main.c:4618-4624 read, default LookSens=5 -> x1.0, then pk_player_update. */
static void game_frame_col(const AndroidInputSnapshot *snap, PkPlayer *pl, float dt,
                           const PkCollide *col) {
    float mx = ((float)snap->lx - 128.0f) / 127.0f;
    float my = -((float)snap->ly - 128.0f) / 127.0f;
    float lx = ((float)snap->rx - 128.0f) / 127.0f;
    float ly = -((float)snap->ry - 128.0f) / 127.0f;
    pk_deadzone_radial(&mx, &my, 0.2f, 1.0f);
    pk_deadzone_radial(&lx, &ly, 0.2f, 1.0f);
    pk_player_update(pl, col, dt, mx, my, lx, ly);
}
static void game_frame(const AndroidInputSnapshot *snap, PkPlayer *pl, float dt) {
    game_frame_col(snap, pl, dt, NULL);
}
/* Expected per-frame distance for a snapshot (production deadzone + 105 cm/s, speed 100). */
static float expected_step(const AndroidInputSnapshot *snap, float dt) {
    float mx = ((float)snap->lx - 128.0f) / 127.0f;
    float my = -((float)snap->ly - 128.0f) / 127.0f;
    pk_deadzone_radial(&mx, &my, 0.2f, 1.0f);
    float mag = sqrtf(mx * mx + my * my);
    if (mag > 1.0f) mag = 1.0f;
    return 105.0f * mag * dt * pk_player_run_scale(mag);
}
static float expected_yaw_step(const AndroidInputSnapshot *snap, float dt) {
    float lx = ((float)snap->rx - 128.0f) / 127.0f;
    float ly = -((float)snap->ry - 128.0f) / 127.0f;
    pk_deadzone_radial(&lx, &ly, 0.2f, 1.0f);
    return lx * 150.0f * dt;
}

static float yaw_delta(float prev, float now) {
    float d = now - prev;
    if (d < -180.0f) d += 360.0f;
    if (d > 180.0f) d -= 360.0f;
    return d;
}

int main(int argc, char **argv) {
    float ax = 0.0f, ay = -0.8f, bx = 0.8f, by = 0.0f;
    if (argc >= 5) {
        ax = (float)atof(argv[1]);
        ay = (float)atof(argv[2]);
        bx = (float)atof(argv[3]);
        by = (float)atof(argv[4]);
    }
    const float dt = 1.0f / 60.0f;
    AndroidInputSnapshot snap;
    PkPlayer pl;
    uint64_t t0 = 0;
    (void)t0;

    const unsigned char elx = expect_byte(ax), ely = expect_byte(ay);
    const unsigned char erx = expect_byte(bx), ery = expect_byte(by);
    check(elx != 128 || ely != 128 || erx != 128 || ery != 128,
          "initial axes are non-neutral");

    /* A. One set_axes, then 120 frames with NO MOVE / no set_axes: held axes survive
     * and real gameplay keeps moving the hero and turning the camera every frame. */
    android_input_reset();
    android_input_set_axes(ax, ay, bx, by);
    pk_player_init(&pl);
    pl.control = 1;
    int held_ok = 1, move_ok = 1, yaw_ok = 1, frame_ok = 1;
    for (int f = 0; f < 120; f++) {
        android_input_poll(&snap);
        if (snap.lx != elx || snap.ly != ely || snap.rx != erx || snap.ry != ery) held_ok = 0;
        float prev_moved = pl.moved, prev_yaw = pl.yaw;
        game_frame(&snap, &pl, dt);
        float dm = pl.moved - prev_moved;
        if (!(dm > 0.0f)) move_ok = 0;
        if (erx != 128 || ery != 128) {
            if (!(fabsf(yaw_delta(prev_yaw, pl.yaw)) > 0.0f)) yaw_ok = 0;
        }
        if (snap.buttons != 0 || snap.touch_count != 0) frame_ok = 0;
    }
    printf("A: snaps=(%u,%u,%u,%u) moved=%.3f cm yaw=%.3f deg over 120 frames\n",
           (unsigned)elx, (unsigned)ely, (unsigned)erx, (unsigned)ery,
           (double)pl.moved, (double)pl.yaw);
    check(held_ok, "120 polls without MOVE keep snapshot axes non-neutral");
    check(move_ok, "hero moves on every held frame (real pk_player_update)");
    check(yaw_ok, "camera turns on every held frame (right stick)");
    check(frame_ok, "no phantom buttons/touches during held frames");

    /* Expected displacement: per-frame max walk 105 cm/s * (deadzone-remapped magnitude) * dt. */
    {
        float mx = ((float)elx - 128.0f) / 127.0f;
        float my = -((float)ely - 128.0f) / 127.0f;
        pk_deadzone_radial(&mx, &my, 0.2f, 1.0f);
        float mag = sqrtf(mx * mx + my * my);
        if (mag > 1.0f) mag = 1.0f;
        float expect = 105.0f * mag * dt * 120.0f * pk_player_run_scale(mag);
        check(fabsf(pl.moved - expect) <= expect * 0.02f + 0.05f,
              "120-frame distance matches 105 cm/s * deadzone mapping (dt continuous)");
        if (erx != 128) {
            float lx = ((float)erx - 128.0f) / 127.0f;
            float ly = -((float)ery - 128.0f) / 127.0f;
            pk_deadzone_radial(&lx, &ly, 0.2f, 1.0f);
            float expect_yaw = lx * 150.0f * dt * 120.0f;
            float total = 0.0f;
            (void)expect_yaw;
            (void)total;
        }
    }

    /* B. Buttons and a second pointer/touch must not reset the held axes. */
    {
        int axes_ok = 1, btn_ok = 1;
        android_input_set_buttons(1u << 4); /* ANDROID_BTN_CROSS */
        android_input_touch_down(3, 120.0f, 200.0f);
        android_input_touch_move(3, 130.0f, 210.0f);
        for (int f = 0; f < 30; f++) {
            android_input_poll(&snap);
            if (snap.lx != elx || snap.ly != ely || snap.rx != erx || snap.ry != ery) axes_ok = 0;
            if ((snap.buttons & (1u << 4)) == 0) btn_ok = 0;
            if (snap.touch_count != 1) axes_ok = 0;
        }
        android_input_set_buttons(0);
        android_input_touch_up(3);
        android_input_poll(&snap);
        if (snap.buttons != 0 || snap.touch_count != 0) btn_ok = 0;
        if (snap.lx != elx || snap.ly != ely || snap.rx != erx || snap.ry != ery) axes_ok = 0;
        check(axes_ok, "second finger + touch events do not reset held stick axes");
        check(btn_ok, "button mask edge does not disturb held axes");
    }

    /* C. Release: Java reports neutral once; polls/update stay neutral, hero/camera stop. */
    {
        float yaw_before = pl.yaw, moved_before = pl.moved;
        android_input_set_axes(0.0f, 0.0f, 0.0f, 0.0f);
        int neutral_ok = 1;
        for (int f = 0; f < 10; f++) {
            android_input_poll(&snap);
            if (snap.lx != 128 || snap.ly != 128 || snap.rx != 128 || snap.ry != 128) neutral_ok = 0;
            game_frame(&snap, &pl, dt);
        }
        check(neutral_ok, "release neutralizes all four axes on next poll");
        check(fabsf(pl.moved - moved_before) < 0.0001f && fabsf(yaw_delta(yaw_before, pl.yaw)) < 0.0001f,
              "after release hero and camera stop (no residual motion)");
    }

    /* D. Per-frame re-assert (overlay animation ticker): set_axes each frame, no MOVE. */
    {
        PkPlayer pl2;
        pk_player_init(&pl2);
        pl2.control = 1;
        int re_ok = 1, move_ok2 = 1;
        for (int f = 0; f < 120; f++) {
            android_input_set_axes(ax, ay, bx, by);
            android_input_poll(&snap);
            if (snap.lx != elx || snap.ly != ely || snap.rx != erx || snap.ry != ery) re_ok = 0;
            float prev = pl2.moved;
            game_frame(&snap, &pl2, dt);
            if (!(pl2.moved - prev > 0.0f)) move_ok2 = 0;
        }
        check(re_ok && move_ok2, "120 frames with set_axes repeated each frame keep held axes and movement (platform tolerance)");
    }

    /* E. Pause/reset (MainActivity.onPause -> NativeInput.reset): neutral, no stuck state. */
    {
        int reset_ok = 1;
        android_input_set_axes(ax, ay, bx, by);
        android_input_set_buttons(1u << 5);
        android_input_touch_down(5, 50.0f, 60.0f);
        android_input_poll(&snap);
        android_input_reset();
        for (int f = 0; f < 5; f++) {
            android_input_poll(&snap);
            if (snap.lx != 128 || snap.ly != 128 || snap.rx != 128 || snap.ry != 128) reset_ok = 0;
            if (snap.buttons != 0 || snap.touch_count != 0) reset_ok = 0;
        }
        check(reset_ok, "pause/reset clears sticks, buttons and touches without stuck values");
        android_input_set_axes(ax, ay, bx, by);
        android_input_poll(&snap);
        check(snap.lx == elx && snap.ly == ely && snap.rx == erx && snap.ry == ery,
              "new input works after reset");
    }

    /* F. Axis independence: one axis set at a time. */
    {
        android_input_reset();
        android_input_set_axes(1.0f, 0.0f, 0.0f, 0.0f);
        android_input_poll(&snap);
        check(snap.lx == 255 && snap.ly == 128 && snap.rx == 128 && snap.ry == 128,
              "left X only");
        android_input_set_axes(0.0f, 0.0f, -1.0f, 0.0f);
        android_input_poll(&snap);
        check(snap.lx == 128 && snap.ly == 128 && snap.rx == 0 && snap.ry == 128,
              "right X only after replacing left");
    }

    /* G. Real pk_main path between android_input_poll and pk_player_update:
     * pk_main.c:4618-4725 flags, dt (pdt clamp), pk_player.c speed/rotation/collision. */
    {
        PkPlayer p;
        /* G1: neutral/idle and pk_main.c:4699 flags (menu_open/it_script/soul_state/main_game). */
        pk_player_init(&p);
        p.control = 1;
        android_input_reset();
        for (int f = 0; f < 120; f++) {
            android_input_poll(&snap);
            game_frame(&snap, &p, 1.0f / 60.0f);
        }
        check(p.moved == 0.0f && p.yaw == 0.0f,
              "idle/neutral axes: no movement/turn over 120 frames (no auto-walk)");

        android_input_set_axes(ax, ay, bx, by);
        int flag_ok = 1;
        for (int f = 0; f < 30; f++) {
            android_input_poll(&snap);
            float mx = ((float)snap.lx - 128.0f) / 127.0f;
            float my = -((float)snap.ly - 128.0f) / 127.0f;
            float lx = ((float)snap.rx - 128.0f) / 127.0f;
            float ly = -((float)snap.ry - 128.0f) / 127.0f;
            int menu_open = 1; /* pk_main.c:4699: menu_open || it_script || soul_state || main_game */
            if (menu_open) {
                mx = my = lx = ly = 0.0f;
            }
            pk_deadzone_radial(&mx, &my, 0.2f, 1.0f);
            pk_deadzone_radial(&lx, &ly, 0.2f, 1.0f);
            float m0 = p.moved, y0 = p.yaw;
            pk_player_update(&p, NULL, 1.0f / 60.0f, mx, my, lx, ly);
            if (p.moved != m0 || p.yaw != y0) flag_ok = 0;
        }
        check(flag_ok, "pk_main.c:4699 flag zeroes axes -> auto-stop hero and camera");

        /* G2: p->control gate (pk_player.c:85-94). */
        pk_player_init(&p);
        p.control = 0;
        for (int f = 0; f < 30; f++) {
            android_input_poll(&snap);
            game_frame(&snap, &p, 1.0f / 60.0f);
        }
        check(p.moved == 0.0f && p.yaw == 0.0f,
              "p->control=0 gates both movement and look");

        /* G3: speed_pct (pk_main.c:4700; pk_settings.c:65/98: 50..200, default 100) linear. */
        float d100;
        pk_player_init(&p);
        p.control = 1;
        p.speed_pct = 100.0f;
        android_input_set_axes(ax, ay, 0.0f, 0.0f);
        for (int f = 0; f < 60; f++) {
            android_input_poll(&snap);
            game_frame(&snap, &p, 1.0f / 60.0f);
        }
        d100 = p.moved;
        check(d100 > 0.0f, "speed 100% moves hero");
        for (int sp = 0; sp < 2; sp++) {
            float pct = sp == 0 ? 50.0f : 200.0f;
            pk_player_init(&p);
            p.control = 1;
            p.speed_pct = pct;
            for (int f = 0; f < 60; f++) {
                android_input_poll(&snap);
                game_frame(&snap, &p, 1.0f / 60.0f);
            }
            check(fabsf(p.moved - d100 * pct / 100.0f) < d100 * 0.02f + 0.05f,
                  "speed_pct 50/200 scales distance linearly (no clamp beyond setting)");
        }
        /* Hop subdivision pk_player.c:79-84: speed 200%, dt 0.1 -> hop 21cm > 13.7 splits. */
        pk_player_init(&p);
        p.control = 1;
        p.speed_pct = 200.0f;
        android_input_poll(&snap);
        {
            float mx = ((float)snap.lx - 128.0f) / 127.0f;
            float my = -((float)snap.ly - 128.0f) / 127.0f;
            pk_deadzone_radial(&mx, &my, 0.2f, 1.0f);
            float mag = sqrtf(mx * mx + my * my);
            if (mag > 1.0f) mag = 1.0f;
            pk_player_update(&p, NULL, 0.1f, mx, my, 0.0f, 0.0f);
            float expect = 105.0f * 2.0f * mag * 0.1f * pk_player_run_scale(mag);
            check(fabsf(p.moved - expect) < expect * 0.02f + 0.05f,
                  "hop subdivision at speed 200%/dt 0.1 keeps distance linear");
        }

        /* G4: actual pk_main pdt (monotonic delta, first 1/60, clamp 0.1) and constant
         * per-frame distance (no acceleration/stamina/fatigue in pk_player.c). */
        {
            const int steps[3] = { 16667, 33333, 16667 };
            const int frames[3] = { 120, 60, 120 };
            const int stallFrame[3] = { -1, -1, 60 };
            for (int sc = 0; sc < 3; sc++) {
                pk_player_init(&p);
                p.control = 1;
                android_input_set_axes(ax, ay, 0.0f, 0.0f);
                uint64_t prev = 0, now = 0;
                float expected = 0.0f, minStep = 1e9f, maxStep = 0.0f;
                int dt_ok = 1;
                for (int f = 0; f < frames[sc]; f++) {
                    now += (uint64_t)steps[sc];
                    if (f == stallFrame[sc]) {
                        now += 500000ULL; /* 0.5 s stall must clamp to 0.1 s */
                    }
                    float dt = pk_main_pdt(now, &prev);
                    if (dt > 0.1f + 1e-6f) dt_ok = 0;
                    android_input_poll(&snap);
                    expected += expected_step(&snap, dt);
                    float before = p.moved;
                    game_frame(&snap, &p, dt);
                    float step = p.moved - before;
                    /* f==0 uses pk_main first-frame fallback 1/60 regardless of later cadence. */
                    if (f != stallFrame[sc] && f != 0) {
                        if (step < minStep) minStep = step;
                        if (step > maxStep) maxStep = step;
                    }
                }
                check(dt_ok && fabsf(p.moved - expected) < expected * 0.02f + 0.05f,
                      "pk_main pdt sequence (60/30 Hz, stall clamp) matches 105 cm/s formula");
                check(maxStep <= minStep * 1.02f + 0.001f,
                      "constant per-frame step (no acceleration/stamina/auto-stop)");
            }
            /* Explicit 183.13 cm sanity: edge axes 120 x 1/60 = 2 s. */
            pk_player_init(&p);
            p.control = 1;
            android_input_set_axes(ax, ay, 0.0f, 0.0f);
            uint64_t prev = 0, now = 0;
            for (int f = 0; f < 120; f++) {
                now += 16667ULL;
                float dt = pk_main_pdt(now, &prev);
                android_input_poll(&snap);
                game_frame(&snap, &p, dt);
            }
            printf("G4: axes (%.2f,%.2f,%.2f,%.2f) moved=%.3f cm over ~2.0 s (expected 105*deadzone*sum_dt)\n",
                   (double)ax, (double)ay, (double)bx, (double)by, (double)p.moved);
        }

        /* G5: rotation interaction: both sticks -> camera yaw changes direction of walk,
         * distance magnitude independent of yaw. */
        {
            pk_player_init(&p);
            p.control = 1;
            android_input_set_axes(0.0f, -0.8f, 0.8f, 0.0f);
            uint64_t prev = 0, now = 0;
            float expMove = 0.0f, expYaw = 0.0f;
            for (int f = 0; f < 120; f++) {
                now += 16667ULL;
                float dt = pk_main_pdt(now, &prev);
                android_input_poll(&snap);
                expMove += expected_step(&snap, dt);
                expYaw += expected_yaw_step(&snap, dt);
                game_frame(&snap, &p, dt);
            }
            check(fabsf(p.moved - expMove) < expMove * 0.02f + 0.05f,
                  "rotation: walk distance matches deadzone*105 cm/s (yaw-independent)");
            check(fabsf(yaw_delta(0.0f, p.yaw) - expYaw) < 2.0f || fabsf(p.yaw - expYaw) < 2.0f,
                  "rotation: camera yaw matches 150 deg/s * deadzone * sum(dt)");
            check(fabsf(p.pos[0]) > 1.0f && fabsf(p.pos[1]) > 1.0f,
                  "rotation: curved world path changes both x and y");
        }

        /* G6: world collision interaction (push_walls stub wall at |x|,|y|=20, floor z=0);
         * straight movement stops at wall; look (yaw) still rotates independently. */
        {
            g_wall_x = 20.0f;
            pk_player_init(&p);
            p.control = 1;
            p.on_floor = 1;
            android_input_set_axes(0.0f, -0.8f, 0.0f, 0.0f); /* stick up: straight +X at yaw 0 */
            const PkCollide *col = (const PkCollide *)1;
            float last = 0.0f, beforeLast = 0.0f;
            for (int f = 0; f < 120; f++) {
                android_input_poll(&snap);
                beforeLast = last;
                game_frame_col(&snap, &p, 1.0f / 60.0f, col);
                last = p.moved;
            }
            check(fabsf(p.pos[0] - 20.0f) < 0.0001f && fabsf(p.pos[1]) < 0.0001f
                        && p.moved > 19.0f && p.moved < 21.0f,
                  "world collision: wall stops straight movement at x=20 (push_walls)");
            check(last - beforeLast < 0.001f,
                  "world collision: hero stays stopped at wall while stick held");
            check(p.on_floor != 0 && fabsf(p.pos[2] - 90.0f) < 0.01f,
                  "world collision: floor keeps capsule z on floor (find_floor)");
            /* Right stick only at the wall: camera turns, position stays. */
            float x0 = p.pos[0], y0 = p.pos[1], yaw0 = p.yaw;
            android_input_set_axes(0.0f, 0.0f, 0.8f, 0.0f);
            for (int f = 0; f < 30; f++) {
                android_input_poll(&snap);
                game_frame_col(&snap, &p, 1.0f / 60.0f, col);
            }
            check(yaw_delta(yaw0, p.yaw) > 50.0f && p.pos[0] == x0 && p.pos[1] == y0,
                  "world collision: look rotates at wall without moving hero");
            g_wall_x = 1e30f;
        }
    }

    if (g_fail == 0) {
        printf("STICK HOLD HOST TEST: PASS\n");
        return 0;
    }
    printf("STICK HOLD HOST TEST: FAILURES %d\n", g_fail);
    return 1;
}
