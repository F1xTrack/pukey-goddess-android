package com.nativeruntimetest;

/**
 * Тонкая JNI-прослойка к нативному рендереру (libnativeruntime.so).
 * Все методы, кроме touch/pause/resume, вызываются только из GL-потока GLSurfaceView.
 * touch() вызывается из UI-потока и лишь кладёт событие в очередь, которую
 * разбирает GL-поток в drawFrame().
 */
final class NativeBridge {
    static {
        System.loadLibrary("nativeruntime");
    }

    static native void surfaceCreated();

    static native void surfaceChanged(int width, int height);

    static native void drawFrame();

    static native void touch(int action, float x, float y, int width, int height);

    static native void pause();

    static native void resume();

    private NativeBridge() {
    }
}
