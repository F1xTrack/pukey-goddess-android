/*
 * JNI bridge com.nativeruntimetest.NativeEngine -> Android engine entry points
 * (pk_engine_android.h). Minimal fallback prototypes keep this translation
 * unit compilable until pk_engine_android.h/pk_main.c integration lands.
 *
 * Debug builds log GLES_CAPS on init and honest Engine FPS windows every ~5 s
 * on the GL thread. The reset request is atomic and consumed on the GL thread.
 */
#define _POSIX_C_SOURCE 200809L

#include <jni.h>

#include <android/log.h>
#include <limits.h>
#include <stdatomic.h>
#include <string.h>
#include <time.h>

#include "android_files.h"
#include "pk_light_bake.h"
#include "pk_schema_gen.h"

#ifndef NDEBUG
#include <GLES3/gl3.h>
#endif

#if defined(__has_include)
# if __has_include("pk_engine_android.h")
#  include "pk_engine_android.h"
# else
int pk_android_init(int fb_w, int fb_h);
void pk_android_resize(int fb_w, int fb_h);
void pk_android_frame(void);
void pk_android_pause(void);
void pk_android_resume(void);
void pk_android_shutdown(void);
int pk_android_is_ready(void);
const char *pk_android_last_error(void);
int pk_engine_get_ui_context(void);
const char *pk_engine_get_language_code(void);
int pk_engine_get_target_fps(void);
int pk_engine_is_quit_requested(void);
# endif
#else
# include "pk_engine_android.h"
#endif

#ifndef NDEBUG

#define ENGINE_LOG_TAG "PukeyEngine"
#define ENGINE_STATS_WINDOW_NS 5000000000ULL

static _Atomic int g_stats_reset_req = 0;

/* Touched only on the GL thread (inside NativeEngine_frame). */
static unsigned long g_engine_frames = 0;
static unsigned long long g_engine_window_start_ns = 0;
static unsigned long long g_engine_last_frame_end_ns = 0;
static unsigned long long g_engine_max_frame_ns = 0;

static unsigned long long engine_now_ns(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000000000ULL +
           (unsigned long long)ts.tv_nsec;
}

static int engine_has_extension(const char *extensions, const char *name)
{
    size_t name_len;

    if (extensions == NULL || name == NULL) {
        return 0;
    }
    name_len = strlen(name);
    for (const char *p = extensions; *p != '\0';) {
        const char *start;
        size_t len;

        while (*p == ' ') {
            ++p;
        }
        if (*p == '\0') {
            break;
        }
        start = p;
        while (*p != '\0' && *p != ' ') {
            ++p;
        }
        len = (size_t)(p - start);
        if (len == name_len && memcmp(start, name, name_len) == 0) {
            return 1;
        }
    }
    return 0;
}

static void log_gles_capabilities(void)
{
    const char *version = (const char *)glGetString(GL_VERSION);
    const char *sl = (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION);
    const char *extensions = (const char *)glGetString(GL_EXTENSIONS);
    GLint max_texture_size = 0;
    GLint max_texture_units = 0;

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &max_texture_units);
    __android_log_print(
        ANDROID_LOG_INFO, ENGINE_LOG_TAG,
        "GLES_CAPS: version=%s; glsl=%s; maxTex=%d; maxUnits=%d; "
        "s3tc_dxt1=%d; s3tc_dxt5=%d; etc1=%d; astc_ldr=%d",
        version != NULL ? version : "(null)",
        sl != NULL ? sl : "(null)",
        (int)max_texture_size,
        (int)max_texture_units,
        engine_has_extension(extensions, "GL_EXT_texture_compression_s3tc") ||
            engine_has_extension(extensions, "GL_EXT_texture_compression_dxt1"),
        engine_has_extension(extensions, "GL_EXT_texture_compression_s3tc") ||
            engine_has_extension(extensions, "GL_EXT_texture_compression_dxt5"),
        engine_has_extension(extensions, "GL_OES_compressed_ETC1_RGB8_texture"),
        engine_has_extension(extensions, "GL_KHR_texture_compression_astc_ldr"));
}

