/* Host stub of pk_log.h (no GCC __attribute__ for MSVC). */
#ifndef PK_LOG_H
#define PK_LOG_H

#include <stdarg.h>
#include <stdio.h>

void pk_log_init(void);
void pk_log_flush(void);
void pk_logf(const char *fmt, ...);

#endif /* PK_LOG_H */
