/* Android ARM64 port of upstream src/gfx/pk_saver.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * Background save thread on pthreads; pk_save_write() goes through pk_file_replace -> android_saves. */
#include "pk_saver.h"
#include "pk_log.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SLOTS 2
#define PATH_CAP 256
#define FINISH_TIMEOUT_SECONDS 2

typedef struct {
    PkSave sv;
    char path[PATH_CAP];
    int pending;
} SaveSlot;

enum { SAVER_IDLE, SAVER_ASYNC, SAVER_SYNC };

static SaveSlot g_slot[SLOTS];
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_mono_cond;
static pthread_cond_t g_sync_cond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t *g_cond = &g_sync_cond;
static pthread_t g_th;
static int g_mode, g_busy, g_closing, g_exited;
static int g_session_failed, g_finished_ok = 1;
static int g_err, g_done;

/* Called under g_mtx. If setup fails, synchronous writes still work. */
static int init_monotonic_cond(void)
{
    if (g_cond == &g_mono_cond) return 1;
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr) != 0) return 0;
    int ok = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0 &&
             pthread_cond_init(&g_mono_cond, &attr) == 0;
    pthread_condattr_destroy(&attr);
    if (ok) g_cond = &g_mono_cond;
    return ok;
}

static int next_slot(void)
{
    for (int i = 0; i < SLOTS; i++) {
        if (g_slot[i].pending) return i;
    }
    return -1;
}

/* The single drainer owns I/O, but never holds the state lock during I/O/logs. */
static void write_slot(int idx)
{
    SaveSlot job = g_slot[idx];
    g_slot[idx].pending = 0;
    g_busy = 1;
    pthread_mutex_unlock(&g_mtx);

    int r = pk_save_write(&job.sv, job.path);
    if (r == 0) pk_logf("[SAVE] %s gravado", job.path);
    else pk_logf("[SAVE] ERRO %d ao gravar %s: save anterior continua", r, job.path);

    pthread_mutex_lock(&g_mtx);
    if (r == 0) g_done++;
    else {
        g_err = r;
        g_session_failed = 1;
    }
    g_busy = 0;
    pthread_cond_broadcast(g_cond);
}

static void *worker(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&g_mtx);
    for (;;) {
        int idx = next_slot();
        if (idx >= 0) write_slot(idx);
        else if (g_closing) break;
        else pthread_cond_wait(g_cond, &g_mtx);
    }
    g_exited = 1;
    pthread_cond_broadcast(g_cond);
    pthread_mutex_unlock(&g_mtx);
    return NULL;
}

static void start_session(void)
{
    g_session_failed = 0;
    g_err = 0;
    g_exited = 0;
    g_mode = init_monotonic_cond() && pthread_create(&g_th, NULL, worker, NULL) == 0
        ? SAVER_ASYNC : SAVER_SYNC;
}

void pk_saver_write(const PkSave *sv, const char *path)
{
    if (!sv || !path || !path[0]) return;
    pthread_mutex_lock(&g_mtx);
    if (g_closing) {
        pthread_mutex_unlock(&g_mtx);
        pk_logf("[SAVE] ERRO: sessao encerrando (%s)", path);
        return;
    }
    if (g_mode == SAVER_IDLE) start_session();

    int s = -1;
    for (int i = 0; i < SLOTS; i++) {
        if (g_slot[i].pending && strcmp(g_slot[i].path, path) == 0) { s = i; break; }
    }
    for (int i = 0; i < SLOTS && s < 0; i++) {
        if (!g_slot[i].pending) s = i;
    }
    if (s < 0) {
        g_session_failed = 1;
        pthread_mutex_unlock(&g_mtx);
        pk_logf("[SAVE] ERRO: fila cheia (%s)", path);
        return;
    }
    g_slot[s].sv = *sv;
    snprintf(g_slot[s].path, sizeof(g_slot[s].path), "%s", path);
    g_slot[s].pending = 1;
    if (g_mode == SAVER_SYNC && !g_busy) {
        while ((s = next_slot()) >= 0) write_slot(s);
    } else {
        pthread_cond_broadcast(g_cond);
    }
    pthread_mutex_unlock(&g_mtx);
}

void pk_saver_wait(void)
{
    pthread_mutex_lock(&g_mtx);
    while (g_busy || next_slot() >= 0) pthread_cond_wait(g_cond, &g_mtx);
    pthread_mutex_unlock(&g_mtx);
}

static int session_ready_to_join(void)
{
    return !g_busy && next_slot() < 0 && (g_mode != SAVER_ASYNC || g_exited);
}

int pk_saver_finish_session(void)
{
    int ok = 0;
    pthread_mutex_lock(&g_mtx);
    if (g_mode != SAVER_IDLE) {
        g_closing = 1;
        pthread_cond_broadcast(g_cond);
        if (!session_ready_to_join()) {
            struct timespec deadline;
            if (g_cond != &g_mono_cond || clock_gettime(CLOCK_MONOTONIC, &deadline) != 0)
                goto out;
            deadline.tv_sec += FINISH_TIMEOUT_SECONDS;
            while (!session_ready_to_join()) {
                if (pthread_cond_timedwait(g_cond, &g_mtx, &deadline) != 0 &&
                    !session_ready_to_join())
                    goto out;
            }
        }
        /* The worker crossed its last state-lock use before reporting g_exited. */
        if (g_mode == SAVER_ASYNC && pthread_join(g_th, NULL) != 0) goto out;
        if (g_mode != SAVER_IDLE) {
            g_finished_ok = !g_session_failed;
            g_mode = SAVER_IDLE;
            g_closing = 0;
        }
    }
    ok = g_finished_ok;
out:
    pthread_mutex_unlock(&g_mtx);
    return ok;
}

int pk_saver_error(void)
{
    int r;
    pthread_mutex_lock(&g_mtx);
    r = g_err;
    g_err = 0;
    pthread_mutex_unlock(&g_mtx);
    return r;
}

int pk_saver_done(void)
{
    int d;
    pthread_mutex_lock(&g_mtx);
    d = g_done;
    pthread_mutex_unlock(&g_mtx);
    return d;
}
