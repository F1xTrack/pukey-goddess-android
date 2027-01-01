package com.nativeruntimetest;

// Host-проверка темпа Present60Scheduler по РЕАЛЬНЫМ timestamp Choreographer.
// Печатает числа для старого/нового кода и проверяет инварианты нового:
// <=60 запросов/с (или не выше фактических callback), независимость от
// запрошенной частоты, дрожание/59.94, пауза, пропуск vsync, смена 120->60->120,
// отсутствие догона сериями после паузы/пропуска.
// Запускается и со старым Present60Scheduler (тогда ассерты падают — это repro).
public class Present60SchedulerMismatchTest {
    private static int failures = 0;

    private static void check(String name, boolean cond) {
        if (!cond) {
            failures++;
            System.out.println("FAIL " + name);
        } else {
            System.out.println("PASS " + name);
        }
    }

    private static void checkNear(String name, double actual, double expected, double tol) {
        boolean ok = Math.abs(actual - expected) <= tol;
        if (!ok) {
            failures++;
            System.out.println("FAIL " + name + ": expected " + expected + " +/- " + tol + ", got " + actual);
        } else {
            System.out.println("PASS " + name + " = " + String.format(java.util.Locale.ROOT, "%.3f", actual));
        }
    }

    private static final class Result {
        long requests;
        long callbacks;
        double seconds;
        double rate() { return requests / seconds; }
    }

    private static long requestIfNeeded(Present60Scheduler s, long t) {
        boolean r = s.tryRequest(t);
        if (r) {
            s.completeDraw(s.getGeneration());
            return 1L;
        }
        return 0L;
    }

    private static Result runConstant(double configuredHz, double actualHz, double seconds) {
        Present60Scheduler s = new Present60Scheduler(configuredHz);
        long p = Math.round(1_000_000_000.0 / actualHz);
        int n = (int) Math.round(actualHz * seconds);
        long req = 0L;
        long t = 0L;
        for (int i = 0; i < n; i++) {
            t = i * p;
            req += requestIfNeeded(s, t);
        }
        Result r = new Result();
        r.requests = req;
        r.callbacks = n;
        r.seconds = (n * (double) p) / 1_000_000_000.0;
        return r;
    }

    private static void caseConstant(String name, double configuredHz, double actualHz,
            double seconds, double expectRate, double tol) {
        Result r = runConstant(configuredHz, actualHz, seconds);
        System.out.printf(java.util.Locale.ROOT,
                "CASE %-26s cfg=%.2f actual=%.2f requests=%d callbacks=%d rate=%.3f%n",
                name, configuredHz, actualHz, r.requests, r.callbacks, r.rate());
        checkNear(name, r.rate(), expectRate, tol);
    }

    private static void testPauseResume() {
        Present60Scheduler s = new Present60Scheduler(120.0);
        long p = Math.round(1_000_000_000.0 / 120.0);
        long t = 0L;
        long reqBefore = 0L;
        for (int i = 0; i < 240; i++) { // 2 s at 120 Hz
            t = i * p;
            reqBefore += requestIfNeeded(s, t);
        }
        long t0 = t + p;
        s.pause();
        long t1 = t0 + 500_000_000L; // pause 0.5 s
        s.resume(t1);
        long first = requestIfNeeded(s, t1);
        check("pause resume first callback requests", first == 1L);
        long reqAfter = 0L;
        long earlyReq = first;
        long earlyEnd = t1 + 150_000_000L;
        int n = 240;
        long last = t1;
        for (int i = 1; i < n; i++) {
            last = t1 + i * p;
            long got = requestIfNeeded(s, last);
            reqAfter += got;
            if (last <= earlyEnd) {
                earlyReq += got;
            }
        }
        double rateAfter = (reqAfter + first) / ((last - t1) / 1e9);
        System.out.printf(java.util.Locale.ROOT,
                "CASE pause_resume after_requests=%d rate_after=%.3f early150ms=%d%n",
                reqAfter + first, rateAfter, earlyReq);
        checkNear("pause resume rate ~60", rateAfter, 60.0, 2.0);
        check("pause resume no burst first 150ms <= 10 requests", earlyReq <= 10);
        check("pause before requests <= 121", reqBefore <= 121);
    }

