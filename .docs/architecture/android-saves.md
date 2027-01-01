# Android saves backend

**Статус:** реализовано отдельно от интеграции.

**Источник:** [android_saves.h](../../app/src/main/cpp/platform/android_saves.h), [android_saves.c](../../app/src/main/cpp/platform/android_saves.c), [saves_test.c](../../tools/tests/saves/saves_test.c), [build-test.ps1](../../tools/tests/saves/build-test.ps1).

**Проверка:** NDK `clang --target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror` успешно собирает модуль и автономный тест. Тест проверяет запись, перезапись, prefixed-имя, traversal, пустую длину, лимит чтения, отсутствие `.tmp` и сброс каталога. На устройстве не запускался.

## Контракт
- `android_saves_set_dir` принимает непустой абсолютный путь к существующему каталогу.
- `android_saves_clear_dir` сбрасывает настроенный каталог.
- `pk_save_read` читает только простое имя без `/`, `..` и NUL.
- Размер чтения ограничивается `max_bytes`.
- Буфер выделяется динамически и принадлежит вызывающему коду.
- `pk_file_replace` принимает простое имя или префикс `ux0:data/pukey/`.
- Путь разрешается только внутри `save_dir`.
- Запись идёт во временный `<name>.tmp`.
- `fsync(fd)` вызывается до закрытия.
- `rename()` атомарно заменяет старый файл.
- `fsync(dir_fd)` вызывается после rename.
- При ошибке `.tmp` удаляется, старый файл не повреждается.
- `len == 0` создаёт пустой файл.
- EINTR и частичные `write()` обрабатываются.
- Мьютекс защищает `save_dir`.

## Не подключено
- JNI, CMake и Java SAF ещё не используют модуль.
- Проверка на устройстве не выполнялась.
- Код и автономный тест являются источником истины.
