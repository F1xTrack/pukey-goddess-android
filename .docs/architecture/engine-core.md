# Engine core import

**Статус:** импортировано отдельно от интеграции.

**Источник:** [pk_pak.c](../../app/src/main/cpp/engine/core/pk_pak.c), [pk_iostore.c](../../app/src/main/cpp/engine/core/pk_iostore.c), [pk_install.c](../../app/src/main/cpp/engine/core/pk_install.c), [pk_bmfont.c](../../app/src/main/cpp/engine/core/pk_bmfont.c), [pk_save.c](../../app/src/main/cpp/engine/core/pk_save.c), [pk_settings.c](../../app/src/main/cpp/engine/core/pk_settings.c), [pk_trophy.c](../../app/src/main/cpp/engine/core/pk_trophy.c), [pk_lz4.c](../../app/src/main/cpp/engine/core/pk_lz4.c), [android_pk_compat.c](../../app/src/main/cpp/engine/core/android_pk_compat.c), [core_test.c](../../tools/tests/core/core_test.c), [build-test.ps1](../../tools/tests/core/build-test.ps1).

**Проверка:** NDK `clang/clang++ --target=aarch64-linux-android26 -O2`, C11 `-Wall -Wextra -Werror`, связка с `platform/android_files.c`, `platform/android_saves.c` и реальным `third_party/ooz` (`kraken_port.cpp`, `pk_oodle.cpp`), `-lz`; на устройстве не запускался.

## Импорт
- Upstream: `Jenova776/pukey-goddess-vita` at `363415f6fb0090e865e8eb30593229742457296f`.
- Лицензия: GPL-3.0-or-later, оригинальные копирайты сохранены.
- Модули `src/core/`: `pk_pak`, `pk_iostore`, `pk_install`, `pk_bmfont`, `pk_save`, `pk_settings`, `pk_trophy`, `pk_lz4`.
- Заголовки `include/`: `pk_pak.h`, `pk_iostore.h`, `pk_install.h`, `pk_bmfont.h`, `pk_convpath.h`, `pk_oodle.h`, `pk_file.h`, `pk_log.h`, `pk_run.h`, `pk_save.h`, `pk_settings.h`, `pk_trophy.h`, `pk_lz4.h`.
- Не перенесены: `pk_file.c` (заменён `android_files.c`/`android_saves.c`), `pk_prefetch.c` и `pk_hitch.c` (Vita-потоки/тайминги), `pk_watch.c` (в upstream отсутствует), UI/game-модули `src/core/`, зависящие от gfx/game-стека.
- `pk_trophy_np.c` не перенесён (Vita `SceNpTrophy`); трофеи работают через локальный `trophies.dat`.

## Адаптации под Android
- `pk_log.h`: без Vita/`ux0:`-логирования; не-Vita пути пишут в `stderr`.
- `pk_iostore.c`: отключены `pk_prefetch.h`, `pk_pf_*`, `pk_hitch` (только `__vita__`).
- `pk_install.c`: `pk_install_draw` снова включён через перенесённый `pk_bmfont.c`.
- `pk_settings.c`: под `__ANDROID__` компилируются defaults/load/save/culture; меню `WB_Setting` (pk_widget/pk_confirm) отключено.
- `pk_trophy.c`: под Android дата через `time()`/`localtime_r()`; `localtime` не используется.
- `pk_file.h`: под `__ANDROID__` макрос `pk_file_replace(path,data,len,keep_ext)` → `pk_android_file_replace`.
- [android_pk_compat.h](../../app/src/main/cpp/engine/include/android_pk_compat.h) + `android_pk_compat.c`: адаптер 4-аргументной сигнатуры к 3-аргументной `android_saves`: резервная копия `<path><keep_ext>` через `pk_save_read`, запись, контрольное чтение (несовпадение — `-3`).

## Стыковка
- `pk_file_open/size/read_at/close` совпадают с `android_files`.
- Расхождение `pk_file_replace` снято адаптером без правки `platform/android_saves.[ch]`.
- Модуль не подключён в CMake, JNI и Java.

Ограничения: тесты на синтетических файлах и временном каталоге; реальных игровых `.pak`/`.ucas` нет; запуск на устройстве не выполнялся. Исправлено ожидание теста `pk_install_check` (10 отсутствующих записей: 5 Paks + 5 conv без `texlz.bin`).
