# EGL Resume / Home→Resume lifecycle

Статус: реализовано частично (обычная пауза + распознавание потери EGL + интегрированный guard).

Интеграция (HEAD 9069918):
- `app/src/main/java/com/nativeruntimetest/EglLifecycleGuard.java` — чистая Java-модель переходов (host-тестируемая).
- `MainActivity.java` вызывает `eglGuard.onResume/onPause/onDestroy/onSurfaceCreated/onSurfaceChanged/onDrawFrame`; native resume/init/shutdown/pause только через guard.
- Потеря контекста: `handleEglContextLost()` один раз останавливает Choreographer, scheduler и показывает сообщение в `statusView`.

Источники: `app/src/main/java/com/nativeruntimetest/MainActivity.java`, `AndroidVideoPlayer.java`, `app/src/main/cpp/engine/pk_main.c`.

## Что сделано

- `MainActivity.java:93`: `glView.setPreserveEGLContextOnPause(true)`, чтобы обычный Home→Resume не уничтожал EGL context.
- `MainActivity.java` поля `eglGeneration`, `eglContextLost`: `onSurfaceCreated` увеличивает поколение; повторный вызов после первого означает реальную потерю context (`eglContextLost=true`, `AndroidVideoPlayer.setGlContextLost(true)`).
- `MainActivity.java` `onDrawFrame`: при `eglContextLost` возвращает управление без обращения к stale GL id и без `NativeEngine.init`.
- `MainActivity.java` `onResume`: при потере context не вызывает `NativeEngine.resume()` и оставляет `enginePaused=true`; при сохранённом context вызывает `NativeEngine.resume()`.
- `pk_main.c` `pk_android_pause/resume`: дополнительно ставят паузу/снимают паузу аудио (`pk_audio_pause`) и видео (`pk_video_pause`), `pk_android_resume` сбрасывает `ui_t_prev`.
- `AndroidVideoPlayer.java`: `glContextLost` guard в `update()` и `drainFrame()`, чтобы не вызывать `updateTexImage` на старом `SurfaceTexture`.

## Ограничение / незакрытый барьер

При реальной потере EGL context полное восстановление GL-ресурсов движка не реализовано: `NativeEngine.init` возвращается рано из-за `g_initialized` (`pk_main.c:3238`), а повторная инициализация всего уровня не выполняется. В этом случае приложение остаётся в безопасной паузе без падения и без `glDelete` старых id, но рендеринг не восстанавливается до перезапуска процесса/активности. Полное восстановление требует отдельного GL-reinit path, который не входит в этот минимальный набор.

## Проверка

- `.\gradlew.bat :app:assembleDebug :app:lintDebug --offline`
- `git diff --check`
- Статические тесты `tools/tests/lifecycle/resume-guard.ps1`.