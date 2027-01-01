# Android GLES 3.2: pk_ui (UI 2D)

Статус: модуль портирован и собирается в `.o`; в CMake/рендерер не интегрирован.

## Источник и лицензия

- Upstream: `Jenova776/pukey-goddess-vita`, SHA `363415f6fb0090e865e8eb30593229742457296f`, `src/gfx/pk_ui.c` и `include/pk_ui.h`.
- Лицензия: GNU GPL v3 или новее (`GPL-3.0-or-later`); атрибуция/копирайты upstream сохранены в заголовках.
- Файлы: [pk_ui.c](../../app/src/main/cpp/engine/gfx/pk_ui.c), [pk_ui.h](../../app/src/main/cpp/engine/gfx/pk_ui.h), [android_shaders_ui.h](../../app/src/main/cpp/engine/gfx/android_shaders_ui.h), [build-check.ps1](../../tools/tests/gfx-ui/build-check.ps1).

## Замены для Android/GLES 3.2

- Убраны `<psp2/gxm.h>`, `<psp2/kernel/processmgr.h>`, `<vitaGL.h>`, `vitaGL`, GXM-хак атласа (`vglMemalign`, `vglGetGxmTexture`, `SceGxmTexture*`, `vglOverloadTexDataPointer`), `GL_CG_*`, `pk_shcache` и `pk_shlab`.
- Время кадра: `sceKernelGetProcessTimeWide()` заменён на `clock_gettime(CLOCK_MONOTONIC)` (микросекунды, как ждёт `pk_glyph_raster_size`).
- 5 Cg-программ (`0` texto, `1` imagem, `2` video, `3` queima, `4` imagem opaca) заменены на GLSL ES 3.00 из [android_shaders_ui.h](../../app/src/main/cpp/engine/gfx/android_shaders_ui.h); линковка через `android_gl_link_program()` из [android_gles.h](../../app/src/main/cpp/platform/android_gles.h) ([android_gles.c](../../app/src/main/cpp/platform/android_gles.c)).
- Имена uniform сохранены (`uProj`, `uTex`, `uPat`); `uTex` привязан к unit 0, `uPat` — к unit 1 через `glUniform1i` (в режиме queima unit 1 получает `g_pat`). Атрибуты как в upstream: `aPos=0`, `aUV=1`, `aCol=2`, `aW=3`; матрица column-major, `uProj * vec4(...)`.

## Разрешение и 1080p

- Жёсткие `960x544` удалены. `pk_ui_init(fb_w, fb_h)` принимает физический размер (при `<= 0` читается `GL_VIEWPORT`, иначе fallback 1920x1080); `pk_ui_set_viewport(w, h)` (w/h `<= 0` — из `GL_VIEWPORT`) закрывает текущий батч и меняет размер для следующей проекции.
- Логическая сетка UI остаётся `1920x1080`: `pk_ui_layout_scale() = min(fb_w/1920, fb_h/1080)`. На целевом нативном `1920x1080` масштаб равен 1.0 (растр глифов в нативных пикселях, без растяжения и мыла); на других размерах — равномерный масштаб с привязкой к левому верхнему углу, как в upstream. `lens_point` использует текущие `fb_w/fb_h` вместо констант Vita.
- `pk_uiw`/рендерер должны вызывать `pk_ui_set_viewport` при изменении surface; сам `pk_ui` GL viewport не меняет.

## Текстуры и R8/LUMINANCE

- Атлас глифов: `GL_R8` (`android_gl_create_texture_2d(..., is_r8=1)`), linear/clamp, плюс swizzle `R=G=B=GL_RED`, `A=GL_ONE` — эквивалент luminância `(r, r, r, 1)`. Режим текста читает `.r`, а режим opaque-атласа (`pk_ui_rect`/image shader) получает `(r, r, r, 1)`, как на G8/Vita.
- Пиксели атласа — CPU-буфер `g_gc->pix`; `pk_glyph_get` больше не пишет напрямую в GPU: новый глиф отправляется суб-прямоугольником через `glTexSubImage2D(GL_RED, GL_UNPACK_ALIGNMENT=1, GL_UNPACK_ROW_LENGTH=1024)`, а `clear/reset/fonts_changed` перезаливают атлас целиком.
- Внешние текстуры (`pk_ui_image*`, `pk_ui_image_chroma`, `pk_ui_burn_prepare`) должны быть `GL_RGBA8` с альфой; источники `GL_LUMINANCE`/G8 поднимаются как `GL_RGBA8` с репликацией `(l,l,l,1)` либо как `GL_R8` с тем же swizzle RGB=RED/A=ONE. `GL_LUMINANCE` в GLES 3.2 не используется.

## Сборка и проверки

- `tools/tests/gfx-ui/build-check.ps1`: NDK clang `--target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c` → `build/checks/gfx-ui/pk_ui.o`; `llvm-nm` не находит `vgl*`/`sce*` (и символов `pk_shader_compile`/`pk_shlab_note`).
- Недостающие в репозитории заголовки `pk_font.h`/`pk_glyph.h` (нужны `pk_ui.h`) берутся из upstream SHA в `build/checks/gfx-ui/upstream-include` (gitignored, не коммитятся; их владельцы — отдельные шаги импорта). `include/pk_uimask.h` в upstream есть, но `pk_ui.c` его не использует (маски нужны `pk_uiw`, там fallback); `src/gfx/pk_uimask.c` в upstream отсутствует (есть `src/core/pk_uimask.c`, не в зоне этой задачи).
- Успешно: сборка `pk_ui.o` без предупреждений, проверка символов пройдена. Ограничения: не проверялось на GPU SM-G988B и не интегрировано в CMake/JNI; `pk_glyph.c`/`pk_font.c` ещё не портированы, blend/depth/viewport — на вызывающем коде.
