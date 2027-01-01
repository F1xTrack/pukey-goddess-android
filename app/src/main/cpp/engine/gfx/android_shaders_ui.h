/*
 * GLSL ES 3.00 translations of UI shaders from
 * Jenova776/pukey-goddess-vita src/gfx/pk_ui.c
 * upstream SHA 363415f6fb0090e865e8eb30593229742457296f.
 * Copyright (C) 2026 jenova. License: GPL-3.0-or-later.
 *
 * Attribute bindings match upstream glBindAttribLocation:
 * aPos=0, aUV=1, aCol=2, aW=3. uTex samples texture unit 0;
 * the burn program's uPat must be bound to texture unit 1
 * with glUniform1i (upstream TEXUNIT0/TEXUNIT1).
 * Matrices are uploaded column-major without transpose; the
 * Cg row-vector mul(v, M) becomes uProj * v in GLSL.
 */
#ifndef ANDROID_SHADERS_UI_H
#define ANDROID_SHADERS_UI_H

#define ANDROID_UI_GLSL_HEADER "#version 300 es\nprecision highp float;\n"

#define ANDROID_UI_VS ANDROID_UI_GLSL_HEADER \
    "layout(location = 0) in vec2 aPos;\n" \
    "layout(location = 1) in vec2 aUV;\n" \
    "layout(location = 2) in vec4 aCol;\n" \
    "layout(location = 3) in float aW;\n" \
    "uniform mat4 uProj;\n" \
    "out vec2 vUV;\nout vec4 vCol;\n" \
    "void main() {\n" \
    "  gl_Position = uProj * vec4(aPos, 0.0, aW);\n" \
    "  vUV = aUV;\n" \
    "  vCol = aCol;\n" \
    "}\n"

#define ANDROID_UI_FS_HEAD ANDROID_UI_GLSL_HEADER \
    "in vec2 vUV;\nin vec4 vCol;\nout vec4 fragColor;\n"

#define ANDROID_UI_FS_TEXT ANDROID_UI_FS_HEAD \
    "uniform sampler2D uTex;\n" \
    "void main() {\n" \
    "  fragColor = vec4(vCol.rgb, vCol.a * texture(uTex, vUV).r);\n" \
    "}\n"

#define ANDROID_UI_FS_IMAGE ANDROID_UI_FS_HEAD \
    "uniform sampler2D uTex;\n" \
    "void main() {\n" \
    "  fragColor = vCol * texture(uTex, vUV);\n" \
    "}\n"

#define ANDROID_UI_FS_VIDEO ANDROID_UI_FS_HEAD \
    "uniform sampler2D uTex;\n" \
    "void main() {\n" \
    "  vec4 t = texture(uTex, vUV);\n" \
    "  float m = max(t.r, t.b);\n" \
    "  float k = t.g - m;\n" \
    "  t.g = min(t.g, m + k * 0.2);\n" \
    "  fragColor = vCol * vec4(t.rgb, k <= 0.25 ? 1.0 : 0.0);\n" \
    "}\n"

#define ANDROID_UI_FS_BURN ANDROID_UI_GLSL_HEADER \
    "in vec2 vUV;\nin vec4 vCol;\nout vec4 fragColor;\n" \
    "uniform sampler2D uTex;\n" \
    "uniform sampler2D uPat;\n" \
    "float ss(float x) { return x * x * (3.0 - 2.0 * x); }\n" \
    "void main() {\n" \
    "  vec4 t = texture(uTex, vUV);\n" \
    "  vec2 pu = vec2(vCol.b > 1.0 ? 1.0 - vUV.x : vUV.x, vUV.y);\n" \
    "  vec3 p = texture(uPat, pu).rgb;\n" \
    "  float dis = vCol.r;\n" \
    "  float cut = 0.14 - dis * 1.12;\n" \
    "  float d = (min(p.g * 1.5 - 0.25, 0.98) + cut) * (1.0 + 5.0 * p.b);\n" \
    "  float w = (1.0 - 0.55 * dis) * 0.075;\n" \
    "  float ch = clamp((d - w) * 20.0, 0.0, 1.0);\n" \
    "  float he = (1.0 - ss(clamp((d - w - 0.05) * 20.0, 0.0, 1.0))) * 0.35;\n" \
    "  float q = clamp(d / w, 0.0, 1.0);\n" \
    "  float e = ss(clamp((q - 0.02) * 2.32558, 0.0, 1.0));\n" \
    "  float glo = (1.0 - q) * (1.0 - ss(clamp((dis - 0.92) * 12.5, 0.0, 1.0))) * 0.4\n" \
    "            * (0.9 + 0.1 * sin((vCol.b + vUV.x * 1.3 + vUV.y * 2.1) * 6.28318));\n" \
    "  vec3 b = t.rgb * t.rgb;\n" \
    "  vec3 hot = vec3(0.28, 0.065, 0.012);\n" \
    "  vec3 x = mix(vec3(0.02, 0.008, 0.004), mix(b, hot, he), ch);\n" \
    "  x = mix(x, vec3(0.45, 0.09, 0.02), vCol.g);\n" \
    "  vec3 fire = mix(vec3(0.95, 0.45, 0.12), vec3(0.9, 0.16, 0.015), e);\n" \
    "  x = mix(x, fire, glo);\n" \
    "  float a = clamp((min(p.r * 1.5 - 0.25, 0.98) + cut) * 60.0, 0.0, 1.0);\n" \
    "  fragColor = vec4(sqrt(x), t.a * vCol.a * a);\n" \
    "}\n"

typedef struct {
    const char *name;
    const char *vs;
    const char *fs;
} AndroidUiShader;

/* order matches g_prog[] / g_batch_mode in pk_ui.c */
static const AndroidUiShader kAndroidUiShaders[] = {
    { "ui texto",        ANDROID_UI_VS, ANDROID_UI_FS_TEXT },
    { "ui imagem",       ANDROID_UI_VS, ANDROID_UI_FS_IMAGE },
    { "ui video",        ANDROID_UI_VS, ANDROID_UI_FS_VIDEO },
    { "ui queima",       ANDROID_UI_VS, ANDROID_UI_FS_BURN },
    { "ui imagem opaca", ANDROID_UI_VS, ANDROID_UI_FS_IMAGE }
};

#define ANDROID_UI_SHADER_COUNT (sizeof(kAndroidUiShaders) / sizeof(kAndroidUiShaders[0]))

#endif /* ANDROID_SHADERS_UI_H */
