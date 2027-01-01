package com.nativeruntimetest;

/**
 * Детерминированные вычисления периода показа/дедлайна в наносекундах.
 * Класс не использует Android API и пригоден для узких тестов.
 */
public final class PresentationClock {
    public static final double DEFAULT_REFRESH_HZ = 60.0;
    public static final long NANOS_PER_SECOND = 1_000_000_000L;

    private PresentationClock() {
    }

    /** Период одного refresh в наносекундах для заданной частоты. */
    public static long framePeriodNanos(double refreshHz) {
        if (!Double.isFinite(refreshHz) || refreshHz <= 0.0) {
            refreshHz = DEFAULT_REFRESH_HZ;
        }
        long period = Math.round(NANOS_PER_SECOND / refreshHz);
        if (period <= 0L) {
            period = Math.round(NANOS_PER_SECOND / DEFAULT_REFRESH_HZ);
        }
        return period;
    }

    /** Дедлайн показа, отсчитываемый от момента начала vsync-цикла. */
    public static long deadlineNanos(long startNanos, double refreshHz) {
        return startNanos + framePeriodNanos(refreshHz);
    }

    /** Обратное преобразование периода в частоту. */
    public static double hzFromPeriodNanos(long periodNanos) {
        if (periodNanos <= 0L) {
            return DEFAULT_REFRESH_HZ;
        }
        return NANOS_PER_SECOND / (double) periodNanos;
    }
}
