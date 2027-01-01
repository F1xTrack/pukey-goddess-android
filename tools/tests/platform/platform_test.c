#include "android_platform.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static void test_time(void) {
    uint64_t u1 = android_time_us();
    uint64_t n1 = android_time_ns();
    uint64_t u2 = android_time_us();
    uint64_t n2 = android_time_ns();
    assert(u2 >= u1);
    assert(n2 >= n1);

    uint64_t start = android_time_us();
    android_sleep_us(5000);
    uint64_t elapsed = android_time_us() - start;
    assert(elapsed >= 4000);
    (void)n1;
    (void)n2;
}

static void test_buttons(void) {
    AndroidInputSnapshot snap;
    const uint32_t mask = ANDROID_BTN_CROSS | ANDROID_BTN_UP;

    android_input_reset();
    android_input_set_buttons(mask);
    android_input_poll(&snap);
    assert(snap.buttons == mask);
    assert(snap.buttons_pressed == mask);
    assert(snap.buttons_released == 0);

    android_input_poll(&snap);
    assert(snap.buttons_pressed == 0);
    assert(snap.buttons_released == 0);

    android_input_set_buttons(0);
    android_input_poll(&snap);
    assert(snap.buttons == 0);
    assert(snap.buttons_released == mask);
    assert(snap.buttons_pressed == 0);

    android_input_poll(&snap);
    assert(snap.buttons_pressed == 0);
    assert(snap.buttons_released == 0);
}

static void test_touch(void) {
    AndroidInputSnapshot snap;
    int i;

    android_input_reset();
    for (i = 1; i <= 4; ++i) {
        android_input_touch_down(i, (float)i, (float)i * 2.0f);
    }
    android_input_touch_down(5, 99.0f, 99.0f); /* ignored */
    android_input_touch_move(2, 20.0f, 40.0f);
    android_input_touch_up(3);

    android_input_poll(&snap);
    assert(snap.touch_count == 3);
    for (i = 0; i < snap.touch_count; ++i) {
        assert(snap.touches[i].active);
    }

    android_input_touch_down(1, (float)NAN, 1.0f); /* ignored */
    android_input_poll(&snap);
    assert(snap.touch_count == 3);

    android_input_reset();
    android_input_poll(&snap);
    assert(snap.touch_count == 0);
}

int main(void) {
    test_time();
    test_buttons();
    test_touch();
    android_input_poll(NULL);
    printf("platform_test: PASS\n");
    return 0;
}
