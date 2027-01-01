package com.nativeruntimetest;

import android.content.Context;
import android.util.AttributeSet;
import android.util.SparseBooleanArray;
import android.view.MotionEvent;
import android.view.ViewConfiguration;

/**
 * GLSurfaceView with touch input for two modes:
 * - test mode (before data import): forwards the legacy single-touch stream to NativeBridge;
 * - engine mode: the world-lane touch stream from {@link TouchRouterLayout} is mapped into
 *   the 1920x1080 logical screen and forwarded to NativeInput.
 * Touches that start in the letterbox bars of the fitted logical area are ignored.
 *
 * Walk context ({@link UiContext#WALK}): a free-screen swipe rotates the camera through
 * {@link NativeInput#addLookDelta(float, float)} (via {@link TouchLookState}); a short
 * stationary tap is delivered as a down/up pair on release; a drag never emits a tap.
 * Outside walking the raw touch stream and taps are delivered immediately on DOWN.
 *
 * In engine mode the router owns touch dispatch and calls {@link #routeWorldDown},
 * {@link #routeWorldMove}, {@link #routeWorldUp} and {@link #routeWorldCancel} per pointer,
 * so touches captured by the overlay never reach this view.
 */
public final class TouchGLSurfaceView extends android.opengl.GLSurfaceView {
    public static final float LOGICAL_WIDTH = TouchLookState.LOGICAL_WIDTH;
    public static final float LOGICAL_HEIGHT = TouchLookState.LOGICAL_HEIGHT;

    private boolean tapInProgress;
    private boolean moved;
    private float tapX;
    private float tapY;
    private int tapPointerId = -1;
    private long tapDownTime;
    private boolean clickPending;
    private final int touchSlop;
    private final float density;
    private volatile boolean engineMode;
    private final SparseBooleanArray activePointers = new SparseBooleanArray();
    private float mappedX;
    private float mappedY;

    private final TouchLookState lookState = new TouchLookState();
    private volatile boolean walkMode;

    public TouchGLSurfaceView(Context context) {
        this(context, null);
    }

    public TouchGLSurfaceView(Context context, AttributeSet attrs) {
        super(context, attrs);
        touchSlop = ViewConfiguration.get(context).getScaledTouchSlop();
        float d = 1f;
        if (context != null && context.getResources() != null
                && context.getResources().getDisplayMetrics() != null) {
            d = context.getResources().getDisplayMetrics().density;
        }
        density = d > 0f ? d : 1f;
    }

    /** Switches touch delivery between the legacy test scene and the native engine. */
    public void setEngineMode(boolean enabled) {
        engineMode = enabled;
        activePointers.clear();
        resetTapTracking();
        clickPending = false;
        lookState.reset();
    }

    /**
     * Applies the current UI context (walk mode enables swipe-look with delayed taps).
     * Any raw pointers / look gesture from the previous mode are cancelled, and
     * {@link #activePointers} is cleared on every walk/non-walk transition.
     */
    public void setUiContext(int ctx) {
        boolean walk = (ctx & UiContext.WALK) != 0;
        if (walk == walkMode) {
            return;
        }
        walkMode = walk;
        lookState.setWalkMode(walk);
        lookState.reset();
        for (int i = 0; i < activePointers.size(); i++) {
            NativeInput.touchCancel(activePointers.keyAt(i));
        }
        activePointers.clear();
        resetTapTracking();
        clickPending = false;
    }

    public boolean isWalkMode() {
        return walkMode;
    }

    private void resetTapTracking() {
        tapInProgress = false;
        moved = false;
        tapPointerId = -1;
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (engineMode) {
            // Engine mode is routed exclusively by TouchRouterLayout (single owner).
            return false;
        }
        boolean result = handleTestTouch(event);
        if (clickPending) {
            clickPending = false;
            performClick();
        }
        return result;
    }

    private boolean handleTestTouch(MotionEvent event) {
        int action = event.getActionMasked();
        int width = getWidth();
        int height = getHeight();
        if (action == MotionEvent.ACTION_DOWN) {
            tapInProgress = true;
            moved = false;
            tapX = event.getX();
            tapY = event.getY();
            tapDownTime = event.getEventTime();
            clickPending = false;
            NativeBridge.touch(MotionEvent.ACTION_DOWN, tapX, tapY, width, height);
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            if (tapInProgress) {
                float dx = event.getX() - tapX;
                float dy = event.getY() - tapY;
                if (dx * dx + dy * dy > touchSlop * touchSlop) {
                    moved = true;
                }
                NativeBridge.touch(MotionEvent.ACTION_MOVE, event.getX(), event.getY(), width, height);
            }
            return true;
        }
        if (action == MotionEvent.ACTION_UP) {
            NativeBridge.touch(MotionEvent.ACTION_UP, event.getX(), event.getY(), width, height);
            if (tapInProgress && !moved
                    && event.getEventTime() - tapDownTime <= ViewConfiguration.getTapTimeout()) {
                clickPending = true;
            }
            tapInProgress = false;
            moved = false;
            tapPointerId = -1;
            return true;
        }
        if (action == MotionEvent.ACTION_CANCEL) {
            NativeBridge.touch(MotionEvent.ACTION_CANCEL, event.getX(), event.getY(), width, height);
            tapInProgress = false;
            moved = false;
            clickPending = false;
            return true;
        }
        return super.onTouchEvent(event);
    }

    // ------------------------------------------------------------------ world lane routing

