#ifndef PK_LIGHT_BAKE_H
#define PK_LIGHT_BAKE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PK_BAKE_INPUT, PK_BAKE_GEOMETRY, PK_BAKE_LIGHTING, PK_BAKE_SIMPLIFY,
    PK_BAKE_SERIALIZE, PK_BAKE_VISIBILITY, PK_BAKE_VISIBILITY_CHECK, PK_BAKE_OUTPUT
} PkBakeStage;

typedef void (*PkBakeProgressFn)(PkBakeStage stage, uint64_t done, uint64_t total, void *user_ctx);

enum { PK_BAKE_OK = 0, PK_BAKE_ERROR = -1, PK_BAKE_CANCELLED = 1 };

/* Synchronous: callbacks run on the calling thread; stage counters are
 * monotonic within each phase. Output progress precedes atomic publication.
 * Run before scene/runtime loading. On Android the engine's private-file
 * root must already be set to data_dir, with no competing SAF mounts.
 * The optional flag must remain live and be written atomically, e.g.
 * __atomic_store_n(cancel_flag, 1, __ATOMIC_RELAXED). Cancellation observed
 * before publication leaves the previous light.bin untouched. */
int pk_light_bake_generate(const char *data_dir, PkBakeProgressFn progress_cb,
                           void *user_ctx, volatile int *cancel_flag,
                           char *err_buf, size_t err_cap);

#ifdef __cplusplus
}
#endif
#endif
