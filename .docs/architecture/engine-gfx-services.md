# Gfx services (Android ARM64)

- Статус: реализовано, проверка — компиляция 8 `.o` (устройство не запускалось).
- Область/источник: сервисные модули `src/gfx/` upstream `Jenova776/pukey-goddess-vita` @ `363415f6fb0090e865e8eb30593229742457296f`, GPL-3.0-or-later; перенос в `engine/gfx/`.
- Проверка: `powershell -File tools/tests/gfx-services/build-check.ps1` → `build/checks/gfx-services/`.

## Модули
| Модуль | Реализация на Android |
|---|---|
| [pk_log.c](../../app/src/main/cpp/engine/gfx/pk_log.c) | лог через `__android_log_print(ANDROID_LOG_INFO, "PukeyEngine", ...)`; `stderr` в CLI/по `PK_LOG_STDERR`; без `ux0:` |
| [pk_saver.c](../../app/src/main/cpp/engine/gfx/pk_saver.c) | фоновая запись: `pthread` + mutex/cond; `pk_save_write()` → `pk_file_replace()` (адаптер к `android_saves`) |
| [pk_watch.c](../../app/src/main/cpp/engine/gfx/pk_watch.c) | watchdog на `android_time_us()` + `pthread`; маркер `[TRAVOU]` в лог |
| [pk_msgscreen.c](../../app/src/main/cpp/engine/gfx/pk_msgscreen.c) | лог установки/ошибки + последний текст в буфере (`pk_msgscreen_last_text()`); fatal не завершает процесс |
| [pk_trophy_np.c](../../app/src/main/cpp/engine/gfx/pk_trophy_np.c) | локальная заглушка PSN Trophy; `trophies.dat` движка (`pk_trophy.c`) не затрагивается |
| [pk_shcache.c](../../app/src/main/cpp/engine/gfx/pk_shcache.c) | прямой GLES 3.2 `glShaderSource`/`glCompileShader`; без `vglGetShaderBinary`; счётчики статистики |
| [pk_shlab.c](../../app/src/main/cpp/engine/gfx/pk_shlab.c) | заглушка диагностики шейдеров Vita |
| [pk_bench.c](../../app/src/main/cpp/engine/gfx/pk_bench.c) | заглушка debug-бенчмарка Vita (`g_bench`, `g_bench_report`) |

## Заголовки
- Скопированы с upstream SHA и GPL-комментарием: [pk_msgscreen.h](../../app/src/main/cpp/engine/gfx/pk_msgscreen.h), [pk_saver.h](../../app/src/main/cpp/engine/gfx/pk_saver.h), [pk_watch.h](../../app/src/main/cpp/engine/gfx/pk_watch.h), [pk_trophy_np.h](../../app/src/main/cpp/engine/gfx/pk_trophy_np.h), [pk_bench.h](../../app/src/main/cpp/engine/gfx/pk_bench.h), [pk_shcache.h](../../app/src/main/cpp/engine/gfx/pk_shcache.h), [pk_shlab.h](../../app/src/main/cpp/engine/gfx/pk_shlab.h).
- `pk_log.h` уже в [engine/include/pk_log.h](../../app/src/main/cpp/engine/include/pk_log.h).

## Проверка и ограничения
- Скрипт: [build-check.ps1](../../tools/tests/gfx-services/build-check.ps1) — `clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -Werror -c`, 8 `.c` → `build/checks/gfx-services/*.o`.
- Собраны все 8 `.o`; линковка/запуск на устройстве не проверялись.
- `pk_msgscreen_fatal` по контракту `noreturn` остаётся в цикле ожидания, чтобы Android-overlay мог прочитать текст; `pk_msgscreen_last_text()`/`last_hard()` — для Java-слоя.
- `pk_shcache` не кэширует бинарники шейдеров (кэш драйвера GLES); `pk_shlab`/`pk_bench` — no-op, только совместимость ABI.