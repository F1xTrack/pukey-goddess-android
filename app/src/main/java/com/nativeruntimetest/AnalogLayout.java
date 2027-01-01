package com.nativeruntimetest;

/**
 * Density- and size-aware placement for the two on-screen analog sticks.
 *
 * The sticks are pushed away from the nearest D-pad/action button clusters so
 * their touch capture circles do not overlap button rectangles. Placement is
 * derived from the actual button geometry instead of a fixed pixel count.
 *
 * Also holds the compact Select/Start placement ({@link #menuButtons}): both
 * buttons are stacked in the top-left corner, left of the game's in-frame
 * Options icon (about 12%..18% of the screen width), outside the top-centre
 * subtitle band (28%..72% width, 0..14% height) and far from the Android
 * "hide buttons" toggle at the top right. Keeping the geometry here makes it
 * host-testable without an Android View.
 */
public final class AnalogLayout {
    /** Select/Start size and top-left stack geometry, in dp. */
    public static final float MENU_BUTTON_WIDTH_DP = 74f;
    public static final float MENU_BUTTON_HEIGHT_DP = 32f;
    public static final float MENU_BUTTON_LEFT_DP = 12f;
    public static final float MENU_BUTTON_TOP_DP = 12f;
    public static final float MENU_BUTTON_GAP_DP = 10f;

    /** Axis-aligned rectangle in view pixels. */
    public static final class ButtonRect {
        public final float left;
        public final float top;
        public final float width;
        public final float height;

        public ButtonRect(float left, float top, float width, float height) {
            this.left = left;
            this.top = top;
            this.width = width;
            this.height = height;
        }

        public float right() {
            return left + width;
        }

        public float bottom() {
            return top + height;
        }

        public float centerX() {
            return left + width * 0.5f;
        }

        public float centerY() {
            return top + height * 0.5f;
        }

        /** Strict overlap: sharing an edge only is not an overlap. */
        public boolean intersects(ButtonRect other) {
            return left < other.right() && other.left < right()
                    && top < other.bottom() && other.top < bottom();
        }

        /** Inclusive hit test in view pixels. */
        public boolean contains(float x, float y) {
            return x >= left && x <= right() && y >= top && y <= bottom();
        }
    }

    /** Select (top) and Start (directly below it, same left edge). */
    public static final class MenuButtons {
        public final ButtonRect select;
        public final ButtonRect start;

        public MenuButtons(ButtonRect select, ButtonRect start) {
            this.select = select;
            this.start = start;
        }
    }
    public static final class StickGeometry {
        public final float centerX;
        public final float centerY;
        public final float radius;

        public StickGeometry(float centerX, float centerY, float radius) {
            this.centerX = centerX;
            this.centerY = centerY;
            this.radius = radius > 1f ? radius : 1f;
        }
    }

    public static final class Layout {
        public final StickGeometry leftStick;
        public final StickGeometry rightStick;

        public Layout(StickGeometry leftStick, StickGeometry rightStick) {
            this.leftStick = leftStick;
            this.rightStick = rightStick;
        }
    }

    private AnalogLayout() {
    }

    public static Layout calculate(int width, int height, float density) {
        if (width <= 0 || height <= 0 || density <= 0f) {
            return new Layout(new StickGeometry(0f, 0f, 1f), new StickGeometry(0f, 0f, 1f));
        }

        float unit = 62f * density;
        float margin = 22f * density;
        float radius = 58f * density;
        float safety = 12f * density;

        float dpadCx = margin + unit * 1.5f;
        float dpadCy = height - margin - unit * 1.5f;
        float actionCx = width - margin - unit * 1.5f;

        // Nearest button cluster edges:
        // BTN_RIGHT right edge = dpadCx + 1.5 * unit
        // BTN_SQUARE left edge = actionCx - 1.5 * unit
        float leftX = dpadCx + unit * 1.5f + radius + safety;
        float rightX = actionCx - unit * 1.5f - radius - safety;

        // Keep both sticks inside the view and separated from each other.
        float minY = margin + radius;
        float maxY = height - margin - radius;
        float stickY = height - margin - radius - 8f * density;
        if (stickY < minY) {
            stickY = minY;
        }
        if (stickY > maxY) {
            stickY = maxY;
        }

        float center = width * 0.5f;
        if (leftX + radius + safety >= center) {
            leftX = center - radius - safety;
        }
        if (rightX - radius - safety <= center) {
            rightX = center + radius + safety;
        }
        if (leftX < radius + safety) {
            leftX = radius + safety;
        }
        if (rightX > width - radius - safety) {
            rightX = width - radius - safety;
        }

        return new Layout(
                new StickGeometry(leftX, stickY, radius),
                new StickGeometry(rightX, stickY, radius));
    }

