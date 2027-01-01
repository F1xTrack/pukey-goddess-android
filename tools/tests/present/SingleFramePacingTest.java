package com.nativeruntimetest;

/** Deterministic GL-thread model. Counts callback invocations, not presented frames. */
public final class SingleFramePacingTest {
    private static final long SECOND = 1_000_000_000L;
    private static final long FAST_FRAME = 2_000_000L;

    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static void fastGpu(int panel, int target) {
        Present60Scheduler s = new Present60Scheduler(panel);
        s.setTargetHz(target);
        FramePresenter multi = new FramePresenter();
        int multiCalls = 0;
        int[] calls = {0};
        for (int i = 0; i < panel; i++) {
            long now = SECOND + Math.round((double) i * SECOND / panel);
            boolean issued = s.tryRequestToken(now) != 0;
            if (issued) {
                // Legacy loop: fence signals successfully, 2 ms including wait.
                multi.beginVsync(now, s.getTargetHz());
                while (multi.canRenderAnother(now, true) && s.additionalRenderBudgetNanos(now) > 0) {
                    multiCalls++;
                    multi.recordFrame(FAST_FRAME);
                    now += FAST_FRAME;
                }
            }
            check(s.renderPendingFrame(() -> calls[0]++) == issued, "callback without request");
            check(!s.renderPendingFrame(() -> calls[0]++), "duplicate draw");
        }
        int expected = Math.min(panel, target);
        System.out.printf("panel=%d target=%d requests=%d multi=%d game=%d completed=%d%n",
                panel, target, s.getRequestAttemptCount(), multiCalls, calls[0], s.getDrawCompletedCount());
        check(multiCalls > expected, "fast GPU must exercise multiple renders");
        check(s.getRequestAttemptCount() == expected && calls[0] == expected
                && s.getDrawCompletedCount() == expected, "one game frame per request");
    }

    private static void transitions() {
        Present60Scheduler s = new Present60Scheduler(120);
        int[] calls = {0};
        Runnable draw = () -> calls[0]++;
        s.setTargetHz(30);
        check(s.tryRequest(SECOND), "initial request");
        s.setTargetHz(120);
        check(s.additionalRenderBudgetNanos(SECOND + 20_000_000L) == 0, "expired extra budget");
        check(s.renderPendingFrame(() -> {
            draw.run();
            check(!s.renderPendingFrame(draw), "reentrant draw");
            check(!s.tryRequest(SECOND + 20_000_000L), "overload must not queue work");
        }), "late first frame skipped");
        check(calls[0] == 1 && s.getDrawCompletedCount() == 1, "late completion");

        check(s.tryRequest(SECOND + 30_000_000L), "request before pause");
        s.pause();
        check(!s.tryRequest(SECOND + 40_000_000L) && !s.renderPendingFrame(draw), "paused draw");
        s.resume(2 * SECOND);
        check(s.tryRequest(2 * SECOND), "resume");
        check(s.renderPendingFrame(() -> {
            draw.run();
            s.pause();
            s.setTargetHz(60);
            s.resume(3 * SECOND);
            check(s.tryRequest(3 * SECOND), "new generation");
        }), "interrupted draw");
        check(s.isRequestPending() && s.getDrawCompletedCount() == 1, "stale completion");
        check(s.renderPendingFrame(draw), "new generation draw");
        check(!s.tryRequest(3 * SECOND + 8_333_333L), "60 target on 120 panel");
        check(s.tryRequest(3 * SECOND + 16_666_667L), "next 60 slot");
        check(s.renderPendingFrame(draw), "next draw");
        check(s.getRequestAttemptCount() == 5 && calls[0] == 4 && s.getDrawCompletedCount() == 3,
                "pause must discard pending and stale completions");
        System.out.println("late/overload/pause/resume/target: requests=5 game=4 completed=3");
    }

    private static void interruptedFrames() {
        Present60Scheduler s = new Present60Scheduler(60);
        check(s.tryRequest(SECOND), "first token");
        check(s.renderPendingFrame(() -> {
            check(s.tryRequest(SECOND - 1), "clock rollback starts a new token");
        }), "draw during rollback");
        check(s.isRequestPending() && s.getDrawCompletedCount() == 0, "old token completed replacement");
        RuntimeException failure = new RuntimeException("draw failed");
        try {
            s.renderPendingFrame(() -> { throw failure; });
            throw new AssertionError("draw failure swallowed");
        } catch (RuntimeException e) {
            check(e == failure, "wrong error");
        }
        check(!s.isRequestPending() && s.getDrawCompletedCount() == 0, "failed frame counted or queued");
        check(s.tryRequest(2 * SECOND) && s.renderPendingFrame(() -> {}), "recovery after gap");
        check(s.getRequestAttemptCount() == 3 && s.getDrawCompletedCount() == 1, "recovery counters");
        System.out.println("rollback/failure/gap: requests=3 completed=1");
    }

    public static void main(String[] args) {
        for (int panel : new int[]{60, 120}) {
            for (int target : new int[]{30, 60, 120}) fastGpu(panel, target);
        }
        transitions();
        interruptedFrames();
    }
}