    /** World-lane pointer DOWN (overlay did not capture this pointer). */
    public void routeWorldDown(int pointerId, float x, float y, long timeMs) {
        int width = getWidth();
        int height = getHeight();
        if (width <= 0 || height <= 0) {
            return;
        }
        if (walkMode) {
            updateWalkTouchSlop(width, height);
            if (mapWalkToLogical(x, y, width, height, false)) {
                lookState.onDown(pointerId, mappedX, mappedY, timeMs);
            }
            drainLookDelta();
            return;
        }
        boolean inside = mapToLogical(x, y, width, height, false);
        boolean firstPointer = activePointers.size() == 0 && !tapInProgress;
        if (inside) {
            activePointers.put(pointerId, true);
            NativeInput.touchDown(pointerId, mappedX, mappedY);
        }
        if (inside && firstPointer) {
            tapInProgress = true;
            moved = false;
            tapX = x;
            tapY = y;
            tapPointerId = pointerId;
            tapDownTime = timeMs;
        } else {
            // Multitouch / letterbox DOWN cancels any pending single-tap click.
            resetTapTracking();
        }
    }

    /** World-lane pointer MOVE sample. */
    public void routeWorldMove(int pointerId, float x, float y, long timeMs) {
        int width = getWidth();
        int height = getHeight();
        if (width <= 0 || height <= 0) {
            return;
        }
        if (walkMode) {
            updateWalkTouchSlop(width, height);
            if (pointerId == lookState.getLookPointerId()) {
                if (mapWalkToLogical(x, y, width, height, true)) {
                    lookState.onMove(pointerId, mappedX, mappedY, timeMs);
                }
            }
            drainLookDelta();
            return;
        }
        if (activePointers.get(pointerId, false)) {
            if (mapToLogical(x, y, width, height, true)) {
                NativeInput.touchMove(pointerId, mappedX, mappedY);
            }
        }
        if (tapInProgress && tapPointerId == pointerId) {
            float dx = x - tapX;
            float dy = y - tapY;
            if (dx * dx + dy * dy > (float) touchSlop * (float) touchSlop) {
                moved = true;
            }
        }
    }

    /** World-lane pointer UP/POINTER_UP for one pointer only. */
    public void routeWorldUp(int pointerId, float x, float y, long timeMs) {
        int width = getWidth();
        int height = getHeight();
        if (walkMode) {
            if (pointerId == lookState.getLookPointerId()) {
                if (mapWalkToLogical(x, y, width, height, true)) {
                    lookState.onUp(pointerId, mappedX, mappedY, timeMs);
                } else {
                    lookState.cancel(pointerId);
                }
            }
            drainLookDelta();
            if (lookState.takeTap()) {
                float tx = lookState.getTapX();
                float ty = lookState.getTapY();
                int tapId = lookState.getTapPointerId();
                if (tapId < 0) {
                    tapId = pointerId;
                }
                NativeInput.touchDown(tapId, tx, ty);
                NativeInput.touchUp(tapId);
                performClick();
            }
            return;
        }
        boolean wasActive = activePointers.get(pointerId, false);
        if (wasActive) {
            activePointers.delete(pointerId);
            NativeInput.touchUp(pointerId);
        }
        if (tapPointerId == pointerId) {
            boolean tap = tapInProgress && !moved && wasActive
                    && activePointers.size() == 0
                    && timeMs - tapDownTime <= ViewConfiguration.getTapTimeout();
            resetTapTracking();
            if (tap) {
                performClick();
            }
        }
    }

    /** ACTION_CANCEL on the world lane: drop raw pointers and the look gesture. */
    public void routeWorldCancel() {
        if (walkMode) {
            lookState.cancel();
        } else {
            for (int i = 0; i < activePointers.size(); i++) {
                NativeInput.touchCancel(activePointers.keyAt(i));
            }
            activePointers.clear();
        }
        resetTapTracking();
        clickPending = false;
    }

    private void updateWalkTouchSlop(int width, int height) {
        float scale = Math.min(width / LOGICAL_WIDTH, height / LOGICAL_HEIGHT);
        if (scale > 0f) {
            lookState.setTouchSlopPx(TouchLookState.TOUCH_SLOP_DP * density / scale);
        }
    }

    private void drainLookDelta() {
        float dx = lookState.takeLookDx();
        float dy = lookState.takeLookDy();
        if (dx != 0f || dy != 0f) {
            NativeInput.addLookDelta(dx, dy);
        }
    }

    private boolean mapWalkToLogical(float x, float y, int width, int height, boolean clamp) {
        // Allow ordinary drags past the rim, but don't project corrupt coordinates onto it.
        return x >= -width && x <= 2f * width && y >= -height && y <= 2f * height
                && mapToLogical(x, y, width, height, clamp);
    }

    private boolean mapToLogical(float x, float y, int width, int height, boolean clamp) {
        if (width <= 0 || height <= 0) {
            return false;
        }
        float scale = Math.min(width / LOGICAL_WIDTH, height / LOGICAL_HEIGHT);
        if (scale <= 0f) {
            return false;
        }
        float vpWidth = LOGICAL_WIDTH * scale;
        float vpHeight = LOGICAL_HEIGHT * scale;
        float offX = (width - vpWidth) * 0.5f;
        float offY = (height - vpHeight) * 0.5f;
        if (x < offX || x > offX + vpWidth || y < offY || y > offY + vpHeight) {
            if (!clamp) {
                return false;
            }
        }
        float vx = (x - offX) / scale;
        float vy = (y - offY) / scale;
        if (vx < 0f) {
            vx = 0f;
        } else if (vx > LOGICAL_WIDTH) {
            vx = LOGICAL_WIDTH;
        }
        if (vy < 0f) {
            vy = 0f;
        } else if (vy > LOGICAL_HEIGHT) {
            vy = LOGICAL_HEIGHT;
        }
        mappedX = vx;
        mappedY = vy;
        return true;
    }

    @Override
    public boolean performClick() {
        boolean result = super.performClick();
        resetTapTracking();
        clickPending = false;
        return result;
    }
}
