# ADR-0001: Импорт открытого C-движка upstream

- Статус: Предложено
- Дата: 2026-12-29
- Источник: `Jenova776/pukey-goddess-vita`, commit `363415f6fb0090e865e8eb30593229742457296f`

## Контекст

Нужен юридически и технически чистый импорт GPL-3+ C-движка без ассетов игры. Upstream распространяется под GPL-3.0-or-later из-за `ooz`; `third_party` содержит ooz GPL-3+, FFmpeg Bink Audio LGPL-2.1+, stb_truetype MIT/public domain, bcdec MIT/Unlicense.

## Решение

Импортировать только исходный код движка в `app/src/main/cpp/engine/`, а third-party код в `app/src/main/cpp/third_party/`, оставив `platform/` отдельным Android-слоем. Сохранить `LICENSE`, копирайты и `THIRD_PARTY.md`. Проприетарные ассеты Alliance Arts не коммитить; движок читает пользовательские файлы во время выполнения.

## Этап 1

Минимальный срез: `src/core/*`, `src/ooz/*`, заголовки `pk_file.h`, `pk_save.h`, `pk_pak.h`, `pk_iostore.h`, `pk_convpath.h`, `pk_oodle.h`, `pk_binka.h`; сборка под NDK ARM64 поверх `android_files.c`; проверка чтения `Paks/` и `conv/schema.bin`, сначала синтетика, затем пользовательские данные. Точные имена `src/core/*.c` и `src/ooz/*.cpp` ещё не инвентаризированы.

## Альтернативы

Полный импорт всего репозитория отклонён из-за лицензионного смешения и ненужных Vita-зависимостей. VitaGL/vitaShaRK/Sce* заменяются Android-бэкендами.

## Последствия

Проект становится GPL-3+ для объединённой работы. Распространение сборки требует публикации исходников. Проверка игровой паритетности отдельна.

## Проверка

Ссылки только на tracked-файлы; `git diff --cached --check` без замечаний.

## Ссылки

- [engine-port-plan.md](../architecture/engine-port-plan.md)
- [gles3-backend-plan.md](../architecture/gles3-backend-plan.md)
- [android-dxt.md](../architecture/android-dxt.md)
- [android_files.h](../../app/src/main/cpp/platform/android_files.h)
- [android_files.c](../../app/src/main/cpp/platform/android_files.c)