    /**
     * Select/Start placement: compact 74x32 dp stack at 12 dp from the top-left
     * edge, 10 dp apart. Both buttons share the same left edge so the second
     * button never reaches the 12%-18% band of the in-frame Options icon.
     */
    public static MenuButtons menuButtons(float density) {
        if (density <= 0f) {
            return new MenuButtons(new ButtonRect(0f, 0f, 0f, 0f),
                    new ButtonRect(0f, 0f, 0f, 0f));
        }
        float left = MENU_BUTTON_LEFT_DP * density;
        float top = MENU_BUTTON_TOP_DP * density;
        float width = MENU_BUTTON_WIDTH_DP * density;
        float height = MENU_BUTTON_HEIGHT_DP * density;
        float gap = MENU_BUTTON_GAP_DP * density;
        return new MenuButtons(
                new ButtonRect(left, top, width, height),
                new ButtonRect(left, top + height + gap, width, height));
    }

    // ------------------------------------------------------------ contextual overlay dock

    /** Context button geometry (dp) shared by the smart overlay. */
    public static final float CTX_BUTTON_WIDTH_DP = 74f;
    public static final float CTX_BUTTON_HEIGHT_DP = 32f;
    public static final float CTX_BUTTON_LEFT_DP = 12f;
    public static final float CTX_BUTTON_TOP_DP = 12f;
    public static final float CTX_BUTTON_GAP_DP = 10f;
    public static final float CTX_MODE_WIDTH_DP = 56f;
    public static final float CTX_MODE_GAP_DP = 8f;
    public static final float WALK_STICK_RADIUS_DP = 62f;

    /** Top-left vertical slot (slot 0 = top): clear of the subtitle band and Options icon. */
    public static ButtonRect topLeftSlot(int slot, float density) {
        if (density <= 0f || slot < 0) {
            return new ButtonRect(0f, 0f, 0f, 0f);
        }
        float left = CTX_BUTTON_LEFT_DP * density;
        float step = (CTX_BUTTON_HEIGHT_DP + CTX_BUTTON_GAP_DP) * density;
        float top = CTX_BUTTON_TOP_DP * density + slot * step;
        return new ButtonRect(left, top,
                CTX_BUTTON_WIDTH_DP * density, CTX_BUTTON_HEIGHT_DP * density);
    }

    /** Top-right "Hide" button (below nothing, clear of the subtitle band). */
    public static ButtonRect topRightHide(int width, float density) {
        if (density <= 0f || width <= 0) {
            return new ButtonRect(0f, 0f, 0f, 0f);
        }
        float w = CTX_BUTTON_WIDTH_DP * density;
        float h = CTX_BUTTON_HEIGHT_DP * density;
        float left = width - CTX_BUTTON_LEFT_DP * density - w;
        return new ButtonRect(left, CTX_BUTTON_TOP_DP * density, w, h);
    }

    /** Small "Auto/Full" mode button directly left of Hide. */
    public static ButtonRect topRightMode(int width, float density) {
        if (density <= 0f || width <= 0) {
            return new ButtonRect(0f, 0f, 0f, 0f);
        }
        ButtonRect hide = topRightHide(width, density);
        float w = CTX_MODE_WIDTH_DP * density;
        float h = CTX_BUTTON_HEIGHT_DP * density;
        float left = hide.left - CTX_MODE_GAP_DP * density - w;
        return new ButtonRect(left, CTX_BUTTON_TOP_DP * density, w, h);
    }

