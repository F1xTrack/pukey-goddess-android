package com.nativeruntimetest;

import java.util.HashMap;
import java.util.Map;

/**
 * Pure-Java on-screen stick/button pointer routing used by {@link GamepadOverlayView}.
 *
 * Host-testable (no Android imports): pointerId -> stick/button maps, absolute stick
 * deflection (same geometry semantics as the original AnalogStick.start/move), mask of
 * pressed buttons, cancel/pause reset, and bounded transition-only [STICK] diagnostics.
 *
 * DOWN inside a stick applies the deflection immediately (pressing near the rim is an
 * intentional deflection even with no MOVE); held values stay unchanged without further
 * MOVE events until release/cancel/reset. The DOWN capture circle is the soft
 * {@link AnalogStick#HIT_RADIUS_FACTOR} radius (1.35R); buttons keep priority.
 */
public final class StickInputState {
    /** Diagnostic sink (GamepadOverlayView wires it to Log.i("STICK", line)). */
    public interface Diag {
        void log(String line);
    }

    private static final float DEFLECT_EPS = 0.05f;

    private final AnalogStick leftStick = new AnalogStick(0f, 0f, 1f);
    private final AnalogStick rightStick = new AnalogStick(0f, 0f, 1f);
    private final Map<Integer, Integer> pointerSticks = new HashMap<>();
    private final Map<Integer, Integer> pointerButtons = new HashMap<>();
    private final Map<Integer, Long> pointerDownNanos = new HashMap<>();
    private final boolean[] deflected = new boolean[2];
    private int mask;
    private Diag diag;

    public void setDiag(Diag sink) {
        diag = sink;
    }

    public void setGeometry(float leftCx, float leftCy, float leftRadius,
                            float rightCx, float rightCy, float rightRadius) {
        leftStick.setGeometry(leftCx, leftCy, leftRadius);
        rightStick.setGeometry(rightCx, rightCy, rightRadius);
    }

    public AnalogStick leftStick() {
        return leftStick;
    }

    public AnalogStick rightStick() {
        return rightStick;
    }

    public int getMask() {
        return mask;
    }

    /**
     * Engine-convention axes (lx, -ly, rx, -ry) passed to the JNI bridge by the view:
     * X right positive, Y down positive in byte space (pk_main.c flips it back).
     */
    public float getAxisLx() {
        return leftStick.getValueX();
    }

    public float getAxisLy() {
        return -leftStick.getValueY();
    }

    public float getAxisRx() {
        return rightStick.getValueX();
    }

    public float getAxisRy() {
        return -rightStick.getValueY();
    }

    public boolean hasActiveStick() {
        return leftStick.isActive() || rightStick.isActive();
    }

    public boolean isStickPointer(int pointerId) {
        return pointerSticks.containsKey(pointerId);
    }

    public boolean isButtonPointer(int pointerId) {
        return pointerButtons.containsKey(pointerId);
    }

    /** @return true if this pointer was captured by a button or stick. */
    public boolean onPointerDown(int pointerId, float x, float y, int buttonBit) {
        if (buttonBit != 0) {
            pointerButtons.put(pointerId, buttonBit);
            pointerDownNanos.put(pointerId, System.nanoTime());
            updateMask();
            log("ev=DOWN kind=BUTTON id=" + pointerId + " active=" + activeCount() + " heldMs=0");
            return true;
        }
        AnalogStick stick = stickAt(x, y);
        if (stick == null || !stick.start(pointerId, x, y)) {
            return false;
        }
        boolean left = stick == leftStick;
        pointerSticks.put(pointerId, left ? 0 : 1);
        pointerDownNanos.put(pointerId, System.nanoTime());
        log("ev=DOWN kind=" + stickKind(left) + " id=" + pointerId
                + " active=" + activeCount() + " heldMs=0");
        updateDeflectDiag(pointerId, left);
        return true;
    }

    /** Feeds one pointer sample; a captured stick pointer ignores buttons under the finger. */
    public void onPointerMove(int pointerId, float x, float y, int buttonBit) {
        Integer stickCode = pointerSticks.get(pointerId);
        if (stickCode != null) {
            boolean left = stickCode == 0;
            AnalogStick stick = left ? leftStick : rightStick;
            stick.move(x, y);
            updateDeflectDiag(pointerId, left);
            return;
        }
        Integer old = pointerButtons.get(pointerId);
        if (old != null && buttonBit != old) {
            // Sliding off a button (buttonBit == 0) must release it immediately;
            // keep the pointer registered as a button pointer so re-entry works.
            pointerButtons.put(pointerId, buttonBit);
            updateMask();
        }
    }

