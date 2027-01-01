package com.nativeruntimetest;

public final class VideoClockTest {
    private static int failures = 0;

    private static void check(String name, boolean cond) {
        if (!cond) {
            failures++;
            System.out.println("FAIL: " + name);
        } else {
            System.out.println("PASS: " + name);
        }
    }

    public static void main(String[] args) throws Exception {
        // First frame: startTimeNs = now - pts.
        {
            VideoClock c = new VideoClock();
            c.onFirstFrame(1_000_000_000L, 41_667L);
            check("firstFrameStarted", c.hasStarted());
            check("firstFrameStartTime", c.getStartTimeNs() == 1_000_000_000L - 41_667L * 1000L);
            check("firstFrameDue", c.dueNs(41_667L) == 1_000_000_000L);
        }

        // Delayed present: frame due in future is not ready.
        {
            VideoClock c = new VideoClock();
            c.onFirstFrame(0L, 0L);
            check("dueNowPresent", c.shouldPresent(0L, 0L));
            check("futureNotPresent", !c.shouldPresent(1_000_000L, 41_667L));
            check("futurePresentAfterDue", c.shouldPresent(42_000_000L, 41_667L));
        }

        // Pause shifts startTime by pause duration.
        {
            VideoClock c = new VideoClock();
            c.onFirstFrame(100_000_000L, 0L);
            long before = c.getStartTimeNs();
            c.applyPause(true, 120_000_000L);
            c.applyPause(false, 170_000_000L);
            check("pauseShift", c.getStartTimeNs() == before + 50_000_000L);
        }

        // Restart resets started state.
        {
            VideoClock c = new VideoClock();
            c.onFirstFrame(10L, 0L);
            c.restart();
            check("restartNotStarted", !c.hasStarted());
            check("restartStartTimeZero", c.getStartTimeNs() == 0L);
        }

        // FrameGate rejects older timestamps and resets on restart.
        {
            VideoClock.FrameGate g = new VideoClock.FrameGate();
            check("gateAcceptFirst", g.acceptTimestamp(100L));
            check("gateRejectOlder", !g.acceptTimestamp(50L));
            check("gateAcceptNewer", g.acceptTimestamp(200L));
            int e0 = g.getEpoch();
            g.restart();
            check("gateEpochIncrements", g.getEpoch() == e0 + 1);
            check("gateAcceptAfterRestart", g.acceptTimestamp(10L));
        }

        // Zero timestamp is accepted as unknown.
        {
            VideoClock.FrameGate g = new VideoClock.FrameGate();
            g.acceptTimestamp(100L);
            check("gateZeroAccepted", g.acceptTimestamp(0L));
        }

        // Production resolver on a synthetic tree.
        {
            java.io.File root = new java.io.File(System.getProperty("java.io.tmpdir"), "vclock-root-" + System.nanoTime());
            java.io.File target = new java.io.File(root, "conv/Movie/Event/T_PRERENDER_TITLE.mp4");
            target.getParentFile().mkdirs();
            java.io.FileWriter w = new java.io.FileWriter(target);
            w.write("x");
            w.close();
            String rel = "ux0:data/pukey/conv/Movie/Event/T_PRERENDER_TITLE.mp4";
            String resolved = VideoClock.resolvePath(root.getAbsolutePath(), new String[] {}, rel);
            check("resolverRelativePath", target.getAbsolutePath().equals(resolved));

            java.io.File base = new java.io.File(System.getProperty("java.io.tmpdir"), "vclock-base-" + System.nanoTime());
            java.io.File target2 = new java.io.File(base, "pukey_data/conv/Movie/Event/T_PRERENDER_TITLE.mp4");
            target2.getParentFile().mkdirs();
            java.io.FileWriter w2 = new java.io.FileWriter(target2);
            w2.write("x");
            w2.close();
            String resolved2 = VideoClock.resolvePath(null, new String[] { new java.io.File(base, "pukey_data").getAbsolutePath() }, "conv/Movie/Event/T_PRERENDER_TITLE.mp4");
            check("resolverBaseFallback", target2.getAbsolutePath().equals(resolved2));

            check("resolverRejectsTraversal", VideoClock.resolvePath(root.getAbsolutePath(), new String[] {}, "conv/../../secret.txt") == null);
            check("resolverMissing", VideoClock.resolvePath(root.getAbsolutePath(), new String[] {}, "conv/Movie/Event/nope.mp4") == null);

            java.io.File root2 = new java.io.File(System.getProperty("java.io.tmpdir"), "vclock-root2-" + System.nanoTime());
            java.io.File target3 = new java.io.File(root2, "conv/Movie/Event/T_PRERENDER_TITLE.mp4");
            target3.getParentFile().mkdirs();
            java.io.FileWriter w3 = new java.io.FileWriter(target3);
            w3.write("x");
            w3.close();
            String resolved3 = VideoClock.resolvePath(root2.getAbsolutePath(), new String[] {}, rel);
            check("resolverRootSwitch", target3.getAbsolutePath().equals(resolved3));
        }

        System.out.println("FAILURES=" + failures);
        if (failures != 0) {
            System.exit(1);
        }
    }
}