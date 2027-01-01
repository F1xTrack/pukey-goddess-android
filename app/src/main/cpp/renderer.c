/*
 * Нативный тестовый рендерер OpenGL ES 2.0 для Native Runtime Test.
 *
 * Оригинальная абстрактная сцена-смоук-тест (не является игрой):
 *  - пульсирующее "ядро" в центре;
 *  - сетка точек, которые подсвечиваются и слегка отталкиваются от точки касания;
 *  - маркер касания и расходящиеся кольца-рябь.
 *
 * Потоки:
 *  - UI-поток: renderer_on_touch() кладёт событие в очередь под мьютексом,
 *    renderer_on_pause()/renderer_on_resume() меняют флаги под тем же мьютексом;
 *  - GL-поток: renderer_on_surface_created/changed/draw_frame() разбирают очередь
 *    и владеют всем GL-состоянием и состоянием сцены.
 */

#include "renderer.h"

#include <GLES2/gl2.h>
#include <android/log.h>
#include <math.h>
#include <pthread.h>
#include <string.h>
#include <stdatomic.h>
#include <time.h>

#define LOG_TAG "NativeRuntimeTest"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

/* Коды совпадают с android.view.MotionEvent.ACTION_*. */
#define TOUCH_DOWN 0
#define TOUCH_UP 1
#define TOUCH_MOVE 2
#define TOUCH_CANCEL 3

#define MAX_EVENTS 64
#define MAX_RIPPLES 24
#define RIPPLE_LIFETIME 1.1
#define RIPPLE_EMIT_INTERVAL 0.09
#define GRID_COLS 9
#define GRID_ROWS 5
#define GRID_SIGMA 0.26f

typedef struct {
    int action;
    float x, y;
    int w, h;
} TouchEvent;

typedef struct {
    float x, y;
    double born;
    int active;
} Ripple;

typedef struct {
    float x, y;
    double last_emit;
    int down;
    int active;
    float level; /* 0..1, плавное появление/затухание маркера */
} TouchState;

typedef struct {
    /* --- разделяемое между UI- и GL-потоком (под g_lock) --- */
    TouchEvent queue[MAX_EVENTS];
    int q_head;
    int q_tail;
    int q_count;
    int paused;
    int reset_requested;

    /* --- принадлежит только GL-потоку --- */
    int gl_ready;
    GLuint program;
    GLuint vbo;
    GLint a_pos;
    GLint u_center;
    GLint u_half;
    GLint u_color;
    GLint u_mode;
    GLint u_ring_radius;
    GLint u_ring_width;
    int width;
    int height;
    double start_time;
    double last_frame;
    TouchState touch;
    Ripple ripples[MAX_RIPPLES];
} RendererState;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static RendererState g;

/* ------------------------------------------------------------------ */
/* Вспомогательное                                                     */
/* ------------------------------------------------------------------ */

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float lerpf(float a, float b, float k) {
    return a + (b - a) * k;
}

/* ------------------------------------------------------------------ */
/* Шейдеры                                                             */
/* ------------------------------------------------------------------ */

static const char *kVertexShader =
    "attribute vec2 aPos;\n"
    "uniform vec2 uCenter;\n"
    "uniform vec2 uHalf;\n"
    "varying vec2 vLocal;\n"
    "void main() {\n"
    "    vLocal = aPos;\n"
    "    gl_Position = vec4(uCenter + aPos * uHalf, 0.0, 1.0);\n"
    "}\n";

/*
 * uMode < 0.5  — залитый диск с мягким краем;
 * uMode >= 0.5 — кольцо: |d - uRingRadius| < uRingWidth (в долях половины квада).
 */
