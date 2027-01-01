/*
 * GLSL ES 3.00 translations of world shaders from
 * Jenova776/pukey-goddess-vita src/gfx/pk_world.c
 * upstream SHA 363415f6fb0090e865e8eb30593229742457296f.
 * Copyright (C) 2026 jenova. License: GPL-3.0-or-later.
 *
 * Attribute bindings match upstream glBindAttribLocation:
 * aPos=0, then aNrm=1,aUV=2 for programs 0..3 and 8..11,
 * or aCol=1,aUV=2 for programs 4..7. Matrices are uploaded
 * column-major without transpose; Cg mul(v, M) becomes M * v.
 * uTex samples texture unit 0.
 */
#ifndef ANDROID_SHADERS_WORLD_H
#define ANDROID_SHADERS_WORLD_H

#define ANDROID_WORLD_GLSL_HEADER "#version 300 es\nprecision highp float;\n"

#define ANDROID_WORLD_FS_ENC \
    "float enc(float z, vec4 q) { float k = 0.498 - q.x / z; return k * step(0.0216, k) + q.y; }\n"

#define ANDROID_WORLD_FS_TONE \
    "vec3 tone(vec3 c) { return clamp(c * (c * 74.868569 + 2.683206) / (c * (c * 73.18917 + 15.67437) + 1.0), 0.0, 1.0); }\n"

/* 0: opaque / translucent */
#define ANDROID_WORLD_VS ANDROID_WORLD_GLSL_HEADER \
    "layout(location = 0) in vec3 aPos;\n" \
    "layout(location = 1) in vec3 aNrm;\n" \
    "layout(location = 2) in vec2 aUV;\n" \
    "uniform mat4 uMVP;\nuniform mat4 uModel;\nuniform vec3 uLight;\n" \
    "uniform vec3 uAmb;\nuniform vec3 uDif;\nuniform vec2 uUVScale;\n" \
    "out vec2 vUV;\nout vec3 vL;\nout float vZ;\n" \
    "void main() {\n" \
    "  vec4 c = uMVP * vec4(aPos, 1.0); gl_Position = c; vZ = c.w;\n" \
    "  vec3 n = normalize((uModel * vec4(aNrm, 0.0)).xyz);\n" \
    "  float d = dot(n, uLight) * 0.5 + 0.5;\n" \
    "  vL = uAmb + uDif * (d * d);\n" \
    "  vUV = aUV * uUVScale;\n" \
    "}\n"

#define ANDROID_WORLD_FS_OPAQUE ANDROID_WORLD_GLSL_HEADER \
    "in vec2 vUV;\nin vec3 vL;\nin float vZ;\nout vec4 fragColor;\n" \
    ANDROID_WORLD_FS_ENC \
    "uniform sampler2D uTex;\nuniform vec4 uTint;\nuniform vec4 uPost;\n" \
    "void main() {\n" \
    "  fragColor = vec4(texture(uTex, vUV).rgb * uTint.rgb * vL, enc(vZ, uPost));\n" \
    "}\n"

/* 1: masked */
#define ANDROID_WORLD_FS_MASKED ANDROID_WORLD_GLSL_HEADER \
    "in vec2 vUV;\nin vec3 vL;\nin float vZ;\nout vec4 fragColor;\n" \
    ANDROID_WORLD_FS_ENC \
    "uniform sampler2D uTex;\nuniform vec4 uTint;\nuniform vec4 uPost;\n" \
    "void main() {\n" \
    "  vec4 t = texture(uTex, vUV);\n" \
    "  if (t.a < 0.33) discard;\n" \
    "  fragColor = vec4(t.rgb * uTint.rgb * vL, enc(vZ, uPost));\n" \
    "}\n"

/* 2: chroma key */
#define ANDROID_WORLD_FS_CHROMA ANDROID_WORLD_GLSL_HEADER \
    "in vec2 vUV;\nin vec3 vL;\nin float vZ;\nout vec4 fragColor;\n" \
    ANDROID_WORLD_FS_ENC \
    "uniform sampler2D uTex;\nuniform vec4 uTint;\nuniform float uUseTex;\nuniform vec4 uPost;\n" \
    "void main() {\n" \
    "  vec4 t = texture(uTex, vUV);\n" \
    "  float k = t.g - max(t.r, t.b);\n" \
    "  if (k > 0.25) discard;\n" \
    "  vec3 c = t.rgb;\n" \
    "  c.g = min(c.g, max(c.r, c.b) + k * 0.2);\n" \
    "  float l = dot(c, vec3(0.299, 0.587, 0.114));\n" \
    "  c = mix(vec3(l, l, l), c, 1.0 + uTint.a) * uTint.rgb + vL;\n" \
    "  fragColor = vec4(c, enc(vZ, uPost));\n" \
    "}\n"

