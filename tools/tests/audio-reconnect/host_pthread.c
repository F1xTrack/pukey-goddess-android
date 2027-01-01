#include "pthread.h"

#include <process.h>

typedef struct HostThreadStart {
    void *(*fn)(void *);
    void *arg;
} HostThreadStart;

static unsigned __stdcall host_thread_tramp(void *p) {
    HostThreadStart *s = (HostThreadStart *)p;
    s->fn(s->arg);
    free(s);
    return 0;
}

extern "C" {

int pthread_mutex_init(pthread_mutex_t *m, const void *attr) {
    (void)attr;
    InitializeCriticalSection(m);
    return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *m) {
    DeleteCriticalSection(m);
    return 0;
}

int pthread_mutex_lock(pthread_mutex_t *m) {
    EnterCriticalSection(m);
    return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *m) {
    LeaveCriticalSection(m);
    return 0;
}

int pthread_cond_init(pthread_cond_t *c, const void *attr) {
    (void)attr;
    InitializeConditionVariable(c);
    return 0;
}

int pthread_cond_destroy(pthread_cond_t *c) {
    (void)c;
    return 0;
}

int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) {
    return SleepConditionVariableCS(c, m, INFINITE) ? 0 : -1;
}

int pthread_cond_signal(pthread_cond_t *c) {
    WakeConditionVariable(c);
    return 0;
}

int pthread_cond_broadcast(pthread_cond_t *c) {
    WakeAllConditionVariable(c);
    return 0;
}

int pthread_create(pthread_t *t, const void *attr, void *(*start)(void *), void *arg) {
    (void)attr;
    HostThreadStart *s = (HostThreadStart *)malloc(sizeof(*s));
    if (!s) return -1;
    s->fn = start;
    s->arg = arg;
    uintptr_t h = _beginthreadex(NULL, 0, host_thread_tramp, s, 0, NULL);
    if (h == 0) {
        free(s);
        return -1;
    }
    *t = (HANDLE)h;
    return 0;
}

int pthread_join(pthread_t t, void **retval) {
    if (retval) *retval = NULL;
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    return 0;
}

}