static const char *kFragmentShader =
    "precision mediump float;\n"
    "varying vec2 vLocal;\n"
    "uniform vec4 uColor;\n"
    "uniform float uMode;\n"
    "uniform float uRingRadius;\n"
    "uniform float uRingWidth;\n"
    "void main() {\n"
    "    float d = length(vLocal);\n"
    "    float a;\n"
    "    if (uMode < 0.5) {\n"
    "        a = 1.0 - smoothstep(0.80, 1.0, d);\n"
    "    } else {\n"
    "        a = 1.0 - smoothstep(uRingWidth * 0.5, uRingWidth, abs(d - uRingRadius));\n"
    "    }\n"
    "    if (a <= 0.001) {\n"
    "        discard;\n"
    "    }\n"
    "    gl_FragColor = vec4(uColor.rgb, uColor.a * a);\n"
    "}\n";

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint shader = glCreateShader(type);
    if (shader == 0) {
        LOGE("glCreateShader failed (type=0x%x)", (unsigned)type);
        return 0;
    }
    glShaderSource(shader, 1, &src, NULL);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        char log[512];
        glGetShaderInfoLog(shader, sizeof(log), NULL, log);
        LOGE("shader compile failed (type=0x%x): %s", (unsigned)type, log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static void release_gl_objects(void) {
    if (g.program != 0) {
        glDeleteProgram(g.program);
        g.program = 0;
    }
    if (g.vbo != 0) {
        glDeleteBuffers(1, &g.vbo);
        g.vbo = 0;
    }
    g.gl_ready = 0;
}

static int init_gl(void) {
    g.program = 0;
    g.vbo = 0;
    g.gl_ready = 0;

    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVertexShader);
    if (vs == 0) return 0;
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFragmentShader);
    if (fs == 0) {
        glDeleteShader(vs);
        return 0;
    }

    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        char log[512];
        glGetProgramInfoLog(program, sizeof(log), NULL, log);
        LOGE("program link failed: %s", log);
        glDeleteProgram(program);
        return 0;
    }
    g.program = program;

    g.a_pos = glGetAttribLocation(g.program, "aPos");
    g.u_center = glGetUniformLocation(g.program, "uCenter");
    g.u_half = glGetUniformLocation(g.program, "uHalf");
    g.u_color = glGetUniformLocation(g.program, "uColor");
    g.u_mode = glGetUniformLocation(g.program, "uMode");
    g.u_ring_radius = glGetUniformLocation(g.program, "uRingRadius");
    g.u_ring_width = glGetUniformLocation(g.program, "uRingWidth");
    if (g.a_pos < 0 || g.u_center < 0 || g.u_half < 0 || g.u_color < 0
            || g.u_mode < 0 || g.u_ring_radius < 0 || g.u_ring_width < 0) {
        LOGE("shader location lookup failed (aPos=%d)", g.a_pos);
        release_gl_objects();
        return 0;
    }

    static const GLfloat kQuad[] = {
        -1.0f, -1.0f,
         1.0f, -1.0f,
        -1.0f,  1.0f,
         1.0f,  1.0f,
    };
    glGenBuffers(1, &g.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        LOGE("GL error after init: 0x%x", (unsigned)err);
    }

    g.gl_ready = 1;
    LOGI("GL initialized (program=%u vbo=%u)", (unsigned)g.program, (unsigned)g.vbo);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Отрисовка                                                           */
/* ------------------------------------------------------------------ */

/* Мировые координаты: y в [-1, 1], x в [-aspect, aspect], aspect = w/h. */
static float world_aspect(void) {
    if (g.width <= 0 || g.height <= 0) return 1.0f;
    return (float)g.width / (float)g.height;
}

