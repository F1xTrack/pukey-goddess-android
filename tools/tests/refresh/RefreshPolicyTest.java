import com.nativeruntimetest.RefreshPolicy;
import com.nativeruntimetest.RefreshPolicy.Mode;

public class RefreshPolicyTest {
    private static int failures = 0;

    private static void check(String name, int actual, int expected) {
        if (actual != expected) {
            failures++;
            System.out.println("FAIL " + name + ": expected " + expected + ", got " + actual);
        } else {
            System.out.println("PASS " + name);
        }
    }

    private static Mode m(int id, int w, int h, double hz) {
        return new Mode(id, w, h, hz);
    }

    public static void main(String[] args) {
        check("null modes", RefreshPolicy.preferredDisplayModeId(null, 5, 1080, 2400), RefreshPolicy.NO_MODE_CHANGE);
        check("empty modes", RefreshPolicy.preferredDisplayModeId(new Mode[0], 5, 1080, 2400), RefreshPolicy.NO_MODE_CHANGE);
        check("invalid physical width", RefreshPolicy.preferredDisplayModeId(new Mode[]{m(3, 1080, 2400, 120.0)}, 5, 0, 2400), RefreshPolicy.NO_MODE_CHANGE);
        check("invalid physical height", RefreshPolicy.preferredDisplayModeId(new Mode[]{m(3, 1080, 2400, 120.0)}, 5, 1080, -1), RefreshPolicy.NO_MODE_CHANGE);

        Mode[] invalidFreqs = {
                m(1, 1080, 2400, 0.0), m(2, 1080, 2400, -60.0),
                m(3, 1080, 2400, Double.NaN), m(4, 1080, 2400, Double.POSITIVE_INFINITY)
        };
        check("invalid frequencies ignored", RefreshPolicy.preferredDisplayModeId(invalidFreqs, 5, 1080, 2400), RefreshPolicy.NO_MODE_CHANGE);

        Mode[] noMatch = {m(1, 1440, 3200, 60.0)};
        check("no matching resolution", RefreshPolicy.preferredDisplayModeId(noMatch, 1, 1080, 2400), RefreshPolicy.NO_MODE_CHANGE);

        Mode[] currentMatch = {m(5, 1080, 2400, 60.000004)};
        check("current already selected", RefreshPolicy.preferredDisplayModeId(currentMatch, 5, 1080, 2400), RefreshPolicy.NO_MODE_CHANGE);

        Mode[] limit = {m(10, 1080, 2400, 144.0), m(11, 1080, 2400, 120.0)};
        check("144 ignored, 120 selected", RefreshPolicy.preferredDisplayModeId(limit, 1, 1080, 2400), 11);

        Mode[] over120 = {m(12, 1080, 2400, 120.00001)};
        check("120.00001 accepted", RefreshPolicy.preferredDisplayModeId(over120, 1, 1080, 2400), 12);

        Mode[] frac = {m(20, 1080, 2400, 119.88), m(21, 1080, 2400, 59.94)};
        check("119.88 over 59.94", RefreshPolicy.preferredDisplayModeId(frac, 1, 1080, 2400), 20);

        Mode[] fallback96 = {m(4, 1080, 2400, 96.00001), m(5, 1080, 2400, 60.000004)};
        check("96 fallback when no 120", RefreshPolicy.preferredDisplayModeId(fallback96, 5, 1080, 2400), 4);

        Mode[] fallback90 = {m(30, 1080, 2400, 90.0), m(31, 1080, 2400, 60.0)};
        check("90 fallback", RefreshPolicy.preferredDisplayModeId(fallback90, 31, 1080, 2400), 30);

        Mode[] duplicates = {m(40, 1080, 2400, 60.0), m(41, 1080, 2400, 60.0)};
        check("duplicate hz chooses lower id", RefreshPolicy.preferredDisplayModeId(duplicates, 99, 1080, 2400), 40);

        Mode[] noDowngradeFaster = {m(50, 1080, 2400, 144.0), m(51, 1080, 2400, 120.0)};
        check("current 144 not downgraded", RefreshPolicy.preferredDisplayModeId(noDowngradeFaster, 50, 1080, 2400), RefreshPolicy.NO_MODE_CHANGE);

        Mode[] noDowngradeEqual = {m(60, 1080, 2400, 120.0), m(61, 1080, 2400, 120.0)};
        check("current 120 not re-requested", RefreshPolicy.preferredDisplayModeId(noDowngradeEqual, 60, 1080, 2400), RefreshPolicy.NO_MODE_CHANGE);

        Mode[] resolutionProtected = {m(1, 1440, 3200, 60.0), m(3, 1080, 2400, 120.0)};
        check("1440 does not switch to 1080", RefreshPolicy.preferredDisplayModeId(resolutionProtected, 1, 1440, 3200), RefreshPolicy.NO_MODE_CHANGE);
        check("1080 can select 120", RefreshPolicy.preferredDisplayModeId(resolutionProtected, 1, 1080, 2400), 3);

        // Реальный набор SM-G988B из analysis/device-test/display-modes.md.
        Mode[] real = {
                m(1, 1440, 3200, 60.000004), m(2, 1440, 3200, 48.000004),
                m(3, 1080, 2400, 120.00001), m(4, 1080, 2400, 96.00001),
                m(5, 1080, 2400, 60.000004), m(6, 1080, 2400, 48.000004),
                m(7, 720, 1600, 120.00001), m(8, 720, 1600, 96.00001),
                m(9, 720, 1600, 60.000004), m(10, 720, 1600, 48.000004)
        };
        check("real 1080 current 60 -> 120 id3", RefreshPolicy.preferredDisplayModeId(real, 5, 1080, 2400), 3);
        check("real 1080 current 120 -> no change", RefreshPolicy.preferredDisplayModeId(real, 3, 1080, 2400), RefreshPolicy.NO_MODE_CHANGE);
        check("real 1440 current 48 -> 60 id1", RefreshPolicy.preferredDisplayModeId(real, 2, 1440, 3200), 1);
        check("real 1440 current 60 -> no change", RefreshPolicy.preferredDisplayModeId(real, 1, 1440, 3200), RefreshPolicy.NO_MODE_CHANGE);
        check("real 720 current 60 -> 120 id7", RefreshPolicy.preferredDisplayModeId(real, 9, 720, 1600), 7);

        Mode[] realNo120 = {
                m(4, 1080, 2400, 96.00001), m(5, 1080, 2400, 60.000004), m(6, 1080, 2400, 48.000004)
        };
        check("real 96 fallback without 120", RefreshPolicy.preferredDisplayModeId(realNo120, 5, 1080, 2400), 4);

        check("unknown current mode selects best", RefreshPolicy.preferredDisplayModeId(real, 999, 1080, 2400), 3);
        check("rotated dims have no match", RefreshPolicy.preferredDisplayModeId(real, 3, 2400, 1080), RefreshPolicy.NO_MODE_CHANGE);

        if (failures == 0) {
            System.out.println("ALL TESTS PASSED");
        } else {
            System.out.println(failures + " TEST(S) FAILED");
            System.exit(1);
        }
    }
}