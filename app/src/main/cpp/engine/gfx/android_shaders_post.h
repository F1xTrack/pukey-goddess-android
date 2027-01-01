/*
 * GLSL ES 3.00 translations of all 18 post-processing programs from
 * Jenova776/pukey-goddess-vita src/gfx/pk_post.c
 * upstream SHA 363415f6fb0090e865e8eb30593229742457296f.
 * Original shader code Copyright (C) 2026 jenova. License: GPL-3.0-or-later.
 *
 * Uniform names (uA, uB, uTex, uT1..uT4), attribute location 0 ("aPos"),
 * UV arithmetic, alpha/CoC encoding, tone curve and gl_FragDepth semantics
 * are kept 1:1 with the Cg originals.
 */
#ifndef ANDROID_SHADERS_POST_H
#define ANDROID_SHADERS_POST_H

#include <stddef.h>

/* Same order as the upstream post program enum. */
enum AndroidPostProgram {
    P_HALF = 0, P_DOF, P_MASK, P_FINE, P_SHRINK, P_GAUSS, P_COMP, P_DRUNK,
    P_RADIAL, P_NEGA, P_COMP_EV, P_COPY, P_GLOW, P_WAVE, P_COMPW, P_DOF12,
    P_SKILL, P_STATIC, P_COUNT
};

#define ANDROID_POST_GLSL_HEADER "#version 300 es\nprecision highp float;\n"

#define ANDROID_POST_VS_BASE ANDROID_POST_GLSL_HEADER \
    "layout(location = 0) in vec2 aPos;\n" \
    "out vec2 vUV;\n" \
    "void main() { gl_Position = vec4(aPos, 0.0, 1.0); vUV = aPos * 0.5 + 0.5; }\n"

#define ANDROID_POST_VS4 ANDROID_POST_GLSL_HEADER \
    "layout(location = 0) in vec2 aPos;\n" \
    "uniform vec4 uA;\n" \
    "out vec2 u0;\nout vec2 u1;\nout vec2 u2;\nout vec2 u3;\n" \
    "void main() { gl_Position = vec4(aPos, 0.0, 1.0); vec2 u = aPos * 0.5 + 0.5;\n" \
    "  u0 = u - uA.xy; u1 = u + uA.xy; u2 = u + uA.xy * vec2(1.0, -1.0); u3 = u + uA.xy * vec2(-1.0, 1.0); }\n"

#define ANDROID_POST_VS_WAVE ANDROID_POST_GLSL_HEADER \
    "layout(location = 0) in vec2 aPos;\n" \
    "uniform vec4 uA;\n" \
    "out vec2 vUV;\nout vec2 vW;\n" \
    "void main() { gl_Position = vec4(aPos, 0.0, 1.0); vUV = aPos * 0.5 + 0.5; vW = vUV - vec2(0.50196 * uA.x); }\n"

#define ANDROID_POST_VS_STATIC ANDROID_POST_GLSL_HEADER \
    "layout(location = 0) in vec2 aPos;\n" \
    "uniform vec4 uA;\n" \
    "out vec2 vUV;\nout vec2 vD;\n" \
    "void main() { gl_Position = vec4(aPos, 0.0, 1.0); vUV = aPos * 0.5 + 0.5; vD = vec2(vUV.x * uA.x, vUV.y); }\n"

#define ANDROID_POST_FS_HEAD ANDROID_POST_GLSL_HEADER \
    "in vec2 vUV;\nout vec4 fragColor;\n"

#define ANDROID_POST_INV \
    "vec3 inv(vec3 y) { y = min(y, vec3(0.985)); vec3 A = 74.868569 - 73.18917 * y; vec3 B = 15.67437 * y - 2.683206;\n" \
    "  return (sqrt(B * B + 4.0 * A * y) + B) / (2.0 * A); }\n"

#define ANDROID_POST_TONE \
    "vec3 tone(vec3 c) { return clamp(c * (c * 74.868569 + 2.683206) / (c * (c * 73.18917 + 15.67437) + 1.0), vec3(0.0), vec3(1.0)); }\n"

#define ANDROID_POST_CORE \
    "vec4 core(vec4 s, vec4 h, vec4 g, float K) { float e = step(0.5, s.a), k = max(s.a - e * 0.50196, e * h.a * 0.498);\n" \
    "  vec3 c = mix(s.rgb, h.rgb, clamp(k * K - 0.5, 0.0, 1.0)); c += g.rgb - c * g.rgb; c = c * g.a / (1.0 - c * (1.0 - g.a)); return vec4(c, k); }\n"

typedef struct {
    const char *name;
    const char *vs;
    const char *fs;
} AndroidPostShader;

