#ifndef PK_AUDIO_LOG_H
#define PK_AUDIO_LOG_H

/* Local logging wrapper for engine/audio (GPL-3.0-or-later project code).
 * Android: __android_log_vprint under tag "pk_audio" (link with -llog).
 * Kept local so engine/include/pk_log.h is not modified by the audio stage. */

#include <stdarg.h>

#ifdef __ANDROID__
#include <android/log.h>

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))
#endif
static inline void pk_audio_logf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    __android_log_vprint(ANDROID_LOG_INFO, "pk_audio", fmt, ap);
    va_end(ap);
}

#else
#include <stdio.h>

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))
#endif
static inline void pk_audio_logf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}
#endif

#endif /* PK_AUDIO_LOG_H */
