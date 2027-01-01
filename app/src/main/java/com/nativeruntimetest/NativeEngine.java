package com.nativeruntimetest;

/**
 * JNI bridge to the original engine (libnativeruntime.so).
 *
 * Called from the GL thread (GLSurfaceView.Renderer); pause/resume may be
 * called from the UI thread. Native side logs debug GLES_CAPS and Engine FPS
 * windows ("GLES_STATS") when built without NDEBUG.
 */
public final class NativeEngine {
    private static volatile boolean libraryLoaded;

    static {
        try {
            System.loadLibrary("nativeruntime");
            libraryLoaded = true;
        } catch (UnsatisfiedLinkError ignored) {
            // The library may already be loaded by another class in this process.
        }
    }

    public static native boolean init(int fbW, int fbH);

    public static native void resize(int fbW, int fbH);

    public static native void frame();

    public static native void pause();

    public static native void resume();

    public static native void shutdown();

    public interface ConvertProgress {
        void onProgress(String stage, int done, int total);
    }

    /** Background-thread call; null on success, otherwise a native diagnostic. */
    public static native String generateSchemaFromExe(String exePath, String outSchemaPath,
                                                      ConvertProgress progress);

    /** Background-thread call; null on success, "CANCELLED" on cancellation. */
    public static native String bakeLighting(String dataDir, ConvertProgress progress);

    /** Thread-safe cancellation of the current lighting bake. */
    public static native void cancelConversion();

    /** One writer (the initializing GL thread); UI only observes the two milestones. */
    static final class QuitGate {
        private final Thread owner = Thread.currentThread();
        private final long context;
        private volatile boolean started;
        private volatile boolean complete;

        QuitGate(long context) {
            this.context = context;
        }

        boolean started() { return started; }
        boolean complete() { return complete; }

        boolean close(long current, Runnable shutdown) {
            if (Thread.currentThread() != owner || context == 0 || current != context || started) {
                return false;
            }
            started = true;
            shutdown.run();
            complete = true;
            return true;
        }
    }

    public static native boolean isReady();

    public static native String lastError();

    /** Bit mask of the current UI context (see {@link UiContext} constants). */
    public static native int nativeGetUiContext();

    /** Safe wrapper: returns 0 (no context) when the native library is unavailable. */
    public static int getUiContext() {
        if (!libraryLoaded) {
            return 0;
        }
        try {
            return nativeGetUiContext();
        } catch (UnsatisfiedLinkError ignored) {
            libraryLoaded = false;
            return 0;
        }
    }

    /** Target frame rate from the game's Frame Rate setting (30 / 60 / 120). */
    public static native int nativeGetTargetFps();

    /** Safe wrapper: defaults to 60 when unavailable; only 30/60/120 are accepted. */
    public static int getTargetFps() {
        if (!libraryLoaded) {
            return 60;
        }
        try {
            int fps = nativeGetTargetFps();
            if (fps == 30 || fps == 60 || fps == 120) {
                return fps;
            }
            return 60;
        } catch (UnsatisfiedLinkError ignored) {
            // Keep libraryLoaded intact: other JNI entry points may still exist.
            return 60;
        }
    }

    /** True once the native engine requested application exit (Quit Game). */
    public static native boolean nativeIsQuitRequested();

    /** Safe wrapper: defaults to false when unavailable. */
    public static boolean isQuitRequested() {
        if (!libraryLoaded) {
            return false;
        }
        try {
            return nativeIsQuitRequested();
        } catch (UnsatisfiedLinkError ignored) {
            return false;
        }
    }

    /** Language code of the game (e.g. "en", "ru", "ja", "pt"). */
    public static native String nativeGetLanguageCode();

    /** Safe wrapper: falls back to "en" when unavailable or empty. */
    public static String getLanguageCode() {
        if (!libraryLoaded) {
            return "en";
        }
        try {
            String code = nativeGetLanguageCode();
            if (code == null || code.trim().isEmpty()) {
                return "en";
            }
            return code;
        } catch (UnsatisfiedLinkError ignored) {
            libraryLoaded = false;
            return "en";
        }
    }

    private NativeEngine() {
    }
}