    /** Second row on the right (Status / Hand), aligned with Hide. */
    public static ButtonRect topRightSecondRow(int width, float density) {
        if (density <= 0f || width <= 0) {
            return new ButtonRect(0f, 0f, 0f, 0f);
        }
        ButtonRect hide = topRightHide(width, density);
        float top = CTX_BUTTON_TOP_DP * density
                + (CTX_BUTTON_HEIGHT_DP + CTX_BUTTON_GAP_DP) * density;
        return new ButtonRect(hide.left, top, hide.width, hide.height);
    }

    /** Larger bottom-right action button (Use / Next). */
    public static ButtonRect bottomRightAction(int width, int height, float density) {
        if (density <= 0f || width <= 0 || height <= 0) {
            return new ButtonRect(0f, 0f, 0f, 0f);
        }
        float w = 92f * density;
        float h = 48f * density;
        float left = width - 22f * density - w;
        float top = height - 24f * density - h;
        return new ButtonRect(left, top, w, h);
    }

    /**
     * Right-edge pair (LR arrows or scroll arrows): two 56 dp squares side by side,
     * right-aligned, vertically centred. {@code row 0} is the centre row, {@code row 1}
     * is shifted up by one button height so both pairs can coexist without overlap.
     */
    public static ButtonRect sidePair(int width, int height, float density, int row, boolean right) {
        if (density <= 0f || width <= 0 || height <= 0) {
            return new ButtonRect(0f, 0f, 0f, 0f);
        }
        float size = 56f * density;
        float gap = 10f * density;
        float rightEdge = width - CTX_BUTTON_LEFT_DP * density;
        float left = right ? rightEdge - size : rightEdge - size * 2f - gap;
        float step = (size + gap);
        float top = height * 0.5f - size * 0.5f - row * step;
        return new ButtonRect(left, top, size, size);
    }

    // ------------------------------------------------------------ collapsed overlay mini-button

    /** Collapsed overlay mini-button: compact square in the top-right corner. */
    public static final float COLLAPSED_BUTTON_SIZE_DP = 46f;
    public static final float COLLAPSED_BUTTON_MARGIN_DP = 12f;

    /** Compact top-right mini-button drawn when the overlay is collapsed. */
    public static ButtonRect collapsedButton(int width, float density) {
        if (width <= 0 || density <= 0f) {
            return new ButtonRect(0f, 0f, 0f, 0f);
        }
        float size = COLLAPSED_BUTTON_SIZE_DP * density;
        float margin = COLLAPSED_BUTTON_MARGIN_DP * density;
        float left = width - margin - size;
        if (left < 0f) {
            left = 0f;
        }
        return new ButtonRect(left, margin, size, size);
    }

    /** Prominent bottom-left walk stick: large radius, pushed to the corner. */
    public static StickGeometry walkStick(int width, int height, float density) {
        if (width <= 0 || height <= 0 || density <= 0f) {
            return new StickGeometry(0f, 0f, 1f);
        }
        float radius = WALK_STICK_RADIUS_DP * density;
        float margin = 22f * density;
        float cx = margin + radius;
        float cy = height - margin - radius - 8f * density;
        if (cx + radius > width) {
            cx = Math.max(radius, width - radius);
        }
        if (cy - radius < 0f) {
            cy = radius;
        }
        return new StickGeometry(cx, cy, radius);
    }

    /** Distance from a point to an axis-aligned rectangle. */
    public static float distanceToRect(float px, float py,
            float left, float top, float right, float bottom) {
        float qx = Math.max(left, Math.min(px, right));
        float qy = Math.max(top, Math.min(py, bottom));
        float dx = px - qx;
        float dy = py - qy;
        return (float) Math.hypot(dx, dy);
    }
}