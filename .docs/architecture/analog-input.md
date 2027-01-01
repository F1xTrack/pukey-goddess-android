# Analog input (on-screen sticks)

Статус: проверено на хосте (Java и нативный код через WSL gcc); на устройстве не проверялось.

Источники: `app/src/main/java/com/nativeruntimetest/{NativeInput.java,AnalogStick.java,AnalogLayout.java,GamepadOverlayView.java,StickInputState.java}`, `app/src/main/cpp/platform/{android_platform.h,android_platform.c,android_input_jni.c}`, `app/src/main/cpp/engine/{pk_main.c,core/pk_player.c}`, `tools/tests/analog/*`, `tools/tests/input-edge/*`, `tools/tests/stick-hold/*`.

## Контракт

- Оси хранятся в `AndroidInputSnapshot` как байты `lx, ly, rx, ry`: нейтраль `128`, диапазон `0..255`.
- Java-стик отдаёт нормализованные `float` в `[-1..1]`, нейтраль `0`; JNI/платформа переводит их в байты.
- Знаки и нормализация совпадают с `pk_main.c`: `mx = (lx - 128)/127`, `my = -(ly - 128)/127`, `lxaxis = (rx - 128)/127`, `lyaxis = -(ry - 128)/127`.
- Радиальный предел применяется один раз в UI (вектор ограничивается единичным кругом). Мёртвая зона (`stick()` и `pk_deadzone_radial`) остаётся в потребителе и не дублируется в UI/платформе.
- Кнопки и оси независимы: `android_input_set_buttons` не трогает оси, `android_input_set_axes` не трогает кнопки/тачи; `android_input_poll` возвращает всё в одном snapshot, без второго poll.
- Источники не сбрасывают друг друга: кнопки, тачи и стики хранятся раздельно; `reset()` обнуляет всё только при pause/destroy/focus loss.

## API платформы

C (`android_platform.h`):

```c
typedef struct {
    uint32_t buttons;
    uint32_t buttons_pressed;
    uint32_t buttons_released;
    int touch_count;
    AndroidTouchPoint touches[ANDROID_MAX_TOUCH_POINTS];
    unsigned char lx, ly, rx, ry;
} AndroidInputSnapshot;

void android_input_set_axes(float lx, float ly, float rx, float ry);
```

Java (`NativeInput.java`):

```java
public static native void setAxes(float lx, float ly, float rx, float ry);
```

## UI и удержание

- `StickInputState` (чистая Java, без Android-зависимостей) — маршрутизация `pointerId`: кнопки приоритетнее при новом касании; захваченный указатель стика остаётся стиком в `MOVE`/`UP` (в т.ч. поверх кнопки/за границей круга); второй палец/кнопка не сбрасывают первый стик; `onPointerUp` отпускает только свой `pointerId`; `onCancel`/`reset` очищают указатели, маску и обе оси.
- Отображение стика absolute (как в исходном `GamepadOverlayView`): `ACTION_DOWN` внутри круга захвата сразу даёт отклонение `(x-center)/radius` с радиальным зажимом `AnalogStick.normalize` — нажатие у края сразу задаёт намеренное отклонение без `MOVE`; центр даёт `0`; выход за радиус/поверх кнопки зажимается на `1` и не теряет стик. Это устранило регрессию anchor-варианта (DOWN у края без движения давал 0).
- Мягкий радиус захвата `DOWN`: видимый/рисуемый круг остаётся `radius = 58 dp` (`AnalogStick.contains` = `radius`), а зона захвата `DOWN` (`AnalogStick.hitTest`, из `StickInputState.stickAt`) — `hitRadius = HIT_RADIUS_FACTOR * radius = 1.35R` (≈`78,3 dp`; `getHitRadius()`). Касание в полосе `1.0R..1.35R` запускает стик, но вектор отклонения по-прежнему клэмпится к `1.0` (`knob` на видимом ободе). `hitRadius` пересчитывается в `setGeometry`. Вне `1.35R` захвата нет. Кнопки приоритетнее: `onPointerDown` при `buttonBit != 0` не доходит до `stickAt`, даже если точка лежит одновременно на кнопке и в мягкой зоне стика.
- Ежевсинковой переотправки осей (тикера) нет: платформа хранит `g_lx..g_ry` до следующего `setAxes`, а `pk_main.c` читает `snap.lx..ry` каждый кадр. `reportAxes()` (единственный вызов `NativeInput.setAxes`) вызывается только на событиях: DOWN стика, MOVE при активном стике, UP стика, CANCEL, `resetMask`/detach/focus/visibility. На UP/CANCEL/`resetMask`/detach/focus loss/`onVisibilityChanged`/`onWindowVisibilityChanged` оси уходят в нейтраль, залипания нет.
- `reportAxes()` шлёт `NativeInput.setAxes(lx, -ly, rx, -ry)`.
- `stopAndResetInput()` безопасно игнорирует вызов до инициализации `state` (callbacks `View`, которые могут прийти из `super`-конструктора до полей).

