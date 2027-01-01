import com.nativeruntimetest.AnalogLayout;
import com.nativeruntimetest.StickInputState;
import com.nativeruntimetest.UiContext;

import java.io.PrintWriter;
import java.util.Locale;

/**
 * Host verification of the production overlay routing (StickInputState + AnalogStick).
 *
 * Sequence requested: DOWN at the rim and at center, MOVE beyond the radius and over a
 * button, HOLD 120 frames (2 s @60 Hz) with no MOVE, release, second-finger DOWN.
 * Also: pointer ids, cancel, pause/reset, transition-only diagnostics.
 *
 * Optional args[0]: axes after rim DOWN + 120 held frames (for C host harness).
 * Optional args[1]: axes with both sticks held (for C host harness).
 */
public final class StickHoldTest {
    private static int failures = 0;

    private static void check(boolean condition, String message) {
        if (condition) {
            System.out.println("PASS: " + message);
        } else {
            System.out.println("FAIL: " + message);
            failures++;
        }
    }

    private static void approx(float actual, float expected, String message) {
        check(Math.abs(actual - expected) < 0.002f,
                message + " (actual=" + actual + ", expected=" + expected + ")");
    }

    private static boolean axesEqual(StickInputState st, float lx, float ly, float rx, float ry) {
        return Math.abs(st.getAxisLx() - lx) < 0.002f
                && Math.abs(st.getAxisLy() - ly) < 0.002f
                && Math.abs(st.getAxisRx() - rx) < 0.002f
                && Math.abs(st.getAxisRy() - ry) < 0.002f;
    }

    private static void writeAxes(String path, StickInputState st) throws Exception {
        if (path == null) return;
        try (PrintWriter pw = new PrintWriter(path, "UTF-8")) {
            pw.println(String.format(Locale.ROOT, "%.4f %.4f %.4f %.4f",
                    st.getAxisLx(), st.getAxisLy(), st.getAxisRx(), st.getAxisRy()));
        }
    }

