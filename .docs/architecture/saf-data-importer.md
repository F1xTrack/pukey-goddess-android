# Импорт данных через SAF в приватное хранилище

**Статус:** правила импорта вложенных медиа `conv/Movie` проверены на хосте, на устройстве не проверялись.

**Источник:** [SafDataImporter.java](../../app/src/main/java/com/nativeruntimetest/SafDataImporter.java), [SafImportValidation.java](../../app/src/main/java/com/nativeruntimetest/SafImportValidation.java), [DataLayout.java](../../app/src/main/java/com/nativeruntimetest/DataLayout.java), [SafTree.java](../../app/src/main/java/com/nativeruntimetest/SafTree.java), [NativeFiles.java](../../app/src/main/java/com/nativeruntimetest/NativeFiles.java), [SafDepthTest.java](../../tools/tests/saf-depth/SafDepthTest.java), [SafImportSafetyTest.java](../../tools/tests/saf-import-safety/SafImportSafetyTest.java).

## Контракт
- `SafDataImporter.importFromTree(Context, Uri, File, AtomicBoolean, ProgressListener)` — блокирующий импорт, вызывать в фоновом потоке; UI-вызовов и логов URI/личных путей нет.
- `ProgressListener.onProgress(copiedFiles, totalFiles, relPath)` уведомляет о каждом готовом файле.
- `ImportResult` содержит `ok`, `targetDir`, `filesReady`, `message`; ошибки и отмена возвращают понятную русскую диагностику.
- `getDataDir(appFilesDir)` -> `<appFilesDir>/pukey_data`.
- `hasImportedData(appFilesDir)` проверяет все 6 путей `DataLayout.requiredPaths()` и размеры через `DataLayout.checkSize`.