## Диагностика `[STICK]` (переходная, ограниченная)

`GamepadOverlayView` подключает `StickInputState.Diag` к `Log.i("STICK", line)`. Логи только на сменах состояния, без координат/персональных данных и без строк на каждый MOVE:
- `ev=DOWN kind=STICK_L|STICK_R|BUTTON id=<pointerId> active=<n> heldMs=0`
- `ev=DEFLECT kind=STICK_L|STICK_R id=<id> active=<n> magPct=<0..100> heldMs=<ms>` — только переход из зоны покоя (≤0.05) в отклонение
- `ev=CENTER kind=STICK_L|STICK_R id=<id> active=<n> heldMs=<ms>` — только возврат в зону покоя
- `ev=UP kind=... id=<id> active=<n> heldMs=<ms>`
- `ev=CANCEL active=<n> heldMs=<max>`; `ev=RESET reason=RESET_MASK|DETACH|FOCUS|VISIBILITY active=<n> heldMs=<max>`

## Почему 183 см за 120 кадров (реальный путь pk_main.c)

`pk_main.c:4618-4624`: `mx=(lx-128)/127`, `my=-(ly-128)/127`, `pk_deadzone_radial(0.2..1.0)`, `LookSens/5=1`; `:4699` обнуляет оси при `menu_open||it_script||soul_state||main_game`; `:4700` `speed_pct=PK_SET_MOVE_SPEED` (дефолт 100, диапазон 50..200); `:4701-4705` `pdt` по монотонному времени, первый кадр 1/60, clamp 0.1 с; `:4724` `pk_player_update(..., pdt, ...)`. `pk_player.c:75-133`: `yaw/pitch += look*150*dt`, ход `105*speed_pct/100` см/с, при `hop>13.7` дробление шага; ускорения/стамины/авто-остановки в `pk_player.c` нет; останов даёт только `control=0`, флаги `:4699`, нулевые оси или коллизия (`push_walls`/`find_floor`). Для edge 0.9: байт 242 → `mx=0.89764` → deadzone `(0.89764-0.2)/0.8=0.87205` → `105*0.87205*2.0 c = 183.13 см` (120×1/60). Для both `(0,-0.8,0.8,0)`: `my=0.81102` → deadzone `0.76378` → `160.39 см`, `lx=0.80315` → deadzone `0.75394` → `yaw=0.75394*150*2=226.18°`.

## Интеграция в pk_main.c (выполнена в HEAD)

В `pk_android_frame()` после `android_input_poll(&snap)`:

```c
pad.lx = snap.lx;
pad.ly = snap.ly;
pad.rx = snap.rx;
pad.ry = snap.ry;
```

