/*
 * Android engine lifecycle entry points (JNI bridge com.nativeruntimetest.NativeEngine).
 * Port of upstream src/main.c (Jenova776/pukey-goddess-vita @
 * 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * License: GNU GPL v3 or later (GPL-3.0-or-later).
 */
#ifndef PK_ENGINE_ANDROID_H
#define PK_ENGINE_ANDROID_H

#ifdef __cplusplus
extern "C" {
#endif

/* All calls except last_error/is_ready run on the GL thread (after the EGL context exists).
 * pk_android_init returns non-zero on success (JNI init maps non-zero to JNI_TRUE), 0 on
 * failure (see pk_android_last_error). Once the engine requests quit (START+SELECT, title
 * Quit, tour/bench end), pk_android_is_ready() returns 0 and pk_android_frame() is a no-op;
 * pk_android_shutdown() releases resources once. Only a completed frame-thread
 * Quit allows a fresh init. Duplicate/concurrent init and incomplete shutdown
 * fail closed; pause/resume do not create or destroy a session. */
int pk_android_init(int fb_w, int fb_h);
void pk_android_resize(int fb_w, int fb_h);
void pk_android_frame(void);
void pk_android_pause(void);
void pk_android_resume(void);
void pk_android_shutdown(void);
int pk_android_is_ready(void);
const char *pk_android_last_error(void);
/* UI context bitmask (PK_UICTX_* in pk_ui_context.h) published by the GL thread once per frame;
 * safe to call from the UI thread. Language code: short game culture ("en", "ru", "ja", "pt", ...). */
int pk_engine_get_ui_context(void);
const char *pk_engine_get_language_code(void);
int pk_engine_get_target_fps(void);
int pk_engine_is_quit_requested(void);

#ifdef __cplusplus
}
#endif

#endif /* PK_ENGINE_ANDROID_H */
