#include "android_platform.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static void test_axes_basic(void) {
    AndroidInputSnapshot snap;

    android_input_reset();
    android_input_set_buttons(ANDROID_BTN_CROSS);
    android_input_set_axes(1.0f, -1.0f, 0.5f, -0.5f);
    android_input_poll(&snap);

    assert(snap.buttons == ANDROID_BTN_CROSS);
    assert(snap.lx == 255);
    assert(snap.ly == 0);
    assert(snap.rx == 191 || snap.rx == 192);
    assert(snap.ry == 63 || snap.ry == 64);

    /* Second poll keeps axes and does not invent button edges. */
    android_input_poll(&snap);
    assert(snap.lx == 255);
    assert(snap.ly == 0);
    assert(snap.buttons_pressed == 0);
}

static void test_axes_clamp_and_nan(void) {
    AndroidInputSnapshot snap;

    android_input_reset();
    android_input_set_axes(2.0f, -2.0f, NAN, INFINITY);
    android_input_poll(&snap);
    assert(snap.lx == 255);
    assert(snap.ly == 0);
    assert(snap.rx == 128);
    assert(snap.ry == 128);
}

static void test_axes_reset_and_buttons_coexist(void) {
    AndroidInputSnapshot snap;

    android_input_reset();
    android_input_set_buttons(ANDROID_BTN_UP | ANDROID_BTN_START);
    android_input_set_axes(0.25f, 0.0f, -0.25f, 0.0f);
    android_input_poll(&snap);
    assert(snap.buttons == (ANDROID_BTN_UP | ANDROID_BTN_START));
    assert(snap.lx > 128 && snap.lx < 255);
    assert(snap.rx < 128 && snap.rx > 0);

    android_input_reset();
    android_input_poll(&snap);
    assert(snap.buttons == 0);
    assert(snap.lx == 128 && snap.ly == 128 && snap.rx == 128 && snap.ry == 128);
    assert(snap.touch_count == 0);
}

static void test_axes_do_not_touch_buttons(void) {
    AndroidInputSnapshot snap;

    android_input_reset();
    android_input_set_buttons(ANDROID_BTN_CROSS);
    android_input_set_axes(1.0f, 1.0f, 1.0f, 1.0f);
    android_input_poll(&snap);
    assert(snap.buttons == ANDROID_BTN_CROSS);
    assert(snap.lx == 255);
}

int main(void) {
    test_axes_basic();
    test_axes_clamp_and_nan();
    test_axes_reset_and_buttons_coexist();
    test_axes_do_not_touch_buttons();
    android_input_poll(NULL);
    printf("analog_platform_test: PASS\n");
    return 0;
}