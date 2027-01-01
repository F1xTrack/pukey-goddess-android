// Lifecycle/GL-context guard for the EGL preserve/resume path.
// Pure Java (no Android/GL imports) so it is host-testable.

package com.nativeruntimetest;

public final class EglLifecycleGuard {
    public interface Actions {
        boolean isNativeReady();
        boolean initEngine(int w, int h);
        void resizeEngine(int w, int h);
        void resumeEngine();
        void pauseEngine();
        void shutdownEngine();
        void notifyContextLost();
        void notifyEngineInitFailed(String message);
    }

    private final Actions actions;

    private int eglEpoch;          // 0 = no EGL context seen yet
    private boolean nativeInitialized;
    private boolean nativeOwned;   // this Activity may init/shutdown native
    private boolean foreignNative;  // native already ready on create (same process)
    private boolean contextLost;
    private boolean userNotified;
    private boolean resumePending;
    private boolean enginePaused = true;
    private boolean destroyed;
    private boolean surfaceReady;
    private int surfaceW;
    private int surfaceH;

    public EglLifecycleGuard(Actions actions) {
        this.actions = actions;
    }

    public void onCreate() {
        if (destroyed) {
            return;
        }
        eglEpoch = 0;
        nativeInitialized = false;
        nativeOwned = false;
        foreignNative = false;
        contextLost = false;
        userNotified = false;
        resumePending = false;
        enginePaused = true;
        surfaceReady = false;
        surfaceW = 0;
        surfaceH = 0;

        if (actions.isNativeReady()) {
            foreignNative = true;
        } else {
            nativeOwned = true;
        }
    }

    public void onResume() {
        if (destroyed) {
            return;
        }
        enginePaused = true;
        if (contextLost) {
            if (!userNotified) {
                userNotified = true;
                actions.notifyContextLost();
            }
            resumePending = false;
            return;
        }
        if (foreignNative) {
            resumePending = false;
            return;
        }
        resumePending = true;
    }

    public void onPause() {
        if (destroyed) {
            return;
        }
        resumePending = false;
        enginePaused = true;
        if (nativeOwned && nativeInitialized && !contextLost && actions.isNativeReady()) {
            actions.pauseEngine();
        }
    }

    public void onSurfaceCreated() {
        if (destroyed) {
            return;
        }
        eglEpoch++;
        surfaceReady = true;
        if (eglEpoch > 1 && nativeInitialized && nativeOwned) {
            contextLost = true;
            if (!userNotified) {
                userNotified = true;
                actions.notifyContextLost();
            }
        }
    }

    public void onSurfaceChanged(int w, int h) {
        if (destroyed) {
            return;
        }
        surfaceW = w;
        surfaceH = h;
        surfaceReady = true;
        if (nativeOwned && nativeInitialized && !contextLost && actions.isNativeReady()) {
            actions.resizeEngine(w, h);
        }
    }

    public void onDrawFrame(int w, int h) {
        if (destroyed) {
            return;
        }
        if (contextLost) {
            return;
        }
        if (foreignNative) {
            return;
        }
        if (eglEpoch == 0) {
            return;
        }
        if (surfaceW <= 0 || surfaceH <= 0) {
            surfaceW = w;
            surfaceH = h;
        }
        if (!nativeInitialized) {
            if (!nativeOwned) {
                return;
            }
            boolean ok = actions.initEngine(surfaceW, surfaceH);
            if (!ok) {
                actions.notifyEngineInitFailed("");
                return;
            }
            nativeInitialized = true;
            if (surfaceW > 0 && surfaceH > 0) {
                actions.resizeEngine(surfaceW, surfaceH);
            }
        }
        if (!actions.isNativeReady()) {
            return;
        }
        if (resumePending) {
            actions.resumeEngine();
            resumePending = false;
            enginePaused = false;
        }
    }

    public void onDestroy() {
        if (destroyed) {
            return;
        }
        destroyed = true;
        resumePending = false;
        if (nativeOwned && nativeInitialized && !contextLost) {
            actions.shutdownEngine();
        }
        nativeInitialized = false;
        nativeOwned = false;
    }

    public boolean isContextLost() {
        return contextLost;
    }

    public boolean isResumePending() {
        return resumePending;
    }

    public boolean isEnginePaused() {
        return enginePaused;
    }

    public int getEglEpoch() {
        return eglEpoch;
    }

    public boolean isForeignNative() {
        return foreignNative;
    }

    // Shared scheduling gate used by MainActivity's Choreographer callback.
    // Planning is forbidden when destroyed/context-lost or genuinely paused.
    // A pending resume (resumePending) is NOT a hard pause: the first GL frame
    // must reach the guard to clear it.
    public boolean mayScheduleCallback(boolean destroyed, boolean eglContextLost,
                                      boolean engineActive, boolean enginePaused) {
        if (destroyed) {
            return false;
        }
        if (eglContextLost || contextLost) {
            return false;
        }
        if (engineActive) {
            if (isEnginePaused() && !isResumePending()) {
                return false;
            }
        } else if (enginePaused) {
            return false;
        }
        return true;
    }
}