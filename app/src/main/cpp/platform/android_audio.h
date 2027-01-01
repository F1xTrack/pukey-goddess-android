#ifndef ANDROID_AUDIO_H
#define ANDROID_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Узкий независимый C-интерфейс вывода PCM16 через системный NDK AAudio.
 *
 * Платформенная сверка (публичный репозиторий Jenova776/pukey-goddess-vita):
 *   - Vita использует sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, grain, rate, SCE_AUDIO_OUT_MODE_STEREO)
 *     с PK_AUDIO_RATE=48000, PK_AUDIO_GRAIN=1024 (include/pk_audio.h).
 *   - Здесь это отражено как поддерживаемый формат, но API не привязан к игре:
 *     частота и число каналов (1 или 2) задаются вызывающим.
 *
 * Потоки: НЕ потокобезопасно. Один экземпляр принадлежит одному потоку-владельцу
 * на всё время жизни (open -> write* -> close). Параллельные вызовы с одним хэндлом
 * запрещены. Разные хэндлы могут жить в разных потоках независимо.
 * Никакого глобального вывода, авто-звука, микрофона и разрешений нет.
 * Требуется API level >= 26 (AAudio).
 */

typedef struct AndroidAudio AndroidAudio;

typedef enum {
    ANDROID_AUDIO_OK = 0,
    ANDROID_AUDIO_ERR_INVALID_ARG = -1,
    ANDROID_AUDIO_ERR_STATE = -2,
    ANDROID_AUDIO_ERR_OPEN = -3,
    ANDROID_AUDIO_ERR_WRITE = -4,
    ANDROID_AUDIO_ERR_TIMEOUT = -5,
    ANDROID_AUDIO_ERR_CLOSED = -6,
    ANDROID_AUDIO_ERR_UNSUPPORTED = -7,
    ANDROID_AUDIO_ERR_INTERNAL = -8
} android_audio_result_t;

typedef struct {
    uint32_t sample_rate;   /* > 0, разумный диапазон <= 192000 */
    uint8_t  channels;      /* 1 (mono) или 2 (stereo) */
} android_audio_config_t;

/* Открыть PCM-поток. *out заполняется новым хэндлом при успехе.
   Возвращает ANDROID_AUDIO_OK или отрицательный код ошибки. */
int android_audio_open(AndroidAudio **out, const android_audio_config_t *cfg);

/* Заблокировать передачу `frames` кадров PCM16. Возвращает число реально
   записанных кадров (>= 0) либо отрицательный код ошибки.
   При таймауте возвращает частичное число (может быть 0).
   timeout_ms: >= 0; 0 = одна неблокирующая попытка. */
int android_audio_write(AndroidAudio *a, const int16_t *pcm, size_t frames, int timeout_ms);

/* Надёжно остановить и освободить поток. После вызова хэндл недействителен.
   Возврат ANDROID_AUDIO_OK (включая a == NULL). */
int android_audio_close(AndroidAudio *a);

/* 1 = хэндл пригоден для записи: не закрыт и поток в состоянии STARTING/STARTED.
   0 = нужен переоткрыв (DISCONNECTED/STOPPED/CLOSED/ERROR и т.п.). */
int android_audio_is_active(const AndroidAudio *a);

/* Фактическая частота/каналы открытого потока. 0 = OK, <0 = поток закрыт. */
int android_audio_get_config(const AndroidAudio *a, uint32_t *sample_rate, int *channels);

/* Текстовое описание кода ошибки (статическая строка). */
const char *android_audio_strerror(int code);

#ifdef __cplusplus
}
#endif

#endif /* ANDROID_AUDIO_H */