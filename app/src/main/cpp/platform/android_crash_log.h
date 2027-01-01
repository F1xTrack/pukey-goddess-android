#ifndef ANDROID_CRASH_LOG_H
#define ANDROID_CRASH_LOG_H

#ifdef __cplusplus
extern "C" {
#endif

/* Аварийная запись строки в унаследованный файловый дескриптор логгера.
 * Безопасна для вызова из обычного кода; при отсутствии fd — no-op. */
void android_crash_log_write(const char *msg);

#ifdef __cplusplus
}
#endif

#endif /* ANDROID_CRASH_LOG_H */
