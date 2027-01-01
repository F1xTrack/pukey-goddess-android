# Политика выбора частоты обновления дисплея

Статус: реализовано локально и интегрировано в `MainActivity` (`b1bb443`, присутствует в `a9e92ca`).

Источник: [`../../app/src/main/java/com/nativeruntimetest/RefreshPolicy.java`](../../app/src/main/java/com/nativeruntimetest/RefreshPolicy.java), тест [`../../tools/tests/refresh/RefreshPolicyTest.java`](../../tools/tests/refresh/RefreshPolicyTest.java) (`RefreshPolicyTest`: случаи по наблюдаемым режимам SM-G988B).

## Назначение

`RefreshPolicy` выбирает `preferredDisplayModeId` только по переданным `Display.Mode`-подобным данным. Логика не использует Android-классы, не меняет системные настройки, разрешение, частоту или энергосбережение.

## API

- Константа `NO_MODE_CHANGE = -1` означает «не менять режим».
- `Mode(id, width, height, refreshRateHz)` хранит `[id, width, height, hz]`.
- `preferredDisplayModeId(modes, currentModeId, physicalWidth, physicalHeight)` возвращает id или `NO_MODE_CHANGE`.
- Это аналитическая рекомендация по переданным данным, а не переключатель устройства: приложение не меняет системные режимы, энергосбережение или частоту дисплея ради FPS.

## Правила

- Сравниваются только `physicalWidth/physicalHeight`, а не логический viewport.
- Режим должен точно совпадать с текущей физической конфигурацией.
- Цель — до `120 Hz`, допускаются системные значения вроде `120.00001` и `119.88`.
- При отсутствии данных режим не выдумывается; возвращается `NO_MODE_CHANGE`.
- Уже более быстрый текущий режим того же разрешения не понижается автоматически.
- `96 Hz`, `90 Hz`, `60 Hz` и другие значения используются как fallback, если нет более быстрого допустимого режима.
- Невалидные частоты, `null`, отсутствие режима и дубли обрабатываются детерминированно.

## Интеграция в MainActivity

