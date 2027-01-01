# Audio/Video Plan

**Статус:** аудит по публичному `main`; локальные доказательства в `analysis/`.

**Источник:** [../../app/src/main/cpp/platform/android_audio.h](../../app/src/main/cpp/platform/android_audio.h), [../../tools/tests/audio/audio_test.c](../../tools/tests/audio/audio_test.c).

## Audio
- Vita: 48 kHz stereo S16, 1024 кадра, 35 голосов, Bink Audio (`pk_ueba`/`pk_binka`).
- Кодек: FFmpeg `binkaudio.c`, LGPL 2.1+; декомпрессия ooz GPL-3+.
- Android: `android_audio` уже даёт PCM16 mono/stereo, задаваемую частоту, таймаут и закрытие.
- Стыковка: один поток-владелец, блоки 1024 кадра S16, 48 kHz, `android_audio_write`.
- Не смешивать с APK-звуком; только синтетическая тишина в тестах.

## Video
- Vita: MP4 H.264 960x540 + AAC через `pk_video`; короткие H.264 960x544 NV12 через `pk_avc`.
- Зависимости: `SceAvPlayer`/`SceVideodec` (Vita), без third-party видеокодека.
- Этап 1: безопасный skip/stub, `pk_video_update` возвращает 0, `pk_avc_start` может завершиться ошибкой.
- Этап 2: Android MediaCodec + GL texture, отдельно от `android_audio`.

## Ограничения
- Точные call sites видео не установлены по публичным файлам.
- `analysis/` не ссылать в коммитах.