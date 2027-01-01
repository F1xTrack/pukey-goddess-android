package com.nativeruntimetest;

import android.app.Application;

/**
 * Точка входа процесса: ставит файловый диагностический логгер как можно
 * раньше, до {@code MainActivity.onCreate()}. Любая ошибка логгера глушится,
 * чтобы диагностика никогда не могла уронить игру.
 */
public final class PukeyApplication extends Application {
    @Override
    public void onCreate() {
        try {
            CrashFileLogger.init(this);
        } catch (Throwable ignored) {
            // Диагностика не должна влиять на запуск игры.
        }
        super.onCreate();
    }
}
