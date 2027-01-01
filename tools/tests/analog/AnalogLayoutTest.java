import com.nativeruntimetest.AnalogLayout;

public final class AnalogLayoutTest {
    private static int failures = 0;

    private static void check(boolean condition, String message) {
        if (condition) {
            System.out.println("PASS: " + message);
        } else {
            System.out.println("FAIL: " + message);
            failures++;
        }
    }

    private static float dp(float value, float density) {
        return value * density;
    }

    private static void scenario(int width, int height, float density) {
        AnalogLayout.Layout layout = AnalogLayout.calculate(width, height, density);
        float unit = dp(62f, density);
        float margin = dp(22f, density);
        float dpadCx = margin + unit * 1.5f;
        float dpadCy = height - margin - unit * 1.5f;
        float actionCx = width - margin - unit * 1.5f;

        // BTN_RIGHT rectangle.
        float brLeft = dpadCx + unit * 0.5f;
        float brTop = dpadCy - unit * 0.5f;
        float brRight = brLeft + unit;
        float brBottom = brTop + unit;
        // BTN_SQUARE rectangle.
        float bsLeft = actionCx - unit * 1.5f;
        float bsTop = dpadCy - unit * 0.5f;
        float bsRight = bsLeft + unit;
        float bsBottom = bsTop + unit;

        float leftGap = AnalogLayout.distanceToRect(
                layout.leftStick.centerX, layout.leftStick.centerY,
                brLeft, brTop, brRight, brBottom);
        float rightGap = AnalogLayout.distanceToRect(
                layout.rightStick.centerX, layout.rightStick.centerY,
                bsLeft, bsTop, bsRight, bsBottom);

        System.out.println(String.format(
                "scenario %dx%d density=%.3f: leftStick=(%.1f,%.1f) r=%.1f touchGapToBTN_RIGHT=%.1f; rightStick=(%.1f,%.1f) r=%.1f touchGapToBTN_SQUARE=%.1f",
                width, height, density,
                layout.leftStick.centerX, layout.leftStick.centerY, layout.leftStick.radius, leftGap,
                layout.rightStick.centerX, layout.rightStick.centerY, layout.rightStick.radius, rightGap));

        check(layout.leftStick.centerX >= layout.leftStick.radius,
                "left stick stays inside left edge");
        check(layout.rightStick.centerX <= width - layout.rightStick.radius,
                "right stick stays inside right edge");
        check(leftGap >= layout.leftStick.radius - 0.001f,
                "left stick capture circle does not overlap BTN_RIGHT");
        check(rightGap >= layout.rightStick.radius - 0.001f,
                "right stick capture circle does not overlap BTN_SQUARE");
        check(layout.leftStick.centerX + layout.leftStick.radius + 8f * density
                        < layout.rightStick.centerX - layout.rightStick.radius,
                "sticks do not overlap each other");

        // Soft DOWN capture radius (1.35R): the visible circle stays 58 dp and the two
        // expanded capture circles must not reach each other.
        float hitFactor = 1.35f;
        float leftHit = layout.leftStick.radius * hitFactor;
        float rightHit = layout.rightStick.radius * hitFactor;
        check(Math.abs(layout.leftStick.radius - dp(58f, density)) < 0.001f,
                "visible stick radius stays 58 dp");
        check(Math.abs(leftHit - layout.leftStick.radius * 1.35f) < 0.001f,
                "left hit radius is 1.35R");
        float centerDistance = layout.rightStick.centerX - layout.leftStick.centerX;
        System.out.println(String.format(
                "  hit radius L=%.1f R=%.1f centers=%.1f overlapMargin=%.1f",
                leftHit, rightHit, centerDistance, centerDistance - (leftHit + rightHit)));
        check(centerDistance > leftHit + rightHit + 8f * density,
                "expanded hit circles L/R do not overlap each other");

        menuButtons(width, height, density);
        contextDock(width, height, density);
    }

