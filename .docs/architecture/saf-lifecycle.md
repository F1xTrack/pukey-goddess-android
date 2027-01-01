# SAF lifecycle и транзакция mount

Статус: proposed (после коммита `cdef390`, доработка MainActivity/SafStorage в текущей волне)

Источники:
- `app/src/main/java/com/nativeruntimetest/MainActivity.java`
- `app/src/main/java/com/nativeruntimetest/SafStorage.java`
- `app/src/main/java/com/nativeruntimetest/SafTree.java`
- `app/src/main/java/com/nativeruntimetest/DataLayout.java`
- `app/src/main/java/com/nativeruntimetest/NativeFiles.java`

## Контракт
- `SafStorage.validateTree(Context, Uri, int token, AtomicInteger currentToken, ValidationCallback)` запускает всю тяжёлую работу (`ContentResolver`, `SafTree.openRead`, `getStatSize`, `DataLayout.checkSize`) в `VALIDATION_EXECUTOR`, а публикацию результата — на main thread через `MAIN_HANDLER`.
- `ValidationResult implements AutoCloseable`: поля `ok`, `message`, методы `boolean mount()` и `close()`. `mount()` выполняет короткий транзакционный `NativeFiles.mount(paths, fds)` с уже открытыми FD и закрывает оригинальные `ParcelFileDescriptor` после синхронного dup.
- Перед публикацией проверяется `token == currentToken.get()`; устаревший результат закрывается без mount и без callback.
- На main thread mount выполняется в `try (ValidationResult r = prepared) { mounted = r.mount(); }`, что гарантирует закрытие FD при успехе, ошибке и отмене.
- При неактуальном токене после mount результат закрывается, callback не вызывается.
- Один путь публикации: mount происходит только в этом блоке, повторных вызовов нет.

## Выбор папки
- Старый рабочий доступ не освобождается до проверки новой папки: `pendingOldUri` освобождается только после успешного mount новой.
- Повторно выбранный тот же URI не освобождается дважды (`oldUri.equals(uri.toString())`).
- При невалидных данных новый grant освобождается, старый mount сохраняется.
- При отзыве persisted grant `refreshFolderStatus()` очищает prefs и показывает `status_lost`.

## Жизненный цикл
- `onResume` вызывает `refreshFolderStatus()`, но `startValidation` пропускает дубль при совпадении `inFlightUri`.
- `onDestroy` выставляет `destroyed`, инкрементирует `validationToken`, вызывает `SafStorage.shutdown()`; запоздавшие результаты закрываются без UI.
- UI обновляется только на main thread; логи не содержат URI и имён файлов.

## Ограничения провайдеров
- `getStatSize()` может вернуть `-1`; такой размер не подтверждает версию (`DataLayout.checkSize` возвращает `null`, но результат помечается как непроверенный).
- Провайдеры SAF могут отзывать доступ вне приложения; `hasPersistedRead` проверяется при старте и resume.
- `DocumentsContract` может вернуть дубликаты имён; `SafTree` отклоняет их.
- Не читается содержимое контейнеров, не выполняются сканы.

## Проверка
- `javac --release 17` с `android-35/android.jar` и временными `R.java` проходит для `MainActivity`, `SafStorage`, `SafTree`, `DataLayout`, `NativeFiles`, `NativeBridge`.
- Gradle/CMake/adb не запускались. `status_validation_started` отсутствует в `strings.xml` — требуется добавление владельцем ресурсов.