# Third-Party: Bink Audio

**Статус:** импортирован декодер из upstream `363415f6fb0090e865e8eb30593229742457296f`.

**Источник:** [../../app/src/main/cpp/third_party/binkaudio/pk_binka.h](../../app/src/main/cpp/third_party/binkaudio/pk_binka.h), [../../tools/tests/binkaudio/binkaudio_test.c](../../tools/tests/binkaudio/binkaudio_test.c).

## Файлы
- `pk_binka.h`, `pk_binka.c` — FFmpeg `libavcodec/binkaudio.c`, LGPL-2.1+.
- Авторы: Peter Ross, Daniel Verkamp; используется под GPL-3+ проекта.
- `tools/tests/binkaudio/*` — автономный NDK-тест.

## Адаптации
- Код скопирован без Vita/SceAudio-вызовов.
- `M_PI` уже защищён `#ifndef`; математика стандартная `<math.h>`.
- Дополнительные замены mathneon не потребовались.
- Hardening: NULL в `init`/`decode`/`free`/`reset`, проверки `channels/rate/frame_len/out_len`, размер и `NULL` входного буфера.
- Причина SIGSEGV: upstream `pk_binka_init` делал `memset(b, ...)` при `b == NULL`.
- Выход: float interleaved, до `PK_BINKA_MAX_FRAME`.

## Проверка
- `tools/tests/binkaudio/build-test.ps1` -> `build/checks/binkaudio/binkaudio_test`.
- Тест: NULL, invalid channels/rate, empty/short/zero data, capacity, free.

## Ограничения
- Не подключён к CMake и `android_audio`.
- Не запускался на устройстве.
- `analysis/` не ссылать в коммитах.