static void engine_stats_request_reset(void)
{
    atomic_store(&g_stats_reset_req, 1);
}

/* Called on the GL thread after a successful pk_android_frame(). */
static void engine_stats_after_frame(void)
{
    unsigned long long frame_end_ns = engine_now_ns();
    unsigned long long elapsed_ns;
    unsigned long long interval_ns;
    unsigned long frame_count;
    unsigned long intervals;
    double render_fps;
    double max_frame_ms;

    if (atomic_exchange(&g_stats_reset_req, 0)) {
        g_engine_frames = 1;
        g_engine_window_start_ns = frame_end_ns;
        g_engine_last_frame_end_ns = frame_end_ns;
        g_engine_max_frame_ns = 0ULL;
        return;
    }

    interval_ns = (g_engine_last_frame_end_ns == 0ULL)
                      ? 0ULL
                      : (frame_end_ns - g_engine_last_frame_end_ns);
    frame_count = g_engine_frames + 1UL;
    g_engine_frames = frame_count;
    g_engine_last_frame_end_ns = frame_end_ns;
    if (interval_ns > g_engine_max_frame_ns) {
        g_engine_max_frame_ns = interval_ns;
    }
    if (g_engine_window_start_ns == 0ULL) {
        g_engine_window_start_ns = frame_end_ns;
    }

    elapsed_ns = frame_end_ns - g_engine_window_start_ns;
    if (elapsed_ns < ENGINE_STATS_WINDOW_NS || frame_count <= 1UL) {
        return;
    }

    intervals = frame_count - 1UL;
    render_fps = ((double)intervals * 1000000000.0) / (double)elapsed_ns;
    max_frame_ms = (double)g_engine_max_frame_ns / 1000000.0;

    __android_log_print(
        ANDROID_LOG_INFO, ENGINE_LOG_TAG,
        "GLES_STATS: frames=%lu intervals=%lu elapsed_ns=%llu "
        "render_fps=%.3f max_frame_ms=%.3f",
        frame_count, intervals, elapsed_ns, render_fps, max_frame_ms);

    g_engine_frames = 1UL;
    g_engine_window_start_ns = frame_end_ns;
    g_engine_last_frame_end_ns = frame_end_ns;
    g_engine_max_frame_ns = 0ULL;
}

#else

#define engine_stats_request_reset() ((void)0)

#endif /* !NDEBUG */

/* Only the GL thread reads the mutable settings index. UI observes a scalar snapshot. */
static _Atomic int g_target_fps = 60;

static void publish_target_fps(int active)
{
    int fps = active ? pk_engine_get_target_fps() : 60;
    atomic_store_explicit(&g_target_fps, fps, memory_order_relaxed);
}

