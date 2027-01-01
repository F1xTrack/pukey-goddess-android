# Engine GFX UIW import (G3b)

**Статус:** Stage 1, модули собираются отдельно, не подключены к CMake/JNI.

**Источник:** [pk_video.c](../../app/src/main/cpp/engine/gfx/pk_video.c), [pk_avc.c](../../app/src/main/cpp/engine/gfx/pk_avc.c), [pk_trophyui.c](../../app/src/main/cpp/engine/gfx/pk_trophyui.c), [pk_uiw.c](../../app/src/main/cpp/engine/gfx/pk_uiw.c), заголовки [pk_video.h](../../app/src/main/cpp/engine/gfx/pk_video.h), [pk_avc.h](../../app/src/main/cpp/engine/gfx/pk_avc.h), [pk_trophyui.h](../../app/src/main/cpp/engine/gfx/pk_trophyui.h), [pk_uiw.h](../../app/src/main/cpp/engine/gfx/pk_uiw.h), [build-check.ps1](../../tools/tests/gfx-uiw/build-check.ps1).

**Проверка:** NDK `clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -Werror -c` собрал 4 `.o` в `build/checks/gfx-uiw/`; `llvm-nm` не нашли `vgl*`/`sce*`. На устройстве не запускалось.

## Импорт
- Upstream: `Jenova776/pukey-goddess-vita` at `363415f6fb0090e865e8eb30593229742457296f`.
- Лицензия: GPL-3.0-or-later, оригинальные комментарии/копирайты сохранены.
- `pk_video.c` и `pk_avc.c`: безопасные Stage 1 stub-реализации с точными сигнатурами upstream.

## Адаптации под Android
- `pk_video.c`: убраны `SceAvPlayer`/`SceGxm`/`vitaGL`; `pk_video_open` принимает клип и возвращает 0, первый `pk_video_update` возвращает 0 (ролик пропущен без зависания), кадр не выдаётся; `pk_video_length` = 0; `pk_video_keep(&f)` удерживает последний валидный кадр (текстура отделяется через `AndroidVideoPlayer.detachTexture`) до `pk_video_keep(NULL)` или потери GL-контекста; без кадра возвращает -1.
- `pk_avc.c`: убраны `SceAvcdec`/потоки Vita; `pk_avc_start` возвращает -1 без блокировки, `pk_avc_frame` возвращает -1 и NULL-буфер, `pk_avc_running` = 0. Stage 2 подключит Android `MediaCodec`.
- `pk_trophyui.c`: `<vitaGL.h>` → `<GLES3/gl3.h>`; вместо `GL_COMPRESSED_RGB_S3TC_DXT1_EXT` атлас/иконка DXT1 декодируются `android_dxt1_decode_rgba8` и загружаются как `GL_RGBA8`/`GL_RGBA`; `glFinish` после загрузки убран.
- `pk_uiw.c`: `<vitaGL.h>` → `<GLES3/gl3.h>`; `pk_hitch` заменён `clock_gettime(CLOCK_MONOTONIC)`; `GL_LUMINANCE` → `GL_R8` (`GL_RED`) + по-канальный `GL_TEXTURE_SWIZZLE_R/G/B = GL_RED`, `A = GL_ONE` (в GLES3 нет `GL_TEXTURE_SWIZZLE_RGBA`); фон blur и `pk_uiw_covered_rows` берут размер из `GL_VIEWPORT`/`g_scr_w,h` вместо жёстких 960×544, целевая текстура blur = половина экрана.

## Ограничения
- `pk_video`/`pk_avc` только пропускают видео; декодирования и звука нет.
- На момент сборки заголовки `pk_ui.h`, `pk_widget.h`, `pk_texture.h`, `pk_uimask.h`, `pk_post.h`, `pk_smesh.h`, `pk_cardburn.h`, `pk_font.h`, `pk_glyph.h` ещё не перенесены; в `pk_trophyui`/`pk_uiw` стоят проверяемые через `__has_include` fallback-объявления (только для компиляции). После их появления подключатся реальные заголовки.
- `pk_trophyui.c` по-прежнему рисует в координатах 960×544 (как в upstream-контракте `pk_ui`); реальные `.pak`/`.ucas` и устройство не проверялись.
