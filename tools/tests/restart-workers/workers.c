#include "pk_saver.h"
#include "pk_watch.h"
#include "pk_log.h"
#include "android_platform.h"

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static atomic_int created, active, joined, fail_create, fail_join;

typedef struct {
    void *(*entry)(void *);
    void *arg;
} TrackedWorker;

int __real_pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int __real_pthread_join(pthread_t, void **);

static void *tracked_worker(void *arg)
{
    TrackedWorker worker = *(TrackedWorker *)arg;
    free(arg);
    atomic_fetch_add(&active, 1);
    void *result = worker.entry(worker.arg);
    atomic_fetch_sub(&active, 1);
    return result;
}

int __wrap_pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                          void *(*entry)(void *), void *arg)
{
    if (atomic_load(&fail_create) && atomic_fetch_sub(&fail_create, 1) == 1) return EAGAIN;
    TrackedWorker *worker = malloc(sizeof(*worker));
    assert(worker);
    *worker = (TrackedWorker){ entry, arg };
    int result = __real_pthread_create(thread, attr, tracked_worker, worker);
    if (!result) atomic_fetch_add(&created, 1);
    else free(worker);
    return result;
}

int __wrap_pthread_join(pthread_t thread, void **value)
{
    if (atomic_exchange(&fail_join, 0)) return EINVAL;
    int result = __real_pthread_join(thread, value);
    if (!result) atomic_fetch_add(&joined, 1);
    return result;
}

static pthread_mutex_t io_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t io_changed = PTHREAD_COND_INITIALIZER;
static int blocked, entered, writes;
static int coins_written[32];
static atomic_uint watch_ticks;
static atomic_int fast_watch;

static void sleep_ms(int ms)
{
    struct timespec delay = { ms / 1000, (ms % 1000) * 1000000L };
    while (nanosleep(&delay, &delay) && errno == EINTR) {}
}

static uint64_t monotonic_us(void)
{
    struct timespec time;
    assert(clock_gettime(CLOCK_MONOTONIC, &time) == 0);
    return time.tv_sec * 1000000ull + time.tv_nsec / 1000;
}

uint64_t android_time_us(void)
{
    unsigned tick = atomic_fetch_add(&watch_ticks, 1);
    if (atomic_load(&fast_watch)) return tick * 1000000ull;
    return monotonic_us();
}

static void wait_on_fixture_gate(void)
{
    entered++;
    pthread_cond_broadcast(&io_changed);
    while (blocked) pthread_cond_wait(&io_changed, &io_lock);
}

void pk_logf(const char *fmt, ...)
{
    if (strncmp(fmt, "[TRAVOU]", 8) != 0) return;
    pthread_mutex_lock(&io_lock);
    wait_on_fixture_gate();
    pthread_mutex_unlock(&io_lock);
}

void pk_log_flush(void) {}

int pk_save_write(const PkSave *save, const char *path)
{
    pthread_mutex_lock(&io_lock);
    wait_on_fixture_gate();
    assert(writes < (int)(sizeof(coins_written) / sizeof(coins_written[0])));
    coins_written[writes++] = save->coins;
    pthread_mutex_unlock(&io_lock);
    return strcmp(path, "fail.dat") == 0 ? -7 : 0;
}

static void submit(int coins, const char *path)
{
    PkSave save = { .coins = coins };
    pk_saver_write(&save, path);
    save.coins = -1;
}

static void block_next_write(void)
{
    pthread_mutex_lock(&io_lock);
    entered = 0;
    blocked = 1;
    pthread_mutex_unlock(&io_lock);
}

static void wait_for_write(void)
{
    pthread_mutex_lock(&io_lock);
    while (!entered) pthread_cond_wait(&io_changed, &io_lock);
    pthread_mutex_unlock(&io_lock);
}

static void unblock_write(void)
{
    pthread_mutex_lock(&io_lock);
    blocked = 0;
    pthread_cond_broadcast(&io_changed);
    pthread_mutex_unlock(&io_lock);
}

static void *delayed_unblock(void *arg)
{
    (void)arg;
    sleep_ms(150);
    unblock_write();
    return NULL;
}

static void assert_joined(void)
{
    assert(atomic_load(&active) == 0);
    assert(atomic_load(&created) == atomic_load(&joined));
}

static void test_watch_restart(void)
{
    assert(pk_watch_stop() == 1);
    atomic_store(&fail_create, 1);
    pk_watch_beat();
    assert(pk_watch_stop() == 1);
    assert_joined();
    for (int i = 0; i < 3; i++) {
        int before = atomic_load(&created);
        unsigned ticks = atomic_load(&watch_ticks);
        pk_watch_beat();
        pk_watch_beat();
        while (atomic_load(&watch_ticks) == ticks) sleep_ms(1);
        assert(atomic_load(&active) == 1);
        assert(atomic_load(&created) == before + 1);
        if (i == 0) {
            atomic_store(&fail_join, 1);
            assert(pk_watch_stop() == 0);
            assert(atomic_load(&joined) == before);
        }
        assert(pk_watch_stop() == 1);
        assert(pk_watch_stop() == 1);
        assert_joined();
    }
    puts("watch: 3 live sessions, failed join retried, idempotent and joined");
}

