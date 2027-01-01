/* Host test for engine/gfx/pk_video.c: pk_video_keep() / stale clip-switch state machine.
 *
 * The real file is compiled unchanged against a fake <jni.h> (fake_include/jni.h) and a
 * small fake of com.nativeruntimetest.AndroidVideoPlayer that models the GL texture
 * ownership: open() creates a texture, close() deletes it unless detachTexture() handed it
 * to the engine, deleteTexture() frees an engine-owned texture. Live texture bookkeeping
 * proves there are no leaks.
 */
#include <jni.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pk_video.h"

/* ------------------------------------------------------------- fake JNI */
static const struct JNINativeInterface g_env_iface;
static const struct JNIInvokeInterface g_vm_iface;
static JavaVM g_vm_ptr;
static JNIEnv g_env_ptr;

/* Real JNI (C): the JNIEnv value given to the caller is a pointer to a slot that holds the
 * JNINativeInterface* table, so (*env)->Fn(env, ...) dereferences it twice. */
static jint f_getenv(JavaVM *vm, void **penv, jint version) {
    (void)vm; (void)version;
    *penv = (void *)&g_env_ptr;
    return JNI_OK;
}
static jint f_attach(JavaVM *vm, JNIEnv **penv, void *args) {
    (void)vm; (void)args;
    *penv = (JNIEnv *)&g_env_ptr;
    return JNI_OK;
}
static jint f_detach(JavaVM *vm) { (void)vm; return JNI_OK; }

static jboolean f_exc_check(JNIEnv *env) { (void)env; return JNI_FALSE; }
static void f_exc_clear(JNIEnv *env) { (void)env; }
static jclass f_find_class(JNIEnv *env, const char *name) { (void)env; return (jclass)name; }
static jobject f_global_ref(JNIEnv *env, jobject o) { (void)env; return o; }
static void f_local_unref(JNIEnv *env, jobject o) { (void)env; (void)o; }
static void f_global_unref(JNIEnv *env, jobject o) { (void)env; (void)o; }
static jmethodID f_method(JNIEnv *env, jclass cls, const char *name, const char *sig) {
    (void)env; (void)cls; (void)sig;
    return (jmethodID)name;   /* literais estaticos: serve de id e de nome */
}

/* ------------------------------------------------------------- fake player */
#define TEX_BASE 1000
#define TEX_MAX  64

static int g_live[TEX_MAX];
static int g_next_id = TEX_BASE;
static int g_live_count, g_created, g_deleted, g_driver_freed;
static int g_open_count, g_closed_count, g_detach_calls, g_delete_calls;

static int tex_alive(unsigned id) {
    return id >= TEX_BASE && id - TEX_BASE < TEX_MAX && g_live[id - TEX_BASE];
}
static unsigned tex_new(void) {
    unsigned id = (unsigned)g_next_id++;
    if (id - TEX_BASE >= TEX_MAX) { fprintf(stderr, "fake: tex ids exhausted\n"); exit(2); }
    g_live[id - TEX_BASE] = 1;
    g_live_count++;
    g_created++;
    return id;
}
static void tex_kill(unsigned id) {
    if (!tex_alive(id)) return;
    g_live[id - TEX_BASE] = 0;
    g_live_count--;
    g_deleted++;
}

typedef struct {
    int open;
    unsigned tex; /* textura ainda presa ao jogador (0 = nenhuma/destacada) */
    int w, h, dur;
} FakePlayer;
static FakePlayer g_pl;
static int g_ctx_lost;
static int g_open_fail;
static int g_fresh_left;
static int g_eos;

static void f_close_internal(void) {
    if (!g_pl.open) return;
    if (g_pl.tex != 0) {
        if (g_ctx_lost) g_pl.tex = 0;   /* contexto morto: nada de glDelete */
        else tex_kill(g_pl.tex);
        g_pl.tex = 0;
    }
    g_pl.open = 0;
    g_closed_count++;
}

/* NewStringUTF guarda o caminho num anel de buffers estaticos. */
static char g_paths[8][64];
static int g_path_next;
static jstring f_new_string(JNIEnv *env, const char *utf) {
    (void)env;
    char *b = g_paths[g_path_next++ & 7];
    snprintf(b, 64, "%s", utf ? utf : "");
    return (jstring)b;
}

