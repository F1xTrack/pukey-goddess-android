package com.nativeruntimetest;

/**
 * Детерминированный выбор preferred display mode id по уже полученным данным.
 * Класс не использует Android API и не меняет системные настройки.
 */
public final class RefreshPolicy {
    public static final int NO_MODE_CHANGE = -1;

    /** Целевая верхняя граница частоты обновления. */
    public static final double TARGET_REFRESH_HZ = 120.0;

    /** Допуск на системные значения вроде 120.00001 / 119.88. */
    public static final double REFRESH_TOLERANCE_HZ = 0.5;

    private RefreshPolicy() {
    }

    public static final class Mode {
        public final int id;
        public final int width;
        public final int height;
        public final double refreshRateHz;

        public Mode(int id, int width, int height, double refreshRateHz) {
            this.id = id;
            this.width = width;
            this.height = height;
            this.refreshRateHz = refreshRateHz;
        }

        @Override
        public String toString() {
            return "Mode{id=" + id + ", width=" + width + ", height=" + height
                    + ", refreshRateHz=" + refreshRateHz + "}";
        }
    }

    public static int preferredDisplayModeId(Mode[] modes, int currentModeId,
            int physicalWidth, int physicalHeight) {
        if (modes == null || physicalWidth <= 0 || physicalHeight <= 0) {
            return NO_MODE_CHANGE;
        }

        Mode best = null;
        Mode current = null;
        for (Mode mode : modes) {
            if (mode == null || mode.id < 0 || mode.width <= 0 || mode.height <= 0
                    || !Double.isFinite(mode.refreshRateHz) || mode.refreshRateHz <= 0.0) {
                continue;
            }
            if (mode.id == currentModeId) {
                current = mode;
            }
            if (mode.width != physicalWidth || mode.height != physicalHeight) {
                continue;
            }
            if (mode.refreshRateHz > TARGET_REFRESH_HZ + REFRESH_TOLERANCE_HZ) {
                continue;
            }
            if (best == null
                    || mode.refreshRateHz > best.refreshRateHz + 1e-9
                    || (Math.abs(mode.refreshRateHz - best.refreshRateHz) <= 1e-9
                            && mode.id < best.id)) {
                best = mode;
            }
        }

        if (best == null) {
            return NO_MODE_CHANGE;
        }

        if (current != null && current.width == physicalWidth
                && current.height == physicalHeight
                && Double.isFinite(current.refreshRateHz)
                && current.refreshRateHz > 0.0
                && current.refreshRateHz + 1e-9 >= best.refreshRateHz) {
            return NO_MODE_CHANGE;
        }
        return best.id;
    }

}