JNIEXPORT jboolean JNICALL
Java_com_nativeruntimetest_NativeEngine_init(JNIEnv *env, jclass cls,
                                             jint fbW, jint fbH)
{
    int result;

    (void)env;
    (void)cls;
#ifndef NDEBUG
    log_gles_capabilities();
#endif
    result = pk_android_init((int)fbW, (int)fbH);
    /* A rejected second Activity must not overwrite the live session's target. */
    if (!result) return JNI_FALSE;
    publish_target_fps(result);
    engine_stats_request_reset();
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeEngine_resize(JNIEnv *env, jclass cls,
                                               jint fbW, jint fbH)
{
    (void)env;
    (void)cls;
    pk_android_resize((int)fbW, (int)fbH);
    engine_stats_request_reset();
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeEngine_frame(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    if (pk_android_is_ready() == 0) {
        return;
    }
    pk_android_frame();
    publish_target_fps(1);
#ifndef NDEBUG
    if (pk_android_is_ready() != 0) {
        engine_stats_after_frame();
    }
#endif
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeEngine_pause(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    pk_android_pause();
    engine_stats_request_reset();
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeEngine_resume(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    pk_android_resume();
    engine_stats_request_reset();
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeEngine_shutdown(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    /* Shutdown publishes IDLE as its final operation. Never overwrite the
     * next renderer's freshly loaded target after that handoff. */
    publish_target_fps(0);
    pk_android_shutdown();
}

JNIEXPORT jboolean JNICALL
Java_com_nativeruntimetest_NativeEngine_isReady(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return (pk_android_is_ready() != 0) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL
Java_com_nativeruntimetest_NativeEngine_lastError(JNIEnv *env, jclass cls)
{
    const char *message;

    (void)cls;
    if (env == NULL) {
        return NULL;
    }
    message = pk_android_last_error();
    if (message == NULL) {
        message = "";
    }
    return (*env)->NewStringUTF(env, message);
}

JNIEXPORT jint JNICALL
Java_com_nativeruntimetest_NativeEngine_nativeGetUiContext(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return (jint)pk_engine_get_ui_context();
}

JNIEXPORT jstring JNICALL
Java_com_nativeruntimetest_NativeEngine_nativeGetLanguageCode(JNIEnv *env, jclass cls)
{
    const char *code;

    (void)cls;
    if (env == NULL) {
        return NULL;
    }
    code = pk_engine_get_language_code();
    if (code == NULL) {
        code = "en";
    }
    return (*env)->NewStringUTF(env, code);
}

JNIEXPORT jint JNICALL
Java_com_nativeruntimetest_NativeEngine_nativeGetTargetFps(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return (jint)atomic_load_explicit(&g_target_fps, memory_order_relaxed);
}

JNIEXPORT jboolean JNICALL
Java_com_nativeruntimetest_NativeEngine_nativeIsQuitRequested(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return (pk_engine_is_quit_requested() != 0) ? JNI_TRUE : JNI_FALSE;
}

static volatile int g_convert_cancel = 0;

typedef struct {
    JNIEnv *env;
    jobject callback;
    jmethodID on_progress;
} JniConvertProgress;

static void jni_report_progress(JniConvertProgress *ctx, const char *stage, int done, int total)
{
    jstring jstage;
    if (ctx == NULL || ctx->env == NULL || ctx->callback == NULL || ctx->on_progress == NULL) {
        return;
    }
    if ((*(ctx->env))->ExceptionCheck(ctx->env)) {
        return;
    }
    jstage = (*(ctx->env))->NewStringUTF(ctx->env, stage ? stage : "");
    if (jstage == NULL) {
        (*(ctx->env))->ExceptionClear(ctx->env);
        return;
    }
    (*(ctx->env))->CallVoidMethod(ctx->env, ctx->callback, ctx->on_progress,
                                  jstage, (jint)done, (jint)total);
    (*(ctx->env))->DeleteLocalRef(ctx->env, jstage);
    if ((*(ctx->env))->ExceptionCheck(ctx->env)) {
        (*(ctx->env))->ExceptionClear(ctx->env);
    }
}

static void schema_progress_bridge(int percent, void *user_ctx)
{
    jni_report_progress((JniConvertProgress *)user_ctx, "schema", percent, 100);
}

static const char *bake_stage_name(PkBakeStage stage)
{
    switch (stage) {
        case PK_BAKE_INPUT: return "input";
        case PK_BAKE_GEOMETRY: return "geometry";
        case PK_BAKE_LIGHTING: return "lighting";
        case PK_BAKE_SIMPLIFY: return "simplify";
        case PK_BAKE_SERIALIZE: return "serialize";
        case PK_BAKE_VISIBILITY: return "visibility";
        case PK_BAKE_VISIBILITY_CHECK: return "visibility_check";
        case PK_BAKE_OUTPUT: return "output";
        default: return "baking";
    }
}

static int clamp_u64_to_int(uint64_t value)
{
    return value > (uint64_t)INT_MAX ? INT_MAX : (int)value;
}

static void bake_progress_bridge(PkBakeStage stage, uint64_t done, uint64_t total, void *user_ctx)
{
    jni_report_progress((JniConvertProgress *)user_ctx,
                        bake_stage_name(stage),
                        clamp_u64_to_int(done),
                        clamp_u64_to_int(total));
}

static void init_progress_ctx(JNIEnv *env, jobject progress, JniConvertProgress *out)
{
    jclass cb_cls;
    memset(out, 0, sizeof(*out));
    if (env == NULL || progress == NULL) {
        return;
    }
    cb_cls = (*env)->GetObjectClass(env, progress);
    if (cb_cls == NULL) {
        (*env)->ExceptionClear(env);
        return;
    }
    out->on_progress = (*env)->GetMethodID(env, cb_cls, "onProgress", "(Ljava/lang/String;II)V");
    (*env)->DeleteLocalRef(env, cb_cls);
    if (out->on_progress == NULL) {
        (*env)->ExceptionClear(env);
        return;
    }
    out->env = env;
    out->callback = progress;
}

JNIEXPORT jstring JNICALL
Java_com_nativeruntimetest_NativeEngine_generateSchemaFromExe(JNIEnv *env, jclass cls,
                                                              jstring exePath,
                                                              jstring outSchemaPath,
                                                              jobject progress)
{
    const char *exe_utf = NULL;
    const char *out_utf = NULL;
    char err[256];
    JniConvertProgress prog;
    int rc;

    (void)cls;
    if (env == NULL) {
        return NULL;
    }
    if (exePath == NULL || outSchemaPath == NULL) {
        return (*env)->NewStringUTF(env, "empty schema path");
    }
    exe_utf = (*env)->GetStringUTFChars(env, exePath, NULL);
    out_utf = (*env)->GetStringUTFChars(env, outSchemaPath, NULL);
    if (exe_utf == NULL || out_utf == NULL) {
        if (exe_utf != NULL) (*env)->ReleaseStringUTFChars(env, exePath, exe_utf);
        if (out_utf != NULL) (*env)->ReleaseStringUTFChars(env, outSchemaPath, out_utf);
        return (*env)->NewStringUTF(env, "failed to read JNI path");
    }

    init_progress_ctx(env, progress, &prog);
    err[0] = '\0';
    rc = pk_schema_generate_from_exe(exe_utf, out_utf,
                                     prog.on_progress ? schema_progress_bridge : NULL,
                                     &prog, err, sizeof(err));

    (*env)->ReleaseStringUTFChars(env, exePath, exe_utf);
    (*env)->ReleaseStringUTFChars(env, outSchemaPath, out_utf);

    if (rc == 0) {
        return NULL;
    }
    return (*env)->NewStringUTF(env, err[0] ? err : "schema generation failed");
}

JNIEXPORT jstring JNICALL
Java_com_nativeruntimetest_NativeEngine_bakeLighting(JNIEnv *env, jclass cls,
                                                     jstring dataDir,
                                                     jobject progress)
{
    const char *dir_utf = NULL;
    char err[256];
    JniConvertProgress prog;
    int rc;

    (void)cls;
    if (env == NULL) {
        return NULL;
    }
    if (dataDir == NULL) {
        return (*env)->NewStringUTF(env, "empty data dir");
    }
    dir_utf = (*env)->GetStringUTFChars(env, dataDir, NULL);
    if (dir_utf == NULL) {
        return (*env)->NewStringUTF(env, "failed to read JNI data dir");
    }

    __atomic_store_n(&g_convert_cancel, 0, __ATOMIC_RELAXED);
    android_files_unmount();
    if (android_files_set_root_dir(dir_utf) != 0) {
        (*env)->ReleaseStringUTFChars(env, dataDir, dir_utf);
        return (*env)->NewStringUTF(env, "invalid staging data dir");
    }

    init_progress_ctx(env, progress, &prog);
    err[0] = '\0';
    rc = pk_light_bake_generate(dir_utf,
                                prog.on_progress ? bake_progress_bridge : NULL,
                                &prog, &g_convert_cancel, err, sizeof(err));

    android_files_clear_root_dir();
    (*env)->ReleaseStringUTFChars(env, dataDir, dir_utf);

    if (rc == PK_BAKE_OK) {
        return NULL;
    }
    if (rc == PK_BAKE_CANCELLED) {
        return (*env)->NewStringUTF(env, "CANCELLED");
    }
    return (*env)->NewStringUTF(env, err[0] ? err : "lighting bake failed");
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeEngine_cancelConversion(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    __atomic_store_n(&g_convert_cancel, 1, __ATOMIC_RELAXED);
}