static jint f_call_int(JNIEnv *env, jclass cls, jmethodID mid, ...) {
    const char *name = (const char *)mid;
    va_list ap;
    (void)env; (void)cls;
    if (!strcmp(name, "open")) {
        const char *path;
        va_start(ap, mid);
        path = (const char *)va_arg(ap, jstring);
        (void)va_arg(ap, int);   /* loop */
        va_end(ap);
        if (g_open_fail) return 0;
        if (g_pl.open) f_close_internal();   /* Java open(): closeLocked() antes */
        g_open_count++;
        g_pl.open = 1;
        g_pl.w = strstr(path, "hd") ? 1280 : 960;
        g_pl.h = strstr(path, "hd") ? 720 : 540;
        g_pl.dur = 2000;
        g_pl.tex = tex_new();
        g_fresh_left = 0;
        g_eos = 0;
        return (jint)g_pl.tex;
    }
    if (!strcmp(name, "update")) {
        int st = 0;
        if (!g_pl.open) return 0;
        if (g_eos) {
            if (g_fresh_left > 0) g_fresh_left--;
            return 0;   /* fim do clipe (bit PLAYING = 0) */
        }
        if (g_fresh_left > 0) { g_fresh_left--; st |= 1; }
        st |= 2;
        return st;
    }
    if (!strcmp(name, "getWidth")) return g_pl.w;
    if (!strcmp(name, "getHeight")) return g_pl.h;
    if (!strcmp(name, "getDurationMs")) return g_pl.dur;
    if (!strcmp(name, "detachTexture")) {
        unsigned t;
        if (!g_pl.open || g_pl.tex == 0) return 0;
        t = g_pl.tex;
        g_pl.tex = 0;
        g_detach_calls++;
        return (jint)t;
    }
    return 0;
}
static jboolean f_call_bool(JNIEnv *env, jclass cls, jmethodID mid, ...) {
    const char *name = (const char *)mid;
    (void)env; (void)cls;
    if (!strcmp(name, "isGlContextLost")) return (jboolean)(g_ctx_lost ? JNI_TRUE : JNI_FALSE);
    return JNI_FALSE;
}
static void f_call_void(JNIEnv *env, jclass cls, jmethodID mid, ...) {
    const char *name = (const char *)mid;
    va_list ap;
    (void)env; (void)cls;
    if (!strcmp(name, "close")) {
        f_close_internal();
        return;
    }
    if (!strcmp(name, "setPaused")) return;
    if (!strcmp(name, "deleteTexture")) {
        unsigned tex;
        va_start(ap, mid);
        tex = (unsigned)va_arg(ap, jint);
        va_end(ap);
        g_delete_calls++;
        if (g_ctx_lost) return;   /* contexto morto: sem glDelete */
        tex_kill(tex);
        return;
    }
}

static const struct JNINativeInterface g_env_iface = {
    f_exc_check, f_exc_clear, f_find_class, f_global_ref, f_local_unref, f_global_unref,
    f_method, f_call_int, f_call_bool, f_call_void, f_new_string
};
static const struct JNIInvokeInterface g_vm_iface = { f_getenv, f_attach, f_detach };

/* pk_log.h */
void pk_logf(const char *fmt, ...) {
    va_list ap;
    (void)fmt;
    va_start(ap, fmt);
    va_end(ap);
}

extern jint JNI_OnLoad(JavaVM *vm, void *reserved);

/* ------------------------------------------------------------- test helpers */
static int g_fail;
#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", msg); g_fail++; } \
    else { printf("PASS: %s\n", msg); } \
} while (0)

static void fake_fresh(int n) { g_fresh_left = n; }
static void fake_eos(int on) { g_eos = on; }

static void ctx_lose(void) {
    int i;
    g_ctx_lost = 1;
    for (i = 0; i < TEX_MAX; i++) {
        if (g_live[i]) { g_live[i] = 0; g_driver_freed++; }
    }
    g_live_count = 0;
    g_pl.tex = 0;
    g_pl.open = 0;
}

/* Engine fechado de verdade: solta keep e o quadro de espera pendente. */
static void test_reset(void) {
    PkVideoFrame f;
    pk_video_keep(NULL);
    pk_video_close();
    (void)pk_video_update(&f);
    if (g_live_count != 0) {
        printf("FAIL: test_reset left %d live textures\n", g_live_count);
        g_fail++;
    }
    g_ctx_lost = 0;
    g_open_fail = 0;
    g_eos = 0;
    g_fresh_left = 0;
    g_pl.open = 0;
    g_pl.tex = 0;
    g_detach_calls = g_delete_calls = 0;
}

