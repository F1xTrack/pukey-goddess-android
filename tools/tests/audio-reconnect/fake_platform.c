#include "host_compat.h"
#include "android_platform.h"

#include <windows.h>

uint64_t android_time_us(void) {
    LARGE_INTEGER f;
    LARGE_INTEGER c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    if (f.QuadPart <= 0) return 0;
    return (uint64_t)((c.QuadPart * 1000000ULL) / (uint64_t)f.QuadPart);
}

uint64_t android_time_ns(void) {
    return android_time_us() * 1000ULL;
}

void android_sleep_us(uint32_t us) {
    DWORD ms = (DWORD)((us + 999u) / 1000u);
    if (ms == 0) ms = 1;
    Sleep(ms);
}

int clock_gettime(int clock_id, struct timespec *tp) {
    (void)clock_id;
    if (!tp) return -1;
    uint64_t us = android_time_us();
    tp->tv_sec = (time_t)(us / 1000000ULL);
    tp->tv_nsec = (long)((us % 1000000ULL) * 1000ULL);
    return 0;
}
