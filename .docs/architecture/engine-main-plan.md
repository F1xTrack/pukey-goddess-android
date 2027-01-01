# План порта `src/main.c` на Android

Статус: аудит выполнен, локальный; код не менялся. Источник: upstream `Jenova776/pukey-goddess-vita`, SHA `363415f6fb0090e865e8eb30593229742457296f`, `src/main.c` (4933 строки). Связанные страницы: [engine-port-plan.md](engine-port-plan.md), [engine-game.md](engine-game.md), [android-viewport.md](android-viewport.md).

## Разделы `src/main.c`

- 1-14 `#include` VitaSDK; 16-75 заголовки движка; 77-81 heap/stack Vita и `SCREEN_W 960`/`SCREEN_H 544`.
- 82-160 пути, отладочные флаги, глобалы сохранений; 164-180 `save_write/load/path`.
- 199-247 аудио-колбэки; 181-3114 склейки `sw_*`/`mg_*`, UI, видео, `frame_swap` (2824), `clocks_check` (2835), тур (2851-3114).
- 3115-3394 `main()`: инициализация; 3395-4906 `for (;;)`: ввод 3396-3441, титул/загрузка 3442-4001, логика 4002-4765, рендер 4766-4882, FPS-лог 4889-4905; 4908-4933 завершение.

## VitaSDK и замены

- `sceKernelGetProcessTimeWide` (46 вызовов: 822, 823, 1380, 1386, 1591, 1868, 1893, 1906, 1915, 1935, 1948, 1955, 2615, 2619, 2623, 2653, 2944, 2955, 2974, 2992, 3276, 3282, 3369, 3394, 3405, 3532, 3676, 3889, 3994, 4017, 4221, 4252, 4363, 4513, 4532, 4614, 4615, 4677, 4769, 4779, 4784, 4786, 4788, 4835, 4875, 4891) → `android_time_us()`; `sceKernelExitProcess` 3139, 3236, 4931 → код возврата; `sceKernelPowerTick` 3401 → убрать.
- `sceCtrlSetSamplingMode` 3141, `sceCtrlPeekBufferPositive` 3397, 3413 → `android_input_poll`/`ANDROID_BTN_*` ([android_platform.h](../../app/src/main/cpp/platform/android_platform.h)).
- `sceTouchSetSamplingState` 3142, `sceTouchPeek` 3427, 3433 → `AndroidTouchPoint`; `tap_x/tap_y` 3440-3441 без множителя `1080/1088`.
- `scePowerSet/Get*ClockFrequency` 2837-2843, 3120-3124 → удалить; `sceDisplayGetVcount`/`WaitVblankStart` 2828-2829, `vglSetVDMBufferSize` 3131, `vglInitWithCustomThreshold` 3136, `vglWaitVblankStart` 3138, `vglSwapBuffers` 2830, 3823, `vglMemFree` 3036 → EGL/GLSurfaceView, [android_gles.h](../../app/src/main/cpp/platform/android_gles.h).
- `sceIoGetstat` 400, 404, `sceIoRemove` 3332, 3343, `sceIoMkdir` 3344 → `pk_file_*`/`android_saves` ([android_files.h](../../app/src/main/cpp/platform/android_files.h), [android_saves.h](../../app/src/main/cpp/platform/android_saves.h)).
- `sceAppUtilInit`/`LaunchWebBrowser` 2548-2554 — прямого Android-модуля нет (нужен JNI Intent). `SceCommonDialog` только в комментарии 3132; `SceAppMgr`/`SceNpTrophy`/`SceSysmodule`/`SceRtc` не вызываются (трофеи через `pk_trophy_np_*`: 3134, 3140, 4929).

## Тайминг и 120 FPS

- `wdt` 4017-4020 и титульный `dt` 3676-3679 — переменные, clamp 0.1 с; `pdt` игрока 4532-4534 переменный; передаются в `pk_chobi_update` 4365, `sw_*_tick` 4366-4374, `pk_gamemenu_input` 4065 и др.
- Жёсткие `1/60`: `pk_confirm_input` 3546, `pk_settings_menu_input` 3595, `newgame_t` 3813, `s_walk` 4489, `s_foc` 4511 — при 120 FPS ускоряются вдвое.
- `frame_swap()` 2823-2831 ограничивает 30 FPS двумя vblank при `PK_SET_FRAME_RATE == 0`, иначе только `vglSwapBuffers` (потолок — vsync 60 Гц). Замена на EGL swap снимает ограничение для `wdt`-логики.
- Кадро-счётчики ускорятся ×2 на 120 FPS: 3443-3501, 4345, 4351, 4362, 4589, 4634, 4655, 4750, 4885-4886; `s_ht * 60.0f` 4232 остаётся 60 Гц. Физика в `main.c` от фиксированных 30/60 FPS не зависит.

## Разбиение API (план)

- `int pk_android_init(int fb_w, int fb_h)` — 3116-3394: лог/сообщения, убрать 3120-3142, `glViewport` 3143 → `android_viewport_compute/gl_rect`, данные 3145-3180, `pk_ui_init(fb_w, fb_h)` 3188, шрифты/виджеты 3182-3355, видео 3362-3368, трофеи 3376-3384; `pk_msgscreen_fatal` 3139/3175/3179/3236/3357-3359 → код `< 0`.
- `void pk_android_resize(int fb_w, int fb_h)` — пересчёт viewport, `pk_ui_init` (в `pk_ui.c` размеры в `g_sw/g_sh`) и aspect.
- `int pk_android_frame(void)` — тело 3396-4906; ввод через `android_input_poll`; `break` 3398/3977/4883 → код выхода; `frame_swap` 3974/4879 убрать; локальные переменные `main` → файловый `static`.
- `void pk_android_shutdown(void)` — 4908-4931 без `sceKernelExitProcess`.

## 1920×1080 и view/proj/UI

- `SCREEN_W/H` (960×544) зашиты в 3143, 3188, 3936, 3952, 3971, 4783, 4797, 4806-4807, 4827, 4842, 4867, 2996-3005. Для 1920×1080: `fb_w/fb_h` в `pk_ui_init`, aspect `fb_w/fb_h` в `pk_world_draw` 4783, полноэкранные `pk_ui_image` 4806-4807 и fade 3952/4797/4827 — на весь кадр, `glScissor` 3933/4842 — масштабировать.
- Камера: `m[16]`/`fov` в 4446, 4569-4620 (`main_camera` 2183, `search_camera` 2222), `g_sw.cam_m` 4622; `pk_world_draw(world, m, fov, aspect)` 4783; `pk_post_tick` 4774; UI 4794-4860 после мира — разделение view/proj/UI сохраняется ([android_viewport.h](../../app/src/main/cpp/platform/android_viewport.h)).

## Ограничения

- Проверен только `src/main.c` на указанном SHA; `pk_*.c`, `pk_post`, `pk_ui` и FBO на 1920×1080 не проверялись.
- На устройстве не запускалось, сборки/adb не выполнялись.
