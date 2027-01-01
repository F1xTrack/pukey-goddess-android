# Engine GFX world import

**Статус:** портирован отдельно, не подключён к CMake/JNI.

**Источник:** [pk_world.c](../../app/src/main/cpp/engine/gfx/pk_world.c), [pk_world.h](../../app/src/main/cpp/engine/gfx/pk_world.h), [build-check.ps1](../../tools/tests/gfx-world/build-check.ps1).

**Проверка:** NDK `clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c` собрал `build/checks/gfx-world/pk_world.o` без предупреждений; `llvm-nm` не нашёл `vgl*`/`sce*`. На устройстве не запускалось.

## Импорт
- Upstream: `Jenova776/pukey-goddess-vita` at `363415f6fb0090e865e8eb30593229742457296f`.
- Лицензия: GPL-3.0-or-later, оригинальные комментарии сохранены.
- Публичные сигнатуры `pk_world_*` сохранены без изменений.

## Адаптации под Android GLES 3.2
- 12 Cg-шейдеров (`k_vs/k_fs_*`, `GL_CG_*`, `pk_shader_compile`, `vitaGL`) заменены каталогом GLSL ES 3.00 [android_shaders_world.h](../../app/src/main/cpp/engine/gfx/android_shaders_world.h) (порядок программ 0..11 совпадает с `fs[]` upstream); пары компилируются и линкуются через `android_gl_link_program` из [android_gles.h](../../app/src/main/cpp/platform/android_gles.h). Атрибуты заданы `layout(location)` в шейдерах; uniform-локации те же (`uMVP`, `uModel`, `uLight`, `uAmb`, `uDif`, `uTint`, `uUseTex`, `uUVScale`, `uCam`, `uFog`, `uFogCol`, `uCelSh`, `uGrow`, `uPost`, `uZ`, `uS`).
- Текстуры: `pk_world.c` не декодирует DXT/swizzle сам — загрузка идёт через `pk_texture_load_ex/_bc5/pk_texture_load_array` (Android-порт использует `platform/android_dxt` → `GL_RGBA8`/`GL_R8`+swizzle); служебная белая текстура поднимается как `GL_RGBA8`. `GL_LUMINANCE`/S3TC в `pk_world.c` отсутствуют.
- Разрешение: жёсткие `960×544`/`480×272` убраны. `PkWorld.fb_w/fb_h` (по умолчанию 1920×1080) обновляются из `GL_VIEWPORT` каждый `pk_world_draw`; от них зависят `pk_dirty_begin`, emissive-маски, буферы `scene_check`/`dirty_check`, `BF_SMALL` и blur-координаты. `view` и `proj` считаются раздельно, `perspective(fovy, aspect, ...)` получает фактический aspect (resize/VR-friendly).
- Время: `sceKernelGetProcessTimeWide()` заменён на `android_time_us()` из [android_platform.h](../../app/src/main/cpp/platform/android_platform.h).
- `pk_world_mip_debug`: `SceGxmTexture/vglGetGxmTexture` заменены на `GL_TEXTURE_BASE_LEVEL/MAX_LEVEL`.
- `glMapBuffer` в `pk_world.c` не встречается; используются совместимые с GLES3 `glBufferData/glBufferSubData`.
- Заголовки, которые ещё не перенесены (`pk_light.h`, `pk_material.h`, `pk_prefetch.h`, `pk_post.h`, `pk_dirty.h`, `pk_visdraw.h`, `pk_ui.h`, `pk_smesh.h`, `pk_texture.h`, `pk_texpack.h`, `pk_zen.h`), подключаются через `__has_include` с минимальными fallback-объявлениями; после их появления подключатся реальные заголовки.

## Ограничения
- Нет интеграции с `pk_post`/`pk_ui`/`pk_texture` на линковке и нет запуска на устройстве.
- Реальные игровые `.pak`/`.ucas` и сцены не проверялись; сборка — только компиляция объекта ARM64.
