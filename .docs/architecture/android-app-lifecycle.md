# Android UI и жизненный цикл приложения

**Статус:** предложено; реальный запуск на устройстве не выполнялся.

**Источник:** [MainActivity.java](../../app/src/main/java/com/nativeruntimetest/MainActivity.java), [TouchGLSurfaceView.java](../../app/src/main/java/com/nativeruntimetest/TouchGLSurfaceView.java), [GamepadOverlayView.java](../../app/src/main/java/com/nativeruntimetest/GamepadOverlayView.java), [activity_main.xml](../../app/src/main/res/layout/activity_main.xml), [strings.xml](../../app/src/main/res/values/strings.xml), [SafDataImporter.java](../../app/src/main/java/com/nativeruntimetest/SafDataImporter.java), [NativeEngine.java](../../app/src/main/java/com/nativeruntimetest/NativeEngine.java), [NativeInput.java](../../app/src/main/java/com/nativeruntimetest/NativeInput.java), [GamepadMapper.java](../../app/src/main/java/com/nativeruntimetest/GamepadMapper.java), [saf-data-importer.md](saf-data-importer.md).

## Контракт запуска
- `MainActivity.onCreate`: `NativeFiles.setSaveDir(getFilesDir())`; при `SafDataImporter.hasImportedData(getFilesDir())` — `NativeFiles.setDataRootDir(getDataDir(getFilesDir()))` и сразу режим движка, иначе стартовая панель поверх тестовой сцены `NativeBridge`.
- Кнопка «Выбрать папку с данными» запускает `ACTION_OPEN_DOCUMENT_TREE` с флагами READ|WRITE (для опционального удаления); persistable-грант берётся с fallback на read-only, при отказе остаётся временный грант сессии.
- Импорт: `SafDataImporter.importFromTree` в `ExecutorService`, статус «Импорт: X / Y…», кнопка выбора отключена; `onDestroy` отменяет импорт (`AtomicBoolean`) и гасит executor.
- Успех (`result.ok` повторно подтверждён `hasImportedData`) → `NativeFiles.setDataRootDir(result.targetDir)` → диалог «Удалить исходную папку?»: negative «Оставить», positive «Удалить» (фоном `deleteSourceTreeAfterVerifiedImport`, при `false` — Toast и статус без краша), отмена диалога = «Оставить»; затем грант освобождается и вызывается `enterEngineMode()`.
- Реальный движок: `NativeRenderer` на GL-потоке `NativeEngine.init(w, h)` → `NativeEngine.resize(w, h)` → `NativeEngine.frame()`; при `init == false` — `NativeEngine.lastError()` на панели статуса, движок не активен, рендерер возвращается к тестовой сцене; `engineInitialized` открывается только после успешного `init`.

## Ввод и жизненный цикл
- `TouchGLSurfaceView`: тестовый режим шлёт `NativeBridge.touch`; режим движка шлёт мультитач (`DOWN/POINTER_DOWN/MOVE/POINTER_UP/UP/CANCEL`) в `NativeInput.touchDown/Move/Up` в координатах логического экрана 1920×1080 (fit без растяжения, касания в полосах игнорируются, активные указатели ограничиваются краями). `performClick()` сохранён: короткий tap вызывает его без дубля, активация доступностью отправляет касание в центр.
- `MainActivity.dispatchKeyEvent`: `GamepadMapper` → `NativeInput.setButtons(mask)` для игровых клавиш при активном движке; маска объединяется по `|` с `GamepadOverlayView.getMask()`.
- `GamepadOverlayView`: полупрозрачные D-pad, △/○/□/✕, Select/Start; переключатель «Кнопки»/«Скрыть кнопки» в верхнем углу; при скрытии маска сбрасывается.
- `onPause`: `NativeInput.reset()`, `gamepad.clear()`, `overlayView.resetMask()`, `NativeEngine.pause()` (или `NativeBridge.pause()`), `glView.onPause()`; `onResume`: `NativeEngine.resume()` (или `NativeBridge.resume()`), `glView.onResume()`, повторный immersive; `onDestroy`: `NativeEngine.shutdown()`. Вызовы `NativeEngine.pause/resume/shutdown` выполняются только после успешного `init` (`renderer.isInitialized()`). URI и пути не логируются.
- Immersive: `WindowInsetsController` на API 30+, `SYSTEM_UI_FLAG_IMMERSIVE_STICKY` ниже; энергосбережение и настройки дисплея не меняются.

## Ограничения и проверки
- Реальные провайдеры SAF могут не давать write/persistable grant или `FLAG_SUPPORTS_DELETE`; удаление тогда недоступно, импорт и запуск работают.
- Повторный `NativeEngine.init` после потери EGL-контекста (`preserveEGLContextOnPause(false)`) выполняется на GL-потоке; корректность повторного init/resume зависит от нативного `pk_android_*`.
- Проверено: `aapt2 compile` + `aapt2 link` (android-35, сгенерирован `R.java`) и `javac --release 17` всех Java-классов пакета — exit 0.
- Не проверено: Gradle/CMake-сборка и lint (за другим агентом), запуск на устройстве, реальный ввод геймпада/оверлея.
