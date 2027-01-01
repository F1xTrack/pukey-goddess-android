/* Android ARM64 port of upstream src/gfx/pk_video.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 *
 * Stage 2: real hardware playback. The Vita SceAvPlayer is replaced by
 * com.nativeruntimetest.AndroidVideoPlayer (MediaExtractor + MediaCodec ->
 * Surface(SurfaceTexture) -> GL_TEXTURE_2D blit through an FBO, AAC audio via
 * AudioTrack). All JNI calls happen on the GL thread, where the engine's only
 * GL context is current. Each decoded frame ends up in a plain GL_TEXTURE_2D
 * that the existing pk_uiw/pk_world code samples unchanged (u1 = v1 = 1,
 * v = 0 is the top row of the picture).
 *
 * Upstream's own H.264 decoder (pk_avc.c) is not used: every clip goes through
 * the platform decoder, muted or not.
 *
 * Texture ownership: the frame texture belongs to AndroidVideoPlayer until the
 * engine asks for it with detachTexture(). pk_video_keep(&f) takes the last
 * valid frame texture over (caller keeps it until pk_video_keep(NULL)), and
 * pk_video_close() hands the last frame of the closing clip over the same way
 * as the "stale" fallback: pk_video_update() returns it with stale=1 until the
 * new clip delivers its first real frame (or the engine is really closed),
 * then deletes it. No GL calls live here: copy/delete goes through JNI so the
 * Java side owns the EGL context and skips GL when the context is lost.
 */

#include "pk_video.h"

#include <jni.h>
#include <stdint.h>
#include <string.h>

#include "pk_log.h"

#ifdef __ANDROID__
#include "pk_pak.h"
static const PkPak *g_pak;
static const char *g_pak_path;
static jmethodID g_m_open_if_present;
static jmethodID g_m_open_range;
#endif

#define PK_VIDEO_CLASS "com/nativeruntimetest/AndroidVideoPlayer"

/* update() status bits returned by AndroidVideoPlayer.update(). */
#define PK_VIDEO_STATUS_FRESH   1
#define PK_VIDEO_STATUS_PLAYING 2

/* Fallback symbol: libnativehelper exports JNI_GetCreatedJavaVMs; only used if
 * JNI_OnLoad (below) never ran. Weak so the shared library still links. */
extern jint JNI_GetCreatedJavaVMs(JavaVM **vmBuf, jsize bufLen, jsize *nVMs) __attribute__((weak));

static int g_inited;
static int g_stopping;
static int g_delete_failed;
static int g_open;
static int g_paused;
static int g_sync;
static int g_hold;
static int g_finished;
static int g_frame;
static int g_duration_ms;
static unsigned int g_tex;
static PkVideoFrame g_last;

/* Quadro guardado por pk_video_keep(&f): a textura saiu do AndroidVideoPlayer e
 * fica valida ate pk_video_keep(NULL) (ou a perda do contexto GL). */
static unsigned int g_keep_tex;
static PkVideoFrame g_keep_frame;

/* Quadro de espera da troca de clipe (stale):
 * 0 = nenhum, 1 = pendente (clipe fechado, espera o proximo open),
 * 2 = ativo (o clipe atual ainda nao entregou o 1o quadro real). */
static unsigned int g_stale_tex;
static PkVideoFrame g_stale_frame;
static int g_stale_state;

/* 1 depois que o Java avisou que o contexto GL morreu: ids nao valem mais, nada de glDelete */
static int g_ctx_lost;

static JavaVM *g_vm;
static jclass g_cls;   /* global ref */
static jmethodID g_m_open;
static jmethodID g_m_update;
static jmethodID g_m_pause;
static jmethodID g_m_close;
static jmethodID g_m_width;
static jmethodID g_m_height;
static jmethodID g_m_duration;
static jmethodID g_m_ctxlost;
static jmethodID g_m_detach;
static jmethodID g_m_deltex;

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    g_vm = vm;
    return JNI_VERSION_1_6;
}

/* Any pending Java exception is logged once and cleared so a Java failure can
 * never propagate into the engine. Returns 0 when no exception was pending. */
static int video_jni_check(JNIEnv *env, const char *what)
{
    if (env == NULL) {
        return -1;
    }
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        pk_logf("[VIDEO] JNI: excecao java em %s (ignorada)", what);
        return -1;
    }
    return 0;
}

