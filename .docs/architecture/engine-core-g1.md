# Engine core G1: шрифты, глифы и текст

Статус: исходники импортированы и собираются в `.o`; в CMake/рендерер не интегрированы.

## Источник и лицензии

- Upstream: `Jenova776/pukey-goddess-vita`, SHA `363415f6fb0090e865e8eb30593229742457296f`.
- `pk_*.c/h` — GNU GPL v3 или новее (`GPL-3.0-or-later`), оригиналы взяты без изменений.
- `third_party/stb/stb_truetype.h` — v1.28, public domain / MIT (выбор лицензии и тексты сохранены в файле).

## Файлы G1

- Шрифты: [pk_font.c](../../app/src/main/cpp/engine/core/pk_font.c), [pk_font.h](../../app/src/main/cpp/engine/include/pk_font.h), [stb_truetype.h](../../app/src/main/cpp/third_party/stb/stb_truetype.h).
- Глифы/раскладка: [pk_glyph.c](../../app/src/main/cpp/engine/core/pk_glyph.c), [pk_glyph.h](../../app/src/main/cpp/engine/include/pk_glyph.h), [pk_linebreak.c](../../app/src/main/cpp/engine/core/pk_linebreak.c), [pk_linebreak.h](../../app/src/main/cpp/engine/include/pk_linebreak.h).
- UI-шрифты/текст: [pk_uifonts.c](../../app/src/main/cpp/engine/core/pk_uifonts.c), [pk_uifonts.h](../../app/src/main/cpp/engine/include/pk_uifonts.h), [pk_text.c](../../app/src/main/cpp/engine/core/pk_text.c), [pk_text.h](../../app/src/main/cpp/engine/include/pk_text.h).
- Сборка: [build-check.ps1](../../tools/tests/core-g1/build-check.ps1).

## Сборка и зависимости

- NDK clang `--target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c`; 5/5 `.o` в `build/checks/core-g1/`: `pk_font.o`, `pk_glyph.o`, `pk_uifonts.o`, `pk_linebreak.o`, `pk_text.o`.
- `llvm-nm -u` по каждому `.o`: символов `vgl*`/`sce*` нет; `#include <psp2/...>` и `vitaGL` в G1 отсутствуют.
- `pk_font.c` подключает `../../third_party/stb/stb_truetype.h` (плюс `-I app/src/main/cpp/third_party/stb`), `PK_PAK`/`PK_LOG` — существующие заголовки.
- `pk_text.c` требует полный `pk_zen.h` (поля `export_count/exports`): в build-скрипте upstream `include/pk_zen.h` (G2) временно берётся в `build/checks/core-g1/upstream-include` (gitignored); локальный `engine/audio/pk_zen.h` — минимальный поднабор. Для линковки `pk_text.o` понадобится полный `pk_zen.c` (G2).
- `pk_uimask.c`, `pk_widget.c`, `pk_cardburn.c` и прочие UI/gameplay-модули в G1 не входят (группа G3).

## Ограничения

- На устройстве SM-G988B не запускалось; CMake/JNI/рендерер не менялись.
- Локальный `analysis/missing-core-diff.md` — аудит для волн G1–G3 (не коммитится).
