#ifndef ANDROID_PLATFORM_H
#define ANDROID_PLATFORM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint64_t android_time_us(void);
uint64_t android_time_ns(void);
void android_sleep_us(uint32_t us);

enum AndroidButton {
    ANDROID_BTN_UP = 1u << 0,
    ANDROID_BTN_DOWN = 1u << 1,
    ANDROID_BTN_LEFT = 1u << 2,
    ANDROID_BTN_RIGHT = 1u << 3,
    ANDROID_BTN_CROSS = 1u << 4,
    ANDROID_BTN_CIRCLE = 1u << 5,
    ANDROID_BTN_SQUARE = 1u << 6,
    ANDROID_BTN_TRIANGLE = 1u << 7,
    ANDROID_BTN_L1 = 1u << 8,
    ANDROID_BTN_R1 = 1u << 9,
    ANDROID_BTN_START = 1u << 10,
    ANDROID_BTN_SELECT = 1u << 11
};

#define ANDROID_MAX_TOUCH_POINTS 4

typedef struct {
    int active;
    int pointer_id;
    float x;
    float y;
} AndroidTouchPoint;

typedef struct {
    uint32_t buttons;
    uint32_t buttons_pressed;
    uint32_t buttons_released;
    int touch_count;
    AndroidTouchPoint touches[ANDROID_MAX_TOUCH_POINTS];
    /* Analog sticks, neutral 128, range 0..255. X increases right, Y increases down
     * in byte space; pk_main.c converts to [-1..1] and flips Y. */
    unsigned char lx;
    unsigned char ly;
    unsigned char rx;
    unsigned char ry;
} AndroidInputSnapshot;

void android_input_reset(void);
void android_input_set_buttons(uint32_t mask);
/* Normalized [-1..1] stick coordinates (neutral 0). Stored as 0..255 bytes. */
void android_input_set_axes(float lx, float ly, float rx, float ry);
void android_input_touch_down(int pointer_id, float vx, float vy);
void android_input_touch_move(int pointer_id, float vx, float vy);
void android_input_touch_up(int pointer_id);
void android_input_touch_cancel(int pointer_id);
void android_input_pause(void);
int android_input_consume_touch_tap(float *x, float *y);
/* Touch-drag camera delta in degrees (dx > 0 = right, dy > 0 = down). Accumulated under the
 * input lock, clamped to +/-45 degrees per frame; consume returns and clears it atomically. */
void android_input_add_look_delta(float dx, float dy);
void android_input_consume_look_delta(float *out_dx, float *out_dy);
void android_input_poll(AndroidInputSnapshot *out);

#ifdef __cplusplus
}
#endif

#endif /* ANDROID_PLATFORM_H */
