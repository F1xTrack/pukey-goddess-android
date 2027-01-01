/*
 * Static checks for the GLSL ES 3.00 post-processing shader table
 * (app/src/main/cpp/engine/gfx/android_shaders_post.h).
 *
 * Built for aarch64-linux-android26 with NDK clang
 * (--target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror).
 * It can also be built and run on the host; when glslangValidator is
 * available (GLSLANG_VALIDATOR env or PATH), every vertex/fragment pair is
 * compiled and linked with it. Otherwise shader compilation on the actual
 * GPU is deferred to SM-G988B.
 */
#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "android_shaders_post.h"

#define UPSTREAM_SHA "363415f6fb0090e865e8eb30593229742457296f"

#define U_A   0x01u
#define U_B   0x02u
#define U_TEX 0x04u
#define U_T1  0x08u
#define U_T2  0x10u
#define U_T3  0x20u
#define U_T4  0x40u

static int g_failures;

static void fail(const char *prog, const char *msg)
{
    fprintf(stderr, "FAIL [%s] %s\n", prog, msg);
    g_failures++;
}

static int is_ident_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

static const char *const kExpectedNames[P_COUNT] = {
    "P_HALF", "P_DOF", "P_MASK", "P_FINE", "P_SHRINK", "P_GAUSS",
    "P_COMP", "P_DRUNK", "P_RADIAL", "P_NEGA", "P_COMP_EV", "P_COPY",
    "P_GLOW", "P_WAVE", "P_COMPW", "P_DOF12", "P_SKILL", "P_STATIC"
};

static const unsigned kExpectedUniforms[P_COUNT] = {
    U_TEX | U_A,                                      /* P_HALF */
    U_TEX | U_A,                                      /* P_DOF */
    U_TEX | U_A,                                      /* P_MASK */
    U_TEX | U_A,                                      /* P_FINE */
    U_TEX | U_A,                                      /* P_SHRINK */
    U_TEX | U_A,                                      /* P_GAUSS */
    U_TEX | U_T1 | U_T2 | U_B,                        /* P_COMP */
    U_TEX | U_T1 | U_A,                               /* P_DRUNK */
    U_TEX | U_A,                                      /* P_RADIAL */
    U_TEX | U_A,                                      /* P_NEGA */
    U_TEX | U_T1 | U_T2 | U_T3 | U_T4 | U_A | U_B,    /* P_COMP_EV */
    U_TEX,                                            /* P_COPY */
    U_TEX | U_T1 | U_T2 | U_A | U_B,                  /* P_GLOW */
    U_TEX | U_T1 | U_T2 | U_A | U_B,                  /* P_WAVE */
    U_TEX | U_T1 | U_T2 | U_T3 | U_A | U_B,           /* P_COMPW */
    U_TEX | U_A,                                      /* P_DOF12 */
    U_TEX | U_A,                                      /* P_SKILL */
    U_TEX | U_T1 | U_A                                /* P_STATIC */
};

static const char *const kForbidden[] = {
    "tex2D", "float4", "float3", "float2", "half", "mul(", "saturate",
    "POSITION", "TEXCOORD", "lerp(", "texture2D", "gl_FragColor",
    "varying", "attribute"
};

static int uniform_bit(const char *name)
{
    if (strcmp(name, "uA") == 0) return U_A;
    if (strcmp(name, "uB") == 0) return U_B;
    if (strcmp(name, "uTex") == 0) return U_TEX;
    if (strcmp(name, "uT1") == 0) return U_T1;
    if (strcmp(name, "uT2") == 0) return U_T2;
    if (strcmp(name, "uT3") == 0) return U_T3;
    if (strcmp(name, "uT4") == 0) return U_T4;
    return 0;
}

/* Parse every "uniform <type> <name>" declaration and return the bit mask. */
static unsigned scan_uniforms(const char *src, const char *prog)
{
    unsigned mask = 0;
    const char *p = src;
    while ((p = strstr(p, "uniform ")) != NULL) {
        const char *type_start;
        const char *name_start;
        size_t type_len, name_len;
        char type[16];
        char name[16];
        int bit;

        p += 8;
        while (*p == ' ') p++;
        type_start = p;
        while (is_ident_char(*p)) p++;
        type_len = (size_t)(p - type_start);
        while (*p == ' ') p++;
        name_start = p;
        while (is_ident_char(*p)) p++;
        name_len = (size_t)(p - name_start);
        if (type_len == 0 || type_len >= sizeof(type) ||
            name_len == 0 || name_len >= sizeof(name)) {
            fail(prog, "malformed uniform declaration");
            continue;
        }
        memcpy(type, type_start, type_len);
        type[type_len] = '\0';
        memcpy(name, name_start, name_len);
        name[name_len] = '\0';

        bit = uniform_bit(name);
        if (bit == 0) {
            char msg[96];
            snprintf(msg, sizeof(msg), "unexpected uniform name '%s'", name);
            fail(prog, msg);
        } else {
            int sampler = (bit & (U_TEX | U_T1 | U_T2 | U_T3 | U_T4)) != 0;
            if ((sampler && strcmp(type, "sampler2D") != 0) ||
                (!sampler && strcmp(type, "vec4") != 0)) {
                char msg[96];
                snprintf(msg, sizeof(msg), "uniform '%s' has wrong type '%s'", name, type);
                fail(prog, msg);
            }
            mask |= (unsigned)bit;
        }
    }
    return mask;
}

