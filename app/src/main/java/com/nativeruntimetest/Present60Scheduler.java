package com.nativeruntimetest;

// Планировщик ЗАПРОСОВ показа: 30/60/120 на РЕАЛЬНЫХ временных метках
// Choreographer.frameTimeNanos, независимо от запрошенного/текущего display Hz.
// request != swap != presented. Единый tryRequest(timestamp).
// Частота режима (refreshHz) только информационная для getRefreshHz/совместимости;
// в расчёте темпа она не участвует (нет деления TARGET_HZ/refreshHz).
public final class Present60Scheduler {
    /** Historical default target (60); kept for compatibility. */
    public static final double TARGET_HZ = 60.0;
    public static final long NANOS_PER_SECOND = 1_000_000_000L;
    public static final long TARGET_PERIOD_NANOS = Math.round(NANOS_PER_SECOND / TARGET_HZ); // 16666667
    public static final double REFRESH_TOLERANCE_HZ = 0.5;
    public static final long CALLBACK_GAP_RESET_NANOS = 100_000_000L; // 100 ms
    public static final long SWAP_MARGIN_NANOS = 2_000_000L;
    public static final double MIN_TARGET_HZ = 30.0;
    public static final double MAX_TARGET_HZ = 120.0;
    public static final double DEFAULT_TARGET_HZ = 60.0;
    // Допуск на округление наносекунд (16.7 нс при 60 Гц) и малые дрожания
    // у границы фазы; не искажает темп 60.24 Гц и выше.
    private static final double SHOW_EPSILON = 1e-6;

    private final Object lock = new Object();

    private double refreshHz;
    private long refreshPeriodNanos;
    /** Current target output rate (30..120, default 60): set from the game's Frame Rate setting. */
    private double targetHz = DEFAULT_TARGET_HZ;
    private long targetPeriodNanos = TARGET_PERIOD_NANOS;
    private double phase;
    private long lastFrameTimeNanos;
    private boolean hasLastFrameTime;
    private long lastShowTimeNanos;
    private boolean hasLastShow;
    private boolean paused;
    private boolean requestPending;
    private boolean gameFrameInProgress;
    private long pendingRequestSerial;
    private long completedRequestSerial;
    private long requestSerial;
    private boolean hasShownOnce;
    private long generation;
    private long requestAttemptCount;
    private long drawCompletedCount;
    private long lastFrameGeneration;

    public Present60Scheduler(double refreshHz) {
        synchronized (lock) {
            setRefreshRateLocked(refreshHz, 0L);
        }
    }

    public Present60Scheduler() {
        this(60.0);
    }

    public void setRefreshRate(double hz, long nowNanos) {
        synchronized (lock) {
            setRefreshRateLocked(hz, nowNanos);
        }
    }

    /**
     * Sets the target output rate (Frame Rate setting: 30 / 60 / 120). Values are
     * clamped to 30..120; invalid input falls back to 60. Takes effect immediately
     * on the next vsync callback without bumping the generation or dropping a
     * pending request.
     */
    public void setTargetHz(double hz) {
        synchronized (lock) {
            double v = hz;
            if (!Double.isFinite(v) || v <= 0.0) {
                v = DEFAULT_TARGET_HZ;
            }
            if (v < MIN_TARGET_HZ) {
                v = MIN_TARGET_HZ;
            } else if (v > MAX_TARGET_HZ) {
                v = MAX_TARGET_HZ;
            }
            if (v == targetHz) {
                return;
            }
            targetHz = v;
            targetPeriodNanos = Math.max(1L, Math.round(NANOS_PER_SECOND / v));
            // Restart phase accumulation so the new rate is reached without an
            // old-target fractional carry; no catch-up burst is emitted.
            phase = 0.0;
        }
    }

    public double getTargetHz() {
        synchronized (lock) {
            return targetHz;
        }
    }

    private void setRefreshRateLocked(double hz, long nowNanos) {
        if (!Double.isFinite(hz) || hz <= 0.0) {
            hz = 60.0;
        }
        refreshHz = hz;
        refreshPeriodNanos = Math.round(NANOS_PER_SECOND / hz);
        if (refreshPeriodNanos <= 0L) {
            refreshPeriodNanos = Math.round(NANOS_PER_SECOND / 60.0);
        }
        generation++;
        paused = false;
        requestPending = false;
        pendingRequestSerial = 0L;
        hasShownOnce = false;
        phase = 0.0;
        hasLastShow = false;
        lastShowTimeNanos = 0L;
        hasLastFrameTime = false;
        lastFrameTimeNanos = 0L;
        lastFrameGeneration = generation;
        // nowNanos оставлен для совместимости API: база темпа всегда реальный
        // frameTimeNanos первого callback, а не системное время вызова.
    }

