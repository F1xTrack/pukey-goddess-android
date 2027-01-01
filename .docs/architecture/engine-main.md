# Engine main: порт `src/main.c` на Android

Статус: порт готов и компилируется в объект `pk_main.o`; линковка в `libnativeruntime`, CMake и запуск на устройстве не проверялись.

## Источник и API

- Upstream: `Jenova776/pukey-goddess-vita`, SHA `363415f6fb0090e865e8eb30593229742457296f`, `src/main.c` (4933 строки), GNU GPL v3+ (`GPL-3.0-or-later`), копирайт сохранён в шапке.
- Код: [pk_main.c](../../app/src/main/cpp/engine/pk_main.c), контракт: [pk_engine_android.h](../../app/src/main/cpp/engine/pk_engine_android.h), проверка: [build-check.ps1](../../tools/tests/engine-main/build-check.ps1).
- Аудит/план: [main-c-audit.md](../../analysis/main-c-audit.md), [engine-main-plan.md](engine-main-plan.md).
- API (уже согласовано с `android_engine_jni.c`): `pk_android_init` (ненулевое значение = успех, как в JNI), `resize`, `frame`, `pause`, `resume`, `shutdown`, `is_ready`, `last_error`.

## Что заменено

- Жизненный цикл: `main()` разбит на `pk_android_init` (3116-3394), `pk_android_frame` (тело цикла 3396-4906), `pk_android_shutdown` (4908-4930); локальные переменные `main()` подняты в файловые `static`. `sceKernelExitProcess` заменён флагом `g_quit_requested` и возвратом из кадра; ошибки инициализации возвращают 0 и текст в `last_error`.
- Время: `sceKernelGetProcessTimeWide()` → `android_time_us()`; `sceKernelPowerTick`, `scePower*`, `vgl*`, `sceDisplay*`, `frame_swap`-vsync удалены (swap делает EGL/GLSurfaceView).
- Ввод: `sceCtrl*`/`sceTouch*` → один `android_input_poll()` на кадр (`buttons_pressed` как edge), `tap_x/tap_y` из виртуальных координат 1920×1080 без множителя 1088; стики центрированы (центр 128), `SCE_CTRL_*` = `ANDROID_BTN_*`.
- Файлы: `sceIoGetstat` (399-404) → `pk_file_open`; проверка `diag/mips_off/debug_diff/bench/passeio` → `pk_file_open`/`pk_file_read_at`; `sceIoRemove`/`sceIoMkdir` → POSIX `remove`/`mkdir` (в `android_files` API удаления нет: на Android диагностические маркеры остаются).
- `open_browser`: JNI Intent-модуля нет — только лог, без выдуманного вызова.
- 1920×1080: `android_viewport_compute(fb_w, fb_h, 1920, 1080)` + `android_viewport_gl_rect`; `g_fb_w/g_fb_h` = размер GL-viewport (по умолчанию 1920×1080), `pk_ui_init(g_fb_w, g_fb_h)`, aspect `g_fb_w/g_fb_h` в `pk_world_draw`, полноэкранные `pk_ui_rect`/`pk_ui_image` и `glScissor` пересчитаны (скролл кредитов масштабирован из 960×544).

## 120 FPS

- Пять жёстких `1.0f/60.0f` заменены на `dt`: `pk_confirm_input`, `pk_settings_menu_input`, `newgame_t`, `s_walk`, `s_foc`; `pdt` игрока дополнительно ограничен `<= 0.1f`.
- `dt` считается один раз на кадр из `android_time_us()`, clamp `<= 0.1f`, используется для тайтла и мира (`wdt = dt`).
- Игровые кадро-счётчики переведены на время: автокамера 6 с, прогрев видео 1 с и 0.5/3/8 с, таймаут полноэкранного видео 15 с и переоткрытие 3 с, трим памяти 0.75/5 с, лог FPS без «лимита» 30/60. Диагностические скрипты `g_debug_*`/`g_tour` оставлены кадровыми.

## Проверка

```powershell
powershell -ExecutionPolicy Bypass -File tools/tests/engine-main/build-check.ps1
```
- NDK `clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c` → `build/checks/engine-main/pk_main.o` без предупреждений.
- `llvm-nm -u pk_main.o`: 0 символов `vgl*`/`sce*`/`Sce*`.
- Заголовки, ещё не закоммиченные параллельно, при необходимости берутся из `build/checks/engine-main/upstream-include` (gitignored); локальные `engine/*` имеют приоритет.

## Ограничения

- Не проверялись: линковка с движком и `android_engine_jni.c`, CMake-интеграция, фактический запуск/120 FPS/1920×1080 на устройстве, `pk_ui`/`pk_post`/FBO на нестандартных aspect.
- `open_browser` не открывает URL на Android; диагностические `remove`/`mkdir` в приватном хранилище не работают без API в `android_files`.
