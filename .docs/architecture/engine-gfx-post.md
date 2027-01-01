# Пост-обработка: порт `pk_post.c` под GLES 3.0 (Android ARM64)

Статус: реализовано (сборка NDK-объекта и проверка символов); проверка на GPU — за интеграцией.
Источник: `Jenova776/pukey-goddess-vita`, `src/gfx/pk_post.c`, upstream SHA `363415f6fb0090e865e8eb30593229742457296f`.
Лицензия: GNU GPL v3 или новее, Copyright (C) 2026 jenova; атрибуция сохранена в шапках файлов.

## Файлы

- [pk_post.c](../../app/src/main/cpp/engine/gfx/pk_post.c) — порт на `<GLES3/gl3.h>` и `platform/android_gles.h`.
- [pk_post.h](../../app/src/main/cpp/engine/gfx/pk_post.h) — прототипы и `pk_post_resize()` (уточнён контракт `w/h <= 0` → `GL_VIEWPORT`).
- [android_shaders_post.h](../../app/src/main/cpp/engine/gfx/android_shaders_post.h) — готовые 18 GLSL ES 3.00 программ (не менялся).
- [build-check.ps1](../../tools/tests/gfx-post/build-check.ps1) — NDK clang `-c` и `llvm-nm -u` на запрет `vgl*`/`sce*`.

## Что изменено в порте

- Программы: все 18 (`P_HALF..P_STATIC`) линкуются `android_gl_link_program()` из `kAndroidPostShaders` (`pk_post.c:160`); `_Static_assert` на совпадение `P_COUNT` (строка 60). Сэмплеры `uTex`, `uT1..uT4` привязываются `glUniform1i` к юнитам 0..4; таблица ожидаемого числа сэмплеров `k_samplers` (строка 65) проверяет их наличие после линковки (строка 183), иначе пост отключается.
- Цели: `glGenFramebuffers`/`glGenTextures`, внутренний формат `GL_RGBA8` (`make_targets`, строка 120), `glCheckFramebufferStatus` на каждый FBO. `T_SCENE` получает `GL_DEPTH_COMPONENT24`-текстуру (строка 148) с `GL_NEAREST`, `GL_COMPARE_MODE = GL_NONE`, `GL_DEPTH_ATTACHMENT`.
- Кэш сцены (`pk_post_static_*`): собственный FBO `RGBA8` + `GL_DEPTH_COMPONENT24`-текстура (строки 302, 320), без хака поверхности vitaGL/`SceGxmTexture`. `P_STATIC` сэмплирует глубину напрямую, padding GXM в 32 px отсутствует, поэтому `uA.x = 1` (строка 385).

## Параметрический размер (без 960×544)

- `pk_post_resize(w,h)` (`pk_post.c:208`): по умолчанию 1920×1080; `w/h <= 0` берут `GL_VIEWPORT`; при активном посте цели и кэш пересоздаются, `pk_post_static_gen()` меняет поколение.
- `compute_sizes()` (`pk_post.c:74`): сцена/`T_OUT*` = `fb` (low = 3/4, как 720×408 от 960×544); `T_HALF`/`T_DOF` = `fb/2`; `T_BL*`/`T_GLOW`/`T_WAVE`/`T_LK*` = `fb/4`; `T_MOS` = 96×54 и `T_BS*`/`T_BW*` = 64×32 фиксированы, как в оригинале (шаги шейдеров `L4` и bloom заданы в UV/долях экрана). При 960×544 таблица совпадает с upstream 1:1.
- Шаги/параметры пассов (`P_HALF`, `P_DOF`, `P_MASK`, `P_FINE`, `P_SHRINK`, `gauss`, `glow_pass`, `pk_post_end`) переведены с `SW/SH` на `g_fb_w/g_fb_h` и `k_size[]`; временные буферы `soft_verify`/`look_verify` считаются от реальных ширин целей.
- `pk_post_set_screen(0,0,0)` хранит «размер текущего кадра» (0 → `g_fb_w/h`), поэтому не устаревает после resize.

## Проверка и ограничения

- Проверка: `pwsh -NoProfile -File tools/tests/gfx-post/build-check.ps1` — NDK `29.0.14206865`, `clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c` без предупреждений; `llvm-nm -u` — 0 символов `vgl*`/`sce*`.
- Не проверялось: компиляция GLSL драйвером на SM-G988B, полнота FBO/сэмплирование depth-текстуры в `P_STATIC`, попиксельное сравнение с Cg-эталоном. Следующий барьер — интеграция в `pk_main`/`pk_world` и прогон на устройстве (включая вызов `pk_post_resize` при смене размера вьюпорта).
