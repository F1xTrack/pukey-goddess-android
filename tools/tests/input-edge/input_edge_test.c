#include "android_platform.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static int g_old_touch = 0;

static void ie_reset(void) {
    android_input_reset();
    g_old_touch = 0;
}

static int ie_detect(const AndroidInputSnapshot *snap, float *tx, float *ty) {
    int touch_n = snap->touch_count;
    float touch_x = touch_n > 0 ? snap->touches[0].x : -1.0f;
    float touch_y = touch_n > 0 ? snap->touches[0].y : -1.0f;
    int tap = 0;
    float x = -1.0f;
    float y = -1.0f;

    if (touch_n > 0 && g_old_touch == 0) {
        tap = 1;
        x = touch_x;
        y = touch_y;
    }
    {
        float cx = -1.0f;
        float cy = -1.0f;
        if (android_input_consume_touch_tap(&cx, &cy)) {
            if (!tap) {
                tap = 1;
                x = cx;
                y = cy;
            }
        }
    }
    g_old_touch = (unsigned)touch_n;
    if (tx) *tx = x;
    if (ty) *ty = y;
    return tap;
}

static void test_two_short_taps_two_logical(void) {
    AndroidInputSnapshot snap;
    float x, y;
    int t;

    ie_reset();
    android_input_touch_down(1, 10.0f, 20.0f);
    android_input_touch_up(1);
    android_input_touch_down(2, 30.0f, 40.0f);
    android_input_touch_up(2);

    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("two-taps poll1: tap=%d x=%.1f y=%.1f touch_count=%d\n", t, x, y, snap.touch_count);
    assert(t == 1 && x == 10.0f && y == 20.0f);

    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("two-taps poll2: tap=%d x=%.1f y=%.1f touch_count=%d\n", t, x, y, snap.touch_count);
    assert(t == 1 && x == 30.0f && y == 40.0f);

    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("two-taps poll3: tap=%d touch_count=%d\n", t, snap.touch_count);
    assert(t == 0 && snap.touch_count == 0);
}

static void test_held_one_tap(void) {
    AndroidInputSnapshot snap;
    float x, y;
    int t;

    ie_reset();
    android_input_touch_down(1, 5.0f, 6.0f);
    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("held poll1: tap=%d x=%.1f y=%.1f\n", t, x, y);
    assert(t == 1 && x == 5.0f && y == 6.0f);

    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("held poll2: tap=%d touch_count=%d\n", t, snap.touch_count);
    assert(t == 0 && snap.touch_count == 1);

    android_input_touch_up(1);
    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("held poll3 after up: tap=%d touch_count=%d\n", t, snap.touch_count);
    assert(t == 0 && snap.touch_count == 0);
}

static void test_pause_50ms_no_phantom_then_valid(void) {
    AndroidInputSnapshot snap;
    float x, y;
    int t;

    ie_reset();
    android_input_touch_down(1, 7.0f, 8.0f);
    android_input_touch_up(1);
    android_input_reset();
    g_old_touch = 0;
    android_sleep_us(50000);
    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("pause50 poll: tap=%d touch_count=%d buttons=0x%x pressed=0x%x released=0x%x lx=%u ly=%u rx=%u ry=%u\n",
           t, snap.touch_count, snap.buttons, snap.buttons_pressed, snap.buttons_released, snap.lx, snap.ly, snap.rx, snap.ry);
    assert(t == 0 && snap.touch_count == 0 && snap.buttons == 0 && snap.buttons_pressed == 0 && snap.buttons_released == 0);
    assert(snap.lx == 128 && snap.ly == 128 && snap.rx == 128 && snap.ry == 128);

    /* valid input after resume */
    android_input_touch_down(2, 9.0f, 10.0f);
    android_input_touch_up(2);
    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("after-resume poll: tap=%d x=%.1f y=%.1f\n", t, x, y);
    assert(t == 1 && x == 9.0f && y == 10.0f);
}

static void test_cancel_no_tap(void) {
    AndroidInputSnapshot snap;
    float x, y;
    int t;

    ie_reset();
    android_input_touch_down(1, 1.0f, 2.0f);
    android_input_touch_cancel(1);
    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("cancel: tap=%d touch_count=%d\n", t, snap.touch_count);
    assert(t == 0 && snap.touch_count == 0);
}

static void test_stale_pending_dropped(void) {
    AndroidInputSnapshot snap;
    float x, y;
    int t;

    ie_reset();
    android_input_touch_down(1, 3.0f, 4.0f);
    android_input_touch_up(1);
    android_sleep_us(250000);
    android_input_poll(&snap);
    t = ie_detect(&snap, &x, &y);
    printf("stale: tap=%d touch_count=%d\n", t, snap.touch_count);
    assert(t == 0 && snap.touch_count == 0);
}

static void test_axes_and_buttons(void) {
    AndroidInputSnapshot snap;

    android_input_reset();
    android_input_set_buttons(ANDROID_BTN_CROSS);
    android_input_set_axes(1.0f, -1.0f, 0.5f, -0.5f);
    android_input_poll(&snap);
    assert(snap.buttons == ANDROID_BTN_CROSS);
    assert(snap.lx == 255 && snap.ly == 0);
    printf("axes/buttons: buttons=0x%x lx=%u ly=%u rx=%u ry=%u\n", snap.buttons, snap.lx, snap.ly, snap.rx, snap.ry);
}

int main(void) {
    test_two_short_taps_two_logical();
    test_held_one_tap();
    test_pause_50ms_no_phantom_then_valid();
    test_cancel_no_tap();
    test_stale_pending_dropped();
    test_axes_and_buttons();
    android_input_poll(NULL);
    printf("input_edge_test: PASS\n");
    return 0;
}