/* 3: quads */
#define ANDROID_WORLD_FS_QUAD ANDROID_WORLD_GLSL_HEADER \
    "in vec2 vUV;\nin vec3 vL;\nin float vZ;\nout vec4 fragColor;\n" \
    ANDROID_WORLD_FS_ENC \
    "uniform sampler2D uTex;\nuniform vec4 uTint;\nuniform float uUseTex;\nuniform vec4 uPost;\n" \
    "void main() {\n" \
    "  vec4 t = texture(uTex, vUV) * uTint;\n" \
    "  if (t.a < uUseTex) discard;\n" \
    "  fragColor = vec4(t.rgb + vL, enc(vZ, uPost) + t.a * uPost.z);\n" \
    "}\n"

/* lit vertex shaders share the fog/exposure weight math; attributes aCol=1 */
#define ANDROID_WORLD_VS_LIT_COMMON ANDROID_WORLD_GLSL_HEADER \
    "layout(location = 0) in vec3 aPos;\n" \
    "layout(location = 1) in vec4 aCol;\n" \
    "layout(location = 2) in vec2 aUV;\n" \
    "uniform mat4 uMVP;\nuniform vec4 uZ;\nuniform vec3 uS;\n" \
    "uniform vec4 uFog;\nuniform vec4 uFogCol;\nuniform vec4 uTint;\n" \
    "out vec2 vUV;\n"

#define ANDROID_WORLD_VS_LIT_BODY \
    "  vec4 q = vec4(aPos, 1.0), c = uMVP * q; gl_Position = c; vZ = c.w; vUV = aUV;\n" \
    "  float t = dot(q, uZ), ep = exp2(t), dt = abs(t - uFog.x);\n" \
    "  float D = dt >= uFog.y ? abs(ep - uFog.w) / dt : 0.693147 * ep;\n" \
    "  vec3 r = c.xyw * uS;\n" \
    "  float A = clamp(exp2(log2(max(1.0 - D, 0.00001)) * sqrt(dot(r, r))), 0.0, 1.0);\n" \
    "  vec3 l = aCol.rgb * aCol.rgb;\n"

/* 4, 5: lit */
#define ANDROID_WORLD_VS_LIT ANDROID_WORLD_VS_LIT_COMMON \
    "out vec3 vL;\nout float vZ;\nout vec3 vF;\n" \
    "void main() {\n" \
    ANDROID_WORLD_VS_LIT_BODY \
    "  vL = l * l * (uTint.rgb * A);\n" \
    "  vF = uFogCol.rgb - uFogCol.rgb * A;\n" \
    "}\n"

/* 6, 7: cel shading (vL.a carries the shadow threshold) */
#define ANDROID_WORLD_VS_CEL ANDROID_WORLD_VS_LIT_COMMON \
    "out vec4 vL;\nout float vZ;\nout vec3 vF;\n" \
    "void main() {\n" \
    ANDROID_WORLD_VS_LIT_BODY \
    "  l = l * l;\n" \
    "  vL = vec4(uTint.rgb * A, dot(l, vec3(1360.8896, 4577.0816, 462.0288)) - 7.5);\n" \
    "  vF = uFogCol.rgb - uFogCol.rgb * A;\n" \
    "}\n"

#define ANDROID_WORLD_FS_LIT_HEADER ANDROID_WORLD_GLSL_HEADER \
    "in vec2 vUV;\n" \
    ANDROID_WORLD_FS_ENC ANDROID_WORLD_FS_TONE

#define ANDROID_WORLD_FS_LIT_OUT \
    "  vec4 t4 = texture(uTex, vUV);\n"

#define ANDROID_WORLD_FS_LIT_CUT \
    "  if (t4.a < 0.33) discard;\n"

#define ANDROID_WORLD_FS_LIT_TAIL \
    "  vec3 t = t4.rgb;\n" \
    "  vec3 a = t * (t * (t * 0.305306011 + 0.682171111) + 0.012522878);\n"

#define ANDROID_WORLD_FS_LIT_END \
    "  fragColor = vec4(tone(a * vL.rgb + vF), enc(vZ, uPost));\n" \
    "}\n"

/* 4: lit */
#define ANDROID_WORLD_FS_LIT ANDROID_WORLD_FS_LIT_HEADER \
    "in vec3 vL;\nin float vZ;\nin vec3 vF;\nout vec4 fragColor;\n" \
    "uniform sampler2D uTex;\nuniform vec4 uPost;\n" \
    "void main() {\n" \
    ANDROID_WORLD_FS_LIT_OUT \
    ANDROID_WORLD_FS_LIT_TAIL \
    ANDROID_WORLD_FS_LIT_END

