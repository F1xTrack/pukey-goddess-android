# GLES3: шейдеры UI и World

Статус: готово к интеграции (в рендерер не подключено). Источник: `Jenova776/pukey-goddess-vita`, `src/gfx/pk_ui.c`, `src/gfx/pk_world.c`, SHA `363415f6fb0090e865e8eb30593229742457296f`.
Лицензия/атрибуция: GPL-3.0-or-later, Copyright (C) 2026 jenova (как в upstream); переводы — производные работы под той же лицензией.

## Файлы

- [android_shaders_ui.h](../../app/src/main/cpp/engine/gfx/android_shaders_ui.h) — 5 UI-программ.
- [android_shaders_world.h](../../app/src/main/cpp/engine/gfx/android_shaders_world.h) — 12 World-программ.
- [shader_catalog_check.c](../../tools/tests/shaders/shader_catalog_check.c) и [build-check.ps1](../../tools/tests/shaders/build-check.ps1) — каталог, проверка, dump; контекст: [gles3-backend-plan.md](gles3-backend-plan.md).

## Реестр UI (g_prog[0..4], g_batch_mode)

Общие атрибуты всех 5: `aPos`=0 vec2, `aUV`=1 vec2, `aCol`=2 vec4, `aW`=3 float; VS uniform `uProj` mat4; varyings `vUV`, `vCol`.
FS: 0 «ui texto» — `uTex` (unit 0), читает `.r`; 1 «ui imagem» — `uTex`; 2 «ui video» — `uTex` (хромакей зелёного); 3 «ui queima» — `uTex` + `uPat` (unit 1); 4 «ui imagem opaca» — `uTex`. Blend/depth как в upstream: режим 4 без blend, остальные `SRC_ALPHA`/`ONE_MINUS_SRC_ALPHA`.

## Реестр World (g_prog[0..11])

| # | Программа | Атрибуты (location) | Uniforms VS | Uniforms FS |
|---|-----------|---------------------|-------------|-------------|
| 0 | opaque | aPos0, aNrm1, aUV2 | uMVP, uModel, uLight, uAmb, uDif, uUVScale | uTex, uTint, uPost |
| 1 | masked | aPos0, aNrm1, aUV2 | те же | uTex, uTint, uPost |
| 2 | chroma | aPos0, aNrm1, aUV2 | те же | uTex, uTint, uUseTex, uPost |
| 3 | quad | aPos0, aNrm1, aUV2 | те же | uTex, uTint, uUseTex, uPost |
| 4 | lit | aPos0, aCol1, aUV2 | uMVP, uZ, uS, uFog, uFogCol, uTint | uTex, uPost |
| 5 | lit masked | aPos0, aCol1, aUV2 | те же | uTex, uPost |
| 6 | cel | aPos0, aCol1, aUV2 | те же | uTex, uCelSh, uPost |
| 7 | cel masked | aPos0, aCol1, aUV2 | те же | uTex, uCelSh, uPost |
| 8 | outline | aPos0, aNrm1, aUV2 | uMVP, uGrow | uPost |
| 9 | glow | aPos0, aNrm1 | uMVP, uLight, uFog | uTint |
| 10 | liquid | aPos0, aNrm1, aUV2 | uMVP, uLight, uFog, uCam | uTint, uCelSh, uPost |
| 11 | particle | aPos0, aNrm1, aUV2 | uMVP | — |

Varyings сохранены по смыслу upstream: `vUV`, `vL` (vec3/vec4), `vZ`, `vF`, `vH`; `uTex` — unit 0.

## Математика и GLES-нюансы

- Матрицы грузятся column-major без транспонирования; Cg `mul(v, M)` переведён в `M * v` (`uProj * vec4(...)`, `uMVP * vec4(...)`), `half` заменён на `float`/`highp`.
- `tex2D` → `texture`, `lerp` → `mix`, `saturate(x)` → `clamp(x, 0.0, 1.0)`; POSITION/TEXCOORD/COLOR → `gl_Position` и `in/out`; `discard` сохранён (alpha test 0.33, chroma key, quad `uUseTex`).
- Тонмаппинг `tone()`, `enc()`, linear→sRGB-полином, emissive-код в альфе, туман `vF`, cel-смешивание `uCelSh` — коэффициенты upstream без изменений.
- `uPat` в «ui queima» должен получить unit 1 через `glUniform1i` (upstream `TEXUNIT1`); по умолчанию sampler указывает на unit 0.

## R8 / GL_LUMINANCE

- `GL_R8` в GLES 3.00 даёт `(r, 0, 0, 1)`. Читает только `.r`: «ui texto» (атлас глифов G8/U8_1RRR) — ему `GL_R8` безопасен.
- Все остальные сэмплирующие программы читают `.rgb`, `.g`, `.b` или `.a` (ui imagem/video/burn, world opaque/masked/chroma/quad/lit/cel). Источники `GL_LUMINANCE` нужно конвертировать в `GL_RGBA8` с репликацией `(l, l, l, 1)` (или отдельный шейдерный вариант, которого в этом каталоге нет); подача их как `GL_R8` даст чёрный/ключевой цвет.

## Проверка

`tools/tests/shaders/build-check.ps1`: NDK clang `--target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -Werror`; каталог 5+12, `#version 300 es`, `void main()`, `fragColor`, `layout(location=...)`, запрет Cg-остатков. При наличии MSVC хост-запуск печатает реестр и PASS; при наличии `glslangValidator` — проверка dumped `.vert/.frag`.
Фактически на этой машине: NDK-сборка OK, хост-проверка PASS (5 UI + 12 world), `glslangValidator` не установлен — компиляция GLSL на GPU остаётся на проверку SM-G988B.

## Ограничения

В `CMakeLists.txt`, `pk_ui.c`/`pk_world.c` Android-порта и рендерер не интегрировано; биндинг атрибутов совпадает с upstream, sampler units и GL-состояния blend/depth должен выставить вызывающий код.