int main(void) {
    PkVideoFrame f, s, k;
    int playing;
    unsigned tA, kept;

    g_vm_ptr = &g_vm_iface;
    g_env_ptr = &g_env_iface;
    if (JNI_OnLoad(&g_vm_ptr, NULL) != JNI_VERSION_1_6) {
        printf("FAIL: JNI_OnLoad\n");
        return 1;
    }

    /* ---------------------------------------------------------------- 1
     * pk_video_keep(&f) antes do close (Fam atras do video da carta):
     * a textura do ultimo quadro valido passa para o chamador e sobrevive
     * ao close do clipe antigo e por todo o clipe novo, ate keep(NULL). */
    test_reset();
    CHECK(pk_video_open("famA.mp4", 1) == 0, "keep: open famA");
    fake_fresh(2);
    playing = pk_video_update(&f);
    CHECK(playing == 1 && f.tex == g_pl.tex && f.frame == 0 && !f.stale, "keep: 1o quadro real da Fam");
    tA = f.tex;
    playing = pk_video_update(&f);
    CHECK(playing == 1 && f.tex == tA && f.frame == 1 && !f.stale, "keep: 2o quadro real da Fam");
    k.tex = 777;
    CHECK(pk_video_keep(&k) == 0, "keep: guarda o quadro atual");
    CHECK(k.tex == tA && k.w == 960 && k.h == 540 && k.u1 == 1.0f && k.v1 == 1.0f &&
          k.frame == 1 && k.stale == 0, "keep: *f recebe tex/w/h/u1/v1/frame do ultimo quadro valido");
    CHECK(g_pl.tex == 0, "keep: textura destacada do AndroidVideoPlayer");
    CHECK(tex_alive(tA), "keep: textura guardada continua viva");
    kept = k.tex;

    pk_video_close();
    CHECK(g_pl.open == 0 && g_pl.tex == 0, "keep: close fecha o decodificador antigo");
    CHECK(tex_alive(kept), "keep: textura guardada NAO e apagada pelo close");

    CHECK(pk_video_open("skill_hd.mp4", 0) == 0, "keep: abre o clipe da carta");
    CHECK(g_pl.tex != 0 && g_pl.tex != kept, "keep: clipe novo tem textura propria");
    fake_fresh(1);
    playing = pk_video_update(&f);
    CHECK(playing == 1 && f.tex == g_pl.tex && f.frame == 0 && f.stale == 0, "keep: 1o quadro real do clipe novo");
    CHECK(tex_alive(kept), "keep: quadro da Fam continua vivo durante o clipe da carta");
    fake_fresh(1);
    playing = pk_video_update(&f);
    CHECK(playing == 1 && f.tex == g_pl.tex && f.frame == 1, "keep: quadros seguintes do clipe novo");
    CHECK(tex_alive(kept), "keep: quadro da Fam continua vivo ate keep(NULL)");

    CHECK(pk_video_keep(NULL) == 0, "keep: keep(NULL) solta");
    CHECK(!tex_alive(kept), "keep: textura guardada apagada por keep(NULL)");

    /* keep sem quadro decodificado: -1 e *f zerado (nao inventa textura) */
    test_reset();
    CHECK(pk_video_open("famB.mp4", 1) == 0, "keep: open sem frame");
    k.tex = 555; k.frame = 9;
    CHECK(pk_video_keep(&k) == -1, "keep: sem quadro valido devolve -1");
    CHECK(k.tex == 0 && k.frame == -1 && k.stale == 0, "keep: falha zera *f");
    CHECK(g_detach_calls == 0, "keep: falha nao destaca textura");
    test_reset();

    /* ---------------------------------------------------------------- 2
     * Troca de clipe Fam -> Fam sem keep explicito: ultimo quadro do clipe
     * fechado volta em pk_video_update() com stale=1 e os mesmos w/h/u1/v1
     * ate o 1o quadro real do clipe novo; ai a textura velha e apagada. */
    test_reset();
    CHECK(pk_video_open("famA.mp4", 1) == 0, "stale: open famA");
    fake_fresh(2);
    pk_video_update(&f);
    pk_video_update(&f);
    tA = f.tex;
    CHECK(f.frame == 1 && f.stale == 0, "stale: famA no quadro 1");
    pk_video_close();
    CHECK(tex_alive(tA), "stale: ultimo quadro do clipe fechado fica como espera");
    CHECK(g_live_count == 1, "stale: so uma textura viva na troca");
    CHECK(pk_video_open("famB.mp4", 1) == 0, "stale: abre famB");
    playing = pk_video_update(&s);
    CHECK(playing == 1 && s.stale == 1 && s.tex == tA && s.frame == 1 &&
          s.w == 960 && s.h == 540 && s.u1 == 1.0f && s.v1 == 1.0f,
          "stale: update devolve o quadro anterior (stale=1, w/h/u1/v1 antigos)");
    CHECK(tex_alive(tA), "stale: textura antiga viva antes do 1o quadro novo");
    playing = pk_video_update(&s);
    CHECK(playing == 1 && s.stale == 1 && s.tex == tA, "stale: continua igual enquanto o clipe novo nao decodifica");
    fake_fresh(1);
    playing = pk_video_update(&s);
    CHECK(playing == 1 && s.stale == 0 && s.tex == g_pl.tex && s.frame == 0, "stale: 1o quadro real do clipe novo substitui");
    CHECK(!tex_alive(tA), "stale: textura antiga apagada depois do 1o quadro real");
    CHECK(g_live_count == 1, "stale: so a textura do clipe atual fica viva");
    fake_fresh(1);
    playing = pk_video_update(&s);
    CHECK(playing == 1 && s.stale == 0 && s.frame == 1, "stale: quadros seguintes normais");

    /* ---------------------------------------------------------------- 3
     * Fechar de verdade sem keep (menu/shutdown): o pending e solto no
     * update seguinte (motor fechado) e nao sobra textura viva. */
    test_reset();
    CHECK(pk_video_open("famA.mp4", 1) == 0, "close: open famA");
    fake_fresh(1);
    pk_video_update(&f);
    tA = f.tex;
    pk_video_close();
    CHECK(g_pl.open == 0 && g_pl.tex == 0, "close: AndroidVideoPlayer fechado");
    CHECK(tex_alive(tA), "close: ultimo quadro fica so como espera pendente");
    playing = pk_video_update(&f);
    CHECK(playing == 0 && f.tex == 0 && f.frame == -1, "close: update com motor fechado devolve vazio");
    CHECK(!tex_alive(tA), "close: espera pendente apagada quando o motor segue fechado");
    CHECK(g_live_count == 0, "close: zero texturas GL vivas apos close real");

    /* clipe fechado sem nenhum quadro decodificado: nada fica pendente */
    CHECK(pk_video_open("famA.mp4", 1) == 0, "close: open sem frame");
    pk_video_close();
    playing = pk_video_update(&f);
    CHECK(playing == 0 && g_live_count == 0, "close: clipe sem quadro nao deixa textura");

    /* open que falha depois de um close: o pending tambem e solto */
    CHECK(pk_video_open("famA.mp4", 1) == 0, "openfail: open famA");
    fake_fresh(1);
    pk_video_update(&f);
    tA = f.tex;
    pk_video_close();
    g_open_fail = 1;
    CHECK(pk_video_open("famB.mp4", 1) == -1, "openfail: open falha");
    CHECK(!tex_alive(tA) && g_live_count == 0, "openfail: espera pendente apagada na falha de open");

    /* ---------------------------------------------------------------- 4
     * Fim de clipe com hold (pk_video_set_hold_last) nao vaza: o ultimo
     * quadro continua valido e o close posterior limpa tudo. */
    test_reset();
    pk_video_set_hold_last(1);
    CHECK(pk_video_open("famA.mp4", 1) == 0, "hold: open");
    fake_fresh(2);
    pk_video_update(&f);
    pk_video_update(&f);
    tA = f.tex;
    fake_eos(1);
    playing = pk_video_update(&f);   /* fim: sem PLAYING -> finished, segura o ultimo quadro */
    CHECK(playing == 0 && f.tex == tA && f.frame == 1 && !f.stale, "hold: ultimo quadro mantido no fim");
    playing = pk_video_update(&f);
    CHECK(playing == 0 && f.tex == tA && f.frame == 1 && !f.stale, "hold: continua igual ate o close");
    CHECK(tex_alive(tA), "hold: textura viva enquanto segurado");
    pk_video_close();
    (void)pk_video_update(&f);
    CHECK(g_live_count == 0, "hold: close + update liberam tudo");
    pk_video_set_hold_last(0);

    /* ---------------------------------------------------------------- 5
     * Perda do contexto GL: ids morrem com o contexto; pk_video.c nao
     * chama deleteTexture e esquece keep/stale (sem UAF/double free). */
    test_reset();
    CHECK(pk_video_open("famA.mp4", 1) == 0, "lost: open famA");
    fake_fresh(2);
    pk_video_update(&f);
    pk_video_update(&f);
    CHECK(pk_video_keep(&k) == 0, "lost: keep antes do contexto cair");
    kept = k.tex;
    CHECK(pk_video_open("famB.mp4", 1) == 0, "lost: open famB");
    fake_fresh(1);
    pk_video_update(&f);
    {
        int del_before = g_delete_calls;
        ctx_lose();
        playing = pk_video_update(&f);    /* o motor percebe o contexto perdido aqui */
        CHECK(playing == 1 && f.tex == 0 && f.stale == 0, "lost: update devolve quadro vazio sem textura");
        CHECK(g_delete_calls == del_before, "lost: nenhum deleteTexture depois do contexto morto");
        pk_video_close();                 /* fecha depois do contexto morto */
        CHECK(g_delete_calls == del_before, "lost: close tambem nao chama deleteTexture");
        CHECK(pk_video_keep(NULL) == 0, "lost: keep(NULL) apos contexto perdido e inofensivo");
        CHECK(g_delete_calls == del_before, "lost: keep(NULL) nao chama deleteTexture (keep esquecido junto)");
        CHECK(!tex_alive(kept), "lost: contexto morto levou a textura guardada junto");
    }
    test_reset();

    /* ---------------------------------------------------------------- 6
     * Shutdown: pk_video_close() e os calls de despedida do motor deixam
     * zero texturas GL vivas (o pending e solto pelo update/keep(NULL)). */
    test_reset();
    CHECK(pk_video_open("famA.mp4", 1) == 0, "shutdown: open");
    fake_fresh(2);
    pk_video_update(&f);
    pk_video_update(&f);
    tA = f.tex;
    pk_video_close();
    CHECK(g_pl.open == 0 && g_pl.tex == 0, "shutdown: decodificador/Surface fechados");
    CHECK(g_live_count <= 1 && (g_live_count == 0 || tex_alive(tA)), "shutdown: no maximo o quadro de espera fica pendente");
    CHECK(pk_video_keep(NULL) == 0, "shutdown: keep(NULL) na despedida");
    playing = pk_video_update(&f);
    CHECK(playing == 0 && f.tex == 0, "shutdown: update final nao entrega quadro");
    CHECK(g_live_count == 0, "shutdown: zero texturas GL vivas");

    /* ciclos repetidos open/close/keep sem acumular texturas */
    {
        int i, peak = 0;
        test_reset();
        for (i = 0; i < 20; i++) {
            PkVideoFrame v;
            if (pk_video_open((i & 1) ? "famA.mp4" : "famB.mp4", 1) != 0) { printf("FAIL: cycle open %d\n", i); g_fail++; break; }
            fake_fresh(2);
            pk_video_update(&v);
            pk_video_update(&v);
            if (g_live_count > peak) peak = g_live_count;
            if (i % 3 == 0) {
                if (pk_video_keep(&k) == 0) {
                    if (g_live_count > peak) peak = g_live_count;
                    if (pk_video_keep(NULL) != 0) { printf("FAIL: cycle keep(NULL)\n"); g_fail++; }
                }
            }
            pk_video_close();
            (void)pk_video_update(&v);
            if (g_live_count > peak) peak = g_live_count;
            if (g_live_count != 0) { printf("FAIL: cycle %d leaked %d textures\n", i, g_live_count); g_fail++; break; }
        }
        CHECK(peak <= 2, "cycles: nunca mais que 2 texturas vivas (atual + guardada)");
        CHECK(g_live_count == 0, "cycles: zero texturas vivas depois de 20 trocas");
    }
    test_reset();

    printf("FAILURES=%d\n", g_fail);
    return g_fail != 0 ? 1 : 0;
}