/* 5: lit masked */
#define ANDROID_WORLD_FS_LIT_MASKED ANDROID_WORLD_FS_LIT_HEADER \
    "in vec3 vL;\nin float vZ;\nin vec3 vF;\nout vec4 fragColor;\n" \
    "uniform sampler2D uTex;\nuniform vec4 uPost;\n" \
    "void main() {\n" \
    ANDROID_WORLD_FS_LIT_OUT \
    ANDROID_WORLD_FS_LIT_CUT \
    ANDROID_WORLD_FS_LIT_TAIL \
    ANDROID_WORLD_FS_LIT_END

/* 6, 7: cel / cel masked */
#define ANDROID_WORLD_FS_CEL_HEADER ANDROID_WORLD_FS_LIT_HEADER \
    "in vec4 vL;\nin float vZ;\nin vec3 vF;\nout vec4 fragColor;\n" \
    "uniform sampler2D uTex;\nuniform vec3 uCelSh;\nuniform vec4 uPost;\n" \
    "void main() {\n" \
    ANDROID_WORLD_FS_LIT_OUT

#define ANDROID_WORLD_FS_CEL_SHADE \
    ANDROID_WORLD_FS_LIT_TAIL \
    "  a *= mix(uCelSh, vec3(1.0), clamp(vL.a, 0.0, 1.0));\n"

#define ANDROID_WORLD_FS_CEL ANDROID_WORLD_FS_CEL_HEADER \
    ANDROID_WORLD_FS_CEL_SHADE \
    ANDROID_WORLD_FS_LIT_END

#define ANDROID_WORLD_FS_CEL_MASKED ANDROID_WORLD_FS_CEL_HEADER \
    ANDROID_WORLD_FS_LIT_CUT \
    ANDROID_WORLD_FS_CEL_SHADE \
    ANDROID_WORLD_FS_LIT_END

/* 8: outline */
#define ANDROID_WORLD_VS_OUTLINE ANDROID_WORLD_GLSL_HEADER \
    "layout(location = 0) in vec3 aPos;\n" \
    "layout(location = 1) in vec3 aNrm;\n" \
    "layout(location = 2) in vec2 aUV;\n" \
    "uniform mat4 uMVP;\nuniform float uGrow;\n" \
    "out vec2 vUV;\nout float vZ;\n" \
    "void main() {\n" \
    "  vec4 c = uMVP * vec4(aPos + aNrm * uGrow, 1.0);\n" \
    "  gl_Position = c;\n" \
    "  vZ = c.w;\n" \
    "  vUV = aUV;\n" \
    "}\n"

#define ANDROID_WORLD_FS_OUTLINE ANDROID_WORLD_GLSL_HEADER \
    "in vec2 vUV;\nin float vZ;\nout vec4 fragColor;\n" \
    ANDROID_WORLD_FS_ENC \
    "uniform vec4 uPost;\n" \
    "void main() {\n" \
    "  fragColor = vec4(0.0, 0.0, 0.0, enc(vZ, uPost));\n" \
    "}\n"

/* 9: glow outline */
#define ANDROID_WORLD_VS_GLOW ANDROID_WORLD_GLSL_HEADER \
    "layout(location = 0) in vec3 aPos;\n" \
    "layout(location = 1) in vec3 aNrm;\n" \
    "uniform mat4 uMVP;\nuniform vec4 uLight;\nuniform vec4 uFog;\n" \
    "void main() {\n" \
    "  vec4 c = uMVP * vec4(aPos, 1.0), o = uMVP * vec4(uLight.xyz, 1.0);\n" \
    "  vec2 r = (c.xy / c.w - o.xy / max(o.w, 1.0)) / uFog.xy;\n" \
    "  vec2 n = (uMVP * vec4(aNrm, 0.0)).xy * uLight.w / uFog.xy;\n" \
    "  vec2 d = n + r * (0.15 / (length(r) + 0.001));\n" \
    "  c.xy += d * uFog.xy * (c.w / (length(d) + 0.00001));\n" \
    "  c.z = (uFog.w - uFog.z * (c.w + 2.0)) * c.w / (c.w + 2.0);\n" \
    "  gl_Position = c;\n" \
    "}\n"

#define ANDROID_WORLD_FS_GLOW ANDROID_WORLD_GLSL_HEADER \
    "uniform vec4 uTint;\nout vec4 fragColor;\n" \
    "void main() {\n" \
    "  fragColor = uTint;\n" \
    "}\n"