- `applyRefreshPolicy()` вызывается в [onCreate](../../app/src/main/java/com/nativeruntimetest/MainActivity.java#L247), [onResume](../../app/src/main/java/com/nativeruntimetest/MainActivity.java#L304) и при смене цели.
- [Выбор режима окна](../../app/src/main/java/com/nativeruntimetest/MainActivity.java#L846) использует сначала `preferredCompatibleModeId`, затем `RefreshPolicy.preferredDisplayModeId`. `WindowManager.LayoutParams.preferredDisplayModeId` и `Surface.setFrameRate` — запросы, а не измерения. Системные настройки, энергосбережение и разрешение не меняются.

## Проверка

```text
mkdir -p build/checks/refresh
javac -d build/checks/refresh app/src/main/java/com/nativeruntimetest/RefreshPolicy.java tools/tests/refresh/RefreshPolicyTest.java
java -cp build/checks/refresh RefreshPolicyTest
```

## Ограничения

- Не доказывает реальные FPS, задержки или стабильность конкретного APK.
- Не учитывает системные ограничения low power mode, пользовательские настройки и `wm size` override.
- Применяет выбор только к окну/Surface текущей Activity; это не глобальная смена системного режима.
- Индекс `.docs/README.md` синхронизирует владелец индекса отдельно.

## draw / swap / presented

Источник: `MainActivity.java` (`NativeRenderer.onDrawFrame`, `applyRefreshPolicy`, `registerFrameCallback`), `Present60Scheduler.java`, `FramePresenter.java`, `android_engine_jni.c` (`GLES_STATS`).

- **request (Choreographer)**: `registerFrameCallback()` ставит один `FrameCallback`; при ненулевом результате `tryRequestToken(frameTimeNanos)` вызывается `glView.requestRender()`. Это не swap и не presented.
- **темп 30/60/120 запросов/с**: `Present60Scheduler.tryRequestToken(frameTimeNanos)` считает фазу по реальным интервалам Choreographer (`phase += gap * targetHz / 1e9`, не более одного запроса на callback). Частота выбранного режима дисплея не участвует в расчёте. При 120 FPS и 60 callback/с можно выдать не более 60 запросов/с. `pause()/resume()` сбрасывают фазу; пропуск vsync/пауза не приводит к серии догоняющих запросов.
- **request vs callback telemetry**: `PRESENT_AGGREGATE` за окно от 5 с различает запросы, игровые завершения и вызовы Choreographer. Счётчики и начало окна сбрасываются при входе в игру и возврате из фона. `preferred_display_hz` заменяет `display_hz` и обозначает предпочтение, а не фактическую частоту. Поля `fence_timeouts` и `fence_errors` исключены вместе с ожиданием fence.
- **draw (engine FPS)**: не более одного `NativeEngine.frame()` на ожидающий запрос; независимая debug-статистика `GLES_STATS` считает интервалы нативных вызовов (`render_fps`), не показы.
- **swap**: `GLSurfaceView` выполняет swap после `onDrawFrame`. Java-агрегат формируется до swap.
- **presented**: отдельно не измеряется. `completed_onDrawFrame_per_s` учитывает только возвраты из игрового вызова без Quit. Инициализация без токена, тестовая сцена и исключения не засчитываются. На границах окон или поколений запросы и завершения могут расходиться.
- **refresh policy**: при совпадении физического разрешения для 30/60 FPS предпочтительны 60 Гц, затем кратные 60 Гц; для 120 FPS — самый быстрый режим в диапазоне 90–120 Гц с допуском. Если совпадения нет, используется `RefreshPolicy.preferredDisplayModeId`. `Surface.setFrameRate` получает частоту выбранного режима, не лимит игры.
- **input/video**: сэмплинг и обновление происходят в `onDrawFrame`; при `eglContextLost` останавливаются.

### Один кадр на запрос для штатной игры

Статус: [API планировщика](../../app/src/main/java/com/nativeruntimetest/Present60Scheduler.java#L311)
подключён в [NativeRenderer.onDrawFrame](../../app/src/main/java/com/nativeruntimetest/MainActivity.java#L451).
Проверки контекста, инициализация и resume через `eglGuard` выполняются до
проверки токена, в том числе при служебном вызове от `GLSurfaceView`.

```java
if (!presentScheduler.renderPendingFrame(NativeEngine::frame)) return;
```

Сразу после кадра проверяется Quit. При выходе `quitGate` запускает shutdown и
освобождение общих GL-ресурсов в контексте владельца до уведомления UI.
Не вызывать повторно `getDrawRequest()/completeDraw()` в этой
ветке: это может завершить уже следующий запрос. Метод сам фиксирует поколение
и токен, выполняет callback без блокировки планировщика и завершает только
исходный запрос. `true` означает, что callback вернулся, а не что буфер показан.
При паузе во время кадра устаревшее завершение не засчитывается. При исключении
запрос снимается без повтора, исключение передаётся вызывающему коду.

Первый разрешённый кадр не зависит от остатка бюджета второго. Защита от
перегрузки — один ожидающий запрос, без очереди догоняющих кадров; обработка
разрыва времени и отрицательного интервала остаётся в `tryRequestToken`.
`FramePresenter` с прежним прогнозом длительности и проверкой готовности GPU
остаётся доступен для явных многокадровых сценариев и проверяется на хосте.
Отдельного Java-переключателя для нативных bench/tour нет: при запуске через
этот же игровой путь на них распространяется то же ограничение.
Тестовая сцена `NativeBridge.drawFrame()` не относится к этой ветке.

### Проверка на хосте

```text
mkdir -p build/work/fps-labels/pacing
javac -encoding UTF-8 --release 17 -d build/work/fps-labels/pacing \
  app/src/main/java/com/nativeruntimetest/Present60Scheduler.java \
  app/src/main/java/com/nativeruntimetest/FramePresenter.java app/src/main/java/com/nativeruntimetest/PresentationClock.java \
  tools/tests/present/*.java
java -cp build/work/fps-labels/pacing com.nativeruntimetest.Present60SchedulerMismatchTest
java -cp build/work/fps-labels/pacing FramePresenterTest
java -cp build/work/fps-labels/pacing com.nativeruntimetest.SingleFramePacingTest
```

[SingleFramePacingTest](../../tools/tests/present/SingleFramePacingTest.java)
сравнивает прежний цикл при условных 2 мс на кадр и новый API. За секунду
для целей 30/60/120 ожидаются 30/60/60 вызовов на 60 Гц и 30/60/120 на 120 Гц.
Это модель, не измерение производительности телефона или `presented`.
В PowerShell [run.ps1](../../tools/tests/android-quit-lifecycle/run.ps1)
дополнительно проверяет порядок вызовов при Quit и поведение `QuitGate`.

## Требования Samsung / границы измерений
- Целевое устройство: SM-G988B, поддерживаемые режимы включают 1080x2400 до 120 Гц (тесты `RefreshPolicyTest`). `RefreshPolicy` выбирает до 120 Гц при совпадении физического разрешения; уже более быстрый текущий режим того же разрешения не понижается. Предпочтение 60/кратного 60 реализовано в `MainActivity.preferredCompatibleModeId` (сам `RefreshPolicy` не менялся).
- Измерения на устройстве (ADB) в этой задаче не выполнялись; реальные FPS, задержки swap/present и стабильность APK не доказаны. `GLES_STATS` даёт только engine draw FPS за 5 с, не swap и не presented.
- Для каждого APK отдельно проверить `aapt2 dump badging` (minSdk 26, targetSdk 35, arm64-v8a, GLES 3.0), подпись через `apksigner verify` и отсутствие игровых данных в ZIP.
