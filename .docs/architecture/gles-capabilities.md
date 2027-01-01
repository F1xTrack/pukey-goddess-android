# Возможности GLES и метрика нативного рендера

Статус: черновик (Android backend 1.0). Источник: [`app/src/main/cpp/renderer.c`](../../app/src/main/cpp/renderer.c).

## GL-запросы

Один раз в `renderer_on_surface_created()` после `init_gl()`:
- `GL_VERSION`, `GL_SHADING_LANGUAGE_VERSION`;
- `GL_MAX_TEXTURE_SIZE`, `GL_MAX_TEXTURE_IMAGE_UNITS`;
- `GL_EXTENSIONS` токенизируется по пробелам, точные имена: `GL_EXT_texture_compression_s3tc`, `GL_EXT_texture_compression_dxt1`, `GL_EXT_texture_compression_dxt5`, `GL_OES_compressed_ETC1_RGB8_texture`, `GL_KHR_texture_compression_astc_ldr`.

Лог: `GLES_CAPS: version=...; glsl=...; maxTex=...; maxUnits=...; s3tc_dxt1=...; s3tc_dxt5=...; etc1=...; astc_ldr=...`. Идентификаторы устройства не выводятся, весь список расширений не дампится.

## Метрика

Инкремент только в конце успешного `renderer_on_draw_frame()` после `draw_scene()` (не при раннем возврате, паузе или сбое init). `CLOCK_MONOTONIC`, только GL-поток. Окно завершается каждые ~5 с; `frames`/`intervals` (N-1), `elapsed_ns`, `render_fps`, `max_frame_ms`. Сброс запрашивается UI одним atomic-флагом; группу полей окна меняет только GL-поток в конце успешного кадра. Пауза/пересоздание исключаются из интервала. Обычный rollover сохраняет текущую метку как начало следующего окна. Без `glFinish`/`glReadPixels`, без изменения питания, дисплея, VSync. Это native render throughput тестовой сцены, не GPU/presented FPS и не FPS полной игры. В release регулярный лог отключён (`NDEBUG`).

## Ограничения

Проверка только синтаксисом NDK clang; на устройстве не запускалось.