package com.nativeruntimetest;

import android.content.Context;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.widget.FrameLayout;

import java.util.HashMap;
import java.util.Map;

/**
 * Root layout of the game scene. In engine mode it is the SINGLE owner of every screen
 * touch: each new pointer is classified once (by {@link GamepadOverlayView#tryCapturePointerDown})
 * into the OVERLAY lane (buttons / stick / collapsed mini-button) or the WORLD lane
 * (swipe camera or direct scene tap), routed per pointerId and released independently.
 *
 * This makes multitouch order-independent: first finger on the stick + second finger
 * swiping the camera works both stick-then-camera and camera-then-stick, and lifting one
 * finger never cancels the other.
 *
 * Outside engine mode (start panel / SAF import dialogs) touches go through the normal
 * ViewGroup dispatch.
 */
public final class TouchRouterLayout extends FrameLayout {
    public static final int LANE_NONE = 0;
    public static final int LANE_OVERLAY = 1;
    public static final int LANE_WORLD = 2;

    /** Lane sinks; pure interface so {@link RouterCore} is host-testable. */
    public interface Sink {
        boolean overlayDown(int pointerId, float x, float y, long timeMs);

        void overlayMove(int pointerId, float x, float y, long timeMs);

        void overlayUp(int pointerId, float x, float y, long timeMs);

        void worldDown(int pointerId, float x, float y, long timeMs);

        void worldMove(int pointerId, float x, float y, long timeMs);

        void worldUp(int pointerId, float x, float y, long timeMs);

        void cancelAll();
    }

    /**
     * Pure-Java pointerId -> lane state machine (no Android imports, host-testable).
     * A pointer's lane is decided once on DOWN and never changes until it is lifted.
     */
    public static final class RouterCore {
        private final Map<Integer, Integer> lanes = new HashMap<>();

        public void down(Sink sink, int pointerId, float x, float y, long timeMs) {
            boolean overlay = sink != null && sink.overlayDown(pointerId, x, y, timeMs);
            lanes.put(pointerId, overlay ? LANE_OVERLAY : LANE_WORLD);
            if (!overlay && sink != null) {
                sink.worldDown(pointerId, x, y, timeMs);
            }
        }

        public void move(Sink sink, int pointerId, float x, float y, long timeMs) {
            if (sink == null) {
                return;
            }
            Integer lane = lanes.get(pointerId);
            if (lane == null) {
                return;
            }
            if (lane == LANE_OVERLAY) {
                sink.overlayMove(pointerId, x, y, timeMs);
            } else {
                sink.worldMove(pointerId, x, y, timeMs);
            }
        }

        public void up(Sink sink, int pointerId, float x, float y, long timeMs) {
            Integer lane = lanes.remove(pointerId);
            if (sink == null || lane == null) {
                return;
            }
            if (lane == LANE_OVERLAY) {
                sink.overlayUp(pointerId, x, y, timeMs);
            } else {
                sink.worldUp(pointerId, x, y, timeMs);
            }
        }

        public void cancel(Sink sink) {
            lanes.clear();
            if (sink != null) {
                sink.cancelAll();
            }
        }

        public int laneOf(int pointerId) {
            Integer lane = lanes.get(pointerId);
            return lane == null ? LANE_NONE : lane;
        }

        public int activeCount() {
            return lanes.size();
        }
    }

    private final RouterCore core = new RouterCore();
    private GamepadOverlayView overlay;
    private TouchGLSurfaceView glView;
    private boolean routingEnabled;

    private final Sink sink = new Sink() {
        @Override
        public boolean overlayDown(int pointerId, float x, float y, long timeMs) {
            return overlay != null && overlay.getVisibility() == VISIBLE
                    && overlay.tryCapturePointerDown(pointerId, x, y);
        }

        @Override
        public void overlayMove(int pointerId, float x, float y, long timeMs) {
            if (overlay != null) {
                overlay.routeMove(pointerId, x, y);
            }
        }

        @Override
        public void overlayUp(int pointerId, float x, float y, long timeMs) {
            if (overlay != null) {
                overlay.routeUp(pointerId, x, y);
            }
        }

        @Override
        public void worldDown(int pointerId, float x, float y, long timeMs) {
            if (glView != null) {
                glView.routeWorldDown(pointerId, x, y, timeMs);
            }
        }

        @Override
        public void worldMove(int pointerId, float x, float y, long timeMs) {
            if (glView != null) {
                glView.routeWorldMove(pointerId, x, y, timeMs);
            }
        }

        @Override
        public void worldUp(int pointerId, float x, float y, long timeMs) {
            if (glView != null) {
                glView.routeWorldUp(pointerId, x, y, timeMs);
            }
        }

        @Override
        public void cancelAll() {
            if (overlay != null) {
                overlay.routeCancel();
            }
            if (glView != null) {
                glView.routeWorldCancel();
            }
        }
    };

    public TouchRouterLayout(Context context) {
        super(context);
    }

    public TouchRouterLayout(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public TouchRouterLayout(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    @Override
    protected void onFinishInflate() {
        super.onFinishInflate();
        bindChildren();
    }

    private void bindChildren() {
        for (int i = 0; i < getChildCount(); i++) {
            android.view.View child = getChildAt(i);
            if (child instanceof GamepadOverlayView) {
                overlay = (GamepadOverlayView) child;
            } else if (child instanceof TouchGLSurfaceView) {
                glView = (TouchGLSurfaceView) child;
            }
        }
    }

    /** Enables exclusive router ownership of touches in engine mode. */
    public void setRoutingEnabled(boolean enabled) {
        if (enabled == routingEnabled) {
            return;
        }
        if (!enabled) {
            core.cancel(sink);
        } else {
            bindChildren();
        }
        routingEnabled = enabled;
    }

    public boolean isRoutingEnabled() {
        return routingEnabled;
    }

    /** Drops all active pointers and cancels both lanes (pause / shutdown). */
    public void cancelActiveTouches() {
        core.cancel(sink);
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        if (!routingEnabled || ev == null) {
            return super.dispatchTouchEvent(ev);
        }
        if (overlay == null || glView == null) {
            bindChildren();
        }
        int action = ev.getActionMasked();
        long time = ev.getEventTime();
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            int index = ev.getActionIndex();
            core.down(sink, ev.getPointerId(index), ev.getX(index), ev.getY(index), time);
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            int count = ev.getPointerCount();
            for (int i = 0; i < count; i++) {
                core.move(sink, ev.getPointerId(i), ev.getX(i), ev.getY(i), time);
            }
            return true;
        }
        if (action == MotionEvent.ACTION_POINTER_UP || action == MotionEvent.ACTION_UP) {
            int index = ev.getActionIndex();
            core.up(sink, ev.getPointerId(index), ev.getX(index), ev.getY(index), time);
            return true;
        }
        if (action == MotionEvent.ACTION_CANCEL) {
            core.cancel(sink);
            return true;
        }
        return true;
    }
}