Повторный poll не используется. Остальная нормализация (`stick()`, `pk_deadzone_radial`, инверсия Y в `pk_main.c`) не менялась. UI передаёт `NativeInput.setAxes(lx, -ly, rx, -ry)`, чтобы байтовая ось Y росла вниз и совпадала с существующей формулой `my = -(ly - 128) / 127`. Кнопки остаются в `pad.buttons = snap.buttons & 0x0FFFu`.

## Разметка стиков

- `AnalogLayout.calculate(width, height, density)` расставляет стики по краям от ближайших кнопок (`BTN_RIGHT` слева, `BTN_SQUARE` справа), а не по фиксированным пикселям.
- Захват стика использует радиус с мягким коэффициентом `HIT_RADIUS_FACTOR = 1.35` (видимый круг — `radius`); кнопки имеют приоритет при новом касании, а уже захваченный указатель стика остаётся стиком в `MOVE`/`UP`.
- Пример 2400x1080, density 2.625: левый стик `(729.8, 849.0)`, радиус `152.3` (захват `205.5`), зазор до `BTN_RIGHT` `183.8`; правый симметрично `(1670.3, 849.0)`, зазор до `BTN_SQUARE` `183.8`.
- Расширенные круги захвата L/R друг друга не касаются: `AnalogLayoutTest` проверяет `centerDistance > hitL + hitR + 8 dp` на всех сценариях: 2400x1080@2.625 запас `529.4 px`, 2400x1080@3.0 `262.2`, 1920x1080@2.0 `494.8`, 1920x1080@2.625 `49.4` (самый тесный), 1600x720@1.5 `531.1`, 1600x720@2.0 `174.8`.

## Кнопки Select/Start

- Позиция вынесена в `AnalogLayout.menuButtons(density)` (`MENU_BUTTON_WIDTH_DP = 74`, `HEIGHT_DP = 32`, `LEFT_DP = 12`, `TOP_DP = 12`, `GAP_DP = 10`): компактная стопка в левом верхнем углу, `Start` прямо под `Select` с тем же левым краем. `GamepadOverlayView.onSizeChanged` кладёт эти прямоугольники через `layoutButton`.
- Причина: прежние `92x40 dp` по центру сверху (`w/2 ± gap/2`, `top = dp(22)`) перекрывали белые субтитры игры (`Hee hee, the first drink...`, `Think you'll like it?`). Стопка слева не попадает ни в полосу субтитров (x `28%..72%`, y `0..14%` высоты), ни в зону иконки `Options` (x `12%..18%`), ни в правую кнопку Android «СКРЫТЬ КНОПКИ» (`top|end`, margin 8dp, ~x `87%..99%`).
- Координаты (px, проценты от `width x height`):
  - 2400x1080 @2.625: `Select` `(31.5..225.8, 31.5..115.5)` = x `1.3%..9.4%`, y `2.9%..10.7%`; `Start` `(31.5..225.8, 141.8..225.8)` = x `1.3%..9.4%`, y `13.1%..20.9%`. На 2400x1080 оба уходят в левый pillarbox (0..240 px) и игровой контент не закрывают.
  - 1920x1080 @2.0: `Select` `(24..172, 24..88)` = x `1.3%..9.0%`, y `2.2%..8.1%`; `Start` `(24..172, 108..172)` = x `1.3%..9.0%`, y `10.0%..15.9%`.
  - Проверяется в `AnalogLayoutTest.menuButtons`: on-screen, `Select`/`Start` не пересекают полосу субтитров, зону `Options`, правый тоггл, друг друга, зазор `>= 10 dp`; `Select` остаётся кликабельной целью (`width > 48 dp`, `height >= 32 dp`).

## Проверки