    public void resize(double hz, long nowNanos) {
        setRefreshRate(hz, nowNanos);
    }

    /** Сброс темпа/генерации без привязки к частоте дисплея (surface change). */
    public void resetPacing(long nowNanos) {
        synchronized (lock) {
            generation++;
            paused = false;
            requestPending = false;
            pendingRequestSerial = 0L;
            hasShownOnce = false;
            phase = 0.0;
            hasLastShow = false;
            lastShowTimeNanos = 0L;
            hasLastFrameTime = false;
            lastFrameTimeNanos = 0L;
            lastFrameGeneration = generation;
        }
    }

    public void pause() {
        synchronized (lock) {
            generation++;
            paused = true;
            requestPending = false;
            pendingRequestSerial = 0L;
            phase = 0.0;
            hasLastFrameTime = false;
            lastFrameTimeNanos = 0L;
            hasLastShow = false;
            lastFrameGeneration = generation;
        }
    }

    public void resume(long nowNanos) {
        synchronized (lock) {
            generation++;
            paused = false;
            requestPending = false;
            pendingRequestSerial = 0L;
            phase = 0.0;
            hasLastShow = false;
            hasLastFrameTime = false;
            lastFrameTimeNanos = 0L;
            lastFrameGeneration = generation;
        }
    }

    public void reset() {
        synchronized (lock) {
            generation++;
            paused = false;
            requestPending = false;
            pendingRequestSerial = 0L;
            hasShownOnce = false;
            phase = 0.0;
            hasLastShow = false;
            hasLastFrameTime = false;
            lastShowTimeNanos = 0L;
            lastFrameTimeNanos = 0L;
            lastFrameGeneration = generation;
            requestAttemptCount = 0L;
            drawCompletedCount = 0L;
            requestSerial = 0L;
            completedRequestSerial = 0L;
        }
    }

    /**
     * Единый атомарный запрос. Возвращает true, если нужно вызвать requestRender().
     * onVsync оставлен для совместимости и делегирует сюда.
     */
    public boolean tryRequest(long frameTimeNanos) {
        return tryRequestToken(frameTimeNanos) != 0L;
    }

    /**
     * Атомарная выдача токена запроса. Возвращает 0, если запрос не нужен.
     * Токен нужно передать в completeDraw(generation, token) для устранения TOCTOU.
     *
     * Темп считается по фактическим интервалам frameTimeNanos:
     * phase += dt * 60, показ при phase >= 1; лишние целые периоды сбрасываются
     * (никаких серий-догонов после пропусков vsync), один запрос на callback.
     */
    public long tryRequestToken(long frameTimeNanos) {
        synchronized (lock) {
            if (paused) {
                return 0L;
            }
            if (lastFrameGeneration != generation) {
                // stale callback from previous generation: ignore
                return 0L;
            }

            boolean showThis;
            if (!hasLastFrameTime) {
                // Первый реальный callback после старта/resume: одна выдача сразу,
                // фаза отсчитывается от этой метки. Запрошенный display Hz не влияет.
                lastFrameTimeNanos = frameTimeNanos;
                hasLastFrameTime = true;
                lastFrameGeneration = generation;
                phase = 0.0;
                showThis = true;
            } else {
                long gap = frameTimeNanos - lastFrameTimeNanos;
                if (gap < 0L || gap > CALLBACK_GAP_RESET_NANOS) {
                    // Сброс часов назад или долгая пауза: перезапуск фазы, максимум
                    // один запрос сейчас, без накопленного долга.
                    phase = 0.0;
                    hasLastShow = false;
                    requestPending = false;
                    pendingRequestSerial = 0L;
                    lastFrameTimeNanos = frameTimeNanos;
                    lastFrameGeneration = generation;
                    showThis = true;
                } else {
                    double increment = ((double) gap * targetHz)
                            / (double) NANOS_PER_SECOND;
                    phase += increment;
                    showThis = (phase + SHOW_EPSILON) >= 1.0;
                    if (showThis) {
                        // Один запрос на callback; все целые периоды сверх него
                        // сбрасываются (нет накопленного долга/серии догонов
                        // после пропусков vsync и на 30 Гц), дробный остаток
                        // сохраняет средний темп 60 Гц при дрожании.
                        phase -= 1.0;
                        if (phase < 0.0) {
                            phase = 0.0;
                        } else if (phase >= 1.0) {
                            phase -= Math.floor(phase);
                        }
                    }
                    lastFrameTimeNanos = frameTimeNanos;
                    lastFrameGeneration = generation;
                }
            }

            if (requestPending) {
                if (phase > 1.0) {
                    phase = 0.999999;
                }
                return 0L;
            }

            if (showThis) {
                requestPending = true;
                requestSerial++;
                pendingRequestSerial = requestSerial;
                requestAttemptCount++;
                hasShownOnce = true;
                lastShowTimeNanos = frameTimeNanos;
                hasLastShow = true;
                return pendingRequestSerial;
            }
            return 0L;
        }
    }

