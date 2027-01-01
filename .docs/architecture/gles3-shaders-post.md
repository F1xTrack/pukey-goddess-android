# GLES3 post: P_STATIC depth и dirty-rect видео

Статус: исправление проверено host-тестом и `clang -fsyntax-only`.

## Проблема

1. `pk_world_set_video` получал один и тот же GL id текстуры видео (FBO `pk_video.c` переиспользуется на клип); `dirty_rects` (`pk_world.c:1640-1717`) и `scene_cached` (`:1500-1540`) хешировали только этот id/uv/vrect, поэтому новый декодированный кадр не инвалидировал `vrect`: видео замирало/обновлялось только внутри dirty rects квадов `?`/стакана (или кадр целиком отбрасывался как `noted=3`).
2. `P_STATIC` восстанавливал глубину статического кэша через `gl_FragDepth = texture(uT1, vD).r` (`android_shaders_post.h:315-323`), что на Android не проверялось (`.docs/architecture/gles3-shaders-post.md`: `gl_FragDepth`/FBO/depth-текстура не тестировались на устройстве). При неверной глубине внутри dirty rects `draw_scene(w, 2)` (`draw_pass(part=2)`) отсекал `MI_Fam_Movie` по depth-тесту: оставался статический фон кэша (розовые полки) ровно по габаритам квадов.

## Исправление

- `pk_world.c`: добавлено `video_serial`; `pk_world_set_video` инкрементирует его при `tex != 0`; серийник входит в `h[0]` (`dirty_rects`) и в `d` (`scene_cached`) — активное видео судит `vrect` каждый кадр и не даёт `noted=3`, при этом статический кэш и частичная перерисовка сохраняются (`st=1`, dirty rects = `vrect` + bbox изменившихся квадов).
- `pk_post.c`,`android_shaders_post.h`: `P_STATIC` теперь только копирует цвет; глубина копируется точно через `glBlitFramebuffer(..., GL_DEPTH_BUFFER_BIT, GL_NEAREST)` из `g_st_fbo` в `T_SCENE` (оба depth — `GL_DEPTH_COMPONENT24`, без MSAA; по прямоугольникам dirty rects или весь экран). `gl_FragDepth` из `P_STATIC` убран.
- `pk_dirty.c/h`: добавлен `pk_dirty_item()` — общая логика «изменился ключ → в dirty union старый+новый rect» (используется в `dirty_rects`), доступна host-тесту.

## Проверка и стоимость

- Host-тест `tools/tests/world-video-dirty/`: `FAILURES=0` (смена кадра при том же `video_tex` id судит `vrect`; смена квада при активном видео сохраняет video-rect; контракт глубины/исходников).
- `clang --target=aarch64-linux-android26 -std=gnu11 -fsyntax-only -Wall -Wextra` для `pk_world.c`, `pk_post.c`, `pk_dirty.c`: exit 0.
- Стоимость: при активном видео на кадр добавляется только `vrect` (P_STATIC color + depth-blit по прямоугольникам + 1 draw видео-квада); полный `draw_scene(w,0)` не вызывается, кэш сцены для видео-выключенных кадров не меняется.

## Ограничения

- Устройство/ADB/Gradle не запускались; поведение `glBlitFramebuffer` и fps на реальном Adreno требуют проверки на устройстве.