/* 10: board liquid */
#define ANDROID_WORLD_VS_LIQUID ANDROID_WORLD_GLSL_HEADER \
    "layout(location = 0) in vec3 aPos;\n" \
    "layout(location = 1) in vec3 aNrm;\n" \
    "layout(location = 2) in vec2 aUV;\n" \
    "uniform mat4 uMVP;\nuniform vec4 uLight;\nuniform vec4 uFog;\nuniform vec3 uCam;\n" \
    "out vec3 vH;\nout float vZ;\n" \
    "void main() {\n" \
    "  float w = sin(2.0943951 * (aPos.x + 0.37 * aPos.y) + uFog.x) * 0.6\n" \
    "          + sin(2.8693213 * (0.41 * aPos.x - aPos.y) - 0.79 * uFog.x) * 0.4;\n" \
    "  float s = clamp(uLight.x + uFog.y * (dot(aPos.xy, uLight.yz) + uLight.w * w + aUV.x * 0.06), 0.0, 40.97);\n" \
    "  float z = s * aPos.z;\n" \
    "  vec4 c = uMVP * vec4(aPos.xy, z, 1.0);\n" \
    "  gl_Position = c; vZ = c.w;\n" \
    "  float r = abs(dot(aNrm.xy, normalize(uCam.xy - aPos.xy)));\n" \
    "  vH = vec3(z, s - z, aNrm.z > 0.7 ? 2.0 : r);\n" \
    "}\n"

#define ANDROID_WORLD_FS_LIQUID ANDROID_WORLD_GLSL_HEADER \
    "in vec3 vH;\nin float vZ;\nout vec4 fragColor;\n" \
    ANDROID_WORLD_FS_ENC \
    "uniform vec4 uTint;\nuniform vec3 uCelSh;\nuniform vec4 uPost;\n" \
    "void main() {\n" \
    "  float g = 1.0 - smoothstep(5.9, 23.7, vH.x);\n" \
    "  vec3 c = mix(uTint.rgb, uCelSh, g * 0.8);\n" \
    "  float e = mix(uTint.a, 1.0, smoothstep(0.25, 0.65, vH.z)) * (1.13 - 0.13 * smoothstep(0.1, 0.2, vH.y));\n" \
    "  c *= vH.z > 1.2 ? 0.98 : e;\n" \
    "  fragColor = vec4(c, enc(vZ, uPost));\n" \
    "}\n"

/* 11: particles */
#define ANDROID_WORLD_VS_PARTICLE ANDROID_WORLD_GLSL_HEADER \
    "layout(location = 0) in vec3 aPos;\n" \
    "layout(location = 1) in vec3 aNrm;\n" \
    "layout(location = 2) in vec2 aUV;\n" \
    "uniform mat4 uMVP;\n" \
    "out vec2 vUV;\nout vec3 vL;\n" \
    "void main() {\n" \
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n" \
    "  vUV = aUV;\n" \
    "  vL = aNrm;\n" \
    "}\n"

#define ANDROID_WORLD_FS_PARTICLE ANDROID_WORLD_GLSL_HEADER \
    "in vec2 vUV;\nin vec3 vL;\nout vec4 fragColor;\n" \
    "void main() {\n" \
    "  float k = clamp(1.0 - dot(vUV, vUV), 0.0, 1.0);\n" \
    "  fragColor = vec4(vL * (k * k), 0.0);\n" \
    "}\n"

typedef struct {
    const char *name;
    const char *vs;
    const char *fs;
} AndroidWorldShader;

/* order matches fs[] / k_vs selection in init_progs() of pk_world.c */
static const AndroidWorldShader kAndroidWorldShaders[] = {
    { "world opaque",      ANDROID_WORLD_VS, ANDROID_WORLD_FS_OPAQUE },
    { "world masked",      ANDROID_WORLD_VS, ANDROID_WORLD_FS_MASKED },
    { "world chroma",      ANDROID_WORLD_VS, ANDROID_WORLD_FS_CHROMA },
    { "world quad",        ANDROID_WORLD_VS, ANDROID_WORLD_FS_QUAD },
    { "world lit",         ANDROID_WORLD_VS_LIT, ANDROID_WORLD_FS_LIT },
    { "world lit masked",  ANDROID_WORLD_VS_LIT, ANDROID_WORLD_FS_LIT_MASKED },
    { "world cel",         ANDROID_WORLD_VS_CEL, ANDROID_WORLD_FS_CEL },
    { "world cel masked",  ANDROID_WORLD_VS_CEL, ANDROID_WORLD_FS_CEL_MASKED },
    { "world outline",     ANDROID_WORLD_VS_OUTLINE, ANDROID_WORLD_FS_OUTLINE },
    { "world glow",        ANDROID_WORLD_VS_GLOW, ANDROID_WORLD_FS_GLOW },
    { "world liquid",      ANDROID_WORLD_VS_LIQUID, ANDROID_WORLD_FS_LIQUID },
    { "world particle",    ANDROID_WORLD_VS_PARTICLE, ANDROID_WORLD_FS_PARTICLE }
};

#define ANDROID_WORLD_SHADER_COUNT (sizeof(kAndroidWorldShaders) / sizeof(kAndroidWorldShaders[0]))

#endif /* ANDROID_SHADERS_WORLD_H */
