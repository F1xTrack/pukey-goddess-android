/* Share the existing fake texture registry without changing the keep suite. */
#define main keep_suite_main
#include "../video-keep-and-ui/video_keep_test.c"
#undef main
#include <assert.h>

static int busy, shutdowns, throw_shutdown, pending;

static jboolean exception_check(JNIEnv *env) { (void)env; return pending; }
static void exception_clear(JNIEnv *env) { (void)env; pending = 0; }

static jboolean call_bool(JNIEnv *env, jclass cls, jmethodID mid, ...)
{
    if (strcmp((const char *)mid, "shutdown")) return f_call_bool(env, cls, mid);
    ++shutdowns;
    if (throw_shutdown) {
        pending = 1;
        return JNI_TRUE; /* must not trust the return with a pending exception */
    }
    f_close_internal();
    return busy ? JNI_FALSE : JNI_TRUE;
}

int main(void)
{
    struct JNINativeInterface env = g_env_iface;
    env.ExceptionCheck = exception_check;
    env.ExceptionClear = exception_clear;
    env.CallStaticBooleanMethod = call_bool;
    g_env_ptr = &env;
    g_vm_ptr = &g_vm_iface;
    assert(pk_video_shutdown() == 1);
    assert(JNI_OnLoad(&g_vm_ptr, NULL) == JNI_VERSION_1_6);
    PkVideoFrame f;
    for (int i = 0; i < 20; ++i) {
        g_next_id = TEX_BASE; /* name reuse in a fresh context */
        assert(pk_video_init() == 0 && pk_video_open("A", 0) == 0);
        assert(pk_video_update(&f) && !f.stale && !f.tex && f.frame == -1);
        fake_fresh(1);
        assert(pk_video_update(&f) && f.tex == TEX_BASE && f.frame == 0);
        if (i % 2) {
            fake_eos(1);
            assert(!pk_video_update(&f) && !f.tex); /* hold reset */
            assert(!g_pl.open && g_live_count == 1);
        } else {
            assert(!pk_video_keep(&f));
            assert(!pk_video_open("B", 1));
            fake_fresh(1);
            assert(pk_video_update(&f));
            pk_video_set_hold_last(1);
            pk_video_pause(1);
            if (i % 4) {
                pk_video_close();
                assert(!pk_video_open("C", 0));
                assert(pk_video_update(&f) && f.stale);
            }
        }
        int detaches = g_detach_calls;
        busy = 1;
        assert(!pk_video_shutdown());
        assert(!g_pl.open && !g_live_count && g_detach_calls == detaches);
        assert(!pk_video_update(&f) && !f.tex && !pk_video_length());
        assert(pk_video_init() < 0 && pk_video_open("blocked", 0) < 0);
        busy = 0;
        assert(pk_video_shutdown() && pk_video_shutdown());
        assert(shutdowns == 2 * (i + 1));
    }
    assert(g_created == g_deleted && g_closed_count == g_open_count);
    printf("20 sessions: textures %d/%d, closed %d/%d, shutdown calls %d\n",
           g_deleted, g_created, g_closed_count, g_open_count, shutdowns);
    assert(!pk_video_open("jni", 0));
    throw_shutdown = 1;
    assert(!pk_video_shutdown() && !pending && g_pl.open);
    assert(pk_video_open("blocked", 0) < 0);
    throw_shutdown = 0;
    assert(pk_video_shutdown() && !g_live_count && !g_pl.open);
    puts("JNI exception blocked restart until retry");
}
