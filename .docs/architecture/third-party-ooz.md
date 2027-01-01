# Третья сторона: ooz/Kraken

Статус: черновик. Источник: `Jenova776/pukey-goddess-vita`, commit `363415f6fb0090e865e8eb30593229742457296f`.

## Файлы

- `app/src/main/cpp/third_party/ooz/kraken_port.cpp`
- `app/src/main/cpp/third_party/ooz/ooz_compat.h`
- `app/src/main/cpp/third_party/ooz/pk_oodle.cpp`
- `app/src/main/cpp/third_party/ooz/pk_oodle.h`
- `tools/tests/ooz/ooz_test.c`
- `tools/tests/ooz/build-test.ps1`

## Лицензия

GPL-3.0-or-later, copyright Powzix. Код нельзя смешивать с проприетарными ассетами; распространение требует исходников.

## Адаптации

Исходники сохранены с оригинальными заголовками. В `pk_oodle.cpp` добавлена проверка NULL/длин буферов. Платформенные макросы Vita не используются. Сборка: `clang++ --target=aarch64-linux-android26 -O2 -fno-exceptions -fno-rtti`.

## Проверка

Скрипт собирает `build/checks/ooz/ooz_test`; `llvm-nm` показывает `pk_oodle_decompress`. Тест проверяет uncompressed Kraken и невалидные буферы. Устройство не использовалось.

## Ограничения

LZNA/Bitknit остаются заглушками; поддерживается Kraken/Mermaid/Selkie/Leviathan. Декодер не подтверждает игровую паритетность.