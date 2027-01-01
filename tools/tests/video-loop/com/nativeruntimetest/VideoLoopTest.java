package com.nativeruntimetest;

/**
 * Host test for the STANDBY loop stall: a short clip (~45 frames) reaches EOS and the
 * player must restart the loop without freezing on the last frame and without waiting
 * for the engine's multi-second watchdog.
 *
 * Reproduces both the old (broken) order and the fixed deferred-restart order.
 */
public final class VideoLoopTest {
    private static int failures = 0;
    private static final long FRAME_NS = 41_666_667L;   /* 24 fps */
    /* первый output PTS кодека не 0 (задержка переупорядочивания/B-кадры) */
    private static final long FIRST_NS = 2 * FRAME_NS;
    private static final int FRAMES = 45;               /* STANDBY ~02 s clip, >40 frames */

    private static void check(String name, boolean cond) {
        if (!cond) {
            failures++;
            System.out.println("FAIL: " + name);
        } else {
            System.out.println("PASS: " + name);
        }
    }

    public static void main(String[] args) {
        // 1) Old order: restartLoop flushes/resets FrameGate BEFORE the EOS frame of the
        //    old epoch is drained by SurfaceTexture. The stale frame (timestamp ~end of
        //    clip) is accepted as the first frame of the new epoch, so every new-epoch
        //    frame (timestamp restarting near 0) is rejected: the clip freezes.
        {
            VideoClock.FrameGate gate = new VideoClock.FrameGate();
            long lastOld = 0L;
            for (int i = 0; i < FRAMES; i++) {
                long ts = FIRST_NS + i * FRAME_NS;
                if (gate.acceptTimestamp(ts)) {
                    lastOld = ts;
                }
            }
            check("oldPass1AllAccepted", lastOld == FIRST_NS + (FRAMES - 1) * FRAME_NS);
            // stale EOS frame arrives after the gate was reset by restartLoop()
            gate.restart();
            check("oldStaleFrameAcceptedAfterReset", gate.acceptTimestamp(lastOld));
            int fresh = 0;
            int lastAccepted = -1;
            for (int i = 0; i < FRAMES; i++) {
                if (gate.acceptTimestamp(FIRST_NS + i * FRAME_NS)) {
                    fresh++;
                    lastAccepted = i;
                }
            }
            /* вся новая эпоха отброшена, кроме последнего кадра с тем же PTS: на экране
             * остаётся тот же последний кадр -> клип визуально замер на конце */
            check("oldNewEpochOnlyLastFrameAccepted", fresh == 1 && lastAccepted == FRAMES - 1);
            check("oldNewEpochRejectedFrames", FRAMES - fresh == FRAMES - 1);
        }

        // 2) Fixed order: the EOS frame of the old epoch is drained while the gate still
        //    belongs to the old epoch; the restart happens only afterwards. Pass 2 and 3
        //    deliver all frames.
        {
            VideoClock.FrameGate gate = new VideoClock.FrameGate();
            VideoClock clock = new VideoClock();
            VideoLoopGate loopGate = new VideoLoopGate();
            long now = 1_000_000_000L;
            long lastDrainNs = 0L;
            int[] freshPerPass = new int[3];
            for (int pass = 0; pass < 3; pass++) {
                for (int i = 0; i < FRAMES; i++) {
                    long ts = pass * 100_000_000_000L + FIRST_NS + i * FRAME_NS;
                    /* presentPending: releaseOutputBuffer(render=true) */
                    clock.onFirstFrame(now, i * 41_666L);
                    loopGate.onFrameReleased();
                    boolean eos = (i == FRAMES - 1);
                    if (eos) {
                        loopGate.requestRestart(now);
                    }
                    /* release done, drain not yet: restart must still wait for the EOS frame */
                    check("fixedNoRestartBeforeDrain_pass" + pass + "_f" + i, !loopGate.shouldRestart(now));
                    /* drainFrame in the same update: the EOS frame is consumed in the old epoch */
                    loopGate.onFrameDrained();
                    if (gate.acceptTimestamp(ts)) {
                        freshPerPass[pass]++;
                        lastDrainNs = ts;
                    }
                    if (eos) {
                        check("fixedRestartReadyAfterDrain_pass" + pass, loopGate.shouldRestart(now));
                        /* restartLoop: flush + counters/gates reset for the new epoch */
                        gate.restart();
                        clock.restart();
                        loopGate.onRestart();
                        check("fixedCountersReset_pass" + pass,
                                loopGate.getFramesReleased() == 0 && loopGate.getFramesDrained() == 0);
                    }
                    now += FRAME_NS;
                }
            }
            check("fixedPass1Frames", freshPerPass[0] == FRAMES);
            check("fixedPass2Frames", freshPerPass[1] == FRAMES);
            check("fixedPass3Frames", freshPerPass[2] == FRAMES);
            check("fixedNoStall", lastDrainNs > 0L);
        }

        // 3) Empty EOS buffer (size==0) after all data frames were already drained:
        //    restart is immediate.
        {
            VideoLoopGate loopGate = new VideoLoopGate();
            loopGate.onFrameReleased();
            loopGate.onFrameDrained();
            loopGate.requestRestart(5_000_000_000L);
            loopGate.requestRestart(5_000_000_000L); // idempotent
            check("emptyEosRestartImmediate", loopGate.shouldRestart(5_000_000_000L));
            loopGate.onRestart();
            check("emptyEosRestartCleared", !loopGate.isRestartPending() && !loopGate.shouldRestart(5_000_000_000L));
        }

        // 4) EOS frame released but its SurfaceTexture callback never arrives: restart
        //    is still bounded by the drain timeout (100 ms), far below the engine's 1 s
        //    stall watchdog / 3 s reopen.
        {
            VideoLoopGate loopGate = new VideoLoopGate();
            long t0 = 2_000_000_000L;
            loopGate.onFrameReleased();
            loopGate.requestRestart(t0);
            check("timeoutWaitsAtStart", !loopGate.shouldRestart(t0));
            check("timeoutWaitsAt50ms", !loopGate.shouldRestart(t0 + 50_000_000L));
            check("timeoutFiresAt100ms", loopGate.shouldRestart(t0 + 100_000_000L));
            check("timeoutBelowWatchdog", VideoLoopGate.DRAIN_TIMEOUT_NS < 1_000_000_000L);
            loopGate.onRestart();
            check("timeoutRestartCleared", !loopGate.shouldRestart(t0 + 200_000_000L));
        }

        // 5) Two frames released, only one drained yet: wait even if timeout not expired.
        {
            VideoLoopGate loopGate = new VideoLoopGate();
            long t0 = 3_000_000_000L;
            loopGate.onFrameReleased();
            loopGate.onFrameReleased();
            loopGate.onFrameDrained();
            loopGate.requestRestart(t0);
            check("pendingDrainWaits", !loopGate.shouldRestart(t0 + 10_000_000L));
            loopGate.onFrameDrained();
            check("pendingDrainReady", loopGate.shouldRestart(t0 + 10_000_000L));
        }

        System.out.println("FAILURES=" + failures);
        if (failures != 0) {
            System.exit(1);
        }
    }
}
