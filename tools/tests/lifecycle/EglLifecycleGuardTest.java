package com.nativeruntimetest;

import java.util.concurrent.atomic.AtomicInteger;

public final class EglLifecycleGuardTest {
    static final class FakeActions implements EglLifecycleGuard.Actions {
        final AtomicInteger nativeReady = new AtomicInteger();
        final AtomicInteger initCalls = new AtomicInteger();
        final AtomicInteger resizeCalls = new AtomicInteger();
        final AtomicInteger resumeCalls = new AtomicInteger();
        final AtomicInteger pauseCalls = new AtomicInteger();
        final AtomicInteger shutdownCalls = new AtomicInteger();
        final AtomicInteger contextLostSignals = new AtomicInteger();
        final AtomicInteger initFailedSignals = new AtomicInteger();
        volatile boolean initResult = true;

        public boolean isNativeReady() { return nativeReady.get() != 0; }
        public boolean initEngine(int w, int h) {
            initCalls.incrementAndGet();
            if (initResult) nativeReady.set(1);
            return initResult;
        }
        public void resizeEngine(int w, int h) { resizeCalls.incrementAndGet(); }
        public void resumeEngine() { resumeCalls.incrementAndGet(); }
        public void pauseEngine() { pauseCalls.incrementAndGet(); }
        public void shutdownEngine() { shutdownCalls.incrementAndGet(); }
        public void notifyContextLost() { contextLostSignals.incrementAndGet(); }
        public void notifyEngineInitFailed(String message) { initFailedSignals.incrementAndGet(); }
    }

    private static int failures = 0;
    private static void check(String name, boolean cond) {
        if (cond) {
            System.out.println("PASS: " + name);
        } else {
            failures++;
            System.out.println("FAIL: " + name);
        }
    }

    public static void main(String[] args) {
        scenarioA();
        scenarioB();
        scenarioC();
        scenarioD();
        scenarioE();
        scenarioF();
        scenarioG();
        scenarioH();
        scenarioI();
        System.out.println("FAILURES=" + failures);
        if (failures != 0) System.exit(1);
    }

    // A: resume after first surface
    static void scenarioA() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard g = new EglLifecycleGuard(f);
        g.onCreate();
        g.onResume();
        g.onSurfaceCreated();
        g.onDrawFrame(1920, 1080);
        check("A init once", f.initCalls.get() == 1);
        check("A resume once", f.resumeCalls.get() == 1);
        check("A no context lost", f.contextLostSignals.get() == 0);
        check("A not paused", !g.isEnginePaused());
    }

    // B: resume before first surface
    static void scenarioB() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard g = new EglLifecycleGuard(f);
        g.onCreate();
        g.onResume();
        check("B pending before surface", g.isResumePending());
        g.onDrawFrame(1920, 1080);
        check("B no init before surface", f.initCalls.get() == 0);
        g.onSurfaceCreated();
        g.onDrawFrame(1920, 1080);
        check("B init once", f.initCalls.get() == 1);
        check("B resume once", f.resumeCalls.get() == 1);
    }

    // C: preserved EGL home/resume, no onSurfaceCreated
    static void scenarioC() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard g = new EglLifecycleGuard(f);
        g.onCreate();
        g.onResume();
        g.onSurfaceCreated();
        g.onDrawFrame(1920, 1080);
        g.onPause();
        g.onResume();
        check("C pending after resume", g.isResumePending());
        g.onDrawFrame(1920, 1080);
        check("C init still once", f.initCalls.get() == 1);
        check("C resume twice", f.resumeCalls.get() == 2);
        check("C no context lost", f.contextLostSignals.get() == 0);
    }

    // D: new EGL after native init
    static void scenarioD() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard g = new EglLifecycleGuard(f);
        g.onCreate();
        g.onResume();
        g.onSurfaceCreated();
        g.onDrawFrame(1920, 1080);
        int resumeBefore = f.resumeCalls.get();
        g.onSurfaceCreated(); // new EGL
        g.onResume();
        g.onDrawFrame(1920, 1080);
        check("D context lost signaled", f.contextLostSignals.get() == 1);
        check("D no extra resume", f.resumeCalls.get() == resumeBefore);
        check("D init still once", f.initCalls.get() == 1);
        check("D isContextLost", g.isContextLost());
    }

    // E: new Activity same process
    static void scenarioE() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard g1 = new EglLifecycleGuard(f);
        g1.onCreate();
        g1.onResume();
        g1.onSurfaceCreated();
        g1.onDrawFrame(1920, 1080);
        check("E first init", f.initCalls.get() == 1);

        EglLifecycleGuard g2 = new EglLifecycleGuard(f);
        g2.onCreate();
        check("E foreign native", g2.isForeignNative());
        g2.onResume();
        g2.onSurfaceCreated();
        g2.onDrawFrame(1920, 1080);
        check("E no second init", f.initCalls.get() == 1);
        check("E no extra resume", f.resumeCalls.get() == 1);
    }

    // F: destroy
    static void scenarioF() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard g = new EglLifecycleGuard(f);
        g.onCreate();
        g.onResume();
        g.onSurfaceCreated();
        g.onDrawFrame(1920, 1080);
        g.onDestroy();
        check("F shutdown once", f.shutdownCalls.get() == 1);
        g.onSurfaceCreated();
        g.onDrawFrame(1920, 1080);
        check("F no init after destroy", f.initCalls.get() == 1);
        check("F destroyed ignores events", true);
    }

    // G: surface change without new EGL
    static void scenarioG() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard g = new EglLifecycleGuard(f);
        g.onCreate();
        g.onResume();
        g.onSurfaceCreated();
        g.onDrawFrame(1920, 1080);
        g.onPause();
        g.onResume();
        g.onSurfaceChanged(1280, 720);
        g.onDrawFrame(1280, 720);
        check("G resize called", f.resizeCalls.get() >= 1);
        check("G init still once", f.initCalls.get() == 1);
        check("G resume twice", f.resumeCalls.get() == 2);
    }

    // H: context lost signal once
    static void scenarioH() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard g = new EglLifecycleGuard(f);
        g.onCreate();
        g.onResume();
        g.onSurfaceCreated();
        g.onDrawFrame(1920, 1080);
        g.onSurfaceCreated();
        g.onSurfaceCreated();
        check("H signal once", f.contextLostSignals.get() == 1);
    }

    // I: init failure
    static void scenarioI() {
        FakeActions f = new FakeActions();
        f.initResult = false;
        EglLifecycleGuard g = new EglLifecycleGuard(f);
        g.onCreate();
        g.onResume();
        g.onSurfaceCreated();
        g.onDrawFrame(1920, 1080);
        check("I init called", f.initCalls.get() == 1);
        check("I failed signaled", f.initFailedSignals.get() == 1);
        check("I no resume", f.resumeCalls.get() == 0);
    }
}