    private static void testMissedVsyncAndGap() {
        Present60Scheduler s = new Present60Scheduler(120.0);
        long p = Math.round(1_000_000_000.0 / 120.0);
        long req = 0L;
        int callbacks = 0;
        long first = 0L;
        long last = 0L;
        for (int i = 0; i < 1200; i++) { // 10 s at 120 Hz, skip every 50th callback
            if (i % 50 == 25) continue;
            long t = i * p;
            if (callbacks == 0) first = t;
            last = t;
            callbacks++;
            req += requestIfNeeded(s, t);
        }
        double sec = (last - first) / 1e9;
        double rate = req / sec;
        System.out.printf(java.util.Locale.ROOT,
                "CASE missed_vsync_120 callbacks=%d requests=%d rate=%.3f%n", callbacks, req, rate);
        checkNear("missed vsync rate ~60", rate, 60.0, 2.5);
        check("missed vsync not above 60/s window", req <= Math.round(sec * 60.0) + 1);

        // Big stall (400 ms): no burst of catch-up requests afterwards.
        Present60Scheduler g = new Present60Scheduler(120.0);
        long tg = 0L;
        for (int i = 0; i < 240; i++) {
            tg = i * p;
            requestIfNeeded(g, tg);
        }
        long gapStart = tg + 400_000_000L;
        long reqGap = 0L;
        int nGap = 120; // 1 s after stall
        for (int i = 0; i < nGap; i++) {
            reqGap += requestIfNeeded(g, gapStart + i * p);
        }
        double gapRate = reqGap / (nGap * (double) p / 1e9);
        System.out.printf(java.util.Locale.ROOT,
                "CASE stall_400ms requests_1s=%d rate=%.3f%n", reqGap, gapRate);
        checkNear("no catch-up burst after stall", gapRate, 60.0, 2.0);
        check("no single callback grants >1", reqGap <= nGap);
    }

    private static void testModeSwitch() {
        Present60Scheduler s = new Present60Scheduler(120.0);
        long p120 = Math.round(1_000_000_000.0 / 120.0);
        long p60 = Math.round(1_000_000_000.0 / 60.0);
        long seg1 = 0L, seg2 = 0L, seg3 = 0L;
        long start1 = 0L, start2 = 0L, start3 = 0L, end3 = 0L;
        // 3 s at 120 Hz
        int n1 = 360;
        for (int i = 0; i < n1; i++) {
            long t = i * p120;
            if (i == 0) start1 = t;
            seg1 += requestIfNeeded(s, t);
        }
        long t1 = (n1 - 1) * p120 + p120;
        // switch to 60 Hz: 3 s starting at t1
        int n2 = 180;
        long t2last = t1;
        for (int i = 0; i < n2; i++) {
            long tt = t1 + i * p60;
            if (i == 0) start2 = tt;
            t2last = tt;
            seg2 += requestIfNeeded(s, tt);
        }
        long t2next = t2last + p60;
        // back to 120 Hz: 3 s
        int n3 = 360;
        for (int i = 0; i < n3; i++) {
            long tt = t2next + i * p120;
            if (i == 0) start3 = tt;
            end3 = tt;
            seg3 += requestIfNeeded(s, tt);
        }
        double r1 = seg1 / ((t1 - start1) / 1e9);
        double r2 = seg2 / ((t2next - start2) / 1e9);
        double r3 = seg3 / ((end3 - start3 + p120) / 1e9);
        System.out.printf(java.util.Locale.ROOT,
                "CASE mode_120_60_120 seg_rates=%.3f/%.3f/%.3f req=%d/%d/%d%n", r1, r2, r3, seg1, seg2, seg3);
        checkNear("mode seg1 120Hz ~60", r1, 60.0, 2.0);
        checkNear("mode seg2 60Hz ~60", r2, 60.0, 2.0);
        checkNear("mode seg3 120Hz ~60", r3, 60.0, 2.0);
    }

