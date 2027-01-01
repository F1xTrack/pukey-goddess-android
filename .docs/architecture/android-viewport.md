# Android viewport: fit без растяжения

Статус: реализовано локально; GL/Java интеграция не выполнена.

Источники: [`../../app/src/main/cpp/platform/android_viewport.h`](../../app/src/main/cpp/platform/android_viewport.h), [`../../app/src/main/cpp/platform/android_viewport.c`](../../app/src/main/cpp/platform/android_viewport.c), тест [`../../tools/tests/viewport/viewport_test.c`](../../tools/tests/viewport/viewport_test.c), сборка [`../../tools/tests/viewport/build-test.ps1`](../../tools/tests/viewport/build-test.ps1).

## Назначение

`AndroidViewport` вычисляет центрированный `glViewport` для целевой логической/рендер-площадки 1920×1080 на экране Android без искажения пропорций. Площадка 960×544 сохраняется только для совместимости с Vita. Поддерживает letterbox/pillarbox и обратное преобразование касаний из верхнего-левого угла экрана в виртуальные координаты.

## API

- `android_viewport_compute(surface_w, surface_h, virtual_w, virtual_h, out)`
- `android_viewport_screen_to_virtual(vp, sx, sy, out_vx, out_vy)`
- `android_viewport_gl_rect(vp, out_x, out_y, out_w, out_h)`

## Расчёт

- `scale = min(surface_w / virtual_w, surface_h / virtual_h)`.
- `vp_w`, `vp_h` получаются усечением `virtual * scale`, затем ограничиваются размерами surface.
- `vp_x = (surface_w - vp_w) / 2`, `vp_y = (surface_h - vp_h) / 2`.
- При 2400×1080 получается fit по высоте: viewport 1905×1080, поля слева/справа.
- При 1080×2400 получается fit по ширине: viewport 1080×612, поля сверху/снизу.
- При точном совпадении 960×544 offset равен 0, `scale = 1.0`.
- Для 1920×1080 на 2400×1080 viewport равен 1920×1080, `scale = 1.0`; на 3200×1440 — 2560×1440, `scale = 4/3`.

## Обратное преобразование

- Точка строго внутри viewport переводится в `[0..virtual_w] x [0..virtual_h]`.
- Точки в чёрных полосах или вне viewport возвращают 0.
- `NaN` и `Inf` отклоняются кодом -1.
- `android_viewport_gl_rect` переводит `vp_y` в координаты OpenGL: `gl_y = surface_h - (vp_y + vp_h)`.

## Проверка

```text
powershell -ExecutionPolicy Bypass -File tools/tests/viewport/build-test.ps1
```

Покрыты landscape 2400×1080 и 3200×1440, portrait 1080×2400, точное совпадение, центр и углы viewport, чёрные полосы, невалидные размеры, `NULL`, `NaN`/`Inf`.

## Ограничения

- Модуль не меняет `renderer.c`, Java, Gradle, CMake или системные настройки.
- Не запускался на устройстве; NDK-компиляция не доказывает поведение APK.
- Индекс `.docs/README.md` синхронизирует владелец индекса отдельно.