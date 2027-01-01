package com.nativeruntimetest;

/** JNI bridge to platform android_input_* (buttons + touch + look). */
public final class NativeInput {
    public static final int BTN_UP = 1 << 0;
    public static final int BTN_DOWN = 1 << 1;
    public static final int BTN_LEFT = 1 << 2;
    public static final int BTN_RIGHT = 1 << 3;
    public static final int BTN_CROSS = 1 << 4;
    public static final int BTN_CIRCLE = 1 << 5;
    public static final int BTN_SQUARE = 1 << 6;
    public static final int BTN_TRIANGLE = 1 << 7;
    public static final int BTN_L1 = 1 << 8;
    public static final int BTN_R1 = 1 << 9;
    public static final int BTN_START = 1 << 10;
    public static final int BTN_SELECT = 1 << 11;

    private static volatile boolean libraryLoaded;

    static {
        try {
            System.loadLibrary("nativeruntime");
            libraryLoaded = true;
        } catch (UnsatisfiedLinkError ignored) {
            // The library may already be loaded by another class in this process.
        }
    }

    public static boolean isLoaded() {
        return libraryLoaded;
    }

    public static native void setButtons(int mask);

    /** Normalized stick axes in [-1..1], neutral 0. Stored by platform as 0..255 bytes. */
    public static native void setAxes(float lx, float ly, float rx, float ry);

    public static native void touchDown(int pointerId, float vx, float vy);

    public static native void touchMove(int pointerId, float vx, float vy);

    public static native void touchUp(int pointerId);

    public static native void touchCancel(int pointerId);

    /** Camera swipe delta in degrees (already scaled by overlay sensitivity). */
    public static native void nativeAddLookDelta(float dx, float dy);

    /** Safe wrapper: ignores the call when the native library is unavailable. */
    public static void addLookDelta(float dx, float dy) {
        if (!libraryLoaded) {
            return;
        }
        try {
            nativeAddLookDelta(dx, dy);
        } catch (UnsatisfiedLinkError ignored) {
            libraryLoaded = false;
        }
    }

    public static native void reset();

    private NativeInput() {
    }
}
