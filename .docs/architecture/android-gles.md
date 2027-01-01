# Android GLES 3.0 utilities

Статус: черновик (Android backend 1.0). Источники: [`app/src/main/cpp/platform/android_gles.h`](../../app/src/main/cpp/platform/android_gles.h), [`android_gles.c`](../../app/src/main/cpp/platform/android_gles.c).

## API

- `android_gl_compile_shader(type, src, err_buf, len)`: компиляция GLSL ES 3.00, 0 при ошибке, усечённый info log.
- `android_gl_link_program(vs, fs, err_buf, len)`: компиляция и линковка, удаление промежуточных шейдеров, удаление program при ошибке.
- `android_gl_create_texture_2d(w,h,is_r8,pixels,linear,clamp)`: `GL_R8/GL_RED` или `GL_RGBA8/GL_RGBA`, `GL_UNPACK_ALIGNMENT=1` с восстановлением, выделение хранилища при `pixels == NULL`.
- `android_gl_update_buffer_orphan(target,vbo,data,bytes,usage)`: orphan через `glBufferData(..., NULL, usage)` + `glBufferSubData`, без `glMapBuffer`.

## Потоки

Вызовы только в текущем GLES3-контексте. Глобального состояния нет; ошибки не оставляют GL-хэндлов.

## Проверка

`clang --target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror -c` → exit 0; `llvm-nm` подтверждает 4 символа.

## Ошибки

`err_buf` может быть NULL; при ненулевой длине строка всегда завершается NUL. `glGetError` проверяется после загрузки текстуры и обновления буфера.
Тестовый артефакт `build/checks/gles/android_gles.o` не коммитится.
Фильтрация: `GL_LINEAR`/`GL_NEAREST`, wrap `GL_CLAMP_TO_EDGE`/`GL_REPEAT`.
Маски и шрифты используют `GL_R8`; цветные текстуры — `GL_RGBA8`.
Документ не меняет `.docs/README.md`.

## Ограничения

Runtime на устройстве проверится после интеграции в GLES3-контекст. CMake/Gradle, renderer, DXT и Java не изменялись. Сеть, adb, G:\Steam и подагенты не использовались.