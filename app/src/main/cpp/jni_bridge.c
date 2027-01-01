/*
 * JNI-мост между com.nativeruntimetest.NativeBridge и нативным рендерером.
 */

#include <jni.h>

#include "renderer.h"

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeBridge_surfaceCreated(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    renderer_on_surface_created();
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeBridge_surfaceChanged(JNIEnv *env, jclass cls,
                                                       jint width, jint height) {
    (void)env;
    (void)cls;
    renderer_on_surface_changed((int)width, (int)height);
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeBridge_drawFrame(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    renderer_on_draw_frame();
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeBridge_touch(JNIEnv *env, jclass cls,
                                              jint action, jfloat x, jfloat y,
                                              jint width, jint height) {
    (void)env;
    (void)cls;
    renderer_on_touch((int)action, (float)x, (float)y, (int)width, (int)height);
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeBridge_pause(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    renderer_on_pause();
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeBridge_resume(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    renderer_on_resume();
}
