package com.nativeruntimetest;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.util.AttributeSet;
import android.util.Log;
import android.view.View;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * Contextual on-screen controls styled for PUKEY GODDESS.
 *
 * Smart mode (default): only controls that a direct tap cannot replace are shown for the
 * current {@link UiContext} (left stick + Menu in walking, Menu in table, clean screen
 * otherwise). The camera sensitivity button is gone: the game's native Camera Sensitivity
 * and Invert Camera settings own the look tuning. Full mode restores the classic complete
 * gamepad (opt-in via the small Auto/Full button).
 *
 * Touch routing is owned by {@link TouchRouterLayout}: it calls {@link #tryCapturePointerDown}
 * once per new pointer and then {@link #routeMove}/{@link #routeUp}/{@link #routeCancel}
 * for that pointer only. Pointer state lives in pure-Java {@link StickInputState}
 * (host-testable): button/stick capture by pointerId, immediate absolute deflection on DOWN,
 * held axes persist without re-sending every vsync.
 *
 * When collapsed ("Hide"), the view stays VISIBLE and draws only a compact gothic mini-button
 * in the top-right corner; every touch outside that button is routed to the world lane.
 *
 * Transition-only diagnostics use tag "STICK" via StickInputState.Diag: DOWN, DEFLECT,
 * CENTER, UP, CANCEL, RESET with active press count and hold duration; no coordinates, no
 * personal data, no per-MOVE logs.
 */
public final class GamepadOverlayView extends View {
    public interface MaskListener {
        void onMaskChanged(int mask);
    }

    public interface LocalActionListener {
        void onHideOverlay();

        void onShowOverlay();

        void onToggleSmartMode();
    }

    private static final String STICK_LOG_TAG = "STICK";

    // PUKEY GODDESS palette: coal translucent plates, magenta accents, cream strokes/text.
    // Full 8-digit ARGB only: 6-digit literals have alpha 0x00 (transparent text that
    // renders only the black shadow layer, i.e. unreadable black text on dark plates).
    private static final int FILL_COLOR = UiContext.BUTTON_FILL_COLOR;
    private static final int PRESSED_COLOR = UiContext.BUTTON_PRESSED_COLOR;
    private static final int STROKE_DARK = 0xCC0E0A12;
    private static final int STROKE_COLOR = UiContext.BUTTON_STROKE_COLOR;
    private static final int TEXT_COLOR = UiContext.BUTTON_TEXT_COLOR;
    private static final int ACCENT_COLOR = 0xFFE82870;
    private static final int ACCENT_BRIGHT = UiContext.BUTTON_STROKE_ACTIVE_COLOR;
    private static final int RING_FILL = 0xCC2B1520;
    private static final int RING_STROKE = 0xC8E82870;
    private static final int INNER_STROKE = 0x55F7EDE2;
    private static final int KNOB_FILL = 0xE6C21E5C;
    private static final int KNOB_STROKE = 0xFFF7EDE2;

    private static final float OFFSCREEN = -10000f;

    private static final class PadButton {
        final int bit;       // native button bit (0 for local UI actions)
        final int action;    // UiContext.ACT_*
        String label;
        final RectF rect = new RectF();
        final Path path = new Path();
        boolean localPressed;

        PadButton(int bit, int action, String label) {
            this.bit = bit;
            this.action = action;
            this.label = label;
        }
    }

    private final List<PadButton> buttons = new ArrayList<>();
    private final Map<Integer, PadButton> localPointers = new HashMap<>();
    private final Map<Integer, PadButton> nativePointerButtons = new HashMap<>();
    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint strokeDarkPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint strokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint accentPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ringFillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ringStrokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint innerStrokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint knobFillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint knobStrokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint collapsedFillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint collapsedStrokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint collapsedIconPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path collapsedPath = new Path();
    private final StickInputState state = new StickInputState();
    private MaskListener listener;
    private LocalActionListener localListener;
    private int mask;
    private int uiContext;
    private boolean smartMode = true;
    private boolean collapsed;
    private int collapsedPointerId = -1;
    private boolean collapsedPressed;
    private UiContext.Labels labels = UiContext.labels("en");
    private int viewWidth;
    private int viewHeight;

    public GamepadOverlayView(Context context) {
        this(context, null);
    }

    public GamepadOverlayView(Context context, AttributeSet attrs) {
        super(context, attrs);
        fillPaint.setStyle(Paint.Style.FILL);
        strokeDarkPaint.setStyle(Paint.Style.STROKE);
        strokeDarkPaint.setStrokeWidth(dp(4f));
        strokeDarkPaint.setColor(STROKE_DARK);
        strokePaint.setStyle(Paint.Style.STROKE);
        strokePaint.setStrokeWidth(dp(1.5f));
        strokePaint.setColor(STROKE_COLOR);
        accentPaint.setStyle(Paint.Style.STROKE);
        accentPaint.setStrokeWidth(dp(2f));
        accentPaint.setColor(ACCENT_BRIGHT);
        accentPaint.setStrokeCap(Paint.Cap.ROUND);
        textPaint.setStyle(Paint.Style.FILL);
        textPaint.setColor(TEXT_COLOR);
        textPaint.setTextAlign(Paint.Align.CENTER);
        textPaint.setTypeface(Typeface.create("serif", Typeface.BOLD));
        textPaint.setFakeBoldText(true);
        textPaint.setShadowLayer(Math.max(1f, dp(1.5f)), 0f, dp(1f),
                UiContext.BUTTON_TEXT_SHADOW_COLOR);
        ringFillPaint.setStyle(Paint.Style.FILL);
        ringFillPaint.setColor(RING_FILL);
        ringStrokePaint.setStyle(Paint.Style.STROKE);
        ringStrokePaint.setStrokeWidth(dp(2f));
        ringStrokePaint.setColor(RING_STROKE);
        innerStrokePaint.setStyle(Paint.Style.STROKE);
        innerStrokePaint.setStrokeWidth(dp(1f));
        innerStrokePaint.setColor(INNER_STROKE);
        knobFillPaint.setStyle(Paint.Style.FILL);
        knobFillPaint.setColor(KNOB_FILL);
        knobStrokePaint.setStyle(Paint.Style.STROKE);
        knobStrokePaint.setStrokeWidth(dp(1.5f));
        knobStrokePaint.setColor(KNOB_STROKE);
        collapsedFillPaint.setStyle(Paint.Style.FILL);
        collapsedFillPaint.setColor(0x8818121B);
        collapsedStrokePaint.setStyle(Paint.Style.STROKE);
        collapsedStrokePaint.setStrokeWidth(dp(1.3f));
        collapsedStrokePaint.setColor(0x99E82870);
        collapsedIconPaint.setStyle(Paint.Style.STROKE);
        collapsedIconPaint.setStrokeWidth(dp(1.6f));
        collapsedIconPaint.setStrokeCap(Paint.Cap.ROUND);
        collapsedIconPaint.setStrokeJoin(Paint.Join.ROUND);
        collapsedIconPaint.setColor(0xDDF2E2D8);
        state.setDiag(new StickInputState.Diag() {
            @Override
            public void log(String line) {
                Log.i(STICK_LOG_TAG, line);
            }
        });
        state.setGeometry(0f, 0f, dp(58f), 0f, 0f, dp(58f));
    }

    public void setOnMaskChangedListener(MaskListener maskListener) {
        listener = maskListener;
    }

    public void setLocalActionListener(LocalActionListener actionListener) {
        localListener = actionListener;
    }

    public int getMask() {
        return mask;
    }

    public boolean isSmartMode() {
        return smartMode;
    }

    public boolean isCollapsed() {
        return collapsed;
    }

    /** Hides all controls and shows only the compact top-right mini-button. */
    public void setCollapsed(boolean value) {
        if (collapsed == value) {
            return;
        }
        collapsed = value;
        collapsedPointerId = -1;
        collapsedPressed = false;
        stopAndResetInput(value ? "COLLAPSE" : "EXPAND");
        invalidate();
    }

    public int getUiContext() {
        return uiContext;
    }

    public void setLabels(UiContext.Labels newLabels) {
        if (newLabels == null || newLabels == labels) {
            return;
        }
        labels = newLabels;
        updateLayout();
        invalidate();
    }

    public void setSmartMode(boolean smart) {
        if (smart == smartMode) {
            return;
        }
        smartMode = smart;
        stopAndResetInput("MODE");
        updateLayout();
        invalidate();
    }

    /**
     * Applies the current engine UI context. A held left stick survives button-only
     * changes (e.g. Use/Status appearing or disappearing); held input is reset only when
     * a visible stick actually disappears (WALK -> TABLE/pause).
     */
    public void setUiContext(int ctx) {
        if (ctx == uiContext) {
            return;
        }
        int oldActions = UiContext.visibleActions(uiContext, smartMode);
        uiContext = ctx;
        int newActions = UiContext.visibleActions(uiContext, smartMode);
        if (oldActions == newActions) {
            return;
        }
        int reset = UiContext.contextChangeReset(oldActions, newActions);
        if (reset == UiContext.RESET_ALL) {
            stopAndResetInput("CTX");
        } else if (reset == UiContext.RESET_BUTTONS_ONLY) {
            releaseButtonsOutside(newActions);
        }
        updateLayout();
        invalidate();
    }

    /** Releases held buttons whose action is no longer visible; sticks stay untouched. */
    private void releaseButtonsOutside(int newActions) {
        List<Integer> dropLocal = new ArrayList<>();
        for (Map.Entry<Integer, PadButton> e : localPointers.entrySet()) {
            int action = e.getValue().action;
            if (action != 0 && (newActions & action) == 0) {
                dropLocal.add(e.getKey());
            }
        }
        for (Integer id : dropLocal) {
            PadButton b = localPointers.remove(id);
            if (b != null) {
                b.localPressed = false;
            }
        }
        List<Integer> dropNative = new ArrayList<>();
        for (Map.Entry<Integer, PadButton> e : nativePointerButtons.entrySet()) {
            int action = e.getValue().action;
            if (action != 0 && (newActions & action) == 0) {
                dropNative.add(e.getKey());
            }
        }
        for (Integer id : dropNative) {
            nativePointerButtons.remove(id);
            state.onPointerUp(id);
        }
        if (!dropNative.isEmpty()) {
            syncMask();
        }
    }

    /** Clears pressed state without notifying the listener (caller reapplies buttons). */
    public void resetMask() {
        stopAndResetInput("RESET_MASK");
    }

    private void stopAndResetInput(String reason) {
        // View callbacks (onWindowFocusChanged/onVisibilityChanged/etc.) may run
        // from the super constructor before field initializers create `state`.
        if (state == null) {
            return;
        }
        clearLocalPointers();
        collapsedPointerId = -1;
        collapsedPressed = false;
        state.reset(reason);
        reportAxes();
        if (mask != 0) {
            mask = 0;
            invalidate();
        }
    }

    private void clearLocalPointers() {
        for (PadButton b : localPointers.values()) {
            b.localPressed = false;
        }
        localPointers.clear();
        nativePointerButtons.clear();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        stopAndResetInput("DETACH");
    }

    @Override
    public void onWindowFocusChanged(boolean hasWindowFocus) {
        super.onWindowFocusChanged(hasWindowFocus);
        if (!hasWindowFocus) {
            stopAndResetInput("FOCUS");
        }
    }

    @Override
    protected void onVisibilityChanged(View changedView, int visibility) {
        super.onVisibilityChanged(changedView, visibility);
        if (visibility != VISIBLE && state != null
                && (state.hasActiveStick() || mask != 0 || !localPointers.isEmpty())) {
            stopAndResetInput("VISIBILITY");
        }
    }

    @Override
    public void onWindowVisibilityChanged(int visibility) {
        super.onWindowVisibilityChanged(visibility);
        if (visibility != VISIBLE && state != null
                && (state.hasActiveStick() || mask != 0 || !localPointers.isEmpty())) {
            stopAndResetInput("VISIBILITY");
        }
    }

    private void reportAxes() {
        /* Engine Y convention is inverted relative to screen Y (see pk_main.c normalization). */
        NativeInput.setAxes(state.getAxisLx(), state.getAxisLy(), state.getAxisRx(), state.getAxisRy());
    }

    private void syncMask() {
        int next = state.getMask();
        if (next != mask) {
            mask = next;
            invalidate();
            if (listener != null) {
                listener.onMaskChanged(mask);
            }
        }
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        viewWidth = w;
        viewHeight = h;
        updateLayout();
    }

    private void updateLayout() {
        buttons.clear();
        if (viewWidth <= 0 || viewHeight <= 0) {
            return;
        }
        int actions = UiContext.visibleActions(uiContext, smartMode);
        if (smartMode) {
            buildSmartButtons(actions);
            configureSmartSticks(actions);
        } else {
            buildFullPad();
        }
    }

    private void buildSmartButtons(int actions) {
        float d = density();
        int slot = 0;
        if ((actions & UiContext.ACT_MENU) != 0) {
            addButton(NativeInput.BTN_START, UiContext.ACT_MENU, labels.menu,
                    AnalogLayout.topLeftSlot(slot++, d));
        }
        if ((actions & UiContext.ACT_BACK) != 0) {
            addButton(NativeInput.BTN_CIRCLE, UiContext.ACT_BACK, labels.back,
                    AnalogLayout.topLeftSlot(slot++, d));
        }
        if ((actions & UiContext.ACT_SCROLL) != 0) {
            addButton(NativeInput.BTN_UP, UiContext.ACT_SCROLL, "▲",
                    AnalogLayout.sidePair(viewWidth, viewHeight, d, 1, false));
            addButton(NativeInput.BTN_DOWN, UiContext.ACT_SCROLL, "▼",
                    AnalogLayout.sidePair(viewWidth, viewHeight, d, 1, true));
        }
        if ((actions & UiContext.ACT_HIDE) != 0) {
            addButton(0, UiContext.ACT_HIDE, labels.hide,
                    AnalogLayout.topRightHide(viewWidth, d));
        }
        if ((actions & UiContext.ACT_MODE) != 0) {
            addButton(0, UiContext.ACT_MODE, labels.fullPad,
                    AnalogLayout.topRightMode(viewWidth, d));
        }
    }

    private void configureSmartSticks(int actions) {
        if ((actions & UiContext.ACT_LEFT_STICK) != 0) {
            AnalogLayout.StickGeometry stick =
                    AnalogLayout.walkStick(viewWidth, viewHeight, density());
            state.setGeometry(stick.centerX, stick.centerY, stick.radius,
                    OFFSCREEN, OFFSCREEN, 1f);
        } else {
            state.setGeometry(OFFSCREEN, OFFSCREEN, 1f, OFFSCREEN, OFFSCREEN, 1f);
        }
    }

    private void buildFullPad() {
        float d = density();
        float unit = dp(62f);
        float margin = dp(22f);
        float dpadCx = margin + unit * 1.5f;
        float dpadCy = viewHeight - margin - unit * 1.5f;
        addButton(NativeInput.BTN_UP, UiContext.ACT_DPAD, "▲",
                rect(dpadCx - unit / 2f, dpadCy - unit * 1.5f, unit, unit));
        addButton(NativeInput.BTN_DOWN, UiContext.ACT_DPAD, "▼",
                rect(dpadCx - unit / 2f, dpadCy + unit / 2f, unit, unit));
        addButton(NativeInput.BTN_LEFT, UiContext.ACT_DPAD, "◀",
                rect(dpadCx - unit * 1.5f, dpadCy - unit / 2f, unit, unit));
        addButton(NativeInput.BTN_RIGHT, UiContext.ACT_DPAD, "▶",
                rect(dpadCx + unit / 2f, dpadCy - unit / 2f, unit, unit));

        float actionCx = viewWidth - margin - unit * 1.5f;
        float actionCy = viewHeight - margin - unit * 1.5f;
        addButton(NativeInput.BTN_TRIANGLE, 0, "△",
                rect(actionCx - unit / 2f, actionCy - unit * 1.5f, unit, unit));
        addButton(NativeInput.BTN_CROSS, 0, "✕",
                rect(actionCx - unit / 2f, actionCy + unit / 2f, unit, unit));
        addButton(NativeInput.BTN_SQUARE, 0, "□",
                rect(actionCx - unit * 1.5f, actionCy - unit / 2f, unit, unit));
        addButton(NativeInput.BTN_CIRCLE, 0, "○",
                rect(actionCx + unit / 2f, actionCy - unit / 2f, unit, unit));

        AnalogLayout.MenuButtons menu = AnalogLayout.menuButtons(d);
        addButton(NativeInput.BTN_SELECT, 0, "Select",
                rect(menu.select.left, menu.select.top, menu.select.width, menu.select.height));
        addButton(NativeInput.BTN_START, 0, "Start",
                rect(menu.start.left, menu.start.top, menu.start.width, menu.start.height));

        addButton(0, UiContext.ACT_HIDE, labels.hide,
                AnalogLayout.topRightHide(viewWidth, d));
        addButton(0, UiContext.ACT_MODE, labels.smartPad,
                AnalogLayout.topRightMode(viewWidth, d));

        AnalogLayout.Layout layout = AnalogLayout.calculate(viewWidth, viewHeight, d);
        state.setGeometry(layout.leftStick.centerX, layout.leftStick.centerY, layout.leftStick.radius,
                layout.rightStick.centerX, layout.rightStick.centerY, layout.rightStick.radius);
    }

    private static final class FloatRect {
        final float left;
        final float top;
        final float width;
        final float height;

        FloatRect(float left, float top, float width, float height) {
            this.left = left;
            this.top = top;
            this.width = width;
            this.height = height;
        }
    }

    private static FloatRect rect(float left, float top, float width, float height) {
        return new FloatRect(left, top, width, height);
    }

    private void addButton(int bit, int action, String label, AnalogLayout.ButtonRect r) {
        addButton(bit, action, label, rect(r.left, r.top, r.width, r.height));
    }

    private void addButton(int bit, int action, String label, FloatRect r) {
        PadButton button = new PadButton(bit, action, label);
        button.rect.set(r.left, r.top, r.left + r.width, r.top + r.height);
        buildChamferPath(button);
        buttons.add(button);
    }

    private void buildChamferPath(PadButton button) {
        RectF r = button.rect;
        float c = Math.min(dp(10f), Math.min(r.width(), r.height()) * 0.32f);
        Path p = button.path;
        p.reset();
        p.moveTo(r.left + c, r.top);
        p.lineTo(r.right - c, r.top);
        p.lineTo(r.right, r.top + c);
        p.lineTo(r.right, r.bottom - c);
        p.lineTo(r.right - c, r.bottom);
        p.lineTo(r.left + c, r.bottom);
        p.lineTo(r.left, r.bottom - c);
        p.lineTo(r.left, r.top + c);
        p.close();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (collapsed) {
            drawCollapsedButton(canvas);
            return;
        }
        int actions = UiContext.visibleActions(uiContext, smartMode);
        if ((actions & UiContext.ACT_LEFT_STICK) != 0) {
            state.leftStick().drawStyled(canvas, ringFillPaint, ringStrokePaint,
                    knobFillPaint, knobStrokePaint, innerStrokePaint);
        }
        if ((actions & UiContext.ACT_RIGHT_STICK) != 0) {
            state.rightStick().drawStyled(canvas, ringFillPaint, ringStrokePaint,
                    knobFillPaint, knobStrokePaint, innerStrokePaint);
        }
        for (int i = 0; i < buttons.size(); i++) {
            PadButton button = buttons.get(i);
            boolean pressed = button.bit != 0
                    ? (mask & button.bit) != 0 : button.localPressed;
            fillPaint.setColor(pressed ? PRESSED_COLOR : FILL_COLOR);
            strokePaint.setColor(pressed ? ACCENT_BRIGHT : STROKE_COLOR);
            accentPaint.setColor(ACCENT_BRIGHT);
            canvas.drawPath(button.path, fillPaint);
            canvas.drawPath(button.path, strokeDarkPaint);
            canvas.drawPath(button.path, strokePaint);
            if (pressed) {
                RectF r = button.rect;
                float inset = dp(5f);
                canvas.drawLine(r.left + dp(12f), r.bottom - inset,
                        r.right - dp(12f), r.bottom - inset, accentPaint);
            }
            drawButtonLabel(canvas, button);
        }
    }

    private void drawButtonLabel(Canvas canvas, PadButton button) {
        RectF r = button.rect;
        String text = button.label == null ? "" : button.label;
        if (text.isEmpty()) {
            return;
        }
        float available = Math.max(1f, r.width() - dp(12f));
        float size = text.length() > 3 ? dp(13f) : dp(16f);
        textPaint.setTextSize(size);
        float measured = textPaint.measureText(text);
        if (measured > available && measured > 0f) {
            float scaled = size * available / measured;
            size = Math.max(dp(7f), scaled);
            textPaint.setTextSize(size);
        }
        // Defensive: no other paint draw may leave textPaint with a wrong/transparent color.
        textPaint.setStyle(Paint.Style.FILL);
        textPaint.setColor(TEXT_COLOR);
        textPaint.setShadowLayer(Math.max(1f, dp(1.5f)), 0f, dp(1f),
                UiContext.BUTTON_TEXT_SHADOW_COLOR);
        float baseline = r.centerY() - (textPaint.ascent() + textPaint.descent()) / 2f;
        canvas.drawText(text, r.centerX(), baseline, textPaint);
    }

    /**
     * Called once by {@link TouchRouterLayout} for a new pointer DOWN/POINTER_DOWN.
     * Captures the pointer into the overlay lane if it hits a visible button, the
     * collapsed mini-button or a stick hit circle; returns false so the router sends
     * the pointer to the world lane (swipe look / direct tap).
     */
    public boolean tryCapturePointerDown(int pointerId, float x, float y) {
        if (collapsed) {
            if (collapsedPointerId == -1 && collapsedRect().contains(x, y)) {
                collapsedPointerId = pointerId;
                collapsedPressed = true;
                invalidate();
                return true;
            }
            return false;
        }
        PadButton button = buttonAt(x, y);
        if (button != null && button.bit == 0) {
            localPointers.put(pointerId, button);
            button.localPressed = true;
            invalidate();
            return true;
        }
        int bit = button != null ? button.bit : 0;
        boolean handled = state.onPointerDown(pointerId, x, y, bit);
        if (handled && bit != 0 && button != null) {
            nativePointerButtons.put(pointerId, button);
        }
        syncMask();
        if (handled) {
            if (bit == 0) {
                reportAxes();
            }
            invalidate();
        }
        return handled;
    }

    /** Routes a MOVE sample for a pointer already captured in the overlay lane. */
    public void routeMove(int pointerId, float x, float y) {
        if (collapsed) {
            if (pointerId == collapsedPointerId) {
                boolean pressed = collapsedRect().contains(x, y);
                if (pressed != collapsedPressed) {
                    collapsedPressed = pressed;
                    invalidate();
                }
            }
            return;
        }
        PadButton local = localPointers.get(pointerId);
        if (local != null) {
            local.localPressed = local.rect.contains(x, y);
            invalidate();
            return;
        }
        if (!state.isStickPointer(pointerId) && !state.isButtonPointer(pointerId)) {
            return;
        }
        PadButton over = buttonAt(x, y);
        int bit = over != null ? over.bit : 0;
        state.onPointerMove(pointerId, x, y, bit);
        if (state.isButtonPointer(pointerId)) {
            if (bit != 0 && over != null) {
                nativePointerButtons.put(pointerId, over);
            } else {
                nativePointerButtons.remove(pointerId);
            }
        }
        syncMask();
        if (state.hasActiveStick()) {
            reportAxes();
        }
        invalidate();
    }

    /** Routes POINTER_UP/UP for one pointer already captured in the overlay lane. */
    public void routeUp(int pointerId, float x, float y) {
        if (pointerId == collapsedPointerId) {
            boolean fire = collapsedRect().contains(x, y);
            collapsedPointerId = -1;
            collapsedPressed = false;
            invalidate();
            if (fire && localListener != null) {
                localListener.onShowOverlay();
            }
            return;
        }
        PadButton local = localPointers.remove(pointerId);
        if (local != null) {
            boolean fire = local.rect.contains(x, y);
            local.localPressed = false;
            invalidate();
            if (fire) {
                dispatchLocalAction(local.action);
            }
            return;
        }
        boolean wasStick = state.isStickPointer(pointerId);
        boolean wasButton = state.isButtonPointer(pointerId);
        nativePointerButtons.remove(pointerId);
        state.onPointerUp(pointerId);
        syncMask();
        if (wasStick) {
            reportAxes();
            invalidate();
        } else if (wasButton) {
            invalidate();
        }
    }

    /** ACTION_CANCEL: clear both overlay lanes (buttons, sticks, collapsed press). */
    public void routeCancel() {
        collapsedPointerId = -1;
        collapsedPressed = false;
        clearLocalPointers();
        state.onCancel();
        syncMask();
        reportAxes();
        invalidate();
    }

    private AnalogLayout.ButtonRect collapsedRect() {
        return AnalogLayout.collapsedButton(viewWidth, density());
    }

    private void drawCollapsedButton(Canvas canvas) {
        AnalogLayout.ButtonRect r = collapsedRect();
        if (r.width <= 0f || r.height <= 0f) {
            return;
        }
        RectF rect = new RectF(r.left, r.top, r.right(), r.bottom());
        // 8-gon chamfer matching the overlay plates.
        float c = Math.min(dp(9f), Math.min(rect.width(), rect.height()) * 0.28f);
        Path p = collapsedPath;
        p.reset();
        p.moveTo(rect.left + c, rect.top);
        p.lineTo(rect.right - c, rect.top);
        p.lineTo(rect.right, rect.top + c);
        p.lineTo(rect.right, rect.bottom - c);
        p.lineTo(rect.right - c, rect.bottom);
        p.lineTo(rect.left + c, rect.bottom);
        p.lineTo(rect.left, rect.bottom - c);
        p.lineTo(rect.left, rect.top + c);
        p.close();
        collapsedFillPaint.setColor(collapsedPressed ? 0xCC3B132C : 0x8818121B);
        collapsedStrokePaint.setColor(collapsedPressed ? 0xFFFF4B91 : 0x99E82870);
        canvas.drawPath(p, collapsedFillPaint);
        canvas.drawPath(p, collapsedStrokePaint);

        // Minimalist vector gamepad icon (no text plate): body outline, d-pad cross, 2 buttons.
        float cx = rect.centerX();
        float cy = rect.centerY();
        float s = Math.min(rect.width(), rect.height());
        RectF body = new RectF(cx - s * 0.30f, cy - s * 0.17f,
                cx + s * 0.30f, cy + s * 0.17f);
        collapsedIconPaint.setStyle(Paint.Style.STROKE);
        collapsedIconPaint.setColor(collapsedPressed ? 0xFFFFF8F0 : 0xDDF2E2D8);
        canvas.drawRoundRect(body, s * 0.13f, s * 0.13f, collapsedIconPaint);
        float dx = cx - s * 0.15f;
        float dy = cy;
        canvas.drawLine(dx - s * 0.07f, dy, dx + s * 0.07f, dy, collapsedIconPaint);
        canvas.drawLine(dx, dy - s * 0.07f, dx, dy + s * 0.07f, collapsedIconPaint);
        collapsedIconPaint.setStyle(Paint.Style.FILL);
        canvas.drawCircle(cx + s * 0.15f, cy - s * 0.045f, s * 0.032f, collapsedIconPaint);
        canvas.drawCircle(cx + s * 0.105f, cy + s * 0.05f, s * 0.032f, collapsedIconPaint);
        collapsedIconPaint.setStyle(Paint.Style.STROKE);
    }

    private void dispatchLocalAction(int action) {
        if (localListener == null) {
            return;
        }
        if (action == UiContext.ACT_HIDE) {
            localListener.onHideOverlay();
        } else if (action == UiContext.ACT_MODE) {
            localListener.onToggleSmartMode();
        }
    }

    private PadButton buttonAt(float x, float y) {
        for (int i = 0; i < buttons.size(); i++) {
            PadButton button = buttons.get(i);
            if (button.rect.contains(x, y)) {
                return button;
            }
        }
        return null;
    }

    private int buttonBitAt(float x, float y) {
        PadButton button = buttonAt(x, y);
        return button != null ? button.bit : 0;
    }

    @Override
    public boolean performClick() {
        return super.performClick();
    }

    private float density() {
        float d = getResources().getDisplayMetrics().density;
        return d > 0f ? d : 1f;
    }

    private float dp(float value) {
        return value * density();
    }
}
