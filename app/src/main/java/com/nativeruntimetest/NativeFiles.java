package com.nativeruntimetest;

public final class NativeFiles {
    static {
        try {
            System.loadLibrary("nativeruntime");
        } catch (UnsatisfiedLinkError ignored) {
            // The library may already be loaded by another class in this process.
        }
    }

    public static native boolean mount(String[] paths, int[] fds);

    public static native void unmount();

    public static native boolean setSaveDir(String dirPath);

    public static native void clearSaveDir();

    public static native boolean setDataRootDir(String dirPath);

    public static native void clearDataRootDir();

    private NativeFiles() {
    }
}
