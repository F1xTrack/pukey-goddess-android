# Engine core G3b: вторая половина ядра (UI/геймплей/медиа)

Статус: импортировано, компилируется в `.o`; CMake/JNI/устройство не затронуты.

## Лицензия и источник

- Upstream: `Jenova776/pukey-goddess-vita`, SHA `363415f6fb0090e865e8eb30593229742457296f`.
- `pk_*.c/h` — GNU GPL v3 или позднее (`GPL-3.0-or-later`), заголовки сохраняют копирайты.
- Состав G3b: 22 `.c` в `engine/core/` и 21 `.h` в `engine/include/`.

## Состав G3b

- MP4 (H.264 Annex B, чистый парсер без I/O): [pk_mp4.c](../../app/src/main/cpp/engine/core/pk_mp4.c), [pk_mp4.h](../../app/src/main/cpp/engine/include/pk_mp4.h).
- Игрок и сцена: [pk_player.c](../../app/src/main/cpp/engine/core/pk_player.c), [pk_player.h](../../app/src/main/cpp/engine/include/pk_player.h), [pk_puke.c](../../app/src/main/cpp/engine/core/pk_puke.c), [pk_notice.c](../../app/src/main/cpp/engine/core/pk_notice.c), [pk_overlay.c](../../app/src/main/cpp/engine/core/pk_overlay.c), [pk_tour.c](../../app/src/main/cpp/engine/core/pk_tour.c), [pk_pilot.h](../../app/src/main/cpp/engine/include/pk_pilot.h).
- Прогресс/поиск/души: [pk_progress.c](../../app/src/main/cpp/engine/core/pk_progress.c), [pk_resume.c](../../app/src/main/cpp/engine/core/pk_resume.c), [pk_searchui.c](../../app/src/main/cpp/engine/core/pk_searchui.c), [pk_soul.c](../../app/src/main/cpp/engine/core/pk_soul.c), [pk_soulrow.c](../../app/src/main/cpp/engine/core/pk_soulrow.c), [pk_rabbit.c](../../app/src/main/cpp/engine/core/pk_rabbit.c), [pk_proof.c](../../app/src/main/cpp/engine/core/pk_proof.c), [pk_run.c](../../app/src/main/cpp/engine/core/pk_run.c), [pk_shot.c](../../app/src/main/cpp/engine/core/pk_shot.c), [pk_tipslist.c](../../app/src/main/cpp/engine/core/pk_tipslist.c).
- Трюки/виджеты/шкала: [pk_trick.c](../../app/src/main/cpp/engine/core/pk_trick.c), [pk_trickfade.c](../../app/src/main/cpp/engine/core/pk_trickfade.c), [pk_tricklist.c](../../app/src/main/cpp/engine/core/pk_tricklist.c), [pk_trickui.c](../../app/src/main/cpp/engine/core/pk_trickui.c), [pk_uimask.c](../../app/src/main/cpp/engine/core/pk_uimask.c), [pk_widget.c](../../app/src/main/cpp/engine/core/pk_widget.c).
- Проверка: [build-check.ps1](../../tools/tests/core-g3b/build-check.ps1).

## Сборка и проверки

- NDK `29.0.14206865`, `clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c`; 22/22 `.o` в `build/checks/core-g3b/`.
- `llvm-nm -u` по всем `.o`: символов `vgl*`/`sce*` нет; `#include <psp2/...>` и `vitaGL` в G3b отсутствуют.
- `pk_mp4.h/.c`: upstream уже без `psp2/`/`sceIo`/`sceAvcdec` (только комментарии); комментарии переформулированы под Stage 1 Android, сигнатуры `pk_mp4_parse`/`pk_mp4_free` сохранены, зависимость `pk_file.h` не потребовалась.
- Скрипт при отсутствии заголовков G1/G2/G3a берёт upstream-заголовок в `build/checks/core-g3b/upstream-include` (gitignored); на текущем дереве хватает `engine/include`.

## Ограничения

- На устройстве не проверялось; CMake/JNI/Java не менялись.
- Линковка требует объекты остальных групп (G1/G2/G3a) и адаптацию `pk_file_replace` в `android_pk_compat.c`.