/* Collect identifiers following "<prefix>" (e.g. "out vec2 ") into out. */
static int collect_names(const char *src, const char *prefix, char names[][16], int max)
{
    int count = 0;
    const char *p = src;
    size_t plen = strlen(prefix);
    while ((p = strstr(p, prefix)) != NULL) {
        size_t len;
        p += plen;
        if (!is_ident_char(*p)) {
            continue;
        }
        len = 0;
        while (is_ident_char(p[len])) len++;
        if (len >= 16 || count >= max) {
            return -1;
        }
        memcpy(names[count], p, len);
        names[count][len] = '\0';
        count++;
        p += len;
    }
    return count;
}

static void check_interface(const char *prog, const char *vs, const char *fs)
{
    char vout[8][16];
    char fin[8][16];
    int nv = collect_names(vs, "out vec2 ", vout, 8);
    int nf = collect_names(fs, "in vec2 ", fin, 8);
    int i, j;

    if (nv <= 0 || nf <= 0) {
        fail(prog, "missing varying interface");
        return;
    }
    if (nv != nf) {
        fail(prog, "vertex outputs and fragment inputs differ in count");
        return;
    }
    for (i = 0; i < nv; i++) {
        int found = 0;
        for (j = 0; j < nf; j++) {
            if (strcmp(vout[i], fin[j]) == 0) {
                found = 1;
                break;
            }
        }
        if (!found) {
            char msg[96];
            snprintf(msg, sizeof(msg), "varying '%s' not declared in fragment shader", vout[i]);
            fail(prog, msg);
        }
    }
}

static void check_shader_strings(const char *prog, const char *vs, const char *fs)
{
    static const char kVersion[] = "#version 300 es\n";
    size_t i;

    if (!vs || !fs) {
        fail(prog, "null shader source");
        return;
    }
    if (vs[0] == '\0' || fs[0] == '\0') {
        fail(prog, "empty shader source");
        return;
    }
    if (strncmp(vs, kVersion, sizeof(kVersion) - 1) != 0) {
        fail(prog, "vertex shader lacks '#version 300 es' first line");
    }
    if (strncmp(fs, kVersion, sizeof(kVersion) - 1) != 0) {
        fail(prog, "fragment shader lacks '#version 300 es' first line");
    }
    if (strstr(vs, "precision highp float;") == NULL) {
        fail(prog, "vertex shader lacks precision highp float");
    }
    if (strstr(fs, "precision highp float;") == NULL) {
        fail(prog, "fragment shader lacks precision highp float");
    }
    if (strstr(vs, "layout(location = 0) in vec2 aPos;") == NULL) {
        fail(prog, "vertex shader lacks layout(location = 0) in vec2 aPos");
    }
    if (strstr(fs, "layout(location") != NULL) {
        fail(prog, "fragment shader must not declare attribute locations");
    }
    if (strstr(fs, "out vec4 fragColor;") == NULL) {
        fail(prog, "fragment shader lacks out vec4 fragColor");
    }
    if (strstr(fs, "texture(") == NULL) {
        fail(prog, "fragment shader does not use texture()");
    }
    for (i = 0; i < sizeof(kForbidden) / sizeof(kForbidden[0]); i++) {
        if (strstr(vs, kForbidden[i]) != NULL || strstr(fs, kForbidden[i]) != NULL) {
            char msg[96];
            snprintf(msg, sizeof(msg), "forbidden Cg/ES1 token found: '%s'", kForbidden[i]);
            fail(prog, msg);
        }
    }
    check_interface(prog, vs, fs);
}

static int write_text_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    size_t len = strlen(text);
    int ok;
    if (!f) {
        return 0;
    }
    ok = fwrite(text, 1, len, f) == len;
    if (fclose(f) != 0) {
        ok = 0;
    }
    return ok;
}

static void print_log_on_failure(const char *log_path)
{
    FILE *f = fopen(log_path, "rb");
    char buf[512];
    size_t n;
    if (!f) {
        return;
    }
    while ((n = fread(buf, 1, sizeof(buf) - 1, f)) > 0) {
        buf[n] = '\0';
        fputs(buf, stderr);
    }
    fclose(f);
}

