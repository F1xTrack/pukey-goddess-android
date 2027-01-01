#ifndef HOST_COMPAT_H
#define HOST_COMPAT_H

/* MSVC 2012 lacks POSIX clock_gettime; android_audio.c uses it only for
 * write deadlines. The host shim supplies it in fake_platform.c. */
#include <time.h>
#include <stdio.h>
#ifdef _MSC_VER
#define snprintf _snprintf
#endif

#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 1
#endif

#ifndef HOST_TIMESPEC_DEFINED
#define HOST_TIMESPEC_DEFINED
struct timespec {
    time_t tv_sec;
    long tv_nsec;
};
#endif

int clock_gettime(int clock_id, struct timespec *tp);

#endif /* HOST_COMPAT_H */
