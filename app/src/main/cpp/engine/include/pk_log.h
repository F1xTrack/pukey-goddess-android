#ifndef PK_LOG_H
#define PK_LOG_H

/* Imported/adapted from Jenova776/pukey-goddess-vita at 363415f... (GPL-3.0-or-later).
 * Android: no Vita logging thread or ux0: files; non-Vita code paths use stderr. */

#include <stdarg.h>
#include <stdio.h>

#define PK_DATA_DIR "ux0:data/pukey"
#define PK_LOG_PATH "ux0:data/pukey/log.txt"

#ifdef __cplusplus
extern "C" {
#endif
void pk_log_init(void);
void pk_log_flush(void);
void pk_logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#ifdef __cplusplus
}
#endif

#define PK_LOG_UNIMPL(feat) pk_logf("[UNIMPLEMENTED] %s (%s:%d)", (feat), __FILE__, __LINE__)

#endif /* PK_LOG_H */