static void test_watch_timeout(void)
{
    block_next_write();
    atomic_store(&fast_watch, 1);
    pk_watch_beat();
    wait_for_write(); /* watchdog entered the held log sink */
    uint64_t started = monotonic_us();
    assert(pk_watch_stop() == 0);
    uint64_t elapsed = monotonic_us() - started;
    assert(elapsed >= 100000 && elapsed < 4000000);
    assert(atomic_load(&active) == 1);
    unblock_write();
    assert(pk_watch_stop() == 1);
    assert_joined();
    atomic_store(&fast_watch, 0);
    printf("watch: stalled log returns 0 after %llu ms, retry joins\n",
           (unsigned long long)(elapsed / 1000));
}

static void test_saver_drain(void)
{
    int before = atomic_load(&created);
    pk_saver_wait();
    assert(pk_saver_finish_session() == 1);
    assert(atomic_load(&created) == before);
    assert_joined();
    block_next_write();
    submit(10, "a.dat");
    wait_for_write();
    submit(20, "b.dat");
    submit(30, "b.dat");
    submit(40, "c.dat");
    pthread_t releaser;
    assert(__real_pthread_create(&releaser, NULL, delayed_unblock, NULL) == 0);
    uint64_t started = monotonic_us();
    assert(pk_saver_finish_session() == 1);
    assert(monotonic_us() - started >= 100000);
    assert(__real_pthread_join(releaser, NULL) == 0);
    assert(writes == 3 && coins_written[0] == 10 && coins_written[1] == 30 && coins_written[2] == 40);
    assert(pk_saver_done() == 3 && pk_saver_error() == 0);
    assert(pk_saver_finish_session() == 1);
    assert_joined();
    puts("saver: delayed drain, copied/coalesced writes, result and join confirmed");
}

static void test_saver_errors(void)
{
    submit(50, "fail.dat");
    pk_saver_wait();
    assert(atomic_load(&active) == 1); /* ordinary drain does not finish the session */
    assert(pk_saver_error() == -7 && pk_saver_error() == 0);
    submit(60, "ok.dat");
    assert(pk_saver_finish_session() == 0);
    assert(pk_saver_finish_session() == 0);
    assert_joined();

    block_next_write();
    submit(70, "a.dat");
    wait_for_write();
    submit(80, "b.dat");
    submit(90, "c.dat");
    submit(100, "d.dat");
    unblock_write();
    assert(pk_saver_finish_session() == 0);
    assert(writes == 8 && coins_written[7] == 90);
    assert_joined();

    atomic_store(&fail_create, 1);
    int before = atomic_load(&created);
    submit(110, "fallback.dat");
    assert(writes == 9 && coins_written[8] == 110);
    assert(pk_saver_finish_session() == 1);
    assert(atomic_load(&created) == before);
    assert_joined();
    puts("saver: I/O error survives UI poll, full queue fails finish, synchronous fallback works");
}

static void test_saver_timeout(void)
{
    block_next_write();
    submit(120, "slow.dat");
    wait_for_write();
    uint64_t started = monotonic_us();
    assert(pk_saver_finish_session() == 0);
    uint64_t elapsed = monotonic_us() - started;
    assert(elapsed >= 100000 && elapsed < 5000000);
    assert(atomic_load(&active) == 1);
    assert(atomic_load(&created) == atomic_load(&joined) + 1);
    submit(121, "rejected-while-closing.dat");
    unblock_write();
    atomic_store(&fail_join, 1);
    assert(pk_saver_finish_session() == 0);
    assert(pk_saver_finish_session() == 1);
    assert(writes == 10 && coins_written[9] == 120);
    assert_joined();

    submit(130, "again.dat");
    assert(pk_saver_finish_session() == 1);
    assert(writes == 11 && coins_written[10] == 130);
    assert_joined();
    printf("saver: stalled I/O returns 0 after %llu ms, join retry and next session succeed\n",
           (unsigned long long)(elapsed / 1000));
}

void test_audio_restart(atomic_int *active_threads, atomic_int *create_failure);

int main(void)
{
    alarm(20);
    test_watch_restart();
    test_watch_timeout();
    test_saver_drain();
    test_saver_errors();
    test_saver_timeout();
    int before = atomic_load(&created);
    test_audio_restart(&active, &fail_create);
    assert(atomic_load(&created) == before + 10);
    assert_joined();
    return 0;
}
