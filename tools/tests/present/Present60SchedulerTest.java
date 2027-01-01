package com.nativeruntimetest;

// Copied from analysis/present60-prototype/Present60SchedulerTest.java (host test).
import java.util.ArrayList;
import java.util.List;

public class Present60SchedulerTest {
    private static int failures = 0;

    private static void check(String name, boolean cond) {
        if (!cond) {
            failures++;
            System.out.println("FAIL " + name);
        } else {
            System.out.println("PASS " + name);
        }
    }

    private static long periodNanos(double hz) {
        return Math.round(1_000_000_000.0 / hz);
    }

    private static long runCount(Present60Scheduler s, double hz, long durationNs) {
        long p = periodNanos(hz);
        long n = durationNs / p;
        long t = 0L;
        long count = 0L;
        for (long i = 0; i < n; i++) {
            t = i * p;
            if (s.tryRequest(t)) {
                count++;
                s.completeDraw(s.getGeneration());
            }
        }
        return count;
    }

    public static void main(String[] args) {
        double[] hzs = {59.94, 60.0, 60.24, 90.0, 120.0, 144.0};

        System.out.println("=== Throughput table (600 vsync) ===");
        for (double hz : hzs) {
            Present60Scheduler s = new Present60Scheduler(hz);
            long p = periodNanos(hz);
            long n = 600;
            long count = 0;
            for (long i = 0; i < n; i++) {
                if (s.tryRequest(i * p)) { count++; s.completeDraw(s.getGeneration()); }
            }
            System.out.printf("%.2f\t%d\t\t%.4f%n", hz, count, (double) count / n);
        }

        // Long durations
        long[] durations = {60L * 1_000_000_000L, 600L * 1_000_000_000L};
        for (long dur : durations) {
            for (double hz : hzs) {
                Present60Scheduler s = new Present60Scheduler(hz);
                long p = periodNanos(hz);
                long first = 0L;
                long last = (dur / p - 1) * p;
                long maxAllowed = 1L + (last - first) * 60L / 1_000_000_000L + 1L;
                long count = runCount(s, hz, dur);
                check("long dur " + dur + " hz " + hz + " <= maxAllowed", count <= maxAllowed);
                if (hz == 60.24) {
                    check("60.24 not all frames dur " + dur, count < (dur / p));
                }
            }
        }

        // Generation/completion
        {
            Present60Scheduler s = new Present60Scheduler(120.0);
            long p = periodNanos(120.0);
            // New timestamp-based pacing is independent of configured/requested Hz:
            // the first real callback issues one request immediately (old code
            // with configured 120 Hz returned false here because it divided 60/120).
            boolean r0 = s.tryRequest(0L);
            check("gen first request true", r0);
            long gen0 = s.getGeneration();
            s.pause();
            s.resume(10 * p);
            long gen1 = s.getGeneration();
            check("generation changed on resume", gen1 != gen0);
            boolean r1 = false;
            for (int i = 1; i <= 5 && !r1; i++) {
                r1 = s.tryRequest((10 + i) * p);
            }
            check("gen new request", r1);
            long genPending = s.getGeneration();
            s.completeDraw(gen0);
            check("stale completion ignored", s.isRequestPending());
            s.completeDraw(genPending);
            check("current completion clears", !s.isRequestPending());
        }

        // Dynamic target Hz (Frame Rate setting 30 / 60 / 120)
        {
            Present60Scheduler s = new Present60Scheduler(120.0);
            s.setTargetHz(120.0);
            long p = periodNanos(120.0);
            long count = 0;
            for (long i = 0; i < 240; i++) {
                if (s.tryRequest(i * p)) { count++; s.completeDraw(s.getGeneration()); }
            }
            check("target 120 on 120Hz hits every vsync", count >= 239);
            Present60Scheduler b = new Present60Scheduler(60.0);
            b.setTargetHz(120.0);
            long budget120 = b.additionalRenderBudgetNanos(0L);
            b.setTargetHz(30.0);
            long budget30 = b.additionalRenderBudgetNanos(0L);
            check("target 30 budget > target 120 budget", budget30 > budget120 * 3);
            check("target 30 budget near 33.3ms minus swap margin",
                    budget30 > 30_000_000L && budget30 <= 33_333_333L);
            check("target 120 budget near 8.3ms minus swap margin",
                    budget120 > 5_000_000L && budget120 <= 8_333_333L);
            s.setTargetHz(30.0);
            long count30 = 0;
            for (long i = 0; i < 240; i++) {
                if (s.tryRequest(i * p)) { count30++; s.completeDraw(s.getGeneration()); }
            }
            check("target 30 on 120Hz hits every 4th vsync (~60 of 240)",
                    count30 >= 58 && count30 <= 62);
        }
        {
            // Live switch 60 -> 120 -> 30 keeps exact rates.
            Present60Scheduler s = new Present60Scheduler(120.0);
            long p = periodNanos(120.0);
            long[] counts = new long[3];
            int[] targets = {60, 120, 30};
            long t = 0;
            for (int seg = 0; seg < 3; seg++) {
                s.setTargetHz(targets[seg]);
                for (int i = 0; i < 240; i++) {
                    t += p;
                    if (s.tryRequest(t)) { counts[seg]++; s.completeDraw(s.getGeneration()); }
                }
            }
            // 240 callbacks = 2 s per segment.
            check("live switch 60 segment ~120 requests", counts[0] >= 118 && counts[0] <= 122);
            check("live switch 120 segment ~240 requests", counts[1] >= 238);
            check("live switch 30 segment ~60 requests", counts[2] >= 58 && counts[2] <= 62);
        }

        if (failures == 0) {
            System.out.println("ALL TESTS PASSED");
        } else {
            System.out.println("FAILURES: " + failures);
            System.exit(1);
        }
    }
}
