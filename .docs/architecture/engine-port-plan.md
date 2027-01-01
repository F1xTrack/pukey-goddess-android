# План переноса открытого C-движка на Android ARM64

Статус: черновик. Источник: `Jenova776/pukey-goddess-vita`, ветка `main`; `CMakeLists.txt`, `THIRD_PARTY.md`.

## Цель

Поэтапно перенести открытый C/C++ движок на Android ARM64 (minSdk 26) без изменения игровых ресурсов, используя существующий Android-бэкенд и проверяя каждый этап отдельно.

## Опорные файлы

- [android_files.h](../../app/src/main/cpp/platform/android_files.h)
- [android_files.c](../../app/src/main/cpp/platform/android_files.c)
- [renderer.c](../../app/src/main/cpp/renderer.c)
- [files_test.c](../../tools/tests/io/files_test.c)
- [gles-capabilities.md](gles-capabilities.md)
- [native-files.md](native-files.md)
- [saf-lifecycle.md](saf-lifecycle.md)
- [visual-parity.md](../guides/visual-parity.md)

## Группы модулей

- Ядро: `src/main.c`, `src/core/*.c`.
- Графика: `src/gfx/*.c` (vitaGL, vitaShaRK, SceGxm, SceShaccCg).
- Игра: `src/game/*.c`.
- Аудио: `src/audio/*.c` (SceAudio).
- C++: `src/ooz/*.cpp` (`-O3`, без исключений/RTTI).

Все модули линкуются в один исполняемый файл; переключаемых бэкендов в CMake нет.

## Критичные платформенные пробелы

1. Графика: Cg/vitaGL/DXT/GXM -> GLES3/GLSL ES; проверить S3TC/DXT/ETC2/ASTC.
2. Ввод: SceCtrl/SceTouch -> тач и кнопки Android.
3. Файлы/сейвы: расширить FD-бэкенд записью и атомарной заменой, app-private storage.
4. Видео: SceAvPlayer/SceVideodec -> MediaCodec или временная заглушка; проверить, можно ли пропускать ролики.
5. Время/потоки, трофеи, Power/RTC/CommonDialog/AppMgr: инвентаризация и заглушки.
6. Библиотеки: `ooz` GPL-3+, FFmpeg Bink Audio LGPL-2.1+, `stb_truetype` MIT/PD, `bcdec` только PC-конвертер.

## Этапы

1. Нативная сборка ядра под NDK arm64; синтетические тесты компиляции.
2. Файловый и сейв-бэкенд; round-trip и атомарная замена.
3. Минимальный GLES3-рендерер; треугольник и текстура.
4. Аудио через AAudio; видео-заглушка или MediaCodec.
5. Интеграция игровых модулей с пользовательскими данными.

## Проверка

- Синтетика/моки: компиляция, файловый round-trip, рендер треугольника/текстуры, тон.
- Пользовательские данные: реальные файлы игры, сейвы, ролики, шейдеры, производительность и ввод.

## Ограничения

Метрики и синтетические тесты не подтверждают игровую паритетность. Индекс `.docs/README.md` синхронизируется отдельно.