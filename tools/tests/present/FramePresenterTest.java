import com.nativeruntimetest.FramePresenter;
import com.nativeruntimetest.PresentationClock;

public class FramePresenterTest {
    private static int failures = 0;

    private static void check(String name, boolean actual, boolean expected) {
        if (actual != expected) {
            failures++;
            System.out.println("FAIL " + name + ": expected " + expected + ", got " + actual);
        } else {
            System.out.println("PASS " + name);
        }
    }

    private static void checkInt(String name, int actual, int expected) {
        if (actual != expected) {
            failures++;
            System.out.println("FAIL " + name + ": expected " + expected + ", got " + actual);
        } else {
            System.out.println("PASS " + name);
        }
    }

    public static void main(String[] args) {
        FramePresenter p = new FramePresenter();
        long start = 1_000_000_000L;
        long period = PresentationClock.framePeriodNanos(60.0);
        p.beginVsync(start, 60.0);

        // First real frame is always allowed.
        check("first frame allowed", p.canRenderAnother(start, true), true);
        p.recordFrame(2_000_000L); // 2 ms
        checkInt("one frame recorded", p.framesThisVsync(), 1);

        // Fast scene: second frame should fit within the 60 Hz budget.
        long t2 = start + 2_500_000L;
        check("second frame fits (fast)", p.canRenderAnother(t2, true), true);
        p.recordFrame(2_000_000L);
        checkInt("two frames recorded", p.framesThisVsync(), 2);

        // Heavy scene: after a slow frame EMA grows; near deadline no third frame.
        FramePresenter heavy = new FramePresenter();
        heavy.beginVsync(start, 60.0);
        check("heavy first allowed", heavy.canRenderAnother(start, true), true);
        heavy.recordFrame(16_000_000L); // ~16 ms, almost whole budget
        long tHeavy = start + 16_500_000L;
        check("heavy no second (time)", heavy.canRenderAnother(tHeavy, true), false);
        checkInt("heavy one frame", heavy.framesThisVsync(), 1);

        // GPU not ready: no additional frame even with time.
        FramePresenter gpu = new FramePresenter();
        gpu.beginVsync(start, 60.0);
        gpu.recordFrame(1_000_000L);
        long tGpu = start + 1_500_000L;
        check("gpu not ready blocks", gpu.canRenderAnother(tGpu, false), false);

        // Deadline itself blocks further frames.
        FramePresenter dl = new FramePresenter();
        dl.beginVsync(start, 60.0);
        dl.recordFrame(1_000_000L);
        long nearDeadline = dl.deadlineNanos() - 1_000_000L;
        check("near deadline blocks", dl.canRenderAnother(nearDeadline, true), false);

        // 120 Hz: period shorter, but first frame still allowed.
        FramePresenter hz120 = new FramePresenter();
        hz120.beginVsync(start, 120.0);
        check("120Hz first allowed", hz120.canRenderAnother(start, true), true);

        // Pause handling is external: presenter itself does not render; reset works.
        FramePresenter r = new FramePresenter();
        r.beginVsync(start, 60.0);
        r.recordFrame(5_000_000L);
        r.reset();
        checkInt("reset frames", r.framesThisVsync(), 0);

        // Swap counter.
        FramePresenter sc = new FramePresenter();
        sc.incrementSwap();
        sc.incrementSwap();
        checkInt("swap count", (int) sc.swapCount(), 2);

        if (failures == 0) {
            System.out.println("ALL TESTS PASSED");
        } else {
            System.out.println(failures + " TEST(S) FAILED");
            System.exit(1);
        }
    }
}