static int run_glslang(const char *validator, const char *tmpdir, size_t index,
                       const AndroidPostShader *sh, int *ran)
{
    char vert_path[512];
    char frag_path[512];
    char log_path[512];
    char cmd[2048];
    int rc;

    snprintf(vert_path, sizeof(vert_path), "%s/post_%02zu.vert", tmpdir, index);
    snprintf(frag_path, sizeof(frag_path), "%s/post_%02zu.frag", tmpdir, index);
    snprintf(log_path, sizeof(log_path), "%s/post_%02zu.log", tmpdir, index);

    if (!write_text_file(vert_path, sh->vs)) {
        char msg[600];
        snprintf(msg, sizeof(msg), "cannot write %s", vert_path);
        fail(sh->name, msg);
        return 0;
    }
    if (!write_text_file(frag_path, sh->fs)) {
        char msg[600];
        snprintf(msg, sizeof(msg), "cannot write %s", frag_path);
        fail(sh->name, msg);
        remove(vert_path);
        return 0;
    }

#ifdef _WIN32
    /* cmd.exe needs an extra outer quote pair when the command starts quoted. */
    if (strpbrk(validator, " \t") != NULL) {
        snprintf(cmd, sizeof(cmd), "\"\"%s\" -l \"%s\" \"%s\" >\"%s\" 2>&1\"",
                 validator, vert_path, frag_path, log_path);
    } else {
        snprintf(cmd, sizeof(cmd), "%s -l \"%s\" \"%s\" >\"%s\" 2>&1",
                 validator, vert_path, frag_path, log_path);
    }
#else
    snprintf(cmd, sizeof(cmd), "\"%s\" -l \"%s\" \"%s\" >\"%s\" 2>&1",
             validator, vert_path, frag_path, log_path);
#endif
    rc = system(cmd);
    *ran = 1;
    if (rc != 0) {
        char msg[128];
        snprintf(msg, sizeof(msg), "glslangValidator failed (exit %d):", rc);
        fail(sh->name, msg);
        print_log_on_failure(log_path);
    }
    remove(vert_path);
    remove(frag_path);
    remove(log_path);
    return rc == 0;
}

int main(void)
{
    const char *validator = getenv("GLSLANG_VALIDATOR");
    const char *tmpdir = getenv("POST_SHADER_TMPDIR");
    size_t i;

    if (tmpdir == NULL || tmpdir[0] == '\0') {
        tmpdir = ".";
    }

    {
        size_t count = ANDROID_POST_SHADER_COUNT;
        if (count != (size_t)P_COUNT) {
            fprintf(stderr, "FAIL registry count %zu != %d\n", count, (int)P_COUNT);
            g_failures++;
        }
        printf("post shader registry (upstream SHA %s):\n", UPSTREAM_SHA);
    }

    for (i = 0; i < ANDROID_POST_SHADER_COUNT; i++) {
        const AndroidPostShader *sh = &kAndroidPostShaders[i];
        unsigned uniforms;

        if (strcmp(sh->name, kExpectedNames[i]) != 0) {
            char msg[128];
            snprintf(msg, sizeof(msg), "registry order mismatch: expected %s", kExpectedNames[i]);
            fail(sh->name, msg);
        }
        printf("  [%2zu] %-10s vs=%4zu B fs=%4zu B\n", i, sh->name,
               sh->vs ? strlen(sh->vs) : (size_t)0,
               sh->fs ? strlen(sh->fs) : (size_t)0);

        check_shader_strings(sh->name, sh->vs, sh->fs);
        if (!sh->vs || !sh->fs) {
            continue;
        }
        uniforms = scan_uniforms(sh->vs, sh->name) | scan_uniforms(sh->fs, sh->name);
        if (uniforms != kExpectedUniforms[i]) {
            char msg[128];
            snprintf(msg, sizeof(msg), "uniform set 0x%02x != expected 0x%02x",
                     uniforms, kExpectedUniforms[i]);
            fail(sh->name, msg);
        }
    }

    if (validator == NULL || validator[0] == '\0') {
#ifdef _WIN32
        if (system("glslangValidator --version >NUL 2>&1") == 0) {
            validator = "glslangValidator";
        }
#else
        if (system("glslangValidator --version >/dev/null 2>&1") == 0) {
            validator = "glslangValidator";
        }
#endif
    }

    if (validator != NULL && validator[0] != '\0') {
        int ran = 0;
        int passed = 0;
        for (i = 0; i < ANDROID_POST_SHADER_COUNT; i++) {
            if (run_glslang(validator, tmpdir, i, &kAndroidPostShaders[i], &ran)) {
                passed++;
            }
        }
        if (ran) {
            printf("glslangValidator: %d/%zu pairs compiled and linked\n",
                   passed, ANDROID_POST_SHADER_COUNT);
        }
    } else {
        printf("glslangValidator: not provided (GLSLANG_VALIDATOR unset); "
               "GPU shader compilation deferred to SM-G988B\n");
    }

    if (g_failures != 0) {
        fprintf(stderr, "post_shader_check: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("post_shader_check: %zu programs OK, 0 failures\n", ANDROID_POST_SHADER_COUNT);
    return 0;
}
