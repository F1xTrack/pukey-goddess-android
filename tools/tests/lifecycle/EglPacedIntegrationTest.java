package com.nativeruntimetest;

public final class EglPacedIntegrationTest {
    private static int failures = 0;
    private static void check(String name, boolean cond) {
        if (cond) System.out.println("PASS: " + name);
        else { failures++; System.out.println("FAIL: " + name); }
    }

    private static class FakeActions implements EglLifecycleGuard.Actions {
        private boolean ready;
        public boolean isNativeReady() { return ready; }
        public boolean initEngine(int w, int h) { ready = true; return true; }
        public void resizeEngine(int w, int h) {}
        public void resumeEngine() {}
        public void pauseEngine() {}
        public void shutdownEngine() {}
        public void notifyContextLost() {}
        public void notifyEngineInitFailed(String m) {}
    }

    public static void main(String[] args) {
        coldLaunch10();
        coldLaunch120();
        ordinaryResumeNoSurface();
        contextLossRefusal();
        staleAndOutOfOrder();
        foreignNativeRefusal();
        System.out.println("FAILURES=" + failures);
        if (failures != 0) System.exit(1);
    }

    private static void coldLaunch10() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard guard = new EglLifecycleGuard(f);
        guard.onCreate();
        guard.onResume();
        guard.onSurfaceCreated();
        Present60Scheduler sched = new Present60Scheduler(60.0);
        int requests = 0;
        int nativeFrames = 0;
        for (int i = 0; i < 10; i++) {
            long frameTime = (long) i * 16_666_667L;
            if (guard.mayScheduleCallback(false, false, true, guard.isEnginePaused())) {
                long t = sched.tryRequestToken(frameTime);
                if (t != 0L) requests++;
            }
            if (!guard.isContextLost()) {
                guard.onDrawFrame(1920, 1080);
                if (f.isNativeReady()) {
                    nativeFrames++;
                    Present60Scheduler.DrawRequest dr = sched.getDrawRequest();
                    if (dr != null) sched.completeDraw(dr.generation, dr.token);
                }
            }
        }
        check("cold launch 10: requests > 0", requests > 0);
        check("cold launch 10: nativeFrames == 10", nativeFrames == 10);
        check("cold launch 10: no hang", nativeFrames == 10);
    }

    private static void coldLaunch120() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard guard = new EglLifecycleGuard(f);
        guard.onCreate();
        guard.onResume();
        guard.onSurfaceCreated();
        Present60Scheduler sched = new Present60Scheduler(60.0);
        int requests = 0;
        int nativeFrames = 0;
        for (int i = 0; i < 120; i++) {
            long frameTime = (long) i * 16_666_667L;
            if (guard.mayScheduleCallback(false, false, true, guard.isEnginePaused())) {
                long t = sched.tryRequestToken(frameTime);
                if (t != 0L) requests++;
            }
            if (!guard.isContextLost()) {
                guard.onDrawFrame(1920, 1080);
                if (f.isNativeReady()) {
                    nativeFrames++;
                    Present60Scheduler.DrawRequest dr = sched.getDrawRequest();
                    if (dr != null) sched.completeDraw(dr.generation, dr.token);
                }
            }
        }
        check("soak 120: requests == 120", requests == 120);
        check("soak 120: nativeFrames == 120", nativeFrames == 120);
        check("soak 120: no pending hang", !sched.isRequestPending());
    }

    private static void ordinaryResumeNoSurface() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard guard = new EglLifecycleGuard(f);
        guard.onCreate();
        guard.onResume();
        guard.onSurfaceCreated();
        guard.onDrawFrame(1920, 1080);
        guard.onPause();
        guard.onResume(); // no onSurfaceCreated
        Present60Scheduler sched = new Present60Scheduler(60.0);
        int requests = 0;
        int nativeFrames = 0;
        for (int i = 0; i < 10; i++) {
            long frameTime = (long) i * 16_666_667L;
            if (guard.mayScheduleCallback(false, false, true, guard.isEnginePaused())) {
                long t = sched.tryRequestToken(frameTime);
                if (t != 0L) requests++;
            }
            if (!guard.isContextLost()) {
                guard.onDrawFrame(1920, 1080);
                if (f.isNativeReady()) {
                    nativeFrames++;
                    Present60Scheduler.DrawRequest dr = sched.getDrawRequest();
                    if (dr != null) sched.completeDraw(dr.generation, dr.token);
                }
            }
        }
        check("ordinary resume: requests > 0", requests > 0);
        check("ordinary resume: nativeFrames == 10", nativeFrames == 10);
    }

    private static void contextLossRefusal() {
        FakeActions f = new FakeActions();
        EglLifecycleGuard guard = new EglLifecycleGuard(f);
        guard.onCreate();
        guard.onResume();
        guard.onSurfaceCreated();
        guard.onDrawFrame(1920, 1080);
        guard.onSurfaceCreated(); // new EGL -> loss
        Present60Scheduler sched = new Present60Scheduler(60.0);
        int requests = 0;
        int nativeFrames = 0;
        for (int i = 0; i < 10; i++) {
            long frameTime = (long) i * 16_666_667L;
            if (guard.mayScheduleCallback(false, false, true, guard.isEnginePaused())) {
                long t = sched.tryRequestToken(frameTime);
                if (t != 0L) requests++;
            }
            if (!guard.isContextLost()) {
                guard.onDrawFrame(1920, 1080);
                if (f.isNativeReady()) {
                    nativeFrames++;
                    Present60Scheduler.DrawRequest dr = sched.getDrawRequest();
                    if (dr != null) sched.completeDraw(dr.generation, dr.token);
                }
            }
        }
        check("context loss: requests == 0", requests == 0);
        check("context loss: nativeFrames == 0", nativeFrames == 0);
        check("context loss: guard.isContextLost", guard.isContextLost());
    }

    private static void staleAndOutOfOrder() {
        Present60Scheduler sched = new Present60Scheduler(60.0);
        long p = Math.round(1_000_000_000.0 / 60.0);
        sched.tryRequestToken(0L);
        sched.tryRequestToken(0L);
        Present60Scheduler.DrawRequest dr1 = sched.getDrawRequest();
        check("stale: first pending", dr1 != null);
        sched.completeDraw(dr1.generation, dr1.token);
        check("stale: first cleared", !sched.isRequestPending());
        sched.tryRequestToken(p);
        sched.tryRequestToken(p);
        Present60Scheduler.DrawRequest dr2 = sched.getDrawRequest();
        check("stale: second pending", dr2 != null && dr2.token != dr1.token);
        sched.completeDraw(dr1.generation, dr1.token);
        check("stale: old token ignored", sched.isRequestPending());
        sched.completeDraw(dr1.generation - 1, dr2.token);
        check("out-of-order: old gen ignored", sched.isRequestPending());
        sched.completeDraw(dr2.generation, dr2.token);
        check("fresh: clears", !sched.isRequestPending());
    }

    private static void foreignNativeRefusal() {
        FakeActions f = new FakeActions();
        f.isNativeReady(); // make ready? FakeActions has no setter; use reflection not needed
        // Simulate same-process re-entry by making a guard whose actions report ready.
        FakeActions readyActions = new FakeActions() {
            public boolean isNativeReady() { return true; }
        };
        EglLifecycleGuard guard = new EglLifecycleGuard(readyActions);
        guard.onCreate();
        check("foreign native: isForeignNative", guard.isForeignNative());
        check("foreign native: maySchedule false",
                !guard.mayScheduleCallback(false, false, true, guard.isEnginePaused()));
    }
}