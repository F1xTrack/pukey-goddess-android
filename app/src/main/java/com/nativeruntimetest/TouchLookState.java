package com.nativeruntimetest;

/**
 * Pure-Java classifier for camera-swipe vs tap on the GL touch surface (host-testable,
 * no Android imports).
 *
 * Walk mode ({@link #setWalkMode(boolean)} true):
 * - DOWN captures the first pointer as a tap candidate.
 * - MOVE or UP beyond the touch slop (10 dp, set by the view in logical pixels) switches to
 *   DRAG; valid movement produces camera deltas in degrees. The candidate tap is cancelled.
 * - UP before the slop and within the tap timeout emits a short tap; UP after DRAG never
 *   emits a tap.
 * - Extra pointers (e.g. a finger still holding the left stick or another swipe) are ignored.
 *
 * Non-walk mode (TABLE, TITLE, menus): DOWN immediately emits a tap so direct taps reach the
 * game without delay; no look deltas are produced.
 */
public final class TouchLookState {
    static final float LOGICAL_WIDTH = 1920f;
    static final float LOGICAL_HEIGHT = 1080f;
    /** Touch slop in dp (the view converts it to logical pixels from density/scale). */
    public static final float TOUCH_SLOP_DP = 10f;
    /**
     * Fixed degrees per logical pixel: 5 × the v1.3 end-to-end default (0.12 × 0.12).
     * Camera Sensitivity and Invert Camera are applied by the game, not by the overlay.
     */
    public static final float DEG_PER_LOGICAL_PX = 0.072f;
    /**
     * Maximum duration of a short tap. Must stay below the platform's 200 ms
     * INPUT_EDGE_STALE_US tap edge so a tap on a slow frame is not dropped.
     */
    public static final long TAP_TIMEOUT_MS = 150L;

    private float touchSlopPx = TOUCH_SLOP_DP;
    private boolean walkMode = true;

    private int lookPointerId = -1;
    private float downX;
    private float downY;
    private float lastX;
    private float lastY;
    private long downTimeMs;
    private boolean dragging;

    private boolean tapReady;
    private float tapX;
    private float tapY;
    private int tapPointerId = -1;

    private float lookDx;
    private float lookDy;

    public void setWalkMode(boolean walk) {
        if (walkMode != walk) {
            reset();
        }
        walkMode = walk;
    }

    public boolean isWalkMode() {
        return walkMode;
    }

    /** Touch slop in the same coordinate space as the x/y passed to the events. */
    public void setTouchSlopPx(float px) {
        if (px > 0f && Float.isFinite(px)) {
            touchSlopPx = px;
        }
    }

    public float getTouchSlopPx() {
        return touchSlopPx;
    }

    public int getLookPointerId() {
        return lookPointerId;
    }

    public boolean isDragging() {
        return dragging;
    }

    public void onDown(int pointerId, float x, float y, long timeMs) {
        if (!walkMode) {
            // Direct taps without delay outside walking.
            tapReady = true;
            tapX = x;
            tapY = y;
            tapPointerId = pointerId;
            return;
        }
        if (lookPointerId != -1 || !validLookPosition(x, y)) {
            return;
        }
        lookPointerId = pointerId;
        downX = x;
        downY = y;
        lastX = x;
        lastY = y;
        downTimeMs = timeMs;
        dragging = false;
    }

    public void onMove(int pointerId, float x, float y, long timeMs) {
        if (!walkMode || pointerId != lookPointerId || !validLookPosition(x, y)) {
            return;
        }
        applyPosition(x, y);
    }

    private void applyPosition(float x, float y) {
        if (!dragging) {
            float tx = x - downX;
            float ty = y - downY;
            if (tx * tx + ty * ty < touchSlopPx * touchSlopPx) {
                return;
            }
            dragging = true;
            tapReady = false;
        }
        lookDx += (x - lastX) * DEG_PER_LOGICAL_PX;
        lookDy += (y - lastY) * DEG_PER_LOGICAL_PX;
        lastX = x;
        lastY = y;
    }

    public void onUp(int pointerId, float x, float y, long timeMs) {
        if (!walkMode) {
            return;
        }
        if (pointerId != lookPointerId) {
            return;
        }
        if (validLookPosition(x, y)) {
            applyPosition(x, y); // Coalesced input can deliver its last segment only on UP.
            if (!dragging && (timeMs - downTimeMs) <= TAP_TIMEOUT_MS) {
                tapReady = true;
                tapX = x;
                tapY = y;
                tapPointerId = pointerId;
            }
        }
        lookPointerId = -1;
        dragging = false;
    }

    /** Cancels the active gesture without emitting a tap (CANCEL, pause, context change). */
    public void cancel() {
        reset();
    }

    /** Cancels the gesture when it belongs to the given pointer. */
    public void cancel(int pointerId) {
        if (pointerId == lookPointerId) {
            cancel();
        }
    }

    /** Full reset including queued tap/deltas (scroll change, pause, mode switch). */
    public void reset() {
        lookPointerId = -1;
        dragging = false;
        tapReady = false;
        tapPointerId = -1;
        lookDx = 0f;
        lookDy = 0f;
    }

    /** @return true once per pending tap. */
    public boolean takeTap() {
        boolean result = tapReady;
        tapReady = false;
        return result;
    }

    public float getTapX() {
        return tapX;
    }

    public float getTapY() {
        return tapY;
    }

    public int getTapPointerId() {
        return tapPointerId;
    }

    /** Consumes accumulated look delta in degrees, before the game's sensitivity. */
    public float takeLookDx() {
        float v = lookDx;
        lookDx = 0f;
        return v;
    }

    public float takeLookDy() {
        float v = lookDy;
        lookDy = 0f;
        return v;
    }

    private static boolean validLookPosition(float x, float y) {
        // Inclusive viewport bounds also reject NaN/Inf; any valid delta fits one viewport.
        return x >= 0f && x <= LOGICAL_WIDTH && y >= 0f && y <= LOGICAL_HEIGHT;
    }
}
