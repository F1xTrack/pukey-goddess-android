/* Reuse the texture-ownership fake but intercept the two new JNI calls. */
#define main keep_test_main
#include "../video-keep-and-ui/video_keep_test.c"
#undef main

#include "pk_pak.h"
#include <assert.h>
#include <limits.h>

static const char *request_path, *bound_pak_path;
static int loose_result, loose_calls, range_calls, expected_loop;
static int64_t actual_offset, actual_length;

static jstring route_string(JNIEnv *env, const char *utf) {
    (void)env;
    return (jstring)utf;
}

static jmethodID route_method(JNIEnv *env, jclass cls, const char *name, const char *sig) {
    if (!strcmp(name, "openRange")) assert(!strcmp(sig, "(Ljava/lang/String;JJZ)I"));
    if (!strcmp(name, "openIfPresent")) assert(!strcmp(sig, "(Ljava/lang/String;Z)I"));
    return f_method(env, cls, name, sig);
}

static jint route_int(JNIEnv *env, jclass cls, jmethodID mid, ...) {
    const char *name = mid;
    if (!strcmp(name, "openIfPresent") || !strcmp(name, "open")) {
        va_list ap;
        va_start(ap, mid);
        assert(!strcmp(va_arg(ap, jstring), request_path));
        assert(va_arg(ap, int) == expected_loop);
        va_end(ap);
        loose_calls++;
        if (loose_result != INT_MAX) return loose_result;
        return f_call_int(env, cls, (jmethodID)"open", (jstring)request_path, expected_loop);
    }
    if (!strcmp(name, "openRange")) {
        va_list ap;
        va_start(ap, mid);
        assert(!strcmp(va_arg(ap, jstring), bound_pak_path));
        actual_offset = va_arg(ap, int64_t);
        actual_length = va_arg(ap, int64_t);
        assert(va_arg(ap, int) == expected_loop);
        va_end(ap);
        range_calls++;
        jint tex = f_call_int(env, cls, (jmethodID)"open", (jstring)"hd", expected_loop);
        g_pl.w = 2560;
        g_pl.h = 1440;
        return tex;
    }
    return f_call_int(env, cls, mid);
}

static void check_route(const char *request, int loose, int64_t expected_offset, int loop) {
    request_path = request;
    loose_result = loose;
    expected_loop = loop;
    range_calls = loose_calls = 0;
    int rc = pk_video_open(request, loop);
    assert(loose_calls == 1);
    if (expected_offset >= 0) {
        assert(rc == 0 && range_calls == 1);
        assert(actual_offset == expected_offset && actual_length == 8);
        PkVideoFrame frame;
        g_fresh_left = 1;
        assert(pk_video_update(&frame) == 1 && frame.tex != 0 && !frame.stale);
        assert(frame.w == 2560 && frame.h == 1440 && frame.u1 == 1.0f && frame.v1 == 1.0f);
    } else {
        assert(rc == (loose == INT_MAX ? 0 : -1) && range_calls == 0);
    }
    pk_video_close();
    pk_video_update(NULL); /* retire any stale frame left by close */
}

void test_routes(PkPak *pak, const char *path) {
    struct JNINativeInterface route_env = g_env_iface;
    route_env.NewStringUTF = route_string;
    route_env.GetStaticMethodID = route_method;
    route_env.CallStaticIntMethod = route_int;
    g_env_ptr = &route_env;
    g_vm_ptr = &g_vm_iface;
    assert(JNI_OnLoad(&g_vm_ptr, NULL) == JNI_VERSION_1_6);
    bound_pak_path = path;
    pk_video_set_pak(pak, path);
    check_route("ux0:data/pukey/conv/Movie/Event/Event.mp4", INT_MAX, -1, 0);
    check_route("ux0:data/pukey/conv/Movie/Event/Event.mp4", 0, -1, 0);
    check_route("ux0:data/pukey/conv/Movie/Event/Event.mp4", -1, INT64_C(0x100000000) + 53, 0);
    check_route("conv/Movie/Fam/STANDBY_A_TYPEA/CLIP/CLIP.mp4", -1, 128 + 53, 1);
    check_route("conv/Movie/Fam/STANDBY_A_TYPEA+CLIP+CLIP.mp4", -1, 128 + 53, 1);
    check_route("conv/Movie/Fam+STANDBY_A_TYPEA+CLIP+CLIP.mp4", -1, 128 + 53, 1);
    check_route("/test/conv/Movie/Logo/Logo.mp4", -1, 256 + 53, 0);
    check_route("conv/Movie/Event/Literal+Plus.mp4", -1, 384 + 53, 0);
    check_route("conv/Movie/Fam/A+B+C.mp4", -1, -1, 0);
    check_route("conv/Movie/Logo/Compressed.mp4", -1, -1, 0);
    check_route("conv/Movie/Logo/Absent.mp4", -1, -1, 0);
    check_route("conv/Movie/Other/../Logo/Logo.mp4", -1, -1, 0);
    check_route("conv/Other/Logo/Logo.mp4", -1, -1, 0);
    pk_video_set_pak(NULL, NULL);
    check_route("conv/Movie/Logo/Logo.mp4", -1, -1, 0);
    assert(g_live_count == 0);
}
