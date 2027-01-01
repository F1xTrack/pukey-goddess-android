# Input edge contract (Android)

Статус: реализовано локально в platform-слое (`android_platform.c/.h`, JNI, `NativeInput`, `TouchGLSurfaceView`).

## Проблема

Короткое касание (tap) могло произойти между тиками рендера: UI-поток вызывал `touchDown` и `touchUp` до следующего `android_input_poll()`. Старый код снимал точку в `touchUp` немедленно, поэтому `touch_count` в snapshot оказывался `0`, а `pk_main` видел tap только как переход `0 -> >0`. Удержание 200 мс работало, потому что точка оставалась активной через poll.

## Контракт

- Кнопки: `android_input_set_buttons(mask)` теперь фиксирует фронты `pressed/released` во время вызова (latch), а не только между poll. `android_input_poll()` возвращает и очищает latch. Повторный одинаковый mask не создаёт ложных фронтов.
- Касания: `touchDown` создаёт/обновляет слот с `polled=0`. `touchUp`:
  - если слот ещё не был прочитан poll (`polled==0`), записывает pending tap с координатами слота;
  - затем деактивирует слот.
  - если слот уже был прочитан poll, просто деактивирует его (без pending), чтобы удержание не превращалось в дополнительный tap.
- `poll`:
  - возвращает активные слоты;
  - добавляет не более одного pending tap на poll (если есть свободный слот), чтобы быстрые последовательности распределялись по тикам;
  - помечает poll как содержащий tap (`g_touch_tap_this_poll`) и сохраняет его координаты;
  - после отдачи помечает активные слоты как `polled=1`;
  - очищает pending, если между poll прошло больше `INPUT_EDGE_STALE_US` (пауза/сброс).
- `android_input_consume_touch_tap()` отдаёт и сбрасывает tap текущего poll ровно один раз; `pk_main.c` использует его как fallback, когда `touch_count` не дал нового фронта (второй короткий тап подряд).
- `pk_android_pause()` вызывает `android_input_reset()` и сбрасывает `old_touch`: после pause/resume не остаётся старых кнопок, осей, касаний или pending tap; новый ввод принимается с нейтрального состояния.
- `android_input_consume_touch_tap()` всегда очищает tap-флаг текущего poll, даже если tap уже определён через `touch_count`, чтобы следующий held/poll не получил дубликат.
- `touchCancel` деактивирует слот без pending tap.
- `android_input_reset()` очищает активные слоты, pending taps, latch кнопок и оси.
- Оси `lx/ly/rx/ry`, D-pad и битовые маски кнопок сохраняют прежнюю семантику.

## Координаты

- Координаты pending tap берутся из последнего `touchDown/touchMove` соответствующего слота (логическое пространство 1920x1080).
- `TouchGLSurfaceView` передаёт координаты через `NativeInput.touchDown/Move`; `touchUp`/`touchCancel` не требуют координат, потому что platform хранит их в слоте.

## Совместимость

- `AndroidInputSnapshot` не изменён: те же поля и смысл `buttons`, `buttons_pressed`, `buttons_released`, `touch_count`, `touches[]`, `lx/ly/rx/ry`.
- `pk_main.c` по-прежнему использует `tap = touch_n > 0 && old_touch == 0`, поэтому pending tap виден ровно один тик.
- Хост-тесты: `tools/tests/input-edge/input_edge_test.c` (сборка/запуск через `tools/tests/input-edge/build-test.ps1`), NDK syntax check. Existing `tools/tests/platform` и `tools/tests/analog` сохраняют прохождение.