import com.nativeruntimetest.AnalogStick;

public final class AnalogStickTest {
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
        check(Math.abs(actual - expected) < 0.001f, message + " (actual=" + actual + ")");
    }

    public static void main(String[] args) {
        // Neutral stick.
        AnalogStick s = new AnalogStick(100f, 100f, 50f);
        check(!s.isActive(), "initial stick is inactive");
        approx(s.getValueX(), 0f, "initial X is neutral");
        approx(s.getValueY(), 0f, "initial Y is neutral");

        // Right.
        check(s.start(1, 150f, 100f), "start on right succeeds");
        check(s.isActive() && s.getPointerId() == 1, "stick tracks pointer id");
        approx(s.getValueX(), 1f, "right X");
        approx(s.getValueY(), 0f, "right Y");

        // Diagonal up-right is radially limited to unit circle.
        s.move(150f, 50f);
        float mag = (float) Math.hypot(s.getValueX(), s.getValueY());
        check(mag <= 1.001f, "diagonal magnitude <= 1");
        approx(s.getValueX(), (float) (1f / Math.sqrt(2f)), "diagonal X");
        approx(s.getValueY(), (float) (1f / Math.sqrt(2f)), "diagonal Y");

        // Dead-zone is not applied by Java; small movement stays proportional.
        s.move(110f, 100f);
        approx(s.getValueX(), 0.2f, "small movement stays proportional");
        approx(s.getValueY(), 0f, "small movement Y");

        // Release by pointer id.
        check(s.release(1), "release matching pointer");
        check(!s.isActive(), "inactive after release");
        approx(s.getValueX(), 0f, "neutral X after release");
        approx(s.getValueY(), 0f, "neutral Y after release");
        check(!s.release(1), "second release is ignored");

        // Wrong pointer does not steal an active stick.
        AnalogStick s2 = new AnalogStick(0f, 0f, 40f);
        check(s2.start(7, 40f, 0f), "start pointer 7");
        check(!s2.start(8, -40f, 0f), "second pointer cannot start same stick");
        check(s2.release(8) == false, "wrong pointer release ignored");
        check(s2.isActive() && s2.getValueX() > 0f, "original pointer remains active");
        check(s2.release(7), "original pointer release works");

        // Cancel resets.
        AnalogStick s3 = new AnalogStick(0f, 0f, 40f);
        s3.start(3, 0f, -40f);
        approx(s3.getValueY(), 1f, "up gives positive Y");
        s3.cancel();
        check(!s3.isActive(), "inactive after cancel");
        approx(s3.getValueX(), 0f, "neutral X after cancel");
        approx(s3.getValueY(), 0f, "neutral Y after cancel");

        // Radial clamp at edge.
        AnalogStick s4 = new AnalogStick(0f, 0f, 40f);
        s4.start(4, 1000f, 0f);
        approx(s4.getValueX(), 1f, "clamped X");
        approx(s4.getValueY(), 0f, "clamped Y");

        // Independent sticks do not reset each other.
        AnalogStick left = new AnalogStick(0f, 0f, 40f);
        AnalogStick right = new AnalogStick(100f, 0f, 40f);
        left.start(1, 40f, 0f);
        right.start(2, 140f, 0f);
        approx(left.getValueX(), 1f, "left remains active");
        approx(right.getValueX(), 1f, "right remains active");
        left.reset();
        approx(left.getValueX(), 0f, "left reset");
        approx(right.getValueX(), 1f, "right unaffected by left reset");

        // Soft DOWN capture radius: visible 58 dp circle stays, hit radius is 1.35R.
        AnalogStick hit = new AnalogStick(0f, 0f, 50f);
        approx(hit.getRadius(), 50f, "visible radius unchanged");
        approx(hit.getHitRadius(), 50f * 1.35f, "hit radius is 1.35 * visible radius");
        check(hit.hitTest(60f, 0f), "hitTest at 1.2R captures stick");
        check(hit.hitTest(67.5f, 0f), "hitTest at 1.35R (boundary) still captures");
        check(!hit.hitTest(75f, 0f), "hitTest at 1.5R does not capture");
        check(!hit.contains(60f, 0f), "visible circle does not include 1.2R");
        check(hit.contains(50f, 0f), "visible circle includes 1.0R");
        check(hit.start(11, 60f, 0f), "DOWN in soft margin (1.2R) starts stick");
        approx(hit.getValueX(), 1f, "1.2R DOWN clamps deflection to 1.0");
        approx(hit.getKnobX(), 50f, "knob stays on visible rim when clamped");
        hit.move(-60f, 0f);
        approx(hit.getValueX(), -1f, "MOVE to 1.2R opposite side clamps to -1.0");
        hit.release(11);
        check(!hit.isActive(), "release after soft-margin start is clean");
        hit.setGeometry(0f, 0f, 100f);
        approx(hit.getHitRadius(), 135f, "setGeometry recomputes hit radius");

        // normalize() direct checks.
        float[] n = AnalogStick.normalize(0f, -40f, 40f);
        approx(n[0], 0f, "normalize up X");
        approx(n[1], 1f, "normalize up Y");
        float[] n2 = AnalogStick.normalize(30f, 30f, 40f); // dx=30,dy=30 -> nx=.75, ny=-.75 clamped
        float m2 = (float) Math.hypot(n2[0], n2[1]);
        check(m2 <= 1.001f, "normalize radial clamp");

        if (failures == 0) {
            System.out.println("ALL TESTS PASSED");
        } else {
            System.out.println("FAILURES: " + failures);
            System.exit(1);
        }
    }
}