    private static void testJitter() {
        // 120 Hz callbacks with small alternating timestamp jitter (+/- 0.35 ms).
        Present60Scheduler s = new Present60Scheduler(120.0);
        long p = Math.round(1_000_000_000.0 / 120.0);
        long jit = 350_000L;
        int n = 1200; // 10 s
        long req = 0L;
        long first = 0L, last = 0L;
        for (int i = 0; i < n; i++) {
            long t = i * p + ((i % 2 == 0) ? -jit : jit);
            if (i == 0) first = t;
            last = t;
            req += requestIfNeeded(s, t);
        }
        double rate = req / ((last - first) / 1e9);
        System.out.printf(java.util.Locale.ROOT, "CASE jitter_120_0.35ms requests=%d rate=%.3f%n", req, rate);
        checkNear("jitter 120Hz ~60", rate, 60.0, 1.5);

        // 60 Hz callbacks with the same small timestamp jitter.
        Present60Scheduler s60 = new Present60Scheduler(60.0);
        long p60 = Math.round(1_000_000_000.0 / 60.0);
        int n60 = 600;
        long req60 = 0L;
        long first60 = 0L, last60 = 0L;
        for (int i = 0; i < n60; i++) {
            long t = i * p60 + ((i % 2 == 0) ? -jit : jit);
            if (i == 0) first60 = t;
            last60 = t;
            req60 += requestIfNeeded(s60, t);
        }
        double rate60 = req60 / ((last60 - first60) / 1e9);
        System.out.printf(java.util.Locale.ROOT, "CASE jitter_60_0.35ms requests=%d rate=%.3f%n", req60, rate60);
        checkNear("jitter 60Hz ~60", rate60, 60.0, 1.5);
    }

