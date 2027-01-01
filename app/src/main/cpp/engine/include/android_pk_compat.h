#ifndef ANDROID_PK_COMPAT_H
#define ANDROID_PK_COMPAT_H

/* Upstream GPL-3.0-or-later header pk_file.h exposes
 *   pk_file_replace(path, data, len, keep_ext)
 * whereas platform/android_saves.[ch] exports pk_file_replace(path, data, len).
 * This adapter keeps the upstream contract without touching platform/. */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 0 ok; -1 open/write/backup error; -3 readback mismatch. */
int pk_android_file_replace(const char *path, const void *data, size_t len,
                            const char *keep_ext);

#ifdef __cplusplus
}
#endif

#endif /* ANDROID_PK_COMPAT_H */
