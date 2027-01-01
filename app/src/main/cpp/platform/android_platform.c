#include "android_platform.h"

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

uint64_t android_time_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

uint64_t android_time_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

void android_sleep_us(uint32_t us) {
    struct timespec req;
    struct timespec rem;

    req.tv_sec = us / 1000000U;
    req.tv_nsec = (long)(us % 1000000U) * 1000L;
    rem = req;
    while (nanosleep(&rem, &rem) != 0 && errno == EINTR) {
        /* rem already contains remaining time */
    }
}

#define INPUT_EDGE_PENDING_TAPS 16
#define INPUT_EDGE_STALE_US 200000ULL
/* A packet is at most one 1920x1080 logical viewport at 0.072 deg/px.
 * Round the limits up (138.24/77.76), before the game's sensitivity multiplier. */
#define INPUT_LOOK_PACKET_X_DEG 139.0f
#define INPUT_LOOK_PACKET_Y_DEG 78.0f
/* Allow at least two full swipes between frames; bound stalled input, not ordinary motion. */
#define INPUT_LOOK_PENDING_DEG 288.0f

typedef struct {
    float x;
    float y;
    uint64_t time;
} InputPendingTap;

static pthread_mutex_t g_input_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_buttons = 0;
static uint32_t g_pressed_latch = 0;
static uint32_t g_released_latch = 0;

typedef struct {
    int active;
    int pointer_id;
    float x;
    float y;
    int polled;
} InputTouchSlot;

static InputTouchSlot g_touches[ANDROID_MAX_TOUCH_POINTS];
static unsigned char g_lx = 128;
static unsigned char g_ly = 128;
static unsigned char g_rx = 128;
static unsigned char g_ry = 128;
static InputPendingTap g_pending[INPUT_EDGE_PENDING_TAPS];
static int g_pending_count = 0;
static uint64_t g_last_poll_time = 0;
static int g_touch_tap_this_poll = 0;
static float g_touch_tap_x = -1.0f;
static float g_touch_tap_y = -1.0f;
static float g_look_dx = 0.0f;
static float g_look_dy = 0.0f;

static int valid_coord(float v) {
    return isfinite(v);
}

static int find_touch(int pointer_id) {
    int i;
    for (i = 0; i < ANDROID_MAX_TOUCH_POINTS; ++i) {
        if (g_touches[i].active && g_touches[i].pointer_id == pointer_id) {
            return i;
        }
    }
    return -1;
}

static int find_free_touch(void) {
    int i;
    for (i = 0; i < ANDROID_MAX_TOUCH_POINTS; ++i) {
        if (!g_touches[i].active) {
            return i;
        }
    }
    return -1;
}

void android_input_reset(void) {
    pthread_mutex_lock(&g_input_lock);
    g_buttons = 0;
    g_pressed_latch = 0;
    g_released_latch = 0;
    memset(g_touches, 0, sizeof(g_touches));
    g_lx = g_ly = g_rx = g_ry = 128;
    g_pending_count = 0;
    memset(g_pending, 0, sizeof(g_pending));
    g_last_poll_time = 0;
    g_touch_tap_this_poll = 0;
    g_touch_tap_x = -1.0f;
    g_touch_tap_y = -1.0f;
    g_look_dx = 0.0f;
    g_look_dy = 0.0f;
    pthread_mutex_unlock(&g_input_lock);
}

void android_input_set_buttons(uint32_t mask) {
    pthread_mutex_lock(&g_input_lock);
    g_pressed_latch |= mask & ~g_buttons;
    g_released_latch |= g_buttons & ~mask;
    g_buttons = mask;
    pthread_mutex_unlock(&g_input_lock);
}

static unsigned char axis_byte(float v) {
    int b;
    if (!isfinite(v)) {
        return 128;
    }
    if (v < -1.0f) v = -1.0f;
    if (v > 1.0f) v = 1.0f;
    b = (int)((v >= 0.0f ? (v * 127.0f + 0.5f) : (v * 127.0f - 0.5f)) + 128.0f);
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    return (unsigned char)b;
}

void android_input_set_axes(float lx, float ly, float rx, float ry) {
    pthread_mutex_lock(&g_input_lock);
    g_lx = axis_byte(lx);
    g_ly = axis_byte(ly);
    g_rx = axis_byte(rx);
    g_ry = axis_byte(ry);
    pthread_mutex_unlock(&g_input_lock);
}

void android_input_touch_down(int pointer_id, float vx, float vy) {
    int slot;

    if (!valid_coord(vx) || !valid_coord(vy)) {
        return;
    }

    pthread_mutex_lock(&g_input_lock);
    slot = find_touch(pointer_id);
    if (slot >= 0) {
        g_touches[slot].x = vx;
        g_touches[slot].y = vy;
        g_touches[slot].polled = 0;
    } else {
        slot = find_free_touch();
        if (slot >= 0) {
            g_touches[slot].active = 1;
            g_touches[slot].pointer_id = pointer_id;
            g_touches[slot].x = vx;
            g_touches[slot].y = vy;
            g_touches[slot].polled = 0;
        }
    }
    pthread_mutex_unlock(&g_input_lock);
}

void android_input_touch_move(int pointer_id, float vx, float vy) {
    int slot;

    if (!valid_coord(vx) || !valid_coord(vy)) {
        return;
    }

    pthread_mutex_lock(&g_input_lock);
    slot = find_touch(pointer_id);
    if (slot >= 0) {
        g_touches[slot].x = vx;
        g_touches[slot].y = vy;
    }
    pthread_mutex_unlock(&g_input_lock);
}

