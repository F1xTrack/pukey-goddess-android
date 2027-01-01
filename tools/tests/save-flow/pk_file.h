#ifndef PK_FILE_H
#define PK_FILE_H

/* Host shim for save-flow tests: exercise the Android adapter path
 * (android_pk_compat + android_saves) on the host instead of the Vita/PC
 * pk_file.c implementation. This is test-only include glue; it does not
 * modify the application. */
#include <stddef.h>

#include "android_pk_compat.h"
#include "android_saves.h"

#ifdef __cplusplus
extern "C" {
#endif

#define pk_file_replace(path, data, len, keep_ext) \
    pk_android_file_replace((path), (data), (len), (keep_ext))

#ifdef __cplusplus
}
#endif

#endif /* PK_FILE_H */