    private static void testTargetHz() {
        // Frame Rate setting 120 on a 120 Hz display: every vsync = 120 requests/s.
        {
            Present60Scheduler s = new Present60Scheduler(120.0);
            s.setTargetHz(120.0);
            long p = Math.round(1_000_000_000.0 / 120.0);
            int n = 1200; // 10 s
            long req = 0L;
            for (int i = 0; i < n; i++) {
                req += requestIfNeeded(s, i * p);
            }
            double sec = (n - 1) * (double) p / 1e9;
            double rate = req / sec;
            System.out.printf(java.util.Locale.ROOT,
                    "CASE target120_on_120Hz requests=%d rate=%.3f%n", req, rate);
            checkNear("target 120 on 120Hz ~120/s", rate, 120.0, 1.0);
            check("target 120 requests every vsync", req >= n - 2 && req <= n);
        }
        // Frame Rate setting 30 on a 60 Hz display: every 2nd vsync = 30 requests/s.
        {
            Present60Scheduler s = new Present60Scheduler(60.0);
            s.setTargetHz(30.0);
            long p = Math.round(1_000_000_000.0 / 60.0);
            int n = 600; // 10 s
            long req = 0L;
            for (int i = 0; i < n; i++) {
                req += requestIfNeeded(s, i * p);
            }
            double sec = (n - 1) * (double) p / 1e9;
            double rate = req / sec;
            System.out.printf(java.util.Locale.ROOT,
                    "CASE target30_on_60Hz requests=%d rate=%.3f%n", req, rate);
            checkNear("target 30 on 60Hz ~30/s", rate, 30.0, 0.5);
        }
        // Frame Rate setting 30 on a 120 Hz display: every 4th vsync = 30 requests/s.
        {
            Present60Scheduler s = new Present60Scheduler(120.0);
            s.setTargetHz(30.0);
            long p = Math.round(1_000_000_000.0 / 120.0);
            int n = 1200; // 10 s
            long req = 0L;
            for (int i = 0; i < n; i++) {
                req += requestIfNeeded(s, i * p);
            }
            double sec = (n - 1) * (double) p / 1e9;
            double rate = req / sec;
            System.out.printf(java.util.Locale.ROOT,
                    "CASE target30_on_120Hz requests=%d rate=%.3f%n", req, rate);
            checkNear("target 30 on 120Hz ~30/s", rate, 30.0, 0.5);
        }
        // Live switch 60 -> 120 -> 30 on a 120 Hz callback stream.
        {
            Present60Scheduler s = new Present60Scheduler(120.0);
            s.setTargetHz(60.0);
            long p = Math.round(1_000_000_000.0 / 120.0);
            int segLen = 480; // 4 s per segment at 120 Hz callbacks
            long t = 0L;
            long r1 = 0L;
            for (int i = 0; i < segLen; i++) {
                t = i * p;
                r1 += requestIfNeeded(s, t);
            }
            s.setTargetHz(120.0);
            long t1 = t + p;
            long r2 = 0L;
            for (int i = 0; i < segLen; i++) {
                t = t1 + i * p;
                r2 += requestIfNeeded(s, t);
            }
            s.setTargetHz(30.0);
            long t2 = t + p;
            long r3 = 0L;
            for (int i = 0; i < segLen; i++) {
                t = t2 + i * p;
                r3 += requestIfNeeded(s, t);
            }
            double sec = segLen * (double) p / 1e9;
            double rate1 = r1 / sec;
            double rate2 = r2 / sec;
            double rate3 = r3 / sec;
            System.out.printf(java.util.Locale.ROOT,
                    "CASE live_60_120_30 rates=%.3f/%.3f/%.3f req=%d/%d/%d%n",
                    rate1, rate2, rate3, r1, r2, r3);
            checkNear("live switch seg1 target 60", rate1, 60.0, 1.0);
            checkNear("live switch seg2 target 120", rate2, 120.0, 2.0);
            checkNear("live switch seg3 target 30", rate3, 30.0, 1.0);
            checkNear("live switch getter holds final 30", s.getTargetHz(), 30.0, 1e-9);
            check("live switch never bursts above one request per callback",
                    r2 <= segLen + 1 && r1 <= segLen + 1 && r3 <= segLen + 1);
        }
        // Range clamp and defaults.
        {
            Present60Scheduler s = new Present60Scheduler(60.0);
            checkNear("default target is 60", s.getTargetHz(), 60.0, 1e-9);
            s.setTargetHz(240.0);
            checkNear("target clamps to 120", s.getTargetHz(), 120.0, 1e-9);
            s.setTargetHz(5.0);
            checkNear("target clamps to 30", s.getTargetHz(), 30.0, 1e-9);
            s.setTargetHz(Double.NaN);
            checkNear("NaN target falls back to 60", s.getTargetHz(), 60.0, 1e-9);
        }
    }

    public static void main(String[] args) {
        System.out.println("== constant-rate matrix (10 s unless noted) ==");
        caseConstant("cfg120_actual60", 120.0, 60.0, 10.0, 60.0, 0.5);
        caseConstant("cfg60_actual120", 60.0, 120.0, 10.0, 60.0, 0.5);
        caseConstant("cfg90_actual90", 90.0, 90.0, 10.0, 60.0, 0.5);
        caseConstant("cfg60_actual60", 60.0, 60.0, 10.0, 60.0, 0.5);
        caseConstant("cfg120_actual120", 120.0, 120.0, 10.0, 60.0, 0.5);
        caseConstant("cfg120_actual30", 120.0, 30.0, 10.0, 30.0, 0.5);
        caseConstant("cfg60_actual30", 60.0, 30.0, 10.0, 30.0, 0.5);
        caseConstant("cfg120_actual90", 120.0, 90.0, 10.0, 60.0, 0.5);
        caseConstant("cfg59.94_actual59.94", 59.94, 59.94, 10.0, 59.94, 0.5);
        caseConstant("cfg60_actual59.94", 60.0, 59.94, 10.0, 59.94, 0.5);

        System.out.println("== dynamic target Hz (Frame Rate setting) ==");
        testTargetHz();

        System.out.println("== behavior ==");
        testPauseResume();
        testMissedVsyncAndGap();
        testModeSwitch();
        testJitter();

        if (failures == 0) {
            System.out.println("ALL MISMATCH TESTS PASSED");
        } else {
            System.out.println(failures + " MISMATCH TEST(S) FAILED");
            System.exit(1);
        }
    }
}
