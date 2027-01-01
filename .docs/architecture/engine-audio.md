# Движок: аудио (Android)

**Статус:** этап 2 портирован. Переподключение AAudio после `DISCONNECTED` или недействительного состояния потока проверено host-тестом с fake AAudio и проверкой синтаксиса NDK clang; на устройстве не проверялось.

**Источник:** upstream `Jenova776/pukey-goddess-vita` SHA `363415f6fb0090e865e8eb30593229742457296f` (GPL-3.0-or-later): `src/audio/pk_audio.c`, `include/pk_audio.h`, `src/core/pk_ueba.c`, `include/pk_ueba.h`, `include/pk_voicefx.h`, `src/core/pk_voicefx.c`, `include/pk_zen.h`, `src/core/pk_zen.c`.

**Файлы:** [pk_audio.c](../../app/src/main/cpp/engine/audio/pk_audio.c), [pk_audio.h](../../app/src/main/cpp/engine/audio/pk_audio.h), [android_audio.c](../../app/src/main/cpp/platform/android_audio.c), [android_audio.h](../../app/src/main/cpp/platform/android_audio.h), [pk_ueba.c](../../app/src/main/cpp/engine/audio/pk_ueba.c), [pk_ueba.h](../../app/src/main/cpp/engine/audio/pk_ueba.h), [pk_zen.c](../../app/src/main/cpp/engine/core/pk_zen.c), [pk_zen.h](../../app/src/main/cpp/engine/include/pk_zen.h), [pk_voicefx.c](../../app/src/main/cpp/engine/audio/pk_voicefx.c), [pk_voicefx.h](../../app/src/main/cpp/engine/audio/pk_voicefx.h), [pk_audio_log.h](../../app/src/main/cpp/engine/audio/pk_audio_log.h), [mixer_test.c](../../tools/tests/audio-mixer/mixer_test.c), [build-test.ps1](../../tools/tests/audio-mixer/build-test.ps1), [audio-reconnect host-тест](../../tools/tests/audio-reconnect/audio_reconnect_test.c).

## Адаптации
- `sceAudioOut` заменён на `android_audio_open(48000, 2)`, `android_audio_write(stream, pcm, 1024, timeout_ms)` (дописывание частичной записи, таймаут 50 мс) и `android_audio_close`.
- `pk_audio.c`: `pthread` вместо потоков Vita; мьютекс микшера и условная переменная для потока-открывателя вместо семафора; `android_sleep_us`/`android_time_us` вместо вызовов ядра; `_Atomic int g_running`.
- `pk_audio_shutdown`: `running=0`, пробуждение открывателя, join `opener -> mixer -> streamer`, закрытие голосов и `g_keep`, закрытие потока, destroy примитивов; повторный вызов — no-op, повторный `pk_audio_init` сбрасывает `g_keep` и метрики.
- Ошибки чтения/декодирования (`pk_ueba_read < 0`) завершают голос, микшер пишет тишину; ошибки `init`: `-1` (повтор/мьютекс), `-2` (AAudio), `-3` (потоки).
- Переподключение AAudio (владелец — поток микшера, callback не используется): `android_audio_open` проверяет фактические частоту/каналы/формат (`48000/2/PCM_I16`, иначе `-7`); `android_audio_is_active`/`android_audio_write` ловят `DISCONNECTED`, `INVALID_STATE`, `INVALID_HANDLE` и неактивное состояние (`-6`). `pk_audio.c` закрывает старый поток до открытия нового (один live-поток, без дублей), не смешивает новые зёрна без вывода, сохраняет недописанный буфер, переоткрывает с backoff 100→200→…→1600 мс без busy loop, логирует потерю/результат/первую и каждую 10-ю неудачу; пауза и shutdown безопасны, при shutdown поток закрывается после join. Громкость и шины не меняются.
- `pk_ueba.c`: локальный лог `pk_audio_logf` (`android/log`, тег `pk_audio`, `-llog`); защита от NULL/пустых/коротких/битых буферов, чанков и PCM; `pk_zen` — минимальный локальный разбор summary и bulk map (полный модуль остаётся в `engine/core`).
- `pk_voicefx.c` перенесён из upstream с `pk_limiter_run`; добавлены проверки NULL.
- `engine/include/pk_log.h` и `engine/include/pk_iostore.h` не изменялись.

## Проверка
- `tools/tests/audio-mixer/build-test.ps1` -> `build/checks/audio-mixer/mixer_test` (NDK clang, `--target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -laaudio -llog -lm -pthread`).
- Тест: `pk_zen`/`pk_ueba` NULL, короткие и битые буферы, `open_pcm` short/eof/rewind/seek, `voicefx`/лимитер, два цикла `pk_audio_init -> 50 мс -> пауза/громкость/шины/keep -> pk_audio_shutdown`.
- `tools/tests/audio-reconnect/run-host-test.ps1` -> host-exe на реальных `android_audio.c` + `pk_audio.c` с fake AAudio и синтетическим ненулевым PCM (440 Гц): проверка отказа при 44.1 кГц/моно/PCM_FLOAT, запись/`-6`, частичные записи (цикл до полного кадра), частичный прогресс + `WOULD_BLOCK`/таймаут, нулевой прогресс, обрыв после частичной записи, внешний `DISCONNECTED`, переоткрытие (закрытие старого до нового, без дублей, громкость/пик сохраняется), пауза, повторные отказы открытия с backoff (3 попытки за 700 мс, без busy loop), shutdown во время retry.

## Ограничения
- Включено в `CMakeLists.txt` (`platform/android_audio.c`:13, `engine/audio/pk_audio.c`, `pk_ueba.c`, `pk_voicefx.c`:105–107, `engine/core/pk_zen.c`:103) и попадает в APK; реальные UEBA-ассеты и фактический вывод звука на устройстве не проверялись.
- `audio-reconnect` — host-тест с fake AAudio/UEBA (MSVC 2012 cl, `/TP`); реальная сборка NDK, Android-устройство и фактический `DISCONNECT` на смене маршрута/BT не прогонялись (нет Gradle/ADB/CMake в этой задаче). `mixer_test` по-прежнему использует синтетическую тишину.
- `analysis/` не ссылать в коммитах.
