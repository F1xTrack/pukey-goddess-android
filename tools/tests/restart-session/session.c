#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../../app/src/main/cpp/engine/gfx/pk_video.h"

static const char *fault;
static int starts, draws, releases, watches, videos, saves, audio, prefetch, quitting;
static int loaded_fps, stored_fps = 120;
static _Atomic uint32_t g_ui_context_mask;
static char g_last_error[256];
static int fail(const char *name) { return !strcmp(fault, name); }
typedef struct { int rate; } PkUserSettings;
static PkUserSettings g_user;
static struct { int on; } g_tour;
static int g_debug_bench, g_debug_lang;
#define PK_SETTINGS_FILE "settings.ini"
static void pk_settings_defaults(PkUserSettings *u) { u->rate = 60; }
static int pk_settings_save(PkUserSettings *u, const char *path)
{
    assert(!strcmp(path, PK_SETTINGS_FILE));
    if (fail("settings")) return -1;
    stored_fps = u->rate;
    return 0;
}
static int pk_watch_stop(void) { ++watches; return !fail("watch"); }
static void pk_pf_stop(void) { assert(audio == starts); ++prefetch; }
int pk_video_shutdown(void) { assert(prefetch == starts); ++videos; return !fail("video"); }
static int pk_saver_finish_session(void) { ++saves; return !fail("save"); }
static void pk_audio_shutdown(void) { ++audio; }
static void pk_log_flush(void) {}
static void set_error(const char *text) { snprintf(g_last_error, sizeof(g_last_error), "%s", text); }
#define pk_logf(...) ((void)0)
#include "session.inc"

/* Compile the actual JNI entry points without an Android VM. */
typedef void JNIEnv;
typedef void *jclass;
typedef int jint, jboolean;
#define JNIEXPORT
#define JNICALL
#define JNI_TRUE 1
#define JNI_FALSE 0
#define engine_stats_request_reset() ((void)0)
#define log_gles_capabilities() ((void)0)
#define engine_stats_after_frame() ((void)0)
static int pk_engine_get_target_fps(void) { return loaded_fps; }
#include "jni.inc"
#define init() Java_com_nativeruntimetest_NativeEngine_init(NULL, NULL, 640, 480)
#define draw() Java_com_nativeruntimetest_NativeEngine_frame(NULL, NULL)
#define stop() Java_com_nativeruntimetest_NativeEngine_shutdown(NULL, NULL)
#define target() Java_com_nativeruntimetest_NativeEngine_nativeGetTargetFps(NULL, NULL)

static int *world, gl_step, trophy_shutdown;
static void pk_trophyui_close(void) { assert(!"ordinary trophy close during final release"); }
static void pk_trophyui_shutdown(void) { ++trophy_shutdown; }
static void pk_uiw_shutdown(void) { assert(gl_step++ == 0); }
static void pk_world_destroy(int *owner) { assert(owner == &starts && gl_step++ == 1); }
static void pk_world_reset_gl(void) { assert(!world && gl_step++ == 2); }
static void pk_post_shutdown(void) { assert(gl_step++ == 3); }

static int start_engine(int w, int h)
{
    assert(w == 640 && h == 480);
    assert(!pk_android_is_ready() && !pk_engine_is_quit_requested());
    assert(!pk_android_init(w, h));
    assert(!world && !s_famk.tex && !s_paused.tex && s_full_on == -1);
    world = &starts;
    ++starts;
    loaded_fps = g_user.rate = stored_fps;
    return !fail("init");
}

static void run_frame(void)
{
    ++draws;
    s_famk.tex = s_paused.tex = 42;
    s_full_on = 7;
    if (quitting) quit_now();
}

static void release_session(void)
{
    assert(watches == starts && videos == starts && saves == starts && audio == starts);
    assert(!pk_android_is_ready() && !pk_android_init(640, 480));
    assert(!s_famk.tex && !s_paused.tex && s_full_on == -1);
    gl_step = 0;
    int before_trophy = trophy_shutdown;
#include "targets.inc"
    assert(gl_step == 4);
    assert(trophy_shutdown == before_trophy + 1);
    pk_android_shutdown(); /* reentrant stop must not re-enter cleanup */
    ++releases;
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    fault = argv[1];
    stop();
    assert(init() == !fail("init"));
    assert(loaded_fps == 120);
    if (!fail("init")) {
        assert(!init() && target() == 120);
        g_paused = 1;
        draw();
        assert(!draws);
        g_paused = 0;
        quitting = !fail("destroy");
        atomic_store(&g_ui_context_mask, 123);
        draw();
        assert(draws == 1 && pk_engine_is_quit_requested() == quitting);
    }
    stop();
    stop();
    draw();
    assert(target() == 60);
    assert(!atomic_load(&g_ui_context_mask) && !pk_android_is_ready());
    assert(starts == 1 && watches == 1 && saves == 1 && audio == 1);
    assert(videos == !fail("destroy"));
    assert(releases == (fail("restart") || fail("init") || fail("settings") || fail("video")));
    assert(trophy_shutdown == releases);
    if (fail("restart")) {
        for (int i = 0; i < 20; ++i) {
            stored_fps = i % 2 ? 30 : 60;
            assert(init() && target() == stored_fps);
            assert(pk_android_is_ready() && !pk_engine_is_quit_requested());
            quitting = 0;
            draw();
            quitting = 1;
            draw();
            draw();
            stop();
            stop();
            assert(draws == 1 + 2 * (i + 1) && releases == i + 2 && trophy_shutdown == releases);
        }
    } else {
        assert(!pk_android_init(640, 480) && starts == 1);
    }
    printf("%s: starts=%d draws=%d releases=%d\n", fault, starts, draws, releases);
    return 0;
}
