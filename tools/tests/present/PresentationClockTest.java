import com.nativeruntimetest.PresentationClock;

public class PresentationClockTest {
    private static int failures = 0;

    private static void check(String name, long actual, long expected) {
        if (actual != expected) {
            failures++;
            System.out.println("FAIL " + name + ": expected " + expected + ", got " + actual);
        } else {
            System.out.println("PASS " + name);
        }
    }

    private static void checkDouble(String name, double actual, double expected, double eps) {
        if (Math.abs(actual - expected) > eps) {
            failures++;
            System.out.println("FAIL " + name + ": expected " + expected + ", got " + actual);
        } else {
            System.out.println("PASS " + name);
        }
    }

    public static void main(String[] args) {
        // 30/60/90/120 Hz periods.
        check("30Hz period", PresentationClock.framePeriodNanos(30.0), 33333333L);
        check("60Hz period", PresentationClock.framePeriodNanos(60.0), 16666667L);
        check("90Hz period", PresentationClock.framePeriodNanos(90.0), 11111111L);
        check("120Hz period", PresentationClock.framePeriodNanos(120.0), 8333333L);

        // Deadline is start + period.
        long start = 1_000_000_000L;
        check("deadline 60", PresentationClock.deadlineNanos(start, 60.0), start + 16666667L);

        // Round trip.
        checkDouble("hz roundtrip 60", PresentationClock.hzFromPeriodNanos(16666667L), 60.0, 0.01);
        checkDouble("hz roundtrip 120", PresentationClock.hzFromPeriodNanos(8333333L), 120.0, 0.02);

        // Invalid input falls back to 60.
        check("invalid 0 fallback", PresentationClock.framePeriodNanos(0.0), 16666667L);
        check("invalid nan fallback", PresentationClock.framePeriodNanos(Double.NaN), 16666667L);
        check("invalid neg fallback", PresentationClock.framePeriodNanos(-30.0), 16666667L);

        if (failures == 0) {
            System.out.println("ALL TESTS PASSED");
        } else {
            System.out.println(failures + " TEST(S) FAILED");
            System.exit(1);
        }
    }
}