## Порядок импорта
- Поддерживается стандартная раскладка выбранной папки: корень содержит `Paks` и `conv` (плюс `conv/Font`, `conv/Movie`, `conv/Lang`).
- Сначала выполняется проверка наличия и размеров обязательных файлов; при ошибке импорта сразу возвращает `ok=false` и ничего не копирует.
- Имена документов проверяются на `..`, `/`, `\`, NUL и пустоту (для всех сегментов пути); виртуальные документы и каталоги в качестве файлов пропускаются.
- Правила глубины (`SafImportValidation`):
  - `LEGACY_MAX_DEPTH = 4` — прежнее поведение без изменений: `Paks` и `conv` (включая `conv/Font`, `conv/Lang` и плоские файлы `conv/Movie`) принимают каталоги до 3 сегментов и файлы до 4 сегментов; прямыми подкаталогами `conv` остаются только `Font`, `Movie`, `Lang`.
  - `MAX_DEPTH = 6` — новые вложенные медиапакеты только под `conv/Movie`: каталоги до 5 сегментов включительно, файлы до 6 сегментов включительно и только с расширением `.mp4` (регистр не важен). Пример из манифеста: `conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_01/T_FAM_STANDBY_A_TYPEA_01.mp4` (6 сегментов).
  - Глубже 6 сегментов, не-`.mp4` на глубине >4, вложенные каталоги в `conv/Font`/`conv/Lang`/`Paks` на глубине >=4 отклоняются; валидация имён и типов не ослаблена.
- Обход ограничен явно: `visitedDirIds` (Set id каталогов) прерывает повторный вход/цикл по одному document id; `MAX_VISITED_DIRECTORIES = 1024` — предел числа каталогов на один корень, при превышении импорт завершается ошибкой fail-closed.
- Копирование идёт через `<name>.part`, буфер 128 КБ, затем атомарный `Files.move(..., REPLACE_EXISTING)`.
- Повторный выбор идемпотентен: файл с совпадающим непустым размером пропускается; отсутствующие/несовпадающие по размеру файлы копируются, существующие файлы с совпадающим размером не перезаписываются. Старый набор данных в `pukey_data` не удаляется.
- `cancelled.get()` проверяется в цикле копирования; `.part` удаляется при отмене или ошибке.
- `NativeFiles.setDataRootDir(getDataDir(...).getAbsolutePath())` — точка подключения чтения из приватных данных.

## Удаление исходной папки (защитный инвариант)
- `canDeleteSourceTree(ctx, treeUri)` проверяет `FLAG_SUPPORTS_DELETE` у корневого документа; при ошибке/`null`/`SecurityException` возвращает `false`.
- `deleteSourceTreeAfterVerifiedImport(ctx, treeUri, appFilesDir)` СНАЧАЛА проверяет `hasImportedData(appFilesDir)`; если все 6 файлов не верифицированы, возвращает `false` и ничего не удаляет.
- Удаляется только `rootDocUri` переданного `treeUri` через `DocumentsContract.deleteDocument`; исключения не приводят к крашу, URI не логируется.
- Удаление выполняется только после явного подтверждения пользователя в UI-диалоге («папка больше не нужна и занимает место»); сам импортер диалог не показывает.

## Проверка
- `pwsh -NoProfile -File tools/tests/saf-depth/build-test.ps1` — запускает `SafImportSafetyTest` и синтетические сценарии `SafDepthTest`: границы глубины, расширения, проверка имён и обходов, ветки `conv` и лимиты.
- Дополнительный сравнительный сценарий запускается только с явно переданным `-ManifestPath <путь>`: тест читает список путей из внешнего манифеста из 150 записей, но не открывает сами файлы данных.
- Тесты не требуют Gradle, CMake или устройства.

## Локальное восстановление вложенных STANDBY (repair)

Статус: проверено на хосте, на устройстве не проверялось.

**Проблема.** В уже установленной игре (`com.nativeruntimetest`, `hasImportedData == true`) могут отсутствовать 17 вложенных роликов `conv/Movie/Fam/STANDBY_A_TYPEA_20261014/*` из-за `MAX_DEPTH=4` старого SAF-импорта. Если исходная папка осталась доступна, весь набор данных импортировать заново не нужно.

**Решение.** `StandbyRepair` (ядро Java) и `StandbyRepairAndroid` (на `SafTree`) подключены в `MainActivity`:
- в `StandbyRepair` задан список 17 допустимых относительных путей и размеров (2 335 885 байт суммарно); сами файлы в APK не входят;
- вызывается в `MainActivity.onCreate` до `enterEngineMode` только если `hasImportedData` и `StandbyRepair.isComplete(files/pukey_data)` == false; при 0 отсутствующих вопросов нет;
- диалог: «Выбрать папку» (`ACTION_OPEN_DOCUMENT_TREE`, только `FLAG_GRANT_READ_URI_PERMISSION`, без persistable-разрешений и без чтения чужих persisted grants) или «Продолжить без восстановления»; отмена/ошибка возвращают тот же диалог, без автоматических циклов;
- I/O только в `ioExecutor`; копируются только отсутствующие файлы `<name>.part` → проверка размера → `fsync` → `Files.move` без замены; существующие файлы и сейвы (`files/save.dat`, `save_challenge.dat`, `trophies.dat`, `settings.ini`) не трогаются;
- после операции движок запускается один раз, меню удаления источника не открывается; гонки с `onPause`/`onResume`/`onDestroy` закрыты флагами/`standbySeq`/отменой.

**Файлы.** [`StandbyRepair.java`](../../app/src/main/java/com/nativeruntimetest/StandbyRepair.java), [`StandbyRepairAndroid.java`](../../app/src/main/java/com/nativeruntimetest/StandbyRepairAndroid.java), [`StandbyRepairTest.java`](../../tools/tests/standby-repair/StandbyRepairTest.java), [`build-test.ps1`](../../tools/tests/standby-repair/build-test.ps1).

**Проверка.** `javac --release 17 -cp <SDK>/platforms/android-35/android.jar` для `app/src/main/java` — OK; host-тест `tools/tests/standby-repair/build-test.ps1` (0/часть/17 отсутствуют, ошибочный/усечённый источник, отмена, конфликт размера, сохранность существующих/сейвов) — ALL TESTS PASSED.

**Ограничения.** Только для установленной игры с `hasImportedData`; обычный SAF-импорт (`SafDataImporter`/`SafImportValidation`/`SafTree`) не меняется; нет новых permissions; на устройстве не проверялось (ADB/Gradle не запускались).
