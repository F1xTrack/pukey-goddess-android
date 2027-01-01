import com.nativeruntimetest.AnalogLayout;
import com.nativeruntimetest.StickInputState;

import java.util.ArrayList;
import java.util.List;

/**
 * Host verification of bounded transition-only [STICK] diagnostics from StickInputState:
 * DOWN, DEFLECT, CENTER, UP, CANCEL, RESET (visibility/focus/detach/resetMask), active
 * press count and hold duration; no coordinates/personal data, no per-MOVE lines.
 */
public final class StickDiagTest {
    private static int failures = 0;

    private static void check(boolean condition, String message) {
        if (condition) {
            System.out.println("PASS: " + message);
        } else {
            System.out.println("FAIL: " + message);
            failures++;
        }
    }

    private static boolean hasLine(List<String> lines, String prefix) {
        for (String l : lines) {
            if (l.startsWith(prefix)) return true;
        }
        return false;
    }

    private static int countPrefix(List<String> lines, String prefix) {
        int n = 0;
        for (String l : lines) {
            if (l.startsWith(prefix)) n++;
        }
        return n;
    }

    public static void main(String[] args) {
        AnalogLayout.Layout layout = AnalogLayout.calculate(2400, 1080, 2.625f);
        float lcx = layout.leftStick.centerX, lcy = layout.leftStick.centerY, lr = layout.leftStick.radius;
        float rcx = layout.rightStick.centerX, rcy = layout.rightStick.centerY, rr = layout.rightStick.radius;
        StickInputState st = new StickInputState();
        st.setGeometry(lcx, lcy, lr, rcx, rcy, rr);
        final List<String> lines = new ArrayList<>();
        st.setDiag(new StickInputState.Diag() {
            @Override
            public void log(String line) {
                lines.add(line);
            }
        });
        int cross = 1 << 4;

        // DOWN center: one DOWN line, no DEFLECT.
        st.onPointerDown(0, lcx, lcy, 0);
        check(lines.size() == 1 && lines.get(0).equals("ev=DOWN kind=STICK_L id=0 active=1 heldMs=0"),
                "DOWN center logs DOWN only (no coordinates)");
        // MOVE out: DEFLECT once; repeated MOVEs while deflected add nothing.
        st.onPointerMove(0, lcx + 0.5f * lr, lcy, 0);
        check(lines.size() == 2 && lines.get(1).startsWith("ev=DEFLECT kind=STICK_L id=0 active=1 magPct=50 "),
                "start of deflection logs DEFLECT with magnitude percent");
        for (int i = 0; i < 10; i++) {
            st.onPointerMove(0, lcx + 0.5f * lr, lcy, 0);
        }
        check(lines.size() == 2, "repeated MOVE while deflected adds no logs");
        // Back to center: CENTER once; repeated center moves add nothing.
        st.onPointerMove(0, lcx, lcy, 0);
        check(lines.size() == 3 && lines.get(2).startsWith("ev=CENTER kind=STICK_L id=0 active=1 "),
                "return to center logs CENTER once");
        for (int i = 0; i < 5; i++) {
            st.onPointerMove(0, lcx, lcy, 0);
        }
        check(lines.size() == 3, "repeated MOVE at center adds no logs");
        // Out again: new DEFLECT transition.
        st.onPointerMove(0, lcx, lcy - 0.8f * lr, 0);
        check(lines.size() == 4 && lines.get(3).startsWith("ev=DEFLECT kind=STICK_L id=0 active=1 magPct=80 "),
                "re-deflection logs DEFLECT again");

        // Rim DOWN on right stick: DOWN + immediate DEFLECT; second finger count.
        st.onPointerDown(1, rcx + 0.9f * rr, rcy, 0);
        check(lines.size() == 6 && lines.get(4).startsWith("ev=DOWN kind=STICK_R id=1 active=2 ")
                        && lines.get(5).startsWith("ev=DEFLECT kind=STICK_R id=1 active=2 magPct=90 "),
                "rim DOWN logs DOWN and immediate DEFLECT with active=2");
        st.onPointerDown(2, lcx, lcy, cross);
        check(lines.size() == 7 && lines.get(6).equals("ev=DOWN kind=BUTTON id=2 active=3 heldMs=0"),
                "button DOWN logs BUTTON with active=3");
        st.onPointerUp(2);
        check(lines.size() == 8 && lines.get(7).startsWith("ev=UP kind=BUTTON id=2 active=2 heldMs="),
                "button UP logs UP with active=2 and heldMs");
        st.onPointerUp(0);
        check(lines.size() == 9 && lines.get(8).startsWith("ev=UP kind=STICK_L id=0 active=1 heldMs="),
                "stick UP logs UP with active=1 and heldMs");
        st.onPointerUp(1);
        check(lines.size() == 10 && lines.get(9).startsWith("ev=UP kind=STICK_R id=1 active=0 heldMs="),
                "last stick UP logs UP with active=0 and heldMs");

        // CANCEL with two active presses.
        st.onPointerDown(3, lcx, lcy, 0);
        st.onPointerDown(4, lcx, lcy, 1 << 5);
        int beforeCancel = lines.size();
        st.onCancel();
        check(lines.size() == beforeCancel + 1
                        && lines.get(beforeCancel).startsWith("ev=CANCEL active=2 heldMs="),
                "CANCEL logs active count and hold duration once");
        st.onPointerMove(3, lcx + lr, lcy, 0);
        check(lines.size() == beforeCancel + 1, "stale MOVE after CANCEL adds no logs");

        // Visibility/focus resets (overlay passes these reasons).
        st.onPointerDown(5, lcx, lcy, 0);
        int beforeVis = lines.size();
        st.reset("VISIBILITY");
        check(lines.size() == beforeVis + 1
                        && lines.get(beforeVis).startsWith("ev=RESET reason=VISIBILITY active=1 heldMs="),
                "reset(VISIBILITY) logs reason/active/heldMs");
        int beforeFocus = lines.size();
        st.reset("FOCUS");
        check(lines.size() == beforeFocus + 1
                        && lines.get(beforeFocus).equals("ev=RESET reason=FOCUS active=0 heldMs=0"),
                "reset(FOCUS) logs reason with active=0 heldMs=0");

        // Sanitization and bounded volume.
        boolean clean = true;
        for (String l : lines) {
            if (l.contains(" x=") || l.contains(" y=") || l.contains("coord") || l.contains("NaN")) {
                clean = false;
            }
        }
        check(clean, "no coordinates/personal data/NaN in diagnostic lines");
        check(lines.size() <= 20, "diagnostic volume bounded (transitions only): " + lines.size() + " lines");
        System.out.println("DIAG lines=" + lines.size());

        if (failures == 0) {
            System.out.println("ALL STICK DIAG TESTS PASSED");
        } else {
            System.out.println("FAILURES: " + failures);
            System.exit(1);
        }
    }
}
