# План бэкенда GLES 3.2

Статус: черновик. Источник: публичный `Jenova776/pukey-goddess-vita`, ветка `main`.

## Опорные файлы

- [renderer.c](../../app/src/main/cpp/renderer.c)
- [gles-capabilities.md](gles-capabilities.md)
- [native-files.md](native-files.md)
- [engine-port-plan.md](engine-port-plan.md)

## Факты устройства

SM-G988B: GLES 3.2, GLSL ES 3.20, maxTex 16383, maxUnits 64, S3TC DXT1/DXT5 = 0, ETC1 = 1, ASTC LDR = 1.

## Шейдеры

35 Cg-программ: `pk_post.c` 18, `pk_world.c` 12, `pk_ui.c` 5. `pk_shlab.c` компилирует произвольный Cg через vitaShaRK. План: перенести строки на GLSL ES 3.00/3.20, компилировать офлайн, убрать runtime-компилятор.

## Текстуры

Форматы: DXT1, DXT5, RGBA8, G8/LUMINANCE. BC7 в проверенном коде не найден; `bcdec` только PC-конвертер. На устройстве S3TC недоступен, поэтому декодировать DXT1/DXT5 в CPU в RGBA8 и загружать `GL_RGBA8`; G8 -> `GL_R8`; `GL_LUMINANCE` убрать. Рост VRAM: DXT1 8x, DXT5 4x плюс mip-цепочки.

Swizzle через `vglGetGxmTexture`/`sceGxmTextureInitSwizzled` заменить на стандартный `glTexImage2D` после декодирования.

## GL-адаптация

- `glMapBuffer(..., GL_WRITE_ONLY)` -> `glMapBufferRange` или `glBufferSubData`.
- FBO и depth из `pk_post.c` перевести на GL depth texture/renderbuffer.
- Blend/depth-вызовы сохранить, но привязать к GL FBO.

## План

1. GLSL-шейдеры и офлайн-компиляция.
2. CPU-декод DXT -> RGBA8/R8 с учётом caps.
3. Buffer mapping, FBO, depth.
4. Кеш текстур и бюджет памяти.