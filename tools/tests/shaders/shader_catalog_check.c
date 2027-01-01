#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "android_shaders_ui.h"
#include "android_shaders_world.h"

static int g_failures;

static const char *const kForbidden[] = {
    "tex2D",
    "float4",
    "float3",
    "float2",
    "mul(",
    "saturate",
    "lerp(",
    "POSITION",
    "TEXCOORD",
    "COLOR",
    "CG",
    "TEXUNIT",
    "WPOS",
    "gl_FragColor",
    "half",
    "clip(",
    "frac(",
    "ddx(",
    "ddy("
};

static void report_fail(const char *scope, size_t idx, const char *name, const char *what) {
    printf("FAIL [%s %zu] %s: %s\n", scope, idx, name, what);
    ++g_failures;
}

static void check_source(const char *scope, size_t idx, const char *name,
                         const char *stage, const char *src) {
    size_t i;
    if (!src || src[0] == '\0') {
        report_fail(scope, idx, name, stage);
        return;
    }
    if (strncmp(src, "#version 300 es\n", 16) != 0) {
        char msg[64];
        snprintf(msg, sizeof(msg), "%s must start with #version 300 es", stage);
        report_fail(scope, idx, name, msg);
    }
    for (i = 0; i < sizeof(kForbidden) / sizeof(kForbidden[0]); ++i) {
        if (strstr(src, kForbidden[i]) != NULL) {
            char msg[96];
            snprintf(msg, sizeof(msg), "%s contains Cg leftover '%s'", stage, kForbidden[i]);
            report_fail(scope, idx, name, msg);
        }
    }
    if (strstr(src, "void main()") == NULL) {
        char msg[64];
        snprintf(msg, sizeof(msg), "%s has no void main()", stage);
        report_fail(scope, idx, name, msg);
    }
}

static void check_contains(const char *scope, size_t idx, const char *name,
                           const char *stage, const char *src, const char *needle) {
    if (src == NULL || strstr(src, needle) == NULL) {
        char msg[160];
        snprintf(msg, sizeof(msg), "%s missing '%s'", stage, needle);
        report_fail(scope, idx, name, msg);
    }
}

static int dump_shader(const char *dir, const char *prefix, size_t idx,
                       const char *ext, const char *src) {
    char path[1024];
    FILE *f;
    size_t len, wrote;
    int n = snprintf(path, sizeof(path), "%s/%s_%02u.%s", dir, prefix, (unsigned)idx, ext);
    if (n < 0 || (size_t)n >= sizeof(path)) {
        return -1;
    }
    f = fopen(path, "wb");
    if (f == NULL) {
        return -1;
    }
    len = strlen(src);
    wrote = fwrite(src, 1, len, f);
    fclose(f);
    return wrote == len ? 0 : -1;
}

static int dump_all(const char *dir) {
    size_t i;
    for (i = 0; i < ANDROID_UI_SHADER_COUNT; ++i) {
        if (dump_shader(dir, "ui", i, "vert", kAndroidUiShaders[i].vs) != 0 ||
            dump_shader(dir, "ui", i, "frag", kAndroidUiShaders[i].fs) != 0) {
            printf("FAIL: cannot dump UI shader %zu to %s\n", i, dir);
            return 1;
        }
    }
    for (i = 0; i < ANDROID_WORLD_SHADER_COUNT; ++i) {
        if (dump_shader(dir, "world", i, "vert", kAndroidWorldShaders[i].vs) != 0 ||
            dump_shader(dir, "world", i, "frag", kAndroidWorldShaders[i].fs) != 0) {
            printf("FAIL: cannot dump world shader %zu to %s\n", i, dir);
            return 1;
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    static const char *const kUiAttrs[] = {
        "layout(location = 0) in vec2 aPos;",
        "layout(location = 1) in vec2 aUV;",
        "layout(location = 2) in vec4 aCol;",
        "layout(location = 3) in float aW;"
    };
    size_t i;
    size_t k;
    unsigned ui_count = (unsigned)ANDROID_UI_SHADER_COUNT;
    unsigned world_count = (unsigned)ANDROID_WORLD_SHADER_COUNT;

    if (argc == 3 && strcmp(argv[1], "--dump") == 0) {
        return dump_all(argv[2]);
    }
    if (argc != 1) {
        fprintf(stderr, "usage: %s [--dump DIR]\n", argv[0]);
        return 2;
    }

    printf("Shader catalog check: %u UI + %u world programs\n", ui_count, world_count);
    if (ui_count != 5u) {
        report_fail("ui", 0, "catalog", "expected 5 programs");
    }
    if (world_count != 12u) {
        report_fail("world", 0, "catalog", "expected 12 programs");
    }

    for (i = 0; i < ui_count; ++i) {
        const AndroidUiShader *s = &kAndroidUiShaders[i];
        if (s->name == NULL || s->name[0] == '\0') {
            report_fail("ui", i, "(null)", "empty program name");
        }
        check_source("ui", i, s->name, "vs", s->vs);
        check_source("ui", i, s->name, "fs", s->fs);
        check_contains("ui", i, s->name, "vs", s->vs, "uniform mat4 uProj;");
        check_contains("ui", i, s->name, "fs", s->fs, "out vec4 fragColor;");
        for (k = 0; k < sizeof(kUiAttrs) / sizeof(kUiAttrs[0]); ++k) {
            check_contains("ui", i, s->name, "vs", s->vs, kUiAttrs[k]);
        }
        if (i == 3) {
            check_contains("ui", i, s->name, "fs", s->fs, "uniform sampler2D uPat;");
        } else {
            check_contains("ui", i, s->name, "fs", s->fs, "uniform sampler2D uTex;");
        }
        printf("  [ui %zu] %-16s vs=%u fs=%u\n", i, s->name,
               (unsigned)strlen(s->vs), (unsigned)strlen(s->fs));
    }

    for (i = 0; i < world_count; ++i) {
        const AndroidWorldShader *s = &kAndroidWorldShaders[i];
        if (s->name == NULL || s->name[0] == '\0') {
            report_fail("world", i, "(null)", "empty program name");
        }
        check_source("world", i, s->name, "vs", s->vs);
        check_source("world", i, s->name, "fs", s->fs);
        check_contains("world", i, s->name, "vs", s->vs, "layout(location = 0) in vec3 aPos;");
        check_contains("world", i, s->name, "fs", s->fs, "out vec4 fragColor;");
        if (i >= 4 && i <= 7) {
            check_contains("world", i, s->name, "vs", s->vs, "layout(location = 1) in vec4 aCol;");
        } else {
            check_contains("world", i, s->name, "vs", s->vs, "layout(location = 1) in vec3 aNrm;");
        }
        if (i != 9) {
            check_contains("world", i, s->name, "vs", s->vs, "layout(location = 2) in vec2 aUV;");
        }
        printf("  [world %2zu] %-18s vs=%u fs=%u\n", i, s->name,
               (unsigned)strlen(s->vs), (unsigned)strlen(s->fs));
    }

    if (g_failures != 0) {
        printf("FAILED: %d problem(s)\n", g_failures);
        return 1;
    }
    printf("PASS: %u UI + %u world shader pairs OK\n", ui_count, world_count);
    return 0;
}