static void draw_shape(float wx, float wy, float world_radius,
                       float r, float gr, float b, float a,
                       int ring, float ring_radius, float ring_width) {
    if (world_radius <= 0.0f || a <= 0.002f) return;
    float aspect = world_aspect();
    float cx = wx / aspect;
    float half_x = world_radius / aspect;
    float half_y = world_radius;

    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    glEnableVertexAttribArray((GLuint)g.a_pos);
    glVertexAttribPointer((GLuint)g.a_pos, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);

    glUniform2f(g.u_center, cx, wy);
    glUniform2f(g.u_half, half_x, half_y);
    glUniform4f(g.u_color, r, gr, b, a);
    glUniform1f(g.u_mode, ring ? 1.0f : 0.0f);
    glUniform1f(g.u_ring_radius, ring_radius);
    glUniform1f(g.u_ring_width, ring_width);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void draw_scene(double t, float dt) {
    float aspect = world_aspect();
    glViewport(0, 0, g.width, g.height);
    glClearColor(0.051f, 0.067f, 0.090f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(g.program);

    /* 1. Пульсирующее кольцо-ядро в центре. */
    float pulse = sinf((float)t * 1.4f);
    float ring_outer = 0.38f + 0.035f * pulse;
    draw_shape(0.0f, 0.0f, ring_outer, 0.31f, 0.76f, 0.97f, 0.55f, 1, 0.72f, 0.26f);
    float core_radius = 0.085f + 0.012f * sinf((float)t * 2.0f);
    draw_shape(0.0f, 0.0f, core_radius, 0.62f, 0.87f, 1.0f, 0.85f, 0, 0.0f, 0.0f);

    /* 2. Сетка узлов, реагирующая на касание. */
    float spread_x = aspect * 0.82f;
    if (spread_x > 1.75f) spread_x = 1.75f;
    const float spread_y = 0.34f;
    float lvl = g.touch.level;
    for (int j = 0; j < GRID_ROWS; ++j) {
        float gy = -spread_y + (2.0f * spread_y) * ((float)j / (float)(GRID_ROWS - 1));
        for (int i = 0; i < GRID_COLS; ++i) {
            float gx = -spread_x + (2.0f * spread_x) * ((float)i / (float)(GRID_COLS - 1));
            float nx = gx, ny = gy;
            float infl = 0.0f;
            if (g.touch.active && lvl > 0.001f) {
                float dx = gx - g.touch.x;
                float dy = gy - g.touch.y;
                float d2 = dx * dx + dy * dy;
                infl = lvl * expf(-d2 / (2.0f * GRID_SIGMA * GRID_SIGMA));
                float d = sqrtf(d2);
                if (d > 0.0001f) {
                    float push = infl * 0.07f / d;
                    nx += dx * push;
                    ny += dy * push;
                }
            }
            float radius = 0.032f * (1.0f + 1.9f * infl);
            float cr = lerpf(0.36f, 1.00f, infl);
            float cg = lerpf(0.47f, 0.74f, infl);
            float cb = lerpf(0.62f, 0.32f, infl);
            float ca = lerpf(0.55f, 0.95f, infl);
            draw_shape(nx, ny, radius, cr, cg, cb, ca, 0, 0.0f, 0.0f);
        }
    }

    /* 3. Расходящиеся кольца-рябь от касаний. */
    for (int i = 0; i < MAX_RIPPLES; ++i) {
        Ripple *rp = &g.ripples[i];
        if (!rp->active) continue;
        double age = t - rp->born;
        if (age < 0.0 || age >= RIPPLE_LIFETIME) {
            rp->active = 0;
            continue;
        }
        float k = (float)(age / RIPPLE_LIFETIME);
        float outer = 0.10f + 0.55f * k;
        float alpha = 0.85f * (1.0f - k) * (1.0f - k);
        draw_shape(rp->x, rp->y, outer, 0.66f, 0.90f, 1.0f, alpha, 1, 0.74f, 0.24f);
    }

    /* 4. Маркер касания. */
    if (g.touch.active && lvl > 0.01f) {
        draw_shape(g.touch.x, g.touch.y, 0.10f, 1.0f, 0.92f, 0.75f, 0.75f * lvl, 1, 0.80f, 0.25f);
        draw_shape(g.touch.x, g.touch.y, 0.048f, 1.0f, 0.72f, 0.30f, 0.95f * lvl, 0, 0.0f, 0.0f);
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisableVertexAttribArray((GLuint)g.a_pos);
    (void)dt;
}

/* ------------------------------------------------------------------ */
/* Обработка очереди событий (выполняется в GL-потоке)                 */
/* ------------------------------------------------------------------ */

static void spawn_ripple(float x, float y, double t) {
    int slot = -1;
    double oldest = 0.0;
    for (int i = 0; i < MAX_RIPPLES; ++i) {
        if (!g.ripples[i].active) {
            slot = i;
            break;
        }
        if (slot < 0 || g.ripples[i].born < oldest) {
            slot = i;
            oldest = g.ripples[i].born;
        }
    }
    if (slot < 0) return;
    g.ripples[slot].x = x;
    g.ripples[slot].y = y;
    g.ripples[slot].born = t;
    g.ripples[slot].active = 1;
}

static void reset_interaction(void) {
    g.touch.down = 0;
    g.touch.active = 0;
    g.touch.level = 0.0f;
    for (int i = 0; i < MAX_RIPPLES; ++i) {
        g.ripples[i].active = 0;
    }
}

static void handle_touch_event(const TouchEvent *ev, double t) {
    if (ev->w <= 0 || ev->h <= 0) return;
    float aspect = (float)ev->w / (float)ev->h;
    /* Пиксели -> NDC -> мировые координаты (y в [-1,1], x в [-aspect,aspect]). */
    float ndc_x = (ev->x / (float)ev->w) * 2.0f - 1.0f;
    float ndc_y = 1.0f - (ev->y / (float)ev->h) * 2.0f;
    float wx = ndc_x * aspect;
    float wy = ndc_y;

    switch (ev->action) {
        case TOUCH_DOWN:
            g.touch.active = 1;
            g.touch.down = 1;
            g.touch.x = wx;
            g.touch.y = wy;
            g.touch.last_emit = t;
            spawn_ripple(wx, wy, t);
            LOGI("touch down wx=%.3f wy=%.3f", wx, wy);
            break;
        case TOUCH_MOVE:
            if (!g.touch.active) {
                g.touch.active = 1;
                g.touch.down = 1;
            }
            g.touch.x = wx;
            g.touch.y = wy;
            if (t - g.touch.last_emit >= RIPPLE_EMIT_INTERVAL) {
                spawn_ripple(wx, wy, t);
                g.touch.last_emit = t;
            }
            break;
        case TOUCH_UP:
            g.touch.x = wx;
            g.touch.y = wy;
            g.touch.down = 0;
            spawn_ripple(wx, wy, t);
            LOGI("touch up wx=%.3f wy=%.3f", wx, wy);
            break;
        case TOUCH_CANCEL:
            g.touch.down = 0;
            LOGI("touch cancel");
            break;
        default:
            break;
    }
}

static void drain_shared_state(double t) {
    TouchEvent events[MAX_EVENTS];
    int count = 0;
    int do_reset = 0;
    int paused = 0;

    pthread_mutex_lock(&g_lock);
    while (g.q_count > 0 && count < MAX_EVENTS) {
        events[count++] = g.queue[g.q_head];
        g.q_head = (g.q_head + 1) % MAX_EVENTS;
        g.q_count--;
    }
    if (g.reset_requested) {
        do_reset = 1;
        g.reset_requested = 0;
    }
    paused = g.paused;
    pthread_mutex_unlock(&g_lock);

    if (do_reset) {
        reset_interaction();
    }
    for (int i = 0; i < count; ++i) {
        handle_touch_event(&events[i], t);
    }
    (void)paused;
}

static int is_paused(void) {
    pthread_mutex_lock(&g_lock);
    int p = g.paused;
    pthread_mutex_unlock(&g_lock);
    return p;
}

/* ------------------------------------------------------------------ */
/* Публичный API                                                       */
/* ------------------------------------------------------------------ */

static int has_extension(const char *extensions, const char *name) {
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

static void log_gles_capabilities(void) {
    const char *version = (const char *)glGetString(GL_VERSION);
    const char *sl = (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION);
    const char *extensions = (const char *)glGetString(GL_EXTENSIONS);
    GLint max_texture_size = 0;
    GLint max_texture_units = 0;

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &max_texture_units);

    LOGI("GLES_CAPS: version=%s; glsl=%s; maxTex=%d; maxUnits=%d; "
         "s3tc_dxt1=%d; s3tc_dxt5=%d; etc1=%d; astc_ldr=%d",
         version != NULL ? version : "(null)",
         sl != NULL ? sl : "(null)",
         (int)max_texture_size,
         (int)max_texture_units,
         has_extension(extensions, "GL_EXT_texture_compression_s3tc") ||
             has_extension(extensions, "GL_EXT_texture_compression_dxt1"),
         has_extension(extensions, "GL_EXT_texture_compression_s3tc") ||
             has_extension(extensions, "GL_EXT_texture_compression_dxt5"),
         has_extension(extensions, "GL_OES_compressed_ETC1_RGB8_texture"),
         has_extension(extensions, "GL_KHR_texture_compression_astc_ldr"));
}

#ifndef NDEBUG
static unsigned long long gles_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000000000ULL +
           (unsigned long long)ts.tv_nsec;
}

static _Atomic int g_gles_stats_reset_pending = 0;
static _Atomic unsigned long g_gles_frame_count = 0;
static _Atomic unsigned long long g_gles_window_start_ns = 0;
static _Atomic unsigned long long g_gles_last_frame_end_ns = 0;
static _Atomic unsigned long long g_gles_max_frame_ns = 0;
#endif

void renderer_on_surface_created(void) {
    /* Контекст мог быть потерян (preserveEGLContextOnPause=false) —
       все GL-объекты создаются заново. Состояние сцены (рябь, касание) сохраняется. */
    release_gl_objects();
    init_gl();
    log_gles_capabilities();
    if (g.start_time == 0.0) {
        g.start_time = now_seconds();
    }
    g.last_frame = now_seconds();
#ifndef NDEBUG
    atomic_store(&g_gles_stats_reset_pending, 1);
#endif
    LOGI("surface created");
}

void renderer_on_surface_changed(int width, int height) {
    g.width = width;
    g.height = height;
    if (g.gl_ready) {
        glViewport(0, 0, width, height);
    }
    LOGI("surface changed %dx%d", width, height);
}

void renderer_on_draw_frame(void) {
    if (!g.gl_ready) {
        return;
    }
    if (is_paused()) {
        return;
    }
    double t = now_seconds() - g.start_time;
    float dt = (float)(now_seconds() - g.last_frame);
    g.last_frame = now_seconds();
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.05f) dt = 0.05f;

    drain_shared_state(t);

    /* Плавное появление/затухание маркера касания. */
    float target = g.touch.down ? 1.0f : 0.0f;
    float step = clampf(dt * 12.0f, 0.0f, 1.0f);
    g.touch.level += (target - g.touch.level) * step;
    if (!g.touch.down && g.touch.level < 0.01f) {
        g.touch.level = 0.0f;
        g.touch.active = 0;
    }

    draw_scene(t, dt);

#ifndef NDEBUG
    {
        unsigned long long frame_end_ns = gles_now_ns();
        if (atomic_exchange(&g_gles_stats_reset_pending, 0)) {
            atomic_store(&g_gles_frame_count, 1);
            atomic_store(&g_gles_window_start_ns, frame_end_ns);
            atomic_store(&g_gles_last_frame_end_ns, frame_end_ns);
            atomic_store(&g_gles_max_frame_ns, 0);
        } else {
            unsigned long long prev_end_ns = atomic_load(&g_gles_last_frame_end_ns);
            unsigned long long interval_ns =
                (prev_end_ns == 0ULL) ? 0ULL : (frame_end_ns - prev_end_ns);
            unsigned long frame_count = atomic_load(&g_gles_frame_count) + 1UL;
            unsigned long long window_start_ns = atomic_load(&g_gles_window_start_ns);

            atomic_store(&g_gles_frame_count, frame_count);
            atomic_store(&g_gles_last_frame_end_ns, frame_end_ns);
            if (interval_ns > atomic_load(&g_gles_max_frame_ns)) {
                atomic_store(&g_gles_max_frame_ns, interval_ns);
            }
            if (window_start_ns == 0ULL) {
                atomic_store(&g_gles_window_start_ns, frame_end_ns);
                window_start_ns = frame_end_ns;
            }

            {
                unsigned long long elapsed_ns = frame_end_ns - window_start_ns;
                if (elapsed_ns >= 5000000000ULL && frame_count > 1UL) {
                    unsigned long intervals = frame_count - 1UL;
                    unsigned long long max_frame_ns = atomic_load(&g_gles_max_frame_ns);
                    double render_fps =
                        ((double)intervals * 1000000000.0) / (double)elapsed_ns;
                    double max_frame_ms = (double)max_frame_ns / 1000000.0;

                    LOGI("GLES_STATS: frames=%lu intervals=%lu elapsed_ns=%llu "
                         "render_fps=%.3f max_frame_ms=%.3f",
                         frame_count, intervals, elapsed_ns, render_fps,
                         max_frame_ms);

                    atomic_store(&g_gles_frame_count, 1UL);
                    atomic_store(&g_gles_window_start_ns, frame_end_ns);
                    atomic_store(&g_gles_last_frame_end_ns, frame_end_ns);
                    atomic_store(&g_gles_max_frame_ns, 0ULL);
                }
            }
        }
    }
#endif
}

void renderer_on_touch(int action, float x, float y, int width, int height) {
    pthread_mutex_lock(&g_lock);
    if (!g.paused && g.q_count < MAX_EVENTS) {
        TouchEvent *ev = &g.queue[g.q_tail];
        ev->action = action;
        ev->x = x;
        ev->y = y;
        ev->w = width;
        ev->h = height;
        g.q_tail = (g.q_tail + 1) % MAX_EVENTS;
        g.q_count++;
    }
    pthread_mutex_unlock(&g_lock);
}

void renderer_on_pause(void) {
    pthread_mutex_lock(&g_lock);
    g.paused = 1;
    g.q_head = 0;
    g.q_tail = 0;
    g.q_count = 0;
    g.reset_requested = 1;
    pthread_mutex_unlock(&g_lock);
#ifndef NDEBUG
    atomic_store(&g_gles_stats_reset_pending, 1);
#endif
    LOGI("native pause");
}

void renderer_on_resume(void) {
    pthread_mutex_lock(&g_lock);
    g.paused = 0;
    pthread_mutex_unlock(&g_lock);
#ifndef NDEBUG
    atomic_store(&g_gles_stats_reset_pending, 1);
#endif
    LOGI("native resume");
}