void android_input_touch_up(int pointer_id) {
    int slot;

    pthread_mutex_lock(&g_input_lock);
    slot = find_touch(pointer_id);
    if (slot >= 0) {
        if (!g_touches[slot].polled && g_pending_count < INPUT_EDGE_PENDING_TAPS) {
            g_pending[g_pending_count].x = g_touches[slot].x;
            g_pending[g_pending_count].y = g_touches[slot].y;
            g_pending[g_pending_count].time = android_time_us();
            ++g_pending_count;
        }
        g_touches[slot].active = 0;
        g_touches[slot].pointer_id = 0;
        g_touches[slot].polled = 0;
    }
    pthread_mutex_unlock(&g_input_lock);
}

void android_input_touch_cancel(int pointer_id) {
    int slot;

    pthread_mutex_lock(&g_input_lock);
    slot = find_touch(pointer_id);
    if (slot >= 0) {
        g_touches[slot].active = 0;
        g_touches[slot].pointer_id = 0;
        g_touches[slot].polled = 0;
    }
    pthread_mutex_unlock(&g_input_lock);
}

void android_input_pause(void) {
    pthread_mutex_lock(&g_input_lock);
    g_pressed_latch = 0;
    g_released_latch = 0;
    g_pending_count = 0;
    memset(g_pending, 0, sizeof(g_pending));
    g_touch_tap_this_poll = 0;
    g_touch_tap_x = -1.0f;
    g_touch_tap_y = -1.0f;
    g_look_dx = 0.0f;
    g_look_dy = 0.0f;
    g_last_poll_time = 0;
    pthread_mutex_unlock(&g_input_lock);
}

static float clamp_look(float v) {
    if (v > INPUT_LOOK_PENDING_DEG) return INPUT_LOOK_PENDING_DEG;
    if (v < -INPUT_LOOK_PENDING_DEG) return -INPUT_LOOK_PENDING_DEG;
    return v;
}

void android_input_add_look_delta(float dx, float dy) {
    if (!valid_coord(dx) || !valid_coord(dy) ||
        fabsf(dx) > INPUT_LOOK_PACKET_X_DEG || fabsf(dy) > INPUT_LOOK_PACKET_Y_DEG) {
        return;
    }
    pthread_mutex_lock(&g_input_lock);
    g_look_dx = clamp_look(g_look_dx + dx);
    g_look_dy = clamp_look(g_look_dy + dy);
    pthread_mutex_unlock(&g_input_lock);
}

void android_input_consume_look_delta(float *out_dx, float *out_dy) {
    pthread_mutex_lock(&g_input_lock);
    if (out_dx != NULL) *out_dx = g_look_dx;
    if (out_dy != NULL) *out_dy = g_look_dy;
    g_look_dx = 0.0f;
    g_look_dy = 0.0f;
    pthread_mutex_unlock(&g_input_lock);
}

int android_input_consume_touch_tap(float *x, float *y) {
    int result;
    pthread_mutex_lock(&g_input_lock);
    result = g_touch_tap_this_poll;
    if (result) {
        if (x != NULL) *x = g_touch_tap_x;
        if (y != NULL) *y = g_touch_tap_y;
        g_touch_tap_this_poll = 0;
    }
    pthread_mutex_unlock(&g_input_lock);
    return result;
}

void android_input_poll(AndroidInputSnapshot *out) {
    int i;
    int count = 0;
    uint64_t now;

    if (out == NULL) {
        return;
    }

    pthread_mutex_lock(&g_input_lock);
    now = android_time_us();

    if (g_last_poll_time != 0 && now - g_last_poll_time > INPUT_EDGE_STALE_US) {
        g_pressed_latch = 0;
        g_released_latch = 0;
        g_pending_count = 0;
    }
    /* Drop stale pending taps (e.g. across pause). */
    {
        int w = 0;
        for (i = 0; i < g_pending_count; ++i) {
            if (now - g_pending[i].time <= INPUT_EDGE_STALE_US) {
                g_pending[w++] = g_pending[i];
            }
        }
        g_pending_count = w;
    }

    g_touch_tap_this_poll = 0;
    g_touch_tap_x = -1.0f;
    g_touch_tap_y = -1.0f;

    out->buttons = g_buttons;
    out->buttons_pressed = g_pressed_latch;
    out->buttons_released = g_released_latch;
    g_pressed_latch = 0;
    g_released_latch = 0;

    memset(out->touches, 0, sizeof(out->touches));
    for (i = 0; i < ANDROID_MAX_TOUCH_POINTS; ++i) {
        if (g_touches[i].active) {
            out->touches[count].active = g_touches[i].active;
            out->touches[count].pointer_id = g_touches[i].pointer_id;
            out->touches[count].x = g_touches[i].x;
            out->touches[count].y = g_touches[i].y;
            ++count;
        }
    }

    /* Report one pending (already released) tap per poll if there is room. */
    if (g_pending_count > 0 && count < ANDROID_MAX_TOUCH_POINTS) {
        out->touches[count].active = 1;
        out->touches[count].pointer_id = 0;
        out->touches[count].x = g_pending[0].x;
        out->touches[count].y = g_pending[0].y;
        g_touch_tap_this_poll = 1;
        g_touch_tap_x = g_pending[0].x;
        g_touch_tap_y = g_pending[0].y;
        ++count;
        /* consume */
        for (i = 1; i < g_pending_count; ++i) {
            g_pending[i - 1] = g_pending[i];
        }
        --g_pending_count;
    }

    out->touch_count = count;

    /* Mark currently active slots as polled (release after this won't latch). */
    for (i = 0; i < ANDROID_MAX_TOUCH_POINTS; ++i) {
        if (g_touches[i].active) {
            g_touches[i].polled = 1;
        }
    }

    out->lx = g_lx;
    out->ly = g_ly;
    out->rx = g_rx;
    out->ry = g_ry;

    g_last_poll_time = now;
    pthread_mutex_unlock(&g_input_lock);
}
