# Подписи целевого FPS на Android

Статус: реализовано, проверено на хосте.

В [pk_settings.c](../../app/src/main/cpp/engine/core/pk_settings.c) `refresh_item`
записывает в `Row_FrameRate → ValueText` значение из редактируемого индекса:
`0 → 30 FPS`, `1 → 60 FPS` (по умолчанию), `2 → 120 FPS`. Исходные ключи
`SET_081…083` описывают варианты ПК, где третья подпись может быть `V-Sync`.
На Android эта строка не запрашивает перевод значения ни на одном языке.
Остальная локализация и формат `FrameLimit` не меняются.

До применения меню показывает выбор, а не текущую цель сессии.
`pk_settings_target_fps()` возвращает цель, не измеренный FPS и не частоту экрана.

`pk_settings_load` обновляет цель один раз по итоговому индексу. Если основной
файл недоступен, сначала проверяется `.tmp`. При отказе обоих чтений или
недопустимом пути Android возвращает `-1`, настройки по умолчанию и цель 60.
В читаемом файле без `FrameLimit` остаётся 60, другие прочитанные значения
сохраняются. Сам вызов `pk_settings_defaults` для подготовки копии настроек
не меняет цель сессии. Загрузка не перезаписывает файл.

## Проверка

Из корня в Developer Command Prompt VS 2022 (x64):

```bat
if not exist build\work\fps-labels mkdir build\work\fps-labels
set "TEMP=%CD%\build\work\fps-labels"
set "TMP=%TEMP%"
cl /nologo /std:c11 /utf-8 /D__ANDROID__ /Iapp/src/main/cpp/engine/include /Iapp/src/main/cpp/platform tools/tests/android-fps-labels/labels.c app/src/main/cpp/engine/core/pk_settings.c /Fobuild/work/fps-labels/ /Febuild/work/fps-labels/labels.exe && build\work\fps-labels\labels.exe
```

[Регрессия](../../tools/tests/android-fps-labels/labels.c) проверяет выбор,
подтверждение, сохранение, загрузку, повторное открытие и сброс для всех
культур. Ожидается `cultures=15 roundtrips=45 FPS-key lookups=0`.
После сохранения каждого из 120/60/30 и восстановления из `.tmp` тест
моделирует отсутствие обоих файлов: ожидается `missing rc=-1 index=1 target=60`.
Также проверяются NULL, пустой путь, пустой и частичный файл.
Виджеты, словарь и хранилище синтетические. На устройстве отдельно проверить
видимость подписей после смены языка и перезапуска, не выводя из них скорость игры.