- `tools/tests/stick-hold/run-stick-hold.ps1 -Mode after` (из этого репозитория) или `-Mode before -Base <путь к базе>` (для сравнения с прежней версией; WSL-дистрибутив по умолчанию `Ubuntu-24.04`, параметр `-WslDistro`) — host-прогон: существующие `AnalogStickTest`/`AnalogLayoutTest`, `LegacyPathProbe` (до: edgeDown=0.9, centerDown=0, beyondRadius=1.0, overButton=0.5, hold120 стабильно, release=0), `StickHoldTest` (после: DOWN у края сразу 0.9 без MOVE, центр 0, MOVE 0.5R/за радиус 1.0/поверх кнопки 0.5 без нажатия кнопки, hold 120 кадров без MOVE, второй палец/кнопка не сбрасывают, release/cancel/pause, pointer id), `StickDiagTest` (только переходные `[STICK]`-строки: DOWN/DEFLECT/CENTER/UP/CANCEL/RESET, active/heldMs, нет координат и строк на каждый MOVE; 16 строк на сценарий), wiring-проверки (нет `postOnAnimation`/тикера/`shouldEmitFrameAxes`, один вызов `NativeInput.setAxes`, причины сброса, `[STICK]`), C-стенд `stick_hold_host_test.c` на production `android_platform.c` + `pk_player.c` с осями из Java (120 poll без MOVE; реальный путь `pk_main.c:4618-4725`: idle, флаги `:4699`, `control=0`, `speed_pct` 50/100/200, дробление шага, `pdt` 60/30 Гц и stall-clamp 0.1, поворот, коллизия-стена/пол, отсутствие ускорения/стамины), существующие `analog_platform_test.c` и `input_edge_test.c` (WSL gcc).
- Мягкий захват: `AnalogStickTest` — `hitRadius = 1.35R`, `hitTest` на `1.2R` и `1.35R` = true, на `1.5R` = false, `contains` (видимый круг) на `1.2R` = false, `start` на `1.2R` даёт `1.0` и knob на ободе, `setGeometry` пересчитывает `hitRadius`; `StickHoldTest` (раздел G) — `DOWN` на `1.2R` захватывает левый/правый стик и клэмпит к `±1.0`, `DOWN` на `1.5R` не захватывает и оси нейтральны, точка на `BTN_RIGHT` внутри мягкой зоны (`dist 185.75 px` при `R 152.25`) с `buttonBit != 0` нажимает кнопку без захвата стика, а без `buttonBit` — захватывает стик; `AnalogLayoutTest` — круги `1.35R` L/R не пересекаются, `Select`/`Start` вне полос субтитров/`Options`/тоггла.
- `javac --release 17` против `android-35/android.jar`: все 28 Java-файлов `app/src/main/java/com/nativeruntimetest/*.java` (сгенерированный стаб `R` для `MainActivity`) компилируются без ошибок; `StickInputState.java` + `GamepadOverlayView.java` — PASS.
- NDK/CMake/Gradle для stick не запускались; после добавления stick пересборка отложена, device-проверка не выполнялась.

## Ограничения

- Device-проверка не выполнялась (ADB недоступен); device-логи `MotionEvent` не снимались; Android View-часть проверена компиляцией `javac android-35` и статическими wiring-проверками, не Android runtime; `[STICK]`-логи проверены через `StickInputState.Diag` на host.
- В HEAD нет покадрового сброса осей: `setAxes` пишет только overlay, `reset` — только pause/destroy/init, кнопки/геймпады/тач-события оси не трогают, `pk_main.c` читает `snap.lx..ry` каждый кадр. Симптом пользователя «остановка при удержании» без device-лога не подтверждён; возможный внешний сброс — `ACTION_CANCEL`/потеря фокуса/`onVisibilityChanged` (оверлей явно нейтрализует).
- C-стенд использует заглушки коллизии (пол z=0, стена-коробка |x|,|y|=20) и `c=NULL` для свободного движения; реальный `collide.bin`/геометрия мира, `pk_main.c:4706` pose-режим и `g_sw.col` не воспроизводились; скорость/стамина проверены по коду (`pk_player.c` без ускорения/стамины) и числами стенда.
- Многокадровый present-цикл (`analysis/phone-fps-diag.md`) и `pk_main.c:4699` (обнуление осей в `main_game`/меню/скриптах) не менялись; для удержания в исследовании бара они не мешают.
