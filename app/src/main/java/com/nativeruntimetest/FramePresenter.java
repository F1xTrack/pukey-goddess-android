package com.nativeruntimetest;

/**
 * Чистая логика планировщика: сколько реальных рендеров можно успеть
 * выполнить в один цикл показа. Не использует Android/GL API.
 */
public final class FramePresenter {
    /** Запас на swap/present и служебные операции. */
    public static final long SWAP_MARGIN_NANOS = 2_000_000L;

    private long emaFrameNanos = 16_666_667L;
    private int framesThisVsync = 0;
    private long vsyncStartNanos = 0L;
    private long deadlineNanos = 0L;
    private long swapCount = 0L;

    public void beginVsync(long nowNanos, double refreshHz) {
        vsyncStartNanos = nowNanos;
        deadlineNanos = PresentationClock.deadlineNanos(nowNanos, refreshHz);
        framesThisVsync = 0;
    }

    public long deadlineNanos() {
        return deadlineNanos;
    }

    public long vsyncStartNanos() {
        return vsyncStartNanos;
    }

    public int framesThisVsync() {
        return framesThisVsync;
    }

    public long estimatedFrameNanos() {
        return emaFrameNanos;
    }

    public long swapCount() {
        return swapCount;
    }

    /**
     * Можно ли начать ещё один реальный рендер.
     * Первый кадр разрешается всегда (даже при тяжёлой сцене — один кадр).
     * Последующие — только если есть время с запасом и GPU очередь свободна.
     */
    public boolean canRenderAnother(long nowNanos, boolean gpuReady) {
        if (framesThisVsync == 0) {
            return true;
        }
        if (!gpuReady) {
            return false;
        }
        if (nowNanos >= deadlineNanos - SWAP_MARGIN_NANOS) {
            return false;
        }
        long estimatedEnd = nowNanos + emaFrameNanos;
        return estimatedEnd <= deadlineNanos - SWAP_MARGIN_NANOS;
    }

    /** Учитывает длительность только что завершённого реального рендера. */
    public void recordFrame(long durationNanos) {
        framesThisVsync++;
        if (durationNanos <= 0L) {
            return;
        }
        if (emaFrameNanos <= 0L) {
            emaFrameNanos = durationNanos;
        } else {
            // Адаптивная оценка: среднее с последним кадром, чтобы быстро
            // реагировать на изменение нагрузки и не накапливать задержку.
            emaFrameNanos = (emaFrameNanos + durationNanos) / 2L;
        }
        if (emaFrameNanos <= 0L) {
            emaFrameNanos = 1L;
        }
    }

    public void incrementSwap() {
        swapCount++;
    }

    /** Сброс состояния для новой сессии/паузы. */
    public void reset() {
        framesThisVsync = 0;
        vsyncStartNanos = 0L;
        deadlineNanos = 0L;
        emaFrameNanos = 16_666_667L;
    }
}
