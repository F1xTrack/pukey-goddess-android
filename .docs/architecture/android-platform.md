# Android platform primitives

Статус: черновик (Android backend 1.0). Источники: [`app/src/main/cpp/platform/android_platform.h`](../../app/src/main/cpp/platform/android_platform.h), [`android_platform.c`](../../app/src/main/cpp/platform/android_platform.c), [`tools/tests/platform/platform_test.c`](../../tools/tests/platform/platform_test.c).

## API

Время: `android_time_us`, `android_time_ns` (`CLOCK_MONOTONIC`), `android_sleep_us` (`nanosleep`, EINTR по остатку).

Ввод: кнопки битовой маской (`ANDROID_BTN_*`), `AndroidTouchPoint` (до 4), `AndroidInputSnapshot`. UI-поток: `android_input_reset`, `android_input_set_buttons`, `android_input_touch_down/move/up`. Игровой поток: `android_input_poll` с edge-триггерами `buttons_pressed/released` и сбросом предыдущего poll. `out == NULL` безопасен.

## Правила

Одновременные касания сверх 4 игнорируются; дубли `pointer_id` обновляют точку; `up` несуществующего id игнорируется; NaN/Inf координаты отклоняются. Мьютекс защищает состояние; `poll` не держит lock во время обработки вне критической секции.

## Проверка

`tools/tests/platform/build-test.ps1` собирает NDK target `aarch64-linux-android26`, `-std=c11 -Wall -Wextra -Werror`. На устройство не запускалось.

## Потоки

UI-поток пишет ввод, GL/игровой поток читает раз в кадр. `poll` атомарно возвращает состояние и edge-триггеры. Паузы/возобновление обрабатываются вызывающим кодом.

## Тест

`tools/tests/platform/platform_test.c` проверяет монотонность времени, сон >=4000 us, edge-триггеры, мультитач до 4, 5-й игнор, move/up, NaN.
Файл `build/checks/platform/platform_test` не коммитится.

## Ограничения

Не заменяет игру/рендер; только переносимые примитивы. CMake/Gradle не изменялись. Сеть, adb, G:\Steam и чужие файлы не использовались.