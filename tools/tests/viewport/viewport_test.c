#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "android_viewport.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { failures++; printf("FAIL: %s\n", msg); } \
    else { printf("PASS: %s\n", msg); } \
} while (0)

static void check_int(const char *name, int actual, int expected) {
    if (actual != expected) {
        failures++;
        printf("FAIL %s: expected %d, got %d\n", name, expected, actual);
    } else {
        printf("PASS %s\n", name);
    }
}

static void check_float(const char *name, float actual, float expected) {
    if (fabsf(actual - expected) > 0.001f) {
        failures++;
        printf("FAIL %s: expected %.3f, got %.3f\n", name, expected, actual);
    } else {
        printf("PASS %s\n", name);
    }
}

int main(void) {
    AndroidViewport vp;
    int x, y, w, h;
    float vx, vy;

    /* Landscape 2400x1080, virtual 960x544. */
    CHECK(android_viewport_compute(2400, 1080, 960, 544, &vp) == 0, "compute landscape 2400x1080");
    check_int("vp_w landscape", vp.vp_w, 1905);
    check_int("vp_h landscape", vp.vp_h, 1080);
    check_int("vp_x landscape", vp.vp_x, 247);
    check_int("vp_y landscape", vp.vp_y, 0);
    check_float("scale landscape", vp.scale, 1080.0f / 544.0f);
    CHECK(android_viewport_gl_rect(&vp, &x, &y, &w, &h) == 0, "gl_rect landscape");
    check_int("gl_x landscape", x, 247);
    check_int("gl_y landscape", y, 0);
    check_int("gl_w landscape", w, 1905);
    check_int("gl_h landscape", h, 1080);

    /* Center and corners. */
    CHECK(android_viewport_screen_to_virtual(&vp, vp.vp_x + (float)vp.vp_w / 2.0f,
            vp.vp_y + (float)vp.vp_h / 2.0f, &vx, &vy) == 1, "center landscape");
    check_float("center vx landscape", vx, 480.0f);
    check_float("center vy landscape", vy, 272.0f);
    CHECK(android_viewport_screen_to_virtual(&vp, (float)vp.vp_x, (float)vp.vp_y, &vx, &vy) == 1, "top-left corner landscape");
    check_float("corner vx", vx, 0.0f);
    check_float("corner vy", vy, 0.0f);
    CHECK(android_viewport_screen_to_virtual(&vp, (float)(vp.vp_x + vp.vp_w),
            (float)(vp.vp_y + vp.vp_h), &vx, &vy) == 1, "bottom-right corner landscape");
    check_float("corner vx max", vx, 960.0f);
    check_float("corner vy max", vy, 544.0f);

    /* Black bars. */
    CHECK(android_viewport_screen_to_virtual(&vp, (float)(vp.vp_x - 1), (float)vp.vp_y, &vx, &vy) == 0, "left bar landscape");
    CHECK(android_viewport_screen_to_virtual(&vp, (float)(vp.vp_x + vp.vp_w + 1), (float)vp.vp_y, &vx, &vy) == 0, "right bar landscape");

    /* Landscape 3200x1440. */
    CHECK(android_viewport_compute(3200, 1440, 960, 544, &vp) == 0, "compute landscape 3200x1440");
    check_int("vp_w 3200", vp.vp_w, 2541);
    check_int("vp_h 3200", vp.vp_h, 1440);
    check_int("vp_x 3200", vp.vp_x, 329);
    check_int("vp_y 3200", vp.vp_y, 0);

    /* Portrait 1080x2400. */
    CHECK(android_viewport_compute(1080, 2400, 960, 544, &vp) == 0, "compute portrait 1080x2400");
    check_int("vp_w portrait", vp.vp_w, 1080);
    check_int("vp_h portrait", vp.vp_h, 612);
    check_int("vp_x portrait", vp.vp_x, 0);
    check_int("vp_y portrait", vp.vp_y, 894);
    CHECK(android_viewport_gl_rect(&vp, &x, &y, &w, &h) == 0, "gl_rect portrait");
    check_int("gl_y portrait", y, 894);
    CHECK(android_viewport_screen_to_virtual(&vp, (float)vp.vp_x, (float)(vp.vp_y - 1), &vx, &vy) == 0, "top bar portrait");
    CHECK(android_viewport_screen_to_virtual(&vp, (float)vp.vp_x, (float)(vp.vp_y + vp.vp_h + 1), &vx, &vy) == 0, "bottom bar portrait");

    /* Exact match. */
    CHECK(android_viewport_compute(960, 544, 960, 544, &vp) == 0, "compute exact");
    check_int("exact vp_x", vp.vp_x, 0);
    check_int("exact vp_y", vp.vp_y, 0);
    check_int("exact vp_w", vp.vp_w, 960);
    check_int("exact vp_h", vp.vp_h, 544);
    check_float("exact scale", vp.scale, 1.0f);

    /* Target render area 1920x1080 on 2400x1080. */
    CHECK(android_viewport_compute(2400, 1080, 1920, 1080, &vp) == 0, "compute 1920 on 2400x1080");
    check_int("1920/2400 vp_x", vp.vp_x, 240);
    check_int("1920/2400 vp_y", vp.vp_y, 0);
    check_int("1920/2400 vp_w", vp.vp_w, 1920);
    check_int("1920/2400 vp_h", vp.vp_h, 1080);
    check_float("1920/2400 scale", vp.scale, 1.0f);
    CHECK(android_viewport_screen_to_virtual(&vp, 1200.0f, 540.0f, &vx, &vy) == 1, "1920/2400 center");
    check_float("1920/2400 center vx", vx, 960.0f);
    check_float("1920/2400 center vy", vy, 540.0f);
    CHECK(android_viewport_screen_to_virtual(&vp, 240.0f, 0.0f, &vx, &vy) == 1, "1920/2400 top-left");
    check_float("1920/2400 corner vx", vx, 0.0f);
    check_float("1920/2400 corner vy", vy, 0.0f);
    CHECK(android_viewport_screen_to_virtual(&vp, 2160.0f, 1080.0f, &vx, &vy) == 1, "1920/2400 bottom-right");
    check_float("1920/2400 max vx", vx, 1920.0f);
    check_float("1920/2400 max vy", vy, 1080.0f);
    CHECK(android_viewport_screen_to_virtual(&vp, 100.0f, 540.0f, &vx, &vy) == 0, "1920/2400 left bar");
    CHECK(android_viewport_screen_to_virtual(&vp, 2300.0f, 540.0f, &vx, &vy) == 0, "1920/2400 right bar");

    /* Target render area 1920x1080 on 3200x1440. */
    CHECK(android_viewport_compute(3200, 1440, 1920, 1080, &vp) == 0, "compute 1920 on 3200x1440");
    check_int("1920/3200 vp_x", vp.vp_x, 320);
    check_int("1920/3200 vp_y", vp.vp_y, 0);
    check_int("1920/3200 vp_w", vp.vp_w, 2560);
    check_int("1920/3200 vp_h", vp.vp_h, 1440);
    check_float("1920/3200 scale", vp.scale, 4.0f / 3.0f);
    CHECK(android_viewport_screen_to_virtual(&vp, 1600.0f, 720.0f, &vx, &vy) == 1, "1920/3200 center");
    check_float("1920/3200 center vx", vx, 960.0f);
    check_float("1920/3200 center vy", vy, 540.0f);
    CHECK(android_viewport_screen_to_virtual(&vp, 100.0f, 720.0f, &vx, &vy) == 0, "1920/3200 left bar");
    CHECK(android_viewport_screen_to_virtual(&vp, 3100.0f, 720.0f, &vx, &vy) == 0, "1920/3200 right bar");

    /* Target render area 1920x1080 on 1080x2400. */
    CHECK(android_viewport_compute(1080, 2400, 1920, 1080, &vp) == 0, "compute 1920 on 1080x2400");
    check_int("1920/1080 portrait vp_x", vp.vp_x, 0);
    check_int("1920/1080 portrait vp_w", vp.vp_w, 1080);
    check_int("1920/1080 portrait vp_h", vp.vp_h, 607);
    CHECK((vp.vp_y * 2 + vp.vp_h) <= 2400, "1920/1080 portrait symmetry");
    CHECK(android_viewport_screen_to_virtual(&vp, 540.0f, (float)vp.vp_y + (float)vp.vp_h / 2.0f, &vx, &vy) == 1, "1920/1080 portrait center");
    check_float("1920/1080 portrait center vx", vx, 960.0f);
    check_float("1920/1080 portrait center vy", vy, 540.0f);
    CHECK(android_viewport_screen_to_virtual(&vp, 540.0f, (float)(vp.vp_y - 1), &vx, &vy) == 0, "1920/1080 portrait top bar");
    CHECK(android_viewport_screen_to_virtual(&vp, 540.0f, (float)(vp.vp_y + vp.vp_h + 1), &vx, &vy) == 0, "1920/1080 portrait bottom bar");

    /* Invalid input. */
    CHECK(android_viewport_compute(0, 1080, 960, 544, &vp) == -1, "compute zero surface");
    CHECK(android_viewport_compute(2400, -1, 960, 544, &vp) == -1, "compute negative surface");
    CHECK(android_viewport_compute(2400, 1080, 0, 544, &vp) == -1, "compute zero virtual");
    CHECK(android_viewport_compute(2400, 1080, 960, 544, NULL) == -1, "compute null out");
    CHECK(android_viewport_screen_to_virtual(NULL, 1.0f, 1.0f, &vx, &vy) == -1, "screen null vp");
    CHECK(android_viewport_screen_to_virtual(&vp, 1.0f, 1.0f, NULL, &vy) == -1, "screen null out");
    CHECK(android_viewport_screen_to_virtual(&vp, NAN, 1.0f, &vx, &vy) == -1, "screen nan");
    CHECK(android_viewport_screen_to_virtual(&vp, 1.0f, INFINITY, &vx, &vy) == -1, "screen inf");
    CHECK(android_viewport_gl_rect(NULL, &x, &y, &w, &h) == -1, "gl_rect null vp");
    CHECK(android_viewport_gl_rect(&vp, NULL, &y, &w, &h) == -1, "gl_rect null out");

    if (failures == 0) {
        printf("ALL TESTS PASSED\n");
        return 0;
    }
    printf("%d TEST(S) FAILED\n", failures);
    return 1;
}