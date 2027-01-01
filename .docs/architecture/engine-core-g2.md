# Engine core G2: UE5/uasset/world/render-data слой

Статус: импортировано и проверено сборкой в `.o`; CMake/JNI-интеграция не выполнялась.

## Состав и источник

- Upstream: `Jenova776/pukey-goddess-vita`, SHA `363415f6fb0090e865e8eb30593229742457296f`.
- Код `pk_*.c/.h` — GNU GPL v3 или новее (`GPL-3.0-or-later`), копирайты сохранены.
- `third_party/bcdec/bcdec.h` — v0.985, оригинальная MIT/Unlicense-шапка сохранена.
- 20 `.c` в `engine/core/`: `pk_bpclass.c`, `pk_camfx.c`, `pk_cammix.c`, `pk_chobi.c`, `pk_dirty.c`, `pk_dxt.c`, `pk_fx.c`, `pk_glow.c`, `pk_light.c`, `pk_liquid.c`, `pk_lookdata.c`, `pk_material.c`, `pk_prefetch.c`, `pk_scene.c`, `pk_scenefx.c`, `pk_smesh.c`, `pk_texlz.c`, `pk_uprops.c`, `pk_vis.c`, `pk_zen.c`, плюс `pk_chobi_ext.inc`.
- 20 `.h` в `engine/include/`: `pk_bpclass.h`, `pk_cammix.h`, `pk_chobi.h`, `pk_dirty.h`, `pk_dxt.h`, `pk_fx.h`, `pk_glow.h`, `pk_light.h`, `pk_liquid.h`, `pk_lookdata.h`, `pk_material.h`, `pk_prefetch.h`, `pk_scene.h`, `pk_scenefx.h`, `pk_smesh.h`, `pk_texlz.h`, `pk_texpack.h`, `pk_uprops.h`, `pk_vis.h`, `pk_zen.h`.
- `pk_post.h` остаётся в `engine/gfx/` (зона G1/GFX), в G2 не дублируется.
- `pk_zen.c/.h` — полный upstream (только добавлена GPL-шапка); заменяет локальный поднабор `engine/audio/pk_zen.*` (G2).
- `pk_prefetch.c`: `#include <psp2/kernel/threadmgr.h>` и Vita-поток удалены; на Android без `PK_PF=1` — безопасный синхронный no-op с теми же сигнатурами `pk_prefetch.h`.

## Проверка

- Скрипт: [build-check.ps1](../../tools/tests/core-g2/build-check.ps1).
- NDK clang `--target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c`; 20/20 `.o` в `build/checks/core-g2/` (без предупреждений).
- `llvm-nm -u` по всем `.o`: 0 символов `vgl*`/`sce*`.
- `#include <psp2/...>` и `vitaGL`-код в G2 отсутствуют (`pk_texpack.h` — только комментарий upstream).
- Заголовки G3, которые тянет `pk_chobi.h`/`pk_scenefx.h` (`pk_chooser.h`, `pk_searchui.h`, `pk_tipslist.h`, `pk_widget.h`, `pk_comickey.h`, `pk_confirm.h`, `pk_overlay.h`, `pk_glass.h`, `pk_rabbit.h`), на время сборки качаются в gitignored `build/checks/core-g2/upstream-include`; в `engine/include` не добавлены.

## Ограничения и следующий шаг

- CMake/JNI-интеграция, линковка с `pk_post.h`/`pk_rabbit.h` (G3) и запуск на устройстве не выполнялись.
- Следующий барьер: связать `pk_prefetch.o`/`pk_zen.o` с `pk_iostore` и подключить G2 в общий таргет после прихода G3.