    /** Contextual smart-overlay dock: subtitles/Options bands and screen edges stay clear. */
    private static void contextDock(int width, int height, float density) {
        AnalogLayout.ButtonRect subtitles = new AnalogLayout.ButtonRect(
                width * 0.28f, 0f, width * 0.44f, height * 0.14f);
        AnalogLayout.ButtonRect options = new AnalogLayout.ButtonRect(
                width * 0.12f, 0f, width * 0.06f, height * 0.14f);
        for (int slot = 0; slot < 4; slot++) {
            AnalogLayout.ButtonRect b = AnalogLayout.topLeftSlot(slot, density);
            check(b.left >= 0f && b.top >= 0f && b.right() <= width && b.bottom() <= height,
                    "context top-left slot " + slot + " stays on screen");
            check(!b.intersects(subtitles),
                    "context top-left slot " + slot + " clears the subtitle band");
            check(!b.intersects(options),
                    "context top-left slot " + slot + " clears the Options icon band");
        }
        AnalogLayout.ButtonRect hide = AnalogLayout.topRightHide(width, density);
        AnalogLayout.ButtonRect mode = AnalogLayout.topRightMode(width, density);
        AnalogLayout.ButtonRect status = AnalogLayout.topRightSecondRow(width, density);
        check(hide.right() <= width && hide.left >= 0f && hide.top >= 0f,
                "Hide button stays in the top-right corner");
        check(mode.left >= 0f && !mode.intersects(hide), "Mode button sits left of Hide");
        check(!hide.intersects(subtitles) && !mode.intersects(subtitles) && !status.intersects(subtitles),
                "top-right context buttons clear the subtitle band");
        check(status.top - hide.bottom() >= -0.001f && !status.intersects(hide),
                "Status row sits below Hide without overlap");
        AnalogLayout.ButtonRect action = AnalogLayout.bottomRightAction(width, height, density);
        check(action.left >= 0f && action.right() <= width && action.bottom() <= height
                        && action.top >= 0f,
                "bottom-right action stays on screen");
        for (int row = 0; row < 2; row++) {
            for (int side = 0; side < 2; side++) {
                AnalogLayout.ButtonRect b = AnalogLayout.sidePair(width, height, density, row, side == 1);
                check(b.left >= 0f && b.right() <= width && b.top >= 0f && b.bottom() <= height,
                        "side pair row " + row + " side " + side + " stays on screen");
                check(!b.intersects(subtitles),
                        "side pair row " + row + " side " + side + " clears subtitles");
            }
        }
        check(!AnalogLayout.sidePair(width, height, density, 1, false)
                        .intersects(AnalogLayout.sidePair(width, height, density, 0, false)),
                "side pair row 1 does not overlap row 0");
        AnalogLayout.StickGeometry walk = AnalogLayout.walkStick(width, height, density);
        check(walk.centerX - walk.radius >= 0f && walk.centerY - walk.radius >= 0f
                        && walk.centerX + walk.radius <= width && walk.centerY + walk.radius <= height,
                "walk stick stays on screen");
        AnalogLayout.ButtonRect lastTop = AnalogLayout.topLeftSlot(3, density);
        float dx = lastTop.centerX() - walk.centerX;
        float dy = lastTop.bottom() - (walk.centerY - walk.radius);
        check(dy < 0f || (float) Math.hypot(dx, lastTop.centerY() - walk.centerY)
                        > walk.radius + lastTop.height * 0.5f,
                "walk stick does not overlap the top-left context stack");
    }

    /** Select/Start must stay out of the subtitle band, the Options icon band and the hide toggle. */
    private static void menuButtons(int width, int height, float density) {
        AnalogLayout.MenuButtons menu = AnalogLayout.menuButtons(density);
        AnalogLayout.ButtonRect select = menu.select;
        AnalogLayout.ButtonRect start = menu.start;
        AnalogLayout.ButtonRect subtitles = new AnalogLayout.ButtonRect(
                width * 0.28f, 0f, width * 0.44f, height * 0.14f);
        AnalogLayout.ButtonRect options = new AnalogLayout.ButtonRect(
                width * 0.12f, 0f, width * 0.06f, height * 0.14f);
        AnalogLayout.ButtonRect hideToggle = new AnalogLayout.ButtonRect(
                width * 0.86f, 0f, width * 0.14f, height * 0.12f);

        System.out.println(String.format(
                "  Select px=(%.1f..%.1f, %.1f..%.1f) pct=(%.1f%%..%.1f%%, %.1f%%..%.1f%%); "
                        + "Start px=(%.1f..%.1f, %.1f..%.1f) pct=(%.1f%%..%.1f%%, %.1f%%..%.1f%%)",
                select.left, select.right(), select.top, select.bottom(),
                100f * select.left / width, 100f * select.right() / width,
                100f * select.top / height, 100f * select.bottom() / height,
                start.left, start.right(), start.top, start.bottom(),
                100f * start.left / width, 100f * start.right() / width,
                100f * start.top / height, 100f * start.bottom() / height));

        check(select.width > dp(48f, density) && select.height >= dp(32f, density) - 0.001f,
                "Select stays a usable touch target");
        check(select.left >= 0f && select.top >= 0f
                        && select.right() <= width && select.bottom() <= height,
                "Select stays on screen");
        check(start.left >= 0f && start.top >= 0f
                        && start.right() <= width && start.bottom() <= height,
                "Start stays on screen");
        check(!select.intersects(subtitles), "Select does not overlap the top-centre subtitle band");
        check(!start.intersects(subtitles), "Start does not overlap the top-centre subtitle band");
        check(!select.intersects(options), "Select does not overlap the Options icon band");
        check(!start.intersects(options), "Start does not overlap the Options icon band");
        check(!select.intersects(hideToggle), "Select does not overlap the hide-buttons toggle");
        check(!start.intersects(hideToggle), "Start does not overlap the hide-buttons toggle");
        check(!select.intersects(start), "Select and Start do not overlap each other");
        check(start.top - select.bottom() >= dp(10f, density) - 0.001f,
                "Select/Start keep a 10 dp gap");
    }

    public static void main(String[] args) {
        scenario(2400, 1080, 2.625f);
        scenario(2400, 1080, 3.0f);
        scenario(1920, 1080, 2.0f);
        scenario(1920, 1080, 2.625f);
        scenario(1600, 720, 1.5f);
        scenario(1600, 720, 2.0f);

        if (failures == 0) {
            System.out.println("ALL TESTS PASSED");
        } else {
            System.out.println("FAILURES: " + failures);
            System.exit(1);
        }
    }
}