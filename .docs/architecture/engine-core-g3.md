# Импорт core G3: `pk_file.c` (заменён платформенным слоем)

Статус: G3 закрыт без копирования upstream-файла; сборка проверена.

## Источник

- Upstream: `Jenova776/pukey-goddess-vita`, SHA `363415f6fb0090e865e8eb30593229742457296f`, `src/core/pk_file.c` (172 строки, GPL-3.0-or-later).
- По решению lead «G3 = все оставшиеся» после G1/G2/G3a/G3b в `src/core/*.c` остался только `pk_file.c`; его заголовок уже есть: [pk_file.h](../../app/src/main/cpp/engine/include/pk_file.h).

## Почему `pk_file.c` не импортирован

- `pk_file_open/pk_file_size/pk_file_read_at/pk_file_close` в upstream читают через `stdio`/`sceIo`, а на Android контракт уже реализован [android_files.c](../../app/src/main/cpp/platform/android_files.c) поверх смонтированных FD (`android_files_mount`).
- `pk_file_replace` (5 арг.) реализован в [android_saves.c](../../app/src/main/cpp/platform/android_saves.c) (атомарная запись в приватную папку), 4-аргументный контракт upstream — в [android_pk_compat.c](../../app/src/main/cpp/engine/core/android_pk_compat.c) (`pk_android_file_replace`); макрос в `pk_file.h` перенаправляет вызов.
- Копия upstream `pk_file.c` дала бы дубли символов `pk_file_*` при линковке и обошла бы FD-бэкенд; поэтому `engine/core/pk_file.c` намеренно не создаётся.
- `#include <psp2/io/*>` в upstream `pk_file.c` (строки 8–11) находятся внутри `#ifdef __vita__`; `vitaGL` нет.

## Проверка

[tools/tests/core-g3/build-check.ps1](../../tools/tests/core-g3/build-check.ps1): скачивает upstream `pk_file.c` в `build/checks/core-g3/upstream/` только для сверки, затем NDK clang (`--target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c`) собирает `android_files.o`, `android_saves.o`, `android_pk_compat.o` в `build/checks/core-g3/`.

- `llvm-nm -u`: в трёх `.o` нет символов `vgl*`/`sce*`.
- `llvm-nm --defined-only`: `pk_file_open/size/read_at/close` в `android_files.o`, `pk_file_replace` в `android_saves.o`, `pk_android_file_replace` в `android_pk_compat.o`.

## Ограничения

- Upstream `pk_file.c` в репозиторий не добавлялся; `pk_file.h` не менялся.
- На устройстве не запускалось; проверка — компиляция и символы через `llvm-nm`.