    /** True if a NEW pointer down at (x, y) would be captured by a stick. */
    public boolean canCaptureStickAt(float x, float y) {
        return stickAt(x, y) != null;
    }

    public void onPointerUp(int pointerId) {
        Integer stickCode = pointerSticks.remove(pointerId);
        Long down = pointerDownNanos.remove(pointerId);
        long heldMs = down == null ? 0L : Math.max(0L, (System.nanoTime() - down) / 1000000L);
        if (stickCode != null) {
            boolean left = stickCode == 0;
            AnalogStick stick = left ? leftStick : rightStick;
            stick.release(pointerId);
            deflected[stickCode] = false;
            log("ev=UP kind=" + stickKind(left) + " id=" + pointerId
                    + " active=" + activeCount() + " heldMs=" + heldMs);
        } else if (pointerButtons.remove(pointerId) != null) {
            updateMask();
            log("ev=UP kind=BUTTON id=" + pointerId
                    + " active=" + activeCount() + " heldMs=" + heldMs);
        }
    }

    /** ACTION_CANCEL: clear both sticks and buttons, log active count and longest hold. */
    public void onCancel() {
        int active = activeCount();
        long heldMs = maxHeldMs();
        clear();
        log("ev=CANCEL active=" + active + " heldMs=" + heldMs);
    }

    /** Pause/detach/focus/visibility reset: clear pointers and neutralize sticks. */
    public void reset(String reason) {
        int active = activeCount();
        long heldMs = maxHeldMs();
        clear();
        log("ev=RESET reason=" + reason + " active=" + active + " heldMs=" + heldMs);
    }

    public void reset() {
        clear();
    }

    private void clear() {
        pointerSticks.clear();
        pointerButtons.clear();
        pointerDownNanos.clear();
        leftStick.reset();
        rightStick.reset();
        deflected[0] = false;
        deflected[1] = false;
        updateMask();
    }

    private int activeCount() {
        return pointerSticks.size() + pointerButtons.size();
    }

    private long maxHeldMs() {
        long now = System.nanoTime();
        long max = 0L;
        for (Long down : pointerDownNanos.values()) {
            if (down != null) {
                long ms = (now - down) / 1000000L;
                if (ms > max) {
                    max = ms;
                }
            }
        }
        return max;
    }

    /** Transition-only: no per-MOVE log; only start of deflection and return to center. */
    private void updateDeflectDiag(int pointerId, boolean left) {
        int code = left ? 0 : 1;
        AnalogStick stick = left ? leftStick : rightStick;
        float mag = (float) Math.hypot(stick.getValueX(), stick.getValueY());
        if (!deflected[code] && mag > DEFLECT_EPS) {
            deflected[code] = true;
            log("ev=DEFLECT kind=" + stickKind(left) + " id=" + pointerId
                    + " active=" + activeCount()
                    + " magPct=" + Math.round(mag * 100f)
                    + " heldMs=" + heldFor(pointerId));
        } else if (deflected[code] && mag <= DEFLECT_EPS) {
            deflected[code] = false;
            log("ev=CENTER kind=" + stickKind(left) + " id=" + pointerId
                    + " active=" + activeCount()
                    + " heldMs=" + heldFor(pointerId));
        }
    }

    private long heldFor(int pointerId) {
        Long down = pointerDownNanos.get(pointerId);
        return down == null ? 0L : Math.max(0L, (System.nanoTime() - down) / 1000000L);
    }

    private static String stickKind(boolean left) {
        return left ? "STICK_L" : "STICK_R";
    }

    private void log(String line) {
        if (diag != null) {
            diag.log(line);
        }
    }

    private void updateMask() {
        int next = 0;
        for (Integer bit : pointerButtons.values()) {
            if (bit != null) {
                next |= bit;
            }
        }
        mask = next;
    }

    /**
     * Buttons are checked first by the caller ({@code buttonBit != 0} wins in
     * {@link #onPointerDown}); this runs only for touches that missed every button.
     * The capture circle is the soft hit radius (visible radius * 1.35), so a DOWN in
     * the 1.0R..1.35R margin still grabs the stick and clamps to full deflection.
     */
    private AnalogStick stickAt(float x, float y) {
        if (!leftStick.isActive() && leftStick.hitTest(x, y)) {
            return leftStick;
        }
        if (!rightStick.isActive() && rightStick.hitTest(x, y)) {
            return rightStick;
        }
        return null;
    }
}
