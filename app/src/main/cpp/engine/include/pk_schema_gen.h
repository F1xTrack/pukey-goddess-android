#ifndef PK_SCHEMA_GEN_H
#define PK_SCHEMA_GEN_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Called synchronously on the calling thread, with increasing percent in 0..100. */
typedef void (*PkSchemaProgressFn)(int percent, void *user_ctx);

/* The input must be a stable, local file distinct from the output. The caller
 * creates the output directory. Returns 0 on publication, -1 on failure.
 * progress_cb and err_buf are optional; errors are NUL-terminated if err_cap > 0.
 * A failure never replaces the existing output. */
int pk_schema_generate_from_exe(const char *exe_path, const char *out_schema_path,
                                PkSchemaProgressFn progress_cb, void *user_ctx,
                                char *err_buf, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif
