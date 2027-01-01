#include <jni.h>

#include "android_platform.h"
#include "android_viewport.h"

/* Reference touch space for this bridge: 1920x1080 screen -> 1920x1080 virtual. */
#define INPUT_VIEW_SURFACE_W 1920
#define INPUT_VIEW_SURFACE_H 1080
#define INPUT_VIEW_VIRTUAL_W 1920
#define INPUT_VIEW_VIRTUAL_H 1080

static int map_touch_to_virtual(jfloat sx, jfloat sy, float *vx, float *vy) {
    AndroidViewport vp;

    if (vx == NULL || vy == NULL) {
        return 0;
    }
    if (android_viewport_compute(INPUT_VIEW_SURFACE_W, INPUT_VIEW_SURFACE_H,
                                 INPUT_VIEW_VIRTUAL_W, INPUT_VIEW_VIRTUAL_H,
                                 &vp) != 0) {
        return 0;
    }
    return android_viewport_screen_to_virtual(&vp, (float)sx, (float)sy, vx, vy) == 1;
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeInput_setButtons(JNIEnv *env, jclass cls,
                                                  jint mask) {
    (void)env;
    (void)cls;
    android_input_set_buttons((uint32_t)mask);
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeInput_touchDown(JNIEnv *env, jclass cls,
                                                 jint pointerId, jfloat vx,
                                                 jfloat vy) {
    float x;
    float y;

    (void)env;
    (void)cls;
    if (!map_touch_to_virtual(vx, vy, &x, &y)) {
        return;
    }
    android_input_touch_down((int)pointerId, x, y);
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeInput_touchMove(JNIEnv *env, jclass cls,
                                                 jint pointerId, jfloat vx,
                                                 jfloat vy) {
    float x;
    float y;

    (void)env;
    (void)cls;
    if (!map_touch_to_virtual(vx, vy, &x, &y)) {
        return;
    }
    android_input_touch_move((int)pointerId, x, y);
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeInput_touchUp(JNIEnv *env, jclass cls,
                                               jint pointerId) {
    (void)env;
    (void)cls;
    android_input_touch_up((int)pointerId);
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeInput_touchCancel(JNIEnv *env, jclass cls,
                                                   jint pointerId) {
    (void)env;
    (void)cls;
    android_input_touch_cancel((int)pointerId);
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeInput_reset(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    android_input_reset();
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeInput_setAxes(JNIEnv *env, jclass cls,
                                              jfloat lx, jfloat ly, jfloat rx,
                                              jfloat ry) {
    (void)env;
    (void)cls;
    android_input_set_axes((float)lx, (float)ly, (float)rx, (float)ry);
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeInput_nativeAddLookDelta(JNIEnv *env, jclass cls,
                                                          jfloat dx, jfloat dy) {
    (void)env;
    (void)cls;
    android_input_add_look_delta((float)dx, (float)dy);
}