    public static void main(String[] args) throws Exception {
        String edgeFile = args.length > 0 ? args[0] : null;
        String bothFile = args.length > 1 ? args[1] : null;
        AnalogLayout.Layout layout = AnalogLayout.calculate(2400, 1080, 2.625f);
        float lcx = layout.leftStick.centerX, lcy = layout.leftStick.centerY, lr = layout.leftStick.radius;
        float rcx = layout.rightStick.centerX, rcy = layout.rightStick.centerY, rr = layout.rightStick.radius;
        StickInputState st = new StickInputState();
        st.setGeometry(lcx, lcy, lr, rcx, rcy, rr);
        int cross = 1 << 4; /* NativeInput.BTN_CROSS */

        // A. DOWN at the rim: intentional deflection is applied immediately, no MOVE needed.
        check(st.onPointerDown(0, lcx + 0.9f * lr, lcy, 0), "rim DOWN captures pointer 0");
        approx(st.getAxisLx(), 0.9f, "rim DOWN gives immediate deflection 0.9 without MOVE");
        approx(st.getAxisLy(), 0f, "rim DOWN Y neutral");
        boolean edgeHold = true;
        for (int f = 0; f < 120; f++) {
            edgeHold &= axesEqual(st, 0.9f, 0f, 0f, 0f);
        }
        check(edgeHold, "rim DOWN held 120 frames (2 s) without MOVE stays 0.9");
        System.out.println("NEW edgeDown=" + st.getAxisLx());
        writeAxes(edgeFile, st);
        st.onPointerUp(0);
        check(axesEqual(st, 0f, 0f, 0f, 0f) && !st.hasActiveStick(),
                "release after rim DOWN neutralizes axes and clears active stick");

        // B. DOWN at center (0), MOVE over radius, MOVE over a button, MOVE back.
        check(st.onPointerDown(1, lcx, lcy, 0), "center DOWN captures pointer 1");
        check(axesEqual(st, 0f, 0f, 0f, 0f), "center DOWN gives neutral 0");
        System.out.println("NEW centerDown=" + st.getAxisLx());
        st.onPointerMove(1, lcx + 0.5f * lr, lcy, 0);
        approx(st.getAxisLx(), 0.5f, "center DOWN + MOVE 0.5R gives 0.5");
        st.onPointerMove(1, lcx + 5f * lr, lcy, 0);
        approx(st.getAxisLx(), 1f, "MOVE beyond radius clamps to 1");
        System.out.println("NEW beyondRadius=" + st.getAxisLx());
        float overX = lcx + 0.5f * lr;
        float btnX = rcx - 200f, btnY = rcy; /* button area */
        st.onPointerMove(1, overX, lcy, cross);
        check(axesEqual(st, 0.5f, 0f, 0f, 0f) && st.getMask() == 0,
                "stick pointer MOVE over button keeps stick and does not press button");
        System.out.println("NEW overButton=" + st.getAxisLx() + " mask=" + st.getMask());
        st.onPointerMove(1, lcx, lcy - 0.8f * lr, 0);
        approx(st.getAxisLy(), -0.8f, "MOVE up 0.8R gives engine Y -0.8");

        // C. Second finger on button and on right stick must not reset first stick.
        check(st.onPointerDown(2, btnX, btnY, cross), "second finger button captured");
        check(st.getMask() == cross && axesEqual(st, 0f, -0.8f, 0f, 0f),
                "button does not reset held first stick");
        st.onPointerMove(2, btnX + 10f, btnY, cross);
        check(st.getMask() == cross && axesEqual(st, 0f, -0.8f, 0f, 0f),
                "button MOVE does not reset held first stick");
        check(st.onPointerDown(3, rcx, rcy, 0), "third finger captures right stick");
        st.onPointerMove(3, rcx + 0.8f * rr, rcy, 0);
        check(axesEqual(st, 0f, -0.8f, 0.8f, 0f), "right stick independent of left");
        boolean both = true;
        for (int f = 0; f < 120; f++) {
            both &= axesEqual(st, 0f, -0.8f, 0.8f, 0f);
        }
        check(both, "both sticks held 120 frames (2 s) without MOVE stay independent");
        System.out.println("NEW hold120Left=" + st.getAxisLy() + " hold120Right=" + st.getAxisRx());
        writeAxes(bothFile, st);

        // D. Releases in order; only the lifted pointer changes; all released at end.
        st.onPointerUp(2);
        check(st.getMask() == 0 && axesEqual(st, 0f, -0.8f, 0.8f, 0f),
                "button release clears mask only");
        st.onPointerUp(1);
        check(axesEqual(st, 0f, 0f, 0.8f, 0f) && st.hasActiveStick(),
                "left release neutralizes only left, right stays active");
        st.onPointerUp(3);
        check(axesEqual(st, 0f, 0f, 0f, 0f) && !st.hasActiveStick(),
                "last release neutralizes all and clears active stick");
        st.onPointerMove(1, lcx + lr, lcy, 0);
        check(axesEqual(st, 0f, 0f, 0f, 0f), "stale MOVE after release ignored");

        // E. Pointer id reuse, odd ids, unknown release ignored.
        check(st.onPointerDown(7, rcx, rcy, 0), "right captures pointer 7");
        st.onPointerMove(7, rcx, rcy - 0.5f * rr, 0);
        approx(st.getAxisRy(), -0.5f, "pointer 7 right stick up 0.5");
        check(st.onPointerDown(3, lcx, lcy, 0), "left captures pointer 3");
        st.onPointerMove(3, lcx - 0.5f * lr, lcy, 0);
        approx(st.getAxisLx(), -0.5f, "pointer 3 left stick left 0.5");
        st.onPointerUp(99);
        check(axesEqual(st, -0.5f, 0f, 0f, -0.5f), "release of unknown pointer ignored");
        st.onPointerUp(3);
        check(axesEqual(st, 0f, 0f, 0f, -0.5f), "pointer 3 release leaves pointer 7");
        check(st.onPointerDown(3, lcx, lcy, 0), "pointer id 3 reused after release");
        st.onPointerUp(3);
        st.onPointerUp(7);
        check(!st.hasActiveStick(), "all released after reuse");

        // F. Cancel and pause/reset clear sticks/mask and ignore stale events.
        st.onPointerDown(5, lcx, lcy, 0);
        st.onPointerMove(5, lcx, lcy - lr, 0);
        st.onPointerDown(6, rcx, rcy, 0);
        st.onPointerMove(6, rcx + rr, rcy, 0);
        st.onPointerDown(8, lcx, lcy, 1 << 5);
        st.onCancel();
        check(axesEqual(st, 0f, 0f, 0f, 0f) && !st.hasActiveStick() && st.getMask() == 0,
                "cancel returns neutral, clears mask and active sticks");
        st.onPointerMove(5, lcx, lcy - lr, 0);
        st.onPointerMove(6, rcx + rr, rcy, 0);
        check(axesEqual(st, 0f, 0f, 0f, 0f) && !st.hasActiveStick(),
                "stale MOVE after cancel ignored");
        check(st.onPointerDown(5, lcx, lcy, 0), "new DOWN after cancel works");
        st.onPointerMove(5, lcx, lcy - lr, 0);
        approx(st.getAxisLy(), -1f, "new pointer full deflection after cancel");

        st.onPointerDown(9, rcx, rcy, 0);
        st.onPointerMove(9, rcx + rr, rcy, 0);
        st.onPointerDown(10, lcx, lcy, 1 << 6);
        st.reset();
        check(axesEqual(st, 0f, 0f, 0f, 0f) && !st.hasActiveStick() && st.getMask() == 0,
                "pause/reset returns neutral, clears mask and active sticks");
        st.onPointerMove(9, rcx + rr, rcy, 0);
        st.onPointerUp(9);
        check(axesEqual(st, 0f, 0f, 0f, 0f) && !st.hasActiveStick(),
                "pointer events after pause/reset do not revive sticks");

        // G. Soft DOWN capture radius (1.35R): 1.2R grabs the stick and clamps to 1.0,
        // 1.5R does not capture, and a button on the overlap keeps priority.
        st.reset();
        check(st.onPointerDown(20, lcx + 1.2f * lr, lcy, 0),
                "DOWN at 1.2R (soft margin) captures left stick");
        approx(st.getAxisLx(), 1f, "1.2R DOWN clamps to full deflection 1.0");
        approx(st.getAxisLy(), 0f, "1.2R DOWN Y neutral");
        st.onPointerMove(20, lcx - 1.2f * lr, lcy, 0);
        approx(st.getAxisLx(), -1f, "MOVE to 1.2R opposite side clamps to -1.0");
        st.onPointerUp(20);
        check(!st.hasActiveStick() && st.getMask() == 0, "release after soft-margin DOWN clears stick");

        float outsideX = lcx + 1.5f * lr;
        check(outsideX < rcx - rr * 1.35f, "1.5R probe is clear of the right stick hit circle");
        check(!st.onPointerDown(21, outsideX, lcy, 0), "DOWN at 1.5R is not captured by a stick");
        check(!st.isStickPointer(21) && !st.hasActiveStick()
                        && axesEqual(st, 0f, 0f, 0f, 0f),
                "1.5R DOWN leaves axes neutral and captures nothing");

        check(st.onPointerDown(22, rcx - 1.2f * rr, rcy, 0),
                "DOWN at 1.2R captures right stick");
        approx(st.getAxisRx(), -1f, "right 1.2R DOWN clamps to -1.0");
        st.onPointerUp(22);
        check(!st.hasActiveStick(), "right soft-margin release clears stick");

        // BTN_RIGHT rectangle (same geometry as AnalogLayoutTest) and a probe point that
        // lies on the button AND inside the left stick soft margin (outside 1.0R).
        float unit = 62f * 2.625f;
        float margin = 22f * 2.625f;
        float dpadCx = margin + unit * 1.5f;
        float dpadCy = 1080f - margin - unit * 1.5f;
        float brLeft = dpadCx + unit * 0.5f;
        float brRight = brLeft + unit;
        float px = brRight - 2f;
        float py = lcy;
        float probeDist = (float) Math.hypot(px - lcx, py - lcy);
        check(probeDist > lr && probeDist < lr * 1.35f,
                "probe lies on BTN_RIGHT inside the left soft margin (dist=" + probeDist + ")");
        check(st.onPointerDown(23, px, py, cross), "button wins over the soft stick margin");
        check(st.getMask() == cross && !st.hasActiveStick(),
                "button pressed, no stick captured on the overlap");
        st.onPointerUp(23);
        check(st.getMask() == 0, "button release clears mask");
        check(st.onPointerDown(24, px, py, 0),
                "same point without a button falls through to the stick");
        check(st.isStickPointer(24) && st.hasActiveStick(),
                "soft margin captures the stick when no button is hit");
        st.onPointerUp(24);
        check(!st.hasActiveStick(), "final release clears the stick");

        // H. Production UiContext policy shared with the overlay: a button-only change
        // (WALK -> WALK|BACK adds Back) keeps a held stick; losing the stick (WALK -> TABLE) resets it.
        int walkActions = UiContext.visibleActions(UiContext.WALK, true);
        int confirmActions = UiContext.visibleActions(UiContext.WALK | UiContext.CONFIRM, true);
        int buttonActions = UiContext.visibleActions(UiContext.WALK | UiContext.BACK, true);
        int tableActions = UiContext.visibleActions(UiContext.TABLE, true);
        check((walkActions & UiContext.ACT_LEFT_STICK) != 0
                        && (confirmActions & UiContext.ACT_LEFT_STICK) != 0
                        && (buttonActions & UiContext.ACT_LEFT_STICK) != 0,
                "left stick stays visible across WALK -> WALK|CONFIRM/|BACK");
        check(UiContext.contextChangeReset(walkActions, confirmActions) == UiContext.RESET_NONE,
                "WALK -> WALK|CONFIRM changes no visible action (no reset requested)");
        check((buttonActions & UiContext.ACT_BACK) != 0
                        && UiContext.contextChangeReset(walkActions, buttonActions) == UiContext.RESET_BUTTONS_ONLY,
                "button-only context change keeps held sticks (RESET_BUTTONS_ONLY)");
        check((tableActions & UiContext.ACT_LEFT_STICK) == 0
                        && UiContext.contextChangeReset(walkActions, tableActions) == UiContext.RESET_ALL,
                "disappearing left stick requires RESET_ALL");
        st.reset();
        check(st.onPointerDown(25, lcx + 0.6f * lr, lcy, 0), "held stick captured before context change");
        /* RESET_BUTTONS_ONLY makes the overlay release gone buttons without touching sticks. */
        check(UiContext.contextChangeReset(walkActions, buttonActions) != UiContext.RESET_ALL,
                "button-only change never selects the stick reset path");
        approx(st.getAxisLx(), 0.6f, "held stick stays deflected across a button-only context change");

        if (failures == 0) {
            System.out.println("ALL STICK HOLD TESTS PASSED");
        } else {
            System.out.println("FAILURES: " + failures);
            System.exit(1);
        }
    }
}