/* Returns the JNIEnv of the calling thread (the GL thread is a Java thread, so
 * GetEnv usually succeeds). *attached is set when this call attached it. */
static JNIEnv *video_get_env(int *attached)
{
    JNIEnv *env = NULL;

    *attached = 0;
    if (g_vm == NULL && JNI_GetCreatedJavaVMs != NULL) {
        JavaVM *vm = NULL;
        jsize count = 0;
        if (JNI_GetCreatedJavaVMs(&vm, 1, &count) == JNI_OK && count > 0 && vm != NULL) {
            g_vm = vm;
        }
    }
    if (g_vm == NULL) {
        return NULL;
    }
    if ((*g_vm)->GetEnv(g_vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK && env != NULL) {
        return env;
    }
    if ((*g_vm)->AttachCurrentThread(g_vm, &env, NULL) == JNI_OK && env != NULL) {
        *attached = 1;
        return env;
    }
    return NULL;
}

static int video_jni_ready(JNIEnv *env)
{
    jclass local;

    if (g_cls != NULL) {
        return 0;
    }
    if (env == NULL) {
        return -1;
    }
    local = (*env)->FindClass(env, PK_VIDEO_CLASS);
    if (local == NULL) {
        (void)video_jni_check(env, "FindClass");
        pk_logf("[VIDEO] classe %s nao encontrada", PK_VIDEO_CLASS);
        return -1;
    }
    g_cls = (jclass)(*env)->NewGlobalRef(env, local);
    (*env)->DeleteLocalRef(env, local);
    if (g_cls == NULL) {
        (void)video_jni_check(env, "NewGlobalRef");
        return -1;
    }
    g_m_open = (*env)->GetStaticMethodID(env, g_cls, "open", "(Ljava/lang/String;Z)I");
    g_m_update = (*env)->GetStaticMethodID(env, g_cls, "update", "()I");
    g_m_pause = (*env)->GetStaticMethodID(env, g_cls, "setPaused", "(Z)V");
    g_m_close = (*env)->GetStaticMethodID(env, g_cls, "close", "()V");
    g_m_width = (*env)->GetStaticMethodID(env, g_cls, "getWidth", "()I");
    g_m_height = (*env)->GetStaticMethodID(env, g_cls, "getHeight", "()I");
    g_m_duration = (*env)->GetStaticMethodID(env, g_cls, "getDurationMs", "()I");
    g_m_ctxlost = (*env)->GetStaticMethodID(env, g_cls, "isGlContextLost", "()Z");
    g_m_detach = (*env)->GetStaticMethodID(env, g_cls, "detachTexture", "()I");
    g_m_deltex = (*env)->GetStaticMethodID(env, g_cls, "deleteTexture", "(I)V");
    if ((*env)->ExceptionCheck(env) || g_m_open == NULL || g_m_update == NULL ||
        g_m_pause == NULL || g_m_close == NULL || g_m_width == NULL ||
        g_m_height == NULL || g_m_duration == NULL || g_m_ctxlost == NULL ||
        g_m_detach == NULL || g_m_deltex == NULL) {
        (void)video_jni_check(env, "GetStaticMethodID");
        (*env)->DeleteGlobalRef(env, g_cls);
        g_cls = NULL;
        return -1;
    }
#ifdef __ANDROID__
    g_m_open_if_present = (*env)->GetStaticMethodID(env, g_cls, "openIfPresent", "(Ljava/lang/String;Z)I");
    if (video_jni_check(env, "openIfPresent lookup") == 0 && g_m_open_if_present) {
        g_m_open_range = (*env)->GetStaticMethodID(env, g_cls, "openRange", "(Ljava/lang/String;JJZ)I");
        (void)video_jni_check(env, "openRange lookup");
    }
#endif
    return 0;
}

/* ----------------------------------------------------------- texturas (dono) */

/* Apaga uma textura que passou a ser do motor (destacada por detachTexture). */
static void video_tex_delete(unsigned int tex)
{
    int attached = 0;
    JNIEnv *env;

    if (tex == 0 || g_ctx_lost) {
        return;
    }
    env = video_get_env(&attached);
    if (env != NULL && g_cls != NULL && g_m_deltex != NULL) {
        (*env)->CallStaticVoidMethod(env, g_cls, g_m_deltex, (jint)tex);
        if (video_jni_check(env, "deleteTexture") != 0) g_delete_failed = 1;
    } else {
        /* Never retry an uncertain GL deletion by numeric name. */
        g_delete_failed = 1;
    }
    if (attached) {
        (*g_vm)->DetachCurrentThread(g_vm);
    }
}

/* Tira a textura do quadro atual do AndroidVideoPlayer (close() nao a apaga mais). */
static unsigned int video_tex_detach(void)
{
    int attached = 0;
    JNIEnv *env;
    jint tex = 0;

    if (g_ctx_lost) {
        return 0;
    }
    env = video_get_env(&attached);
    if (env != NULL && g_cls != NULL && g_m_detach != NULL) {
        tex = (*env)->CallStaticIntMethod(env, g_cls, g_m_detach);
        if (video_jni_check(env, "detachTexture") != 0) {
            tex = 0;
        }
    }
    if (attached) {
        (*g_vm)->DetachCurrentThread(g_vm);
    }
    return tex > 0 ? (unsigned int)tex : 0;
}

static void video_frame_reset(PkVideoFrame *f)
{
    memset(f, 0, sizeof(*f));
    f->frame = -1;
}

static void video_keep_clear(void)
{
    video_tex_delete(g_keep_tex);
    g_keep_tex = 0;
    video_frame_reset(&g_keep_frame);
}

static void video_stale_clear(void)
{
    video_tex_delete(g_stale_tex);
    g_stale_tex = 0;
    g_stale_state = 0;
    video_frame_reset(&g_stale_frame);
}

/* 1 = o clipe aberto tem um quadro real e a textura ainda e dele (nao destacada). */
static int video_frame_valid(void)
{
    return g_open && !g_ctx_lost && g_tex != 0 && g_last.tex == g_tex && g_last.w > 0 && g_last.h > 0;
}

int pk_video_init(void)
{
    int attached = 0;
    JNIEnv *env;

    if (g_stopping) return -1;
    if (!g_inited) {
        g_inited = 1;
        memset(&g_last, 0, sizeof(g_last));
        g_last.frame = -1;
        video_frame_reset(&g_keep_frame);
        video_frame_reset(&g_stale_frame);
    }
    if (g_cls != NULL) {
        return 0;
    }
    env = video_get_env(&attached);
    if (env == NULL) {
        pk_logf("[VIDEO] sem JNIEnv (JavaVM ausente): video desativado");
        return -1;
    }
    if (video_jni_ready(env) != 0) {
        if (attached) {
            (*g_vm)->DetachCurrentThread(g_vm);
        }
        pk_logf("[VIDEO] %s indisponivel: video desativado", PK_VIDEO_CLASS);
        return -1;
    }
    if (attached) {
        (*g_vm)->DetachCurrentThread(g_vm);
    }
    pk_logf("[VIDEO] Android MediaCodec video player pronto");
    return 0;
}

void pk_video_set_pak(const PkPak *pak, const char *pak_path)
{
#ifdef __ANDROID__
    g_pak = pak_path && *pak_path ? pak : NULL;
    g_pak_path = g_pak ? pak_path : NULL;
#else
    (void)pak;
    (void)pak_path;
#endif
}

#ifdef __ANDROID__
/* The converter strips exactly this archive prefix; the rest stays unchanged. */
static const char *video_pak_entry(const char *path)
{
    static const char conv[] = "conv/Movie/";
    static const char prefix[] = "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Movie/";
    const char *rel = path;
    if (strncmp(rel, conv, sizeof(conv) - 1) != 0) {
        rel = strstr(path, "/conv/Movie/");
        if (!rel) return NULL;
        rel++;
    }
    rel += sizeof(conv) - 1;
    size_t n = strlen(rel);
    if (n <= 4 || strcmp(rel + n - 4, ".mp4") != 0 || strchr(rel, '\\')) return NULL;
    for (const char *p = rel; p;) {
        const char *sep = strchr(p, '/');
        size_t len = sep ? (size_t)(sep - p) : strlen(p);
        if (len == 0 || (len == 1 && p[0] == '.') ||
            (len == 2 && p[0] == '.' && p[1] == '.')) return NULL;
        p = sep ? sep + 1 : NULL;
    }
    const int allow_flat = strchr(rel, '+') != NULL;
    const char *flat = NULL;
    int ambiguous = 0;
    for (uint32_t i = 0; i < g_pak->count; i++) {
        const char *entry = g_pak->entries[i].path;
        if (strncmp(entry, prefix, sizeof(prefix) - 1) != 0) continue;
        const char *a = entry + sizeof(prefix) - 1;
        if (strcmp(a, rel) == 0) return entry;
        if (!allow_flat) continue;
        const char *b = rel;
        while (*a && (*a == *b || (*a == '/' && *b == '+'))) { a++; b++; }
        if (!*a && !*b) {
            if (flat) ambiguous = 1;
            flat = entry;
        }
    }
    return ambiguous ? NULL : flat;
}

static jint video_open_pak(JNIEnv *env, const char *path, jboolean loop)
{
    const char *entry = video_pak_entry(path);
    int64_t offset, size;
    if (!entry || !pk_pak_find_raw_range(g_pak, entry, &offset, &size)) return 0;
    jstring jpak = (*env)->NewStringUTF(env, g_pak_path);
    if (!jpak) {
        (void)video_jni_check(env, "NewStringUTF(pak)");
        return 0;
    }
    jint tex = (*env)->CallStaticIntMethod(env, g_cls, g_m_open_range, jpak,
                                         (jlong)offset, (jlong)size, loop);
    (*env)->DeleteLocalRef(env, jpak);
    return video_jni_check(env, "openRange") == 0 ? tex : 0;
}
#endif

int pk_video_open(const char *path, int loop)
{
    int attached = 0;
    int w = 0, h = 0, dur = 0;
    JNIEnv *env;
    jstring jpath;
    jint tex;

    if (g_stopping) return -1;
    if (!g_inited) {
        (void)pk_video_init();
    }
    pk_video_close();
    /* o quadro de espera do clipe que acabou de fechar passa a valer para o novo clipe */
    if (g_stale_tex != 0 && g_stale_state == 1) {
        g_stale_state = 2;
    }
    if (path == NULL || path[0] == '\0') {
        video_stale_clear();
        return -1;
    }
    env = video_get_env(&attached);
    if (env == NULL) {
        pk_logf("[VIDEO] sem JNIEnv (JavaVM ausente)");
        video_stale_clear();
        return -1;
    }
    if (video_jni_ready(env) != 0) {
        if (attached) {
            (*g_vm)->DetachCurrentThread(g_vm);
        }
        video_stale_clear();
        return -1;
    }
    jpath = (*env)->NewStringUTF(env, path);
    if (jpath == NULL) {
        (void)video_jni_check(env, "NewStringUTF");
        if (attached) {
            (*g_vm)->DetachCurrentThread(g_vm);
        }
        video_stale_clear();
        return -1;
    }
    jboolean jloop = loop ? JNI_TRUE : JNI_FALSE;
    jmethodID method = g_m_open;
#ifdef __ANDROID__
    if (g_pak && g_m_open_if_present && g_m_open_range) method = g_m_open_if_present;
#endif
    tex = (*env)->CallStaticIntMethod(env, g_cls, method, jpath, jloop);
    (*env)->DeleteLocalRef(env, jpath);
    if (video_jni_check(env, "open") != 0) {
        tex = 0;
    }
#ifdef __ANDROID__
    if (method == g_m_open_if_present && tex == -1) tex = video_open_pak(env, path, jloop);
#endif
    if (tex <= 0) {
        pk_logf("[VIDEO] falhou abrir %s", path);
        if (attached) {
            (*g_vm)->DetachCurrentThread(g_vm);
        }
        video_stale_clear();
        return -1;
    }
    w = (int)(*env)->CallStaticIntMethod(env, g_cls, g_m_width);
    if (video_jni_check(env, "getWidth") != 0) {
        w = 0;
    }
    h = (int)(*env)->CallStaticIntMethod(env, g_cls, g_m_height);
    if (video_jni_check(env, "getHeight") != 0) {
        h = 0;
    }
    dur = (int)(*env)->CallStaticIntMethod(env, g_cls, g_m_duration);
    if (video_jni_check(env, "getDurationMs") != 0 || dur < 0) {
        dur = 0;
    }
    if (attached) {
        (*g_vm)->DetachCurrentThread(g_vm);
    }

    g_tex = (unsigned int)tex;
    g_duration_ms = dur;
    g_frame = -1;
    g_finished = 0;
    g_paused = 0;
    memset(&g_last, 0, sizeof(g_last));
    g_last.tex = 0;          /* valid only after the first decoded frame */
    g_last.w = w;
    g_last.h = h;
    g_last.u1 = 1.0f;
    g_last.v1 = 1.0f;
    g_last.frame = -1;
    g_last.stale = 0;
    g_open = 1;
    pk_logf("[VIDEO] tocando %s%s (%dx%d, %.2f s, tex=%u)", path, loop ? " (loop)" : "",
            w, h, (double)g_duration_ms / 1000.0, g_tex);
    return 0;
}

int pk_video_update(PkVideoFrame *out)
{
    int attached = 0;
    JNIEnv *env;
    jint st = 0;

    if (!g_open) {
        /* fechado de verdade (menu/shutdown): o quadro de espera nao tem mais dono */
        if (g_stale_state != 0) {
            video_stale_clear();
        }
        if (out != NULL) {
            video_frame_reset(out);
        }
        return 0;
    }
    if (g_finished) {
        if (g_hold && g_last.tex) {
            if (out != NULL) {
                *out = g_last;
            }
            return 0;
        }
        pk_video_close();
        if (out != NULL) {
            video_frame_reset(out);
        }
        return 0;
    }
    env = video_get_env(&attached);
    if (env != NULL) {
        jboolean lost = (jboolean)(*env)->CallStaticBooleanMethod(env, g_cls, g_m_ctxlost);
        if (video_jni_check(env, "isGlContextLost") == 0 && lost) {
            if (attached) {
                (*g_vm)->DetachCurrentThread(g_vm);
            }
            /* contexto GL perdido: todos os ids morreram com ele; nao chamar glDelete */
            g_ctx_lost = 1;
            g_keep_tex = 0;
            video_frame_reset(&g_keep_frame);
            g_stale_tex = 0;
            g_stale_state = 0;
            video_frame_reset(&g_stale_frame);
            g_tex = 0;
            g_last.tex = 0;
            if (out != NULL) {
                *out = g_last;
            }
            return 1;
        }
        st = (*env)->CallStaticIntMethod(env, g_cls, g_m_update);
        if (video_jni_check(env, "update") != 0) {
            st = 0;
        }
        if (attached) {
            (*g_vm)->DetachCurrentThread(g_vm);
        }
    }
    if ((st & PK_VIDEO_STATUS_FRESH) != 0) {
        /* 1o quadro real do clipe: o quadro de espera do clipe anterior sai de cena */
        if (g_stale_state != 0) {
            video_stale_clear();
        }
        g_frame = (g_frame < 0) ? 0 : g_frame + 1;
        g_last.tex = g_tex;
        g_last.u1 = 1.0f;
        g_last.v1 = 1.0f;
        g_last.frame = g_frame;
        g_last.stale = 0;
    }
    if ((st & PK_VIDEO_STATUS_PLAYING) != 0) {
        if (out != NULL) {
            if (g_last.tex != 0) {
                *out = g_last;
            } else if (g_stale_state == 2 && g_stale_tex != 0) {
                *out = g_stale_frame;   /* ultimo quadro do clipe anterior (stale=1) */
            } else {
                *out = g_last;
            }
        }
        return 1;
    }
    /* Finished. Hold the last frame (MediaTexture behaviour) until close. */
    g_finished = 1;
    if (g_hold && g_last.tex) {
        if (out != NULL) {
            *out = g_last;
        }
        return 0;
    }
    pk_video_close();
    if (out != NULL) {
        video_frame_reset(out);
    }
    return 0;
}

static void video_reset_clip(void)
{
    g_open = g_finished = g_paused = 0;
    g_tex = 0;
    g_frame = -1;
    g_duration_ms = 0;
    video_frame_reset(&g_last);
}

void pk_video_close(void)
{
    if (g_open) {
        int attached = 0;
        int detached = 0;
        JNIEnv *env;

        /* quadro de espera ativo era do clipe que esta fechando: solta */
        if (g_stale_state != 0) {
            video_stale_clear();
        }
        /* antes de fechar, o ultimo quadro valido deste clipe vira o quadro de espera
         * (stale) do clipe que abrir em seguida: o AndroidVideoPlayer deixa de ser dono
         * da textura, entao o close dele nao a apaga. */
        if (video_frame_valid()) {
            unsigned int t = video_tex_detach();
            if (t != 0) {
                g_stale_tex = t;
                g_stale_frame = g_last;
                g_stale_frame.tex = t;
                g_stale_frame.stale = 1;
                g_stale_state = 1;
                detached = 1;
            }
        }
        env = video_get_env(&attached);
        if (env != NULL && g_cls != NULL && g_m_close != NULL) {
            (*env)->CallStaticVoidMethod(env, g_cls, g_m_close);
            (void)video_jni_check(env, "close");
        }
        if (attached) {
            (*g_vm)->DetachCurrentThread(g_vm);
        }
        pk_logf("[VIDEO] fechado%s", detached ? " (quadro guardado para o proximo clipe)" : "");
    }
    video_reset_clip();
}

int pk_video_shutdown(void)
{
    int attached = 0;
    int stopped = 1;
    g_sync = g_hold = 0;
    if (!g_inited) {
        pk_video_set_pak(NULL, NULL);
        return 1;
    }
    g_stopping = 1;
    /* No detach: Java still owns the current frame. The JNI class cache
     * belongs to the VM, not the clip or EGL generation. */
    video_reset_clip();
    if (g_ctx_lost) return 0;
    if (g_cls != NULL) {
        JNIEnv *env = video_get_env(&attached);
        if (!env) return 0;
        jmethodID shutdown = (*env)->GetStaticMethodID(env, g_cls, "shutdown", "()Z");
        stopped = 0;
        if (video_jni_check(env, "shutdown lookup") == 0 && shutdown) {
            jboolean ok = (*env)->CallStaticBooleanMethod(env, g_cls, shutdown);
            stopped = video_jni_check(env, "shutdown") == 0 && ok;
        }
        video_keep_clear();
        video_stale_clear();
        if (attached) (*g_vm)->DetachCurrentThread(g_vm);
    }
    if (!stopped || g_delete_failed) return 0;
    pk_video_set_pak(NULL, NULL);
    g_stopping = g_inited = 0;
    return 1;
}

int pk_video_keep(PkVideoFrame *f)
{
    unsigned int t;

    if (f == NULL) {
        /* solta o quadro guardado */
        video_keep_clear();
        return 0;
    }
    video_frame_reset(f);
    if (!video_frame_valid()) {
        return -1;
    }
    if (g_keep_tex != 0) {
        video_keep_clear();   /* keep anterior nao foi solto: troca */
    }
    t = video_tex_detach();
    if (t == 0) {
        return -1;
    }
    g_keep_tex = t;
    g_keep_frame = g_last;
    g_keep_frame.tex = t;
    g_keep_frame.stale = 0;
    /* a textura agora e do chamador: o clipe atual fica sem quadro proprio */
    g_last.tex = 0;
    g_last.frame = -1;
    g_tex = 0;
    *f = g_keep_frame;
    return 0;
}

float pk_video_length(void)
{
    return g_duration_ms > 0 ? (float)g_duration_ms / 1000.0f : 0.0f;
}

void pk_video_pause(int on)
{
    int attached = 0;
    JNIEnv *env;

    g_paused = on != 0;
    if (!g_open) {
        return;
    }
    env = video_get_env(&attached);
    if (env != NULL && g_cls != NULL && g_m_pause != NULL) {
        (*env)->CallStaticVoidMethod(env, g_cls, g_m_pause,
                                     on ? (jboolean)JNI_TRUE : (jboolean)JNI_FALSE);
        (void)video_jni_check(env, "setPaused");
    }
    if (attached) {
        (*g_vm)->DetachCurrentThread(g_vm);
    }
}

void pk_video_set_sync(int on)
{
    /* The frame is copied to a GL_TEXTURE_2D by our own FBO pass in the same
     * context right before the engine draws it, so GL command ordering already
     * prevents tearing; glFinish is not needed. Kept for API compatibility. */
    g_sync = on != 0;
}

void pk_video_set_hold_last(int on)
{
    g_hold = on != 0;
}
