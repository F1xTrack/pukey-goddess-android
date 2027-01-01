/* Android ARM64 port of upstream src/gfx/pk_log.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * Vita log queue/thread and ux0: files are replaced by logcat; CLI can mirror to stderr. */
#include "pk_log.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef __ANDROID__
#include <android/log.h>
#endif

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_ready;

void pk_log_init(void)
{
    pthread_mutex_lock(&g_lock);
    g_ready = 1;
    pthread_mutex_unlock(&g_lock);
}

void pk_log_flush(void)
{
    fflush(stderr);
}

void pk_logf(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    int n;

    if (!fmt) return;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) return;

    pthread_mutex_lock(&g_lock);
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "PukeyEngine", "%s", buf);
    {
        const char *mirror = getenv("PK_LOG_STDERR");
        if (mirror && mirror[0] && mirror[0] != '0') fprintf(stderr, "%s\n", buf);
    }
#else
    fprintf(stderr, "%s\n", buf);
#endif
    pthread_mutex_unlock(&g_lock);
}