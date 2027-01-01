# Engine core G3a: UI, HUD, меню, геймплейные модули

Статус: исходники импортированы и собираются в `.o`; в CMake/рендерер не интегрированы.

## Источник и лицензии

- Upstream: `Jenova776/pukey-goddess-vita`, SHA `363415f6fb0090e865e8eb30593229742457296f`.
- `pk_*.c/h` — GNU GPL v3 или новее (`GPL-3.0-or-later`), оригиналы взяты без изменений, кроме `pk_hitch.c` (см. ниже).

## Файлы G3a

- `engine/core/` (20 `.c` + внутренний `pk_mg_int.h`): `pk_board.c`, `pk_cardburn.c`, `pk_check.c`, `pk_chooser.c`, `pk_collide.c`, `pk_comickey.c`, `pk_confirm.c`, `pk_credits.c`, `pk_cursor.c`, `pk_difficulty.c`, `pk_fammouth.c`, `pk_gamemenu.c`, `pk_glass.c`, `pk_growth.c`, `pk_help.c`, `pk_hitch.c`, `pk_hud.c`, `pk_interact.c`, `pk_maingame.c`, `pk_mg_int.h`, `pk_mgext.c`.
- `engine/include/` (20 `.h`): одноимённые заголовки от `pk_board.h` до `pk_mgext.h` включительно.
- Сборка: [build-check.ps1](../../tools/tests/core-g3a/build-check.ps1).

## Адаптация pk_hitch.c

- Заменены `<psp2/kernel/processmgr.h>`/`<psp2/kernel/threadmgr.h>` на `<pthread.h>` + `platform/android_platform.h`.
- `sceKernelGetProcessTimeWide()` -> `android_time_us()`; `sceKernelGetThreadId()`/`SceUID` -> `pthread_self()`/`pthread_equal()`.
- Остальные файлы G3a не содержат `#include <psp2/...>`, `sce*` и `vitaGL` (упоминания в комментариях оставлены).

## Сборка и зависимости

- NDK clang `--target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c`; 20/20 `.o` в `build/checks/core-g3a/`.
- `llvm-nm -u` по каждому `.o`: символов `vgl*`/`sce*` нет; в `pk_hitch.o` — `android_time_us`, `pthread_self`, `pthread_equal`.
- В `build/checks/core-g3a/upstream-include` (gitignored) временно заводятся заголовки G2/G3b из upstream: `pk_bpclass/pk_chobi/pk_overlay/pk_post/pk_progress/pk_rabbit/pk_scene/pk_smesh/pk_soul/pk_soulrow/pk_trick/pk_trickfade/pk_tricklist/pk_uprops/pk_widget/pk_zen`, а также upstream `pk_settings.h` и копии 20 заголовков G3a (чтобы вложенные include от `pk_gamemenu.h` нашли upstream `PkSettingsMenu`).
- Локальный `engine/include/pk_settings.h` — Android-подмножество без меню настроек (`PkSettingsMenu`, `pk_settings_menu_*`); для линковки `pk_gamemenu.o` нужен порт `pk_settings.c/h` с меню (вне G3a).
- `pk_maingame.c`/`pk_mgext.c` и др. зависят от G2 (`pk_scene`, `pk_smesh`, `pk_zen`, `pk_bpclass`, `pk_uprops`) и G3b (`pk_progress`, `pk_soulrow`, `pk_widget`, `pk_trick*`, `pk_post`, `pk_rabbit`, `pk_soul`, `pk_overlay`); `pk_cursor.c` использует zlib из sysroot NDK.

## Ограничения

- На устройстве SM-G988B не запускалось; CMake/JNI/рендерер не менялись.
- Локальный `analysis/missing-core-diff.md` — аудит для волн G1–G3 (не коммитится).
