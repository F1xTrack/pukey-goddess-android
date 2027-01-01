# Android GLES 3.2: pk_texture, pk_visdraw, pk_look

Статус: порт выполнен и скомпилирован в `.o`; на устройстве не запускалось.

## Источник

- Upstream: `Jenova776/pukey-goddess-vita`, SHA `363415f6fb0090e865e8eb30593229742457296f`.
- Лицензия: GNU GPL v3 или позднее (см. `LICENSE` upstream); заголовки файлов сохраняют GPL-3+ и атрибуцию.
- Перенесены: `src/gfx/pk_texture.c`, `pk_visdraw.c`, `pk_look.c` и их заголовки `include/pk_texture.h`, `include/pk_visdraw.h` (`pk_look.h` в upstream отсутствует). `pk_texture.h` был в `include/`, но отсутствовал в `engine/include`.

## Файлы

- [pk_texture.c](../../app/src/main/cpp/engine/gfx/pk_texture.c), [pk_texture.h](../../app/src/main/cpp/engine/gfx/pk_texture.h)
- [pk_visdraw.c](../../app/src/main/cpp/engine/gfx/pk_visdraw.c), [pk_visdraw.h](../../app/src/main/cpp/engine/gfx/pk_visdraw.h)
- [pk_look.c](../../app/src/main/cpp/engine/gfx/pk_look.c)
- Сборка: [build-check.ps1](../../tools/tests/gfx-tex/build-check.ps1)

## Замены

- `pk_texture.c`: убраны VitaGL/GXM (`vglGetTexDataPointer`, `vglGetGxmTexture`, `SceGxmTexture`, `sceGxmTransferFinish`, `vglMemalign/vglFree`) и форматы S3TC/`GL_LUMINANCE`. DXT1/DXT5 декодируются через [android_dxt.h](../../app/src/main/cpp/platform/android_dxt.h) (`android_dxt1_decode_rgba8`/`android_dxt5_decode_rgba8`) и грузятся `glTexImage2D(..., GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba)` с `GL_UNPACK_ALIGNMENT = 1`; буфер освобождается сразу после загрузки. DXT1 принудительно непрозрачен (как в Vita-пути). G8/`GL_LUMINANCE` заменён на `GL_R8`/`GL_RED` + `GL_TEXTURE_SWIZZLE_R/G/B = GL_RED`, `GL_TEXTURE_SWIZZLE_A = GL_ONE`. Mip-цепочка DXT (степени двойки) грузится по уровням `GL_RGBA8` и `GL_LINEAR_MIPMAP_LINEAR`. Готовые пакеты `worldtex/smalltex` со swizzle GXM (`levels > 0`) пропускаются: текстура читается из пакета игры.
- `pk_visdraw.c`: `glMapBuffer`/`glUnmapBuffer` заменены на CPU-тень (`malloc`) + `glBufferSubData` на секцию; таймер — `android_time_us()`.
- `pk_look.c`: Cg-шейдеры переведены 1:1 в GLSL ES 3.00 (`#version 300 es`: `tex2D -> texture`, `lerp -> mix`, `saturate -> clamp`, `half -> float`, `floatN -> vecN`; sampler-параметры `smoke`/`lut` заменены на глобальные `uT3`/`uT2`; uniform-имена и `aPos` сохранены), компиляция через `pk_shader_compile`. `pk_look_dialog_free` — no-op (блока памяти диалогов нет), LUT в heap.

## Проверка

```text
powershell -ExecutionPolicy Bypass -File tools/tests/gfx-tex/build-check.ps1
```

- NDK clang `--target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c`, без предупреждений: `pk_texture.o`, `pk_visdraw.o`, `pk_look.o` — 3/3.
- `llvm-nm -u`: в трёх `.o` нет символов `vgl*`/`sce*`.
- Заголовки других модулей (`pk_light.h`, `pk_zen.h`, `pk_post.h`, `pk_world.h`, `pk_scene.h` и др., 18 шт.) ещё не в `engine/include`/`engine/gfx`; скрипт берёт их из upstream SHA в `build/checks/gfx-tex/upstream-include` (gitignored). После импорта этих модулей их владельцами `-I engine/include`/`-I engine/gfx` подхватят их автоматически.

## Ограничения

- На устройстве и в GL-контексте не запускалось: GLSL-строки не проверены драйвером, `llvm-nm` подтверждает только отсутствие Vita-символов.
- `pk_visdraw`/`pk_look` требуют `light.bin`/`vis.bin`/`look.bin` и остальные gfx-модули, которые ещё не перенесены.
- Индекс `.docs/README.md` синхронизирует владелец индекса отдельно.
