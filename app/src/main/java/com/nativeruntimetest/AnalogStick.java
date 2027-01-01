package com.nativeruntimetest;

import android.graphics.Canvas;
import android.graphics.Paint;

/**
 * State and math for one on-screen analog stick.
 *
 * The stick reports normalized coordinates in [-1..1] with X increasing to the
 * right and Y increasing upward. It applies a radial limit but intentionally
 * no dead zone: the native side already applies {@code stick()} and
 * {@code pk_deadzone_radial()} exactly once.
 */
public final class AnalogStick {
    /**
     * Soft capture margin: DOWN within {@code HIT_RADIUS_FACTOR * radius} grabs the stick.
     * The visible circle stays {@code radius}; deflection is still radially clamped to 1.
     */
    public static final float HIT_RADIUS_FACTOR = 1.35f;

    private float centerX;
    private float centerY;
    private float radius;
    private float hitRadius;
    private int pointerId = -1;
    private boolean active;
    private float valueX;
    private float valueY;
    private float knobX;
    private float knobY;

    public AnalogStick(float centerX, float centerY, float radius) {
        setGeometry(centerX, centerY, radius);
    }

    public void setGeometry(float centerX, float centerY, float radius) {
        this.centerX = centerX;
        this.centerY = centerY;
        this.radius = radius > 1f ? radius : 1f;
        this.hitRadius = this.radius * HIT_RADIUS_FACTOR;
        if (!active) {
            knobX = this.centerX;
            knobY = this.centerY;
        }
    }

    public float getCenterX() {
        return centerX;
    }

    public float getCenterY() {
        return centerY;
    }

    public float getRadius() {
        return radius;
    }

    /** Radius of the DOWN capture circle (visible radius times {@link #HIT_RADIUS_FACTOR}). */
    public float getHitRadius() {
        return hitRadius;
    }

    public boolean isActive() {
        return active;
    }

    public int getPointerId() {
        return pointerId;
    }

    public float getValueX() {
        return valueX;
    }

    public float getValueY() {
        return valueY;
    }

    public float getKnobX() {
        return knobX;
    }

    public float getKnobY() {
        return knobY;
    }

    /** Visible (drawn) circle test; capture uses {@link #hitTest} instead. */
    public boolean contains(float x, float y) {
        return within(x, y, radius);
    }

    /**
     * DOWN capture test: the visible circle plus a soft margin up to {@code hitRadius}.
     * A touch in the margin (1.0R..1.35R) still starts the stick; the deflection vector
     * is radially clamped to 1 by {@link #update}.
     */
    public boolean hitTest(float x, float y) {
        return within(x, y, hitRadius);
    }

    private boolean within(float x, float y, float maxRadius) {
        float dx = x - centerX;
        float dy = y - centerY;
        return dx * dx + dy * dy <= maxRadius * maxRadius;
    }

    public boolean start(int pointerId, float x, float y) {
        if (active) {
            return false;
        }
        this.pointerId = pointerId;
        active = true;
        update(x, y);
        return true;
    }

    public void move(float x, float y) {
        if (!active) {
            return;
        }
        update(x, y);
    }

    public boolean release(int pointerId) {
        if (!active || this.pointerId != pointerId) {
            return false;
        }
        reset();
        return true;
    }

    public void cancel() {
        reset();
    }

    public void reset() {
        active = false;
        pointerId = -1;
        valueX = 0f;
        valueY = 0f;
        knobX = centerX;
        knobY = centerY;
    }

    private void update(float x, float y) {
        float[] v = normalize(x - centerX, y - centerY, radius);
        valueX = v[0];
        valueY = v[1];
        knobX = centerX + valueX * radius;
        knobY = centerY - valueY * radius;
    }

    public static float[] normalize(float dx, float dy, float radius) {
        float[] out = new float[2];
        if (radius <= 0f) {
            return out;
        }
        float nx = dx / radius;
        float ny = -dy / radius; // screen Y grows downward; stick Y grows upward
        float magnitude = (float) Math.hypot(nx, ny);
        if (magnitude > 1f) {
            nx /= magnitude;
            ny /= magnitude;
        }
        out[0] = nx;
        out[1] = ny;
        return out;
    }

    public void draw(Canvas canvas, Paint basePaint, Paint knobPaint) {
        canvas.drawCircle(centerX, centerY, radius, basePaint);
        canvas.drawCircle(knobX, knobY, radius * 0.35f, knobPaint);
    }

    /**
     * Styled draw for the PUKEY GODDESS palette: dark burgundy ring with a magenta rim,
     * cream inner hint and a dark-magenta knob with a cream outline (no yellow knob).
     * Paints are owned/preconfigured by the overlay view (no allocations here).
     */
    public void drawStyled(Canvas canvas, Paint ringFill, Paint ringStroke,
                           Paint knobFill, Paint knobStroke, Paint innerStroke) {
        canvas.drawCircle(centerX, centerY, radius, ringFill);
        canvas.drawCircle(centerX, centerY, radius, ringStroke);
        if (innerStroke != null) {
            canvas.drawCircle(centerX, centerY, radius * 0.72f, innerStroke);
        }
        float knobRadius = radius * 0.36f;
        canvas.drawCircle(knobX, knobY, knobRadius, knobFill);
        canvas.drawCircle(knobX, knobY, knobRadius, knobStroke);
    }
}