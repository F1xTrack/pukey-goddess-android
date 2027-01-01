#ifndef HOST_STDATOMIC_H
#define HOST_STDATOMIC_H

/* Minimal single-thread-flag atomics for MSVC 2012 C++ host build.
 * The production Android build uses the NDK <stdatomic.h>. */
#define _Atomic volatile
#define atomic_load(p) (*(p))
#define atomic_store(p, v) ((void)(*(p) = (v)))
#define __sync_synchronize() ((void)0)
#define __sync_bool_compare_and_swap(p, oldv, newv) \
    ((*(p) == (oldv)) ? (*(p) = (newv), 1) : 0)

#endif /* HOST_STDATOMIC_H */
