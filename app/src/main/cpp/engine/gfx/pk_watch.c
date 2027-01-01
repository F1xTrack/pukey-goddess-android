/* Android ARM64 port of upstream src/gfx/pk_watch.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * Lightweight pthread watchdog on android_time_us(); no Vita kernel calls. */
#include "pk_watch.h"
#include "android_platform.h"
#include "pk_log.h"

#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

enum { WATCH_IDLE, WATCH_JOINABLE, WATCH_UNAVAILABLE };

_Atomic(const char *) g_pk_at = "inicio";
static atomic_uint g_beat;
static atomic_int g_quit;
static atomic_int g_started;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_exit_cond;
static int g_cond_ready, g_exited;
static pthread_t g_th;

/* Called under g_lock; keep the condition alive across sessions. */
static int init_exit_cond(void)
{
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr) != 0) return 0;
    int ok = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0 &&
             pthread_cond_init(&g_exit_cond, &attr) == 0;
    pthread_condattr_destroy(&attr);
    return ok;
}

static void *watch_thread(void *arg)
{
    unsigned last = atomic_load(&g_beat);
    int still = 0;
    uint64_t next = android_time_us() + 1000000ull;

    (void)arg;
    while (!atomic_load(&g_quit)) {
        struct timespec ts = { 0, 200 * 1000 * 1000 };
        nanosleep(&ts, NULL);
        if (atomic_load(&g_quit)) break;

        uint64_t now = android_time_us();
        if (now < next) continue;
        while (next <= now) next += 1000000ull;

        unsigned b = atomic_load(&g_beat);
        if (b != last) { last = b; still = 0; continue; }
        still++;
        if (still == 15 || still == 20 || still == 60) {
            pk_logf("[TRAVOU] quadro %u parado ha %d s em: %s", b, still,
                    atomic_load_explicit(&g_pk_at, memory_order_relaxed));
            pk_log_flush();
        }
    }
    pthread_mutex_lock(&g_lock);
    g_exited = 1;
    pthread_cond_broadcast(&g_exit_cond);
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

void pk_watch_beat(void)
{
    atomic_fetch_add(&g_beat, 1);
    if (atomic_load(&g_started) != WATCH_IDLE) return;
    pthread_mutex_lock(&g_lock);
    if (atomic_load(&g_started) == WATCH_IDLE) {
        if (!g_cond_ready) g_cond_ready = init_exit_cond();
        g_exited = 0;
        atomic_store(&g_quit, 0);
        int started = g_cond_ready && pthread_create(&g_th, NULL, watch_thread, NULL) == 0;
        atomic_store(&g_started, started ? WATCH_JOINABLE : WATCH_UNAVAILABLE);
    }
    pthread_mutex_unlock(&g_lock);
}

int pk_watch_stop(void)
{
    int ok = 0;
    pthread_mutex_lock(&g_lock);
    if (atomic_load(&g_started) == WATCH_JOINABLE) {
        atomic_store(&g_quit, 1);
        struct timespec deadline;
        if (!g_exited && clock_gettime(CLOCK_MONOTONIC, &deadline) != 0) goto out;
        if (!g_exited) deadline.tv_sec++;
        while (!g_exited) {
            if (pthread_cond_timedwait(&g_exit_cond, &g_lock, &deadline) != 0 && !g_exited)
                goto out;
        }
        /* Past the last log call and unlock: the worker no longer needs g_lock. */
        if (atomic_load(&g_started) == WATCH_JOINABLE && pthread_join(g_th, NULL) != 0)
            goto out;
    }
    atomic_store(&g_beat, 0);
    PK_AT("inicio");
    atomic_store(&g_started, WATCH_IDLE);
    ok = 1;
out:
    pthread_mutex_unlock(&g_lock);
    return ok;
}