static const AndroidPostShader kAndroidPostShaders[] = {
    /* [P_HALF] 1/2-res resolve, stores sqrt(linear) and CoC factor in alpha */
    {
        "P_HALF",
        ANDROID_POST_VS4,
        ANDROID_POST_GLSL_HEADER ANDROID_POST_INV
        "in vec2 u0;\nin vec2 u1;\nin vec2 u2;\nin vec2 u3;\n"
        "uniform sampler2D uTex;\nout vec4 fragColor;\n"
        "void main() {\n"
        "  vec4 a = texture(uTex, u0), b = texture(uTex, u1), c = texture(uTex, u2), d = texture(uTex, u3);\n"
        "  vec4 k = vec4(a.a, b.a, c.a, d.a); k -= step(vec4(0.5), k) * 0.50196; k *= step(vec4(0.0216), k);\n"
        "  vec3 l = inv((a.rgb + b.rgb + c.rgb + d.rgb) * 0.25);\n"
        "  fragColor = vec4(sqrt(l * 0.1923077), dot(k, vec4(0.50196)));\n"
        "}\n"
    },
    /* [P_DOF] dof_source(8): Vogel spiral, 8 samples in two vec4 groups */
    {
        "P_DOF",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform vec4 uA;\n"
        "vec3 tone(vec3 c) { return clamp(c * (c * 74.868569 + 2.683206) / (c * (c * 73.18917 + 15.67437) + 1.0), vec3(0.0), vec3(1.0)); }\n"
        "void main() {\n"
        "  vec4 o = texture(uTex, vUV); if (o.a * uA.z < 0.5) { fragColor = vec4(tone(o.rgb * o.rgb * 5.2), o.a); return; }\n"
        "  vec2 R = uA.xy * o.a; float K = uA.z, Q = uA.z * o.a; vec3 sum = o.rgb * o.rgb; float wt = 1.0; vec4 a, b, c, d, w;\n"
        "  a = texture(uTex, vUV + R * vec2(0.25000, 0.00000));\n"
        "  b = texture(uTex, vUV + R * vec2(-0.31929, 0.29250));\n"
        "  c = texture(uTex, vUV + R * vec2(0.04887, -0.55688));\n"
        "  d = texture(uTex, vUV + R * vec2(0.40244, 0.52492));\n"
        "  w = clamp(vec4(a.a, b.a, c.a, d.a) * K + (1.0 - Q * vec4(0.25000, 0.43301, 0.55902, 0.66144)), vec4(0.0), vec4(1.0)) * vec4(0.96250, 0.88750, 0.81250, 0.73750);\n"
        "  sum += a.rgb * a.rgb * w.x + b.rgb * b.rgb * w.y + c.rgb * c.rgb * w.z + d.rgb * d.rgb * w.w; wt += dot(w, vec4(1.0));\n"
        "  a = texture(uTex, vUV + R * vec2(-0.73854, -0.13064));\n"
        "  b = texture(uTex, vUV + R * vec2(0.69960, -0.44503));\n"
        "  c = texture(uTex, vUV + R * vec2(-0.23400, 0.87048));\n"
        "  d = texture(uTex, vUV + R * vec2(-0.44627, -0.85927));\n"
        "  w = clamp(vec4(a.a, b.a, c.a, d.a) * K + (1.0 - Q * vec4(0.75000, 0.82916, 0.90139, 0.96825)), vec4(0.0), vec4(1.0)) * vec4(0.66250, 0.58750, 0.51250, 0.43750);\n"
        "  sum += a.rgb * a.rgb * w.x + b.rgb * b.rgb * w.y + c.rgb * c.rgb * w.z + d.rgb * d.rgb * w.w; wt += dot(w, vec4(1.0));\n"
        "  fragColor = vec4(tone(sum * (5.2 / wt)), o.a);\n"
        "}\n"
    },
    /* [P_MASK] emissive coverage at 1/4 res, 8 of 16 texels */
    {
        "P_MASK",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform vec4 uA;\n"
        "void main() {\n"
        "  vec2 a = uA.xy, b = uA.xy * 3.0; vec4 m, n;\n"
        "  m.x = texture(uTex, vUV + vec2(-b.x, -a.y)).a; m.y = texture(uTex, vUV + vec2(-a.x, b.y)).a;\n"
        "  m.z = texture(uTex, vUV + vec2(a.x, -b.y)).a; m.w = texture(uTex, vUV + vec2(b.x, a.y)).a;\n"
        "  n.x = texture(uTex, vUV + vec2(-a.x, -a.y)).a; n.y = texture(uTex, vUV + vec2(a.x, a.y)).a;\n"
        "  n.z = texture(uTex, vUV + vec2(b.x, -b.y)).a; n.w = texture(uTex, vUV + vec2(-b.x, b.y)).a;\n"
        "  float c = dot(step(vec4(0.5), m) + step(vec4(0.5), n), vec4(0.125)); fragColor = vec4(c, c, c, 1.0);\n"
        "}\n"
    },
    /* [P_FINE] 3x3 grid combining the first three UE gaussians */
    {
        "P_FINE",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform vec4 uA;\n"
        "void main() {\n"
        "  vec2 d = uA.xy; float c = texture(uTex, vUV).r * 0.68819;\n"
        "  c += (texture(uTex, vUV + vec2(d.x, 0.0)).r + texture(uTex, vUV - vec2(d.x, 0.0)).r +\n"
        "        texture(uTex, vUV + vec2(0.0, d.y)).r + texture(uTex, vUV - vec2(0.0, d.y)).r) * 0.04955;\n"
        "  c += (texture(uTex, vUV + d).r + texture(uTex, vUV - d).r + texture(uTex, vUV + vec2(d.x, -d.y)).r +\n"
        "        texture(uTex, vUV + vec2(-d.x, d.y)).r) * 0.02840;\n"
        "  fragColor = vec4(c, c, c, 1.0);\n"
        "}\n"
    },
    /* [P_SHRINK] 2x2 box shrink */
    {
        "P_SHRINK",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform vec4 uA;\n"
        "void main() {\n"
        "  float c = 0.0;\n"
        "  for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++)\n"
        "    c += texture(uTex, vUV + (vec2(float(x), float(y)) * 2.0 - 1.0) * uA.xy).r;\n"
        "  c *= 0.25; fragColor = vec4(c, c, c, 1.0);\n"
        "}\n"
    },
    /* [P_GAUSS] separable 9-tap gaussian, weights exp(-0.125 * i^2) */
    {
        "P_GAUSS",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform vec4 uA;\n"
        "void main() {\n"
        "  float c = 0.0, t = 0.0;\n"
        "  for (int i = -4; i <= 4; i++) { float w = exp(-0.125 * float(i * i)); c += texture(uTex, vUV + uA.xy * float(i)).r * w; t += w; }\n"
        "  c /= t; fragColor = vec4(c, c, c, 1.0);\n"
        "}\n"
    },
    /* [P_COMP] scene + dof + glow/vinheta core */
    {
        "P_COMP",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform sampler2D uT1;\nuniform sampler2D uT2;\nuniform vec4 uB;\n"
        ANDROID_POST_CORE
        "void main() { fragColor = core(texture(uTex, vUV), texture(uT1, vUV), texture(uT2, vUV), uB.w); }\n"
    },
    /* [P_DRUNK] M_PostProcess_Drunk, after P_COMP_EV; uA.x = 2 * WaveIntensity */
    {
        "P_DRUNK",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform sampler2D uT1;\nuniform vec4 uA;\n"
        "void main() {\n"
        "  vec4 w = texture(uT1, vUV);\n"
        "  fragColor = vec4(clamp(texture(uTex, vUV + (w.rg - 0.50196) * uA.x).rgb * (w.b * 1.5), vec3(0.0), vec3(1.0)), 1.0);\n"
        "}\n"
    },
    /* [P_RADIAL] M_PP_RadialBlur, 16 taps */
    {
        "P_RADIAL",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform vec4 uA;\n"
        "void main() {\n"
        "  vec3 c = vec3(0.0); vec2 d = (vUV - uA.xy) * uA.z;\n"
        "  for (int i = 0; i < 16; i++) c += texture(uTex, vUV - d * float(i)).rgb;\n"
        "  fragColor = vec4(c * 0.0625, texture(uTex, vUV).a);\n"
        "}\n"
    },
    /* [P_NEGA] M_PP_NegaPulse */
    {
        "P_NEGA",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform vec4 uA;\n"
        "void main() {\n"
        "  vec2 d = (vUV - 0.5) / (1.0 + max(uA.y, 0.0)), s = d * (4.0 * uA.z); vec3 c;\n"
        "  c.r = texture(uTex, clamp(0.5 + d + s, vec2(0.0), vec2(1.0))).r; c.g = texture(uTex, 0.5 + d).g; c.b = texture(uTex, clamp(0.5 + d - s, vec2(0.0), vec2(1.0))).b;\n"
        "  float t = pow(max(1.0 - dot(c, vec3(0.299, 0.587, 0.114)), 0.00001), 0.677);\n"
        "  vec3 n = mix(vec3(0.85, 0.02, 0.22), vec3(0.67568, 0.62089, 0.64144), t);\n"
        "  fragColor = vec4(mix(c, n, clamp(uA.x, 0.0, 1.0)), 1.0);\n"
        "}\n"
    },
    /* [P_COMP_EV] Event000: inverse tonemap, bloom, vignette, contrast 1.1/shadows 0.75, tonemap */
    {
        "P_COMP_EV",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform sampler2D uT1;\nuniform sampler2D uT2;\nuniform sampler2D uT3;\nuniform sampler2D uT4;\nuniform vec4 uA;\nuniform vec4 uB;\n"
        ANDROID_POST_INV
        ANDROID_POST_TONE
        "void main() {\n"
        "  vec4 s = texture(uTex, vUV);\n"
        "  float k = s.a - step(0.5, s.a) * 0.50196; k *= step(0.0216, k);\n"
        "  vec3 c = inv(mix(s.rgb, texture(uT1, vUV).rgb, clamp(k * uA.z - 0.5, 0.0, 1.0)));\n"
        "  c += uB.rgb * (texture(uT2, vUV).r * 0.6021 + texture(uT3, vUV).r * 0.066 + texture(uT4, vUV).r * 0.127);\n"
        "  vec2 p = (vUV * 2.0 - 1.0) * uA.xy; float v = 1.0 / (1.0 + dot(p, p)); c *= v * v;\n"
        "  float l = dot(c, vec3(0.272229, 0.674082, 0.053690));\n"
        "  c = pow(max(c, vec3(0.00001)) / 0.18, vec3(1.1)) * (0.18 * mix(0.75, 1.0, smoothstep(0.0, 0.09, l)));\n"
        "  fragColor = vec4(tone(c), 1.0);\n"
        "}\n"
    },
    /* [P_COPY] plain copy */
    {
        "P_COPY",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\n"
        "void main() { fragColor = texture(uTex, vUV); }\n"
    },
    /* [P_GLOW] bloom in display color + vignette in alpha, 240x136 */
    {
        "P_GLOW",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform sampler2D uT1;\nuniform sampler2D uT2;\nuniform vec4 uA;\nuniform vec4 uB;\n"
        ANDROID_POST_TONE
        "void main() {\n"
        "  vec3 b = uB.rgb * (texture(uTex, vUV).r * 0.6021 + texture(uT1, vUV).r * 0.066 + texture(uT2, vUV).r * 0.127);\n"
        "  vec2 p = (vUV * 2.0 - 1.0) * uA.xy; float w = 1.0 / (1.0 + dot(p, p)); fragColor = vec4(tone(b), pow(w, 2.4));\n"
        "}\n"
    },
    /* [P_WAVE] wave/darkness buffer at 240x136; UE vertical flip on UV */
    {
        "P_WAVE",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform sampler2D uT1;\nuniform sampler2D uT2;\nuniform vec4 uA;\nuniform vec4 uB;\n"
        "void main() {\n"
        "  vec2 u = vec2(vUV.x, 1.0 - vUV.y); vec2 n = texture(uTex, u + vec2(uA.x)).rg * 2.0 - 1.0; float m = texture(uT1, u).r;\n"
        "  vec2 d = vec2(n.x, -n.y) * mix(m, 1.0, uA.z);\n"
        "  float g = clamp(uB.y - texture(uT2, u).a, 0.0, 1.0) * uA.w * uB.z * (1.0 - m * uB.x);\n"
        "  fragColor = vec4(d * 0.5 + 0.50196, g * 0.666667, 1.0);\n"
        "}\n"
    },
    /* [P_COMPW] P_COMP + P_DRUNK in one pass; uT3 = T_WAVE, vW = vUV - 0.50196 uA.x */
    {
        "P_COMPW",
        ANDROID_POST_VS_WAVE,
        ANDROID_POST_GLSL_HEADER
        "in vec2 vUV;\nin vec2 vW;\nout vec4 fragColor;\n"
        "uniform sampler2D uTex;\nuniform sampler2D uT1;\nuniform sampler2D uT2;\nuniform sampler2D uT3;\nuniform vec4 uA;\nuniform vec4 uB;\n"
        ANDROID_POST_CORE
        "void main() {\n"
        "  vec4 w = texture(uT3, vUV); vec2 v = vW + w.rg * uA.x;\n"
        "  vec4 c = core(texture(uTex, v), texture(uT1, v), texture(uT2, vUV), uB.w);\n"
        "  fragColor = vec4(clamp(c.rgb * (w.b * 1.5), vec3(0.0), vec3(1.0)), c.a);\n"
        "}\n"
    },
    /* [P_DOF12] dof_source(12): Vogel spiral, 12 samples in three vec4 groups */
    {
        "P_DOF12",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform vec4 uA;\n"
        "vec3 tone(vec3 c) { return clamp(c * (c * 74.868569 + 2.683206) / (c * (c * 73.18917 + 15.67437) + 1.0), vec3(0.0), vec3(1.0)); }\n"
        "void main() {\n"
        "  vec4 o = texture(uTex, vUV); if (o.a * uA.z < 0.5) { fragColor = vec4(tone(o.rgb * o.rgb * 5.2), o.a); return; }\n"
        "  vec2 R = uA.xy * o.a; float K = uA.z, Q = uA.z * o.a; vec3 sum = o.rgb * o.rgb; float wt = 1.0; vec4 a, b, c, d, w;\n"
        "  a = texture(uTex, vUV + R * vec2(0.20412, 0.00000));\n"
        "  b = texture(uTex, vUV + R * vec2(-0.26070, 0.23882));\n"
        "  c = texture(uTex, vUV + R * vec2(0.03990, -0.45469));\n"
        "  d = texture(uTex, vUV + R * vec2(0.32859, 0.42859));\n"
        "  w = clamp(vec4(a.a, b.a, c.a, d.a) * K + (1.0 - Q * vec4(0.20412, 0.35355, 0.45644, 0.54006)), vec4(0.0), vec4(1.0)) * vec4(0.97500, 0.92500, 0.87500, 0.82500);\n"
        "  sum += a.rgb * a.rgb * w.x + b.rgb * b.rgb * w.y + c.rgb * c.rgb * w.z + d.rgb * d.rgb * w.w; wt += dot(w, vec4(1.0));\n"
        "  a = texture(uTex, vUV + R * vec2(-0.60301, -0.10666));\n"
        "  b = texture(uTex, vUV + R * vec2(0.57122, -0.36337));\n"
        "  c = texture(uTex, vUV + R * vec2(-0.19106, 0.71075));\n"
        "  d = texture(uTex, vUV + R * vec2(-0.36438, -0.70159));\n"
        "  w = clamp(vec4(a.a, b.a, c.a, d.a) * K + (1.0 - Q * vec4(0.61237, 0.67700, 0.73598, 0.79057)), vec4(0.0), vec4(1.0)) * vec4(0.77500, 0.72500, 0.67500, 0.62500);\n"
        "  sum += a.rgb * a.rgb * w.x + b.rgb * b.rgb * w.y + c.rgb * c.rgb * w.z + d.rgb * d.rgb * w.w; wt += dot(w, vec4(1.0));\n"
        "  a = texture(uTex, vUV + R * vec2(0.79056, 0.28871));\n"
        "  b = texture(uTex, vUV + R * vec2(-0.82244, 0.33949));\n"
        "  c = texture(uTex, vUV + R * vec2(0.39647, -0.84724));\n"
        "  d = texture(uTex, vUV + R * vec2(0.29299, 0.93407));\n"
        "  w = clamp(vec4(a.a, b.a, c.a, d.a) * K + (1.0 - Q * vec4(0.84163, 0.88976, 0.93541, 0.97895)), vec4(0.0), vec4(1.0)) * vec4(0.57500, 0.52500, 0.47500, 0.42500);\n"
        "  sum += a.rgb * a.rgb * w.x + b.rgb * b.rgb * w.y + c.rgb * c.rgb * w.z + d.rgb * d.rgb * w.w; wt += dot(w, vec4(1.0));\n"
        "  fragColor = vec4(tone(sum * (5.2 / wt)), o.a);\n"
        "}\n"
    },
    /* [P_SKILL] PP_RunSkill radial lens distortion */
    {
        "P_SKILL",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_FS_HEAD
        "uniform sampler2D uTex;\nuniform vec4 uA;\n"
        "void main() { vec2 p = vUV - 0.5; fragColor = texture(uTex, 0.5 + p * (1.0 + uA.x * dot(p, p))); }\n"
    },
    /* [P_STATIC] cached scene restore: color only; depth is copied by glBlitFramebuffer (pk_post.c) */
    {
        "P_STATIC",
        ANDROID_POST_VS_BASE,
        ANDROID_POST_GLSL_HEADER
        "in vec2 vUV;\nout vec4 fragColor;\n"
        "uniform sampler2D uTex;\n"
        "void main() { fragColor = texture(uTex, vUV); }\n"
    }
};

#define ANDROID_POST_SHADER_COUNT (sizeof(kAndroidPostShaders) / sizeof(kAndroidPostShaders[0]))

#endif /* ANDROID_SHADERS_POST_H */
