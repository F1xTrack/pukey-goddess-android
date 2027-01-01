# Импорт папки Steam на Android

**Статус:** Java и host-тесты готовы. Привязка JNI и проверка на телефоне — следующий этап.

## Раскладки SAF

| Выбранная папка | Требуемые пути относительно неё |
|---|---|
| Готовая папка | `Paks/`, `conv/schema.bin`. Папки `Paks/` и `conv/` в корне направляют импорт в прежнюю ветку, даже если схема отсутствует: это сохраняет прежнюю диагностику. |
| Корень установки Steam | `PUKEY_GODDESS_SHOT_TRICK/Content/Paks/` и `PUKEY_GODDESS_SHOT_TRICK/Binaries/Win64/PUKEY_GODDESS_SHOT_TRICK-Win64-Shipping.exe`. |
| Внутренняя папка игры | Те же `Content/Paks/` и `Binaries/Win64/...exe`, но без префикса `PUKEY_GODDESS_SHOT_TRICK/`. |

[`SafImportValidation`](../../app/src/main/java/com/nativeruntimetest/SafImportValidation.java)
определяет структуру независимо от Android. Готовая раскладка сохраняет старые правила
глубины и копирования, включая `conv/Font`, `conv/Lang` и `conv/Movie`. Для Steam
[`DataLayout`](../../app/src/main/java/com/nativeruntimetest/DataLayout.java) сверяет размеры
ровно пяти контейнеров Steam 1.0.2. Если SAF не сообщил размер, он проверяется после копирования.
EXE должен быть обычным непустым файлом. Его копия читается как данные, а не запускается.

## Транзакция Steam

[`SafDataImporter`](../../app/src/main/java/com/nativeruntimetest/SafDataImporter.java)
пишет пять контейнеров в `files/pukey_data.tmp/Paks/`; `Engine/` и прочие файлы
Steam не копируются. Схема создаётся в `pukey_data.tmp/conv/schema.bin` из
`cache/import_shipping.exe`. Копия EXE и её `.part` удаляются в `finally` до запекания.
Затем запекатель пишет `conv/light.bin`. «Пропустить свет (быстрее)» сохраняет
контейнеры и схему, но не публикует `light.bin` или его временные файлы. Другие ошибки
схемы или запекателя прерывают импорт; staging удаляется, прежние данные не меняются.

После проверки обязательных файлов staging публикуется через `ATOMIC_MOVE` в
`files/pukey_data`. Прежний каталог, если он есть, перед публикацией переименовывается в
`pukey_data.previous`; при отказе публикации переименование откатывается. Если процесс
закрыли между переименованиями, следующая попытка Steam-импорта восстанавливает `.previous`
при отсутствии `pukey_data`. Это атомарная публикация готового каталога, не гарантия
сохранности при потере питания. Исходная папка удаляется только после повторной проверки
данных, верификации возможности удаления и отдельного подтверждения пользователя.
URI, абсолютные личные пути и сырые ошибки нативного конвертера не выводятся из Java.

## JNI

В [`NativeEngine`](../../app/src/main/java/com/nativeruntimetest/NativeEngine.java):

```java
public interface ConvertProgress { void onProgress(String stage, int done, int total); }
public static native String generateSchemaFromExe(String exePath, String outSchemaPath, ConvertProgress progress);
public static native String bakeLighting(String dataDir, ConvertProgress progress);
public static native void cancelConversion();
```

Схема и свет генерируются синхронно в потоке I/O; `null` — успех, для запекания `CANCELLED`
означает пропуск. Callback схемы может быть `null`. Callback света вызывается синхронно на
потоке вызова и только до возврата из `bakeLighting`. Первый callback нужен сразу после
инициализации флага отмены: до него кнопка пропуска скрыта. В `done/total` мост передаёт
**общий** прогресс запекания, а не счётчики, обнуляющиеся на каждой стадии C-запекателя.
`cancelConversion()` только помечает отмену текущего запекания и не ждёт окончания потока.
Мост на время выполняет запекание с нативным файловым корнем, указывающим на staging,
до запуска игрового рендера; требования к парсерам описаны в
[генераторе схемы](android-schema-gen.md) и [запекателе света](android-light-bake.md).

## Проверка и ограничения

`pwsh -File tools/tests/steam-saf-import/run.ps1` проверяет раскладки, размеры, прогресс,
отмену, публикацию, откат и удаление временного EXE. Хост использует синтетические файлы
и подставной конвертер, не игровой EXE и не реальные SAF-провайдеры.
Steam-ветка создаёт только схему и опциональный свет; она не заменяет ПК-конвертер
для дополнительных ресурсов `conv/` (например, подготовленных роликов).
Следующий барьер: связать JNI, собрать приложение и проверить на Android оба источника,
запуск игры с `light.bin` и без него, а также удаление исходной папки после подтверждения.
