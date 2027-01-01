# Save/Load/Continue: host-прогон

Статус: проверено host-тестами (Linux/WSL, gcc) и NDK-компиляцией; Android-цель и UI-цепочка `pk_main` отдельно не запускались.

## Тест
- Файл: `tools/tests/save-flow/save_flow_test.c`
- Сборка/запуск: `powershell -File tools/tests/save-flow/build-test.ps1`
- Результат последнего запуска: `SUMMARY: failures=0`.
- Для Android предусмотрен тест `tools/tests/save-android-readback/`
  (`save_android_readback_test.c`, `build-test.ps1`), запуск `pwsh -NoProfile -File tools/tests/save-android-readback/build-test.ps1`
  (host через WSL gcc `-D__ANDROID__` + NDK clang `--target=aarch64-linux-android26 -Wall -Wextra -Werror`;
  корень репозитория определяется по расположению скрипта).
- Тестовые данные: только `build/host-saveflow/data` и `/tmp/save-readback-*`, синтетические `PkSave`;
  пользовательские/Steam данные не читаются и не меняются.

## Что доказано
- `pk_save_default` (`app/src/main/cpp/engine/core/pk_save.c:18`) даёт валидный пустой профиль: magic, version, coins=100, game_level=1.
- `pk_save_write` (`pk_save.c:115`) + `pk_android_file_replace` (`android_pk_compat.c`) + `pk_file_replace` (`android_saves.c`) атомарно записывают слот и читают его обратно с теми же полями.
- `pk_save_load` (`pk_save.c:92`) возвращает 0 для валидного слота; `pk_save_source()` (`pk_save.c:90`) равен 0 для основного файла.
- Android-fix: на `__ANDROID__` `load_one` читает через save-dir слой `pk_save_read_prefix` (`android_saves.c`) с валидацией имени/типа; fallback `.tmp/.bak` идёт через тот же слой. `pk_settings_load` и `pk_trophy.c` читают через `pk_save_read`; запись остаётся save-dir-aware. Host-тест проверяет `cwd != save-dir`, реинициализацию, `.bak` при перезаписи, `.tmp/.bak`/порчу, настройки/трофеи, негативные пути и неизменность файлов при чтении.
- Повторная инициализация в том же host-процессе после записи проходит по всем проверенным полям `PkSave`.
- Отсутствующий слот: `pk_save_load` возвращает -2 и заполняет `PkSave` значениями по умолчанию.
- Обрезанный слот (4 байта): возвращает -3.
- Неподдерживаемая версия и неверная magic: возвращают -4.
- Несовпадение checksum: возвращает -5.
- Fallback: при отсутствии основного файла валидный `.tmp` даёт `source=1`, валидный `.bak` даёт `source=2`.
- Повторная запись: вторые данные читаются основным слотом; после удаления основного файла предыдущие данные восстанавливаются из `.bak`.
- `pk_save_delete` (`pk_save.c:105`) удаляет основной слот и копии (политика не менялась).
- `pk_save_new_run` (`pk_save.c:27`) сохраняет XP, финалы, recados/quadros/tips, skill_seen, reserved, one_night и сбрасывает coins/game_level/cleared_round/hand.
- `pk_saver_write/pk_saver_wait` (`pk_saver.c`) асинхронно сохраняют данные и обновляют счётчик `pk_saver_done`.
- Platform backend (`android_saves.c`) отклоняет traversal/subdir/абсолютные пути вне save-dir и symlink/не-regular; чтение допускает простое имя, `ux0:data/pukey/<name>` и абсолютный `<save_dir>/<name>` (совместимость core-теста).

## Условия доступности Continue
- `g_has_save` объявлен в `app/src/main/cpp/engine/pk_main.c:163`.
- В `title_focus` (`pk_main.c:2619`) кнопка Continue (index 1) отключается при `!g_has_save`.
- `g_has_save` устанавливается в 1 при `save_load(&g_save, PK_SAVE_FILE) == 0` (`pk_main.c:3322`) и при успешном удалении/создании сценариев (`pk_main.c:3706`, `3925`).
- Host-тест проверяет эквивалентное условие: `pk_save_load == 0` => доступно, иначе недоступно.

## Что не доказано
- Фактический запуск на Android-устройстве и поведение platform backend под Android не запускались (ADB запрещён по задаче).
- UI-цепочка pk_main (нажатие A, фокус, переход Continuar) не компилируется/не запускается host-тестом; проверены только функции save/load.
- Миграция старых версий save (v1-v6) не покрыта отдельным fixture.
- Потокобезопасность/гонки pk_saver не проверялись стресс-тестом.
- Android-fix чтения проверен только host-тестом (`-D__ANDROID__` + реальные `android_saves.c`/`android_pk_compat.c`) и NDK-компиляцией; на устройстве не запускался. UI-цепочка Continue на Android отдельно не проверена.
- До исправления `pk_save_load`/`pk_settings_load` читали `ux0:data/pukey/...` через libc `fopen`, а запись шла через save-dir.
