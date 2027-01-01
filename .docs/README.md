# Индекс документации

Единый индекс документации проекта Pukey Goddess Droid (Android runtime). Все ссылки относительные; локальные отчёты `analysis/` в Git не хранятся.

## Входные точки
- Проект: [../README.md](../README.md)
- Шаблоны: [templates/adr.md](templates/adr.md), [templates/guide.md](templates/guide.md)

## Архитектура (`architecture/`, 47 страниц)
- [analog-input.md](architecture/analog-input.md)
- [android-app-lifecycle.md](architecture/android-app-lifecycle.md)
- [android-camera-gain.md](architecture/android-camera-gain.md)
- [android-dxt.md](architecture/android-dxt.md)
- [android-engine-jni.md](architecture/android-engine-jni.md)
- [android-fps-labels.md](architecture/android-fps-labels.md)
- [android-glass-touch.md](architecture/android-glass-touch.md)
- [android-gles.md](architecture/android-gles.md)
- [android-platform.md](architecture/android-platform.md)
- [android-quit-lifecycle.md](architecture/android-quit-lifecycle.md)
- [android-save-delete.md](architecture/android-save-delete.md)
- [android-saves.md](architecture/android-saves.md)
- [android-video-clock.md](architecture/android-video-clock.md)
- [android-viewport.md](architecture/android-viewport.md)
- [audio-video-plan.md](architecture/audio-video-plan.md)
- [egl-resume.md](architecture/egl-resume.md)
- [engine-audio.md](architecture/engine-audio.md)
- [engine-core.md](architecture/engine-core.md)
- [engine-core-g1.md](architecture/engine-core-g1.md)
- [engine-core-g2.md](architecture/engine-core-g2.md)
- [engine-core-g3.md](architecture/engine-core-g3.md)
- [engine-core-g3a.md](architecture/engine-core-g3a.md)
- [engine-core-g3b.md](architecture/engine-core-g3b.md)
- [engine-game.md](architecture/engine-game.md)
- [engine-main.md](architecture/engine-main.md)
- [engine-main-plan.md](architecture/engine-main-plan.md)
- [engine-gfx-post.md](architecture/engine-gfx-post.md)
- [engine-gfx-services.md](architecture/engine-gfx-services.md)
- [engine-gfx-tex.md](architecture/engine-gfx-tex.md)
- [engine-gfx-ui.md](architecture/engine-gfx-ui.md)
- [engine-gfx-uiw.md](architecture/engine-gfx-uiw.md)
- [engine-gfx-world.md](architecture/engine-gfx-world.md)
- [engine-port-plan.md](architecture/engine-port-plan.md)
- [gles-capabilities.md](architecture/gles-capabilities.md)
- [gles3-backend-plan.md](architecture/gles3-backend-plan.md)
- [gles3-shaders-post.md](architecture/gles3-shaders-post.md)
- [gles3-shaders-ui-world.md](architecture/gles3-shaders-ui-world.md)
- [input-edge.md](architecture/input-edge.md)
- [native-files.md](architecture/native-files.md)
- [refresh-policy.md](architecture/refresh-policy.md)
- [restart-gl.md](architecture/restart-gl.md)
- [restart-video.md](architecture/restart-video.md)
- [restart-workers.md](architecture/restart-workers.md)
- [saf-data-importer.md](architecture/saf-data-importer.md)
- [saf-lifecycle.md](architecture/saf-lifecycle.md)
- [third-party-binkaudio.md](architecture/third-party-binkaudio.md)
- [third-party-ooz.md](architecture/third-party-ooz.md)

## Руководства (`guides/`, 10 страниц)
- [android-window-checks.md](guides/android-window-checks.md)
- [device-lease.md](guides/device-lease.md)
- [device-tests.md](guides/device-tests.md)
- [drink-host.md](guides/drink-host.md)
- [frame-measurement.md](guides/frame-measurement.md)
- [jni-smoke.md](guides/jni-smoke.md)
- [saf-import-safety.md](guides/saf-import-safety.md)
- [save-flow.md](guides/save-flow.md)
- [visual-parity.md](guides/visual-parity.md)
- [world-hitch-debug.md](guides/world-hitch-debug.md)

## Решения (`decisions/`, 1 страница)
- [0001-upstream-engine-import.md](decisions/0001-upstream-engine-import.md)

## Шаблоны (`templates/`, 2 страницы)
- [adr.md](templates/adr.md)
- [guide.md](templates/guide.md)

## Релиз (`release/`, 1 страница)
- [1.0.md](release/1.0.md)

## Проверка ссылок
- Страниц: 62 (включая этот индекс).
- Внутренних ссылок проверено: 333.
- Битые ссылки: 1 — `architecture/engine-main.md` → `../../analysis/main-c-audit.md` (локальный отчёт, не в Git; страница чужая, не исправлялась).
- Локальные артефакты/отчёты в `analysis/` в Git не хранятся.

## Лицензии и сторонний код
- См. [../LICENSE](../LICENSE), [../THIRD_PARTY.md](../THIRD_PARTY.md).
