# Импорт engine/game: upstream SHA 363415f

Статус: импорт не выполнен — в upstream на зафиксированном SHA отсутствует `src/game/`.

## Источник

- Репозиторий: `Jenova776/pukey-goddess-vita`.
- SHA: `363415f6fb0090e865e8eb30593229742457296f`.
- Лицензия: GNU GPL v3 (проверен `LICENSE` на этом SHA).
- `CMakeLists.txt` содержит `file(GLOB GAME_SRCS ".../src/game/*.c")`, но дерево коммита содержит только `src/audio`, `src/core`, `src/gfx`, `src/main.c`, `src/ooz`.
- Точный список `src/game/*.c`: пуст. Каталога `src/game/` в дереве SHA нет.
- Специфичных для `game` заголовков `include/pk_*.h` не найдено; существующие заголовки относятся к `core`/`gfx`.

## Зависимости

- Модулей `engine/game/` нет, поэтому внешние символы из `core`, `gfx`, `audio`, `main` не перечисляются.
- Vita-специфичные вызовы (`psp2`, `sceKernel*`, `SceCtrl*`, `mathneon`, `vitaGL`) в `src/game/*.c` не проверялись: файлов нет.

## Проверка сборки

Скрипт [`../../tools/tests/game/build-check.ps1`](../../tools/tests/game/build-check.ps1) ищет `app/src/main/cpp/engine/game/*.c` и при наличии компилирует каждый в `.o` через NDK clang.

```text
powershell -ExecutionPolicy Bypass -File tools/tests/game/build-check.ps1
SKIP: no .c sources ... (upstream SHA ... has no src/game/*.c)
```

- Скомпилировано `.c` -> `.o`: 0.
- Ожидают переноса: нет; отсутствуют сами исходники.
- Сборка не подделывалась, `engine/include`, `engine/core`, `CMakeLists.txt`, Java и Gradle не менялись.

## Ограничения

- Импорт нужно пересмотреть: либо исправить путь/ветку upstream, либо зафиксировать другой SHA, где `src/game/*.c` реально существует.
- До этого `engine/game/` не создаётся, а `tools/tests/game/build-check.ps1` завершается с явным `SKIP` и кодом 0.
- Индекс `.docs/README.md` синхронизирует владелец индекса отдельно.