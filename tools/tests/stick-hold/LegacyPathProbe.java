import com.nativeruntimetest.AnalogStick;

/**
 * BEFORE (original production routing semantics) numeric probe: the original
 * GamepadOverlayView calls AnalogStick.start(pointerId, x, y) / move(x, y) with absolute
 * view coords. Prints the same triggers as StickHoldTest (no asserts).
 */
public final class LegacyPathProbe {
    public static void main(String[] args) {
        float cx = 100f, cy = 100f, r = 50f;
        AnalogStick s = new AnalogStick(cx, cy, r);

        // DOWN at rim (0.9R) with no MOVE: immediate deflection.
        s.start(0, cx + 0.9f * r, cy);
        System.out.println("OLD edgeDown=" + s.getValueX());
        s.release(0);

        // DOWN at center: neutral.
        s.start(0, cx, cy);
        System.out.println("OLD centerDown=" + s.getValueX());
        // MOVE 0.5R, beyond radius, over button coords (original loop keeps stick on button).
        s.move(cx + 0.5f * r, cy);
        System.out.println("OLD overButton=" + s.getValueX());
        s.move(cx + 10f * r, cy);
        System.out.println("OLD beyondRadius=" + s.getValueX());
        // Hold 120 reads without MOVE.
        float held = s.getValueX();
        boolean stable = true;
        for (int f = 0; f < 120; f++) {
            stable &= s.getValueX() == held;
        }
        System.out.println("OLD hold120=" + held + " stable=" + stable);
        s.release(0);
        System.out.println("OLD release=" + s.getValueX() + " active=" + s.isActive());
    }
}