    public boolean onVsync(long frameTimeNanos) {
        return tryRequest(frameTimeNanos);
    }

    /**
     * Честный счётчик завершений onDrawFrame/попыток. Не обещает post-swap.
     * Вызывать из onDrawFrame после возврата (до eglSwapBuffers).
     */
    public void completeDraw() {
        synchronized (lock) {
            completeDrawLocked(generation, 0L);
        }
    }

    public void completeDraw(long completedGeneration) {
        synchronized (lock) {
            completeDrawLocked(completedGeneration, 0L);
        }
    }

    public void completeDraw(long completedGeneration, long requestToken) {
        synchronized (lock) {
            completeDrawLocked(completedGeneration, requestToken);
        }
    }

    /**
     * Штатная игра: один вызов на ожидающий запрос, без бюджета дополнительных
     * кадров. Вызывать на GL-потоке после проверок готовности движка и контекста.
     * true означает возврат из render, а не swap или фактический показ.
     */
    public boolean renderPendingFrame(Runnable render) {
        final long drawGeneration;
        final long token;
        synchronized (lock) {
            if (paused || !requestPending || gameFrameInProgress) {
                return false;
            }
            gameFrameInProgress = true;
            drawGeneration = generation;
            token = pendingRequestSerial;
        }
        boolean finished = false;
        try {
            // Не удерживаем lock во время JNI: UI может поставить игру на паузу.
            render.run();
            finished = true;
            return true;
        } finally {
            synchronized (lock) {
                gameFrameInProgress = false;
                if (finished) {
                    completeDrawLocked(drawGeneration, token);
                } else if (generation == drawGeneration && pendingRequestSerial == token) {
                    // При исключении не повторять тот же кадр и не считать его завершённым.
                    requestPending = false;
                    pendingRequestSerial = 0L;
                }
            }
        }
    }

    private void completeDrawLocked(long completedGeneration, long requestToken) {
        if (completedGeneration != generation) {
            return;
        }
        if (!requestPending) {
            return;
        }
        if (requestToken != 0L && requestToken != pendingRequestSerial) {
            return;
        }
        if (pendingRequestSerial == completedRequestSerial) {
            return;
        }
        requestPending = false;
        completedRequestSerial = pendingRequestSerial;
        drawCompletedCount++;
    }

    /**
     * Бюджет дополнительных рендеров до ближайшего выбранного слота показа.
     * Учитывает короткие/длинные слоты.
     */
    public long additionalRenderBudgetNanos(long nowNanos) {
        synchronized (lock) {
            long deadline;
            if (hasLastShow) {
                deadline = lastShowTimeNanos + targetPeriodNanos;
            } else {
                deadline = nowNanos + targetPeriodNanos;
            }
            long budget = deadline - nowNanos - SWAP_MARGIN_NANOS;
            if (budget < 0L) {
                budget = 0L;
            }
            return budget;
        }
    }

    public boolean isRequestPending() {
        synchronized (lock) {
            return requestPending;
        }
    }

    public long getGeneration() {
        synchronized (lock) {
            return generation;
        }
    }

    public long getRequestAttemptCount() {
        synchronized (lock) {
            return requestAttemptCount;
        }
    }

    public long getDrawCompletedCount() {
        synchronized (lock) {
            return drawCompletedCount;
        }
    }

    public long getPendingRequestSerial() {
        synchronized (lock) {
            return pendingRequestSerial;
        }
    }

    // Atomic snapshot of the current pending request. Returns null if there is no
    // pending request. Generation and token come from the same lock acquisition,
    // so a concurrent pause/resume cannot split them.
    public static final class DrawRequest {
        public final long generation;
        public final long token;

        public DrawRequest(long generation, long token) {
            this.generation = generation;
            this.token = token;
        }
    }

    public DrawRequest getDrawRequest() {
        synchronized (lock) {
            if (!requestPending) {
                return null;
            }
            return new DrawRequest(generation, pendingRequestSerial);
        }
    }

    public long getLastShowTimeNanos() {
        synchronized (lock) {
            return lastShowTimeNanos;
        }
    }

    public double getPhase() {
        synchronized (lock) {
            return phase;
        }
    }

    public double getRefreshHz() {
        synchronized (lock) {
            return refreshHz;
        }
    }
}
