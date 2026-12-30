/* Particulas dos scripts: ver pk_fx.h (origem dos valores). */
#include "pk_fx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float rnd(PkFx *f, float a, float b)
{
    f->rng = f->rng * 1664525u + 1013904223u;
    return a + (b - a) * (float)(f->rng >> 8) / 16777215.0f;
}

int pk_fx_spawn(PkFx *f, const char *path, const char *name, const float pos[3])
{
    if (!strstr(path, "NS_Firefly_Fam")) return 0;
    int i = 0;
    for (int k = 0; k < PK_FX_EMIT; k++) if (f->e[k].on && !strcmp(f->e[k].name, name)) { i = k; goto set; }
    while (i < PK_FX_EMIT - 1 && f->e[i].on) i++;
set:
    memset(&f->e[i], 0, sizeof(f->e[i]));
    snprintf(f->e[i].name, sizeof(f->e[i].name), "%s", name);
    memcpy(f->e[i].pos, pos, sizeof(f->e[i].pos));
    f->e[i].on = 1;
    return 1;
}

void pk_fx_stop(PkFx *f, const char *name, int now)
{
    for (int i = 0; i < PK_FX_EMIT; i++)
        if (f->e[i].on && !strcmp(f->e[i].name, name)) f->e[i].on = 0;
    if (!now) return;
    int any = 0;
    for (int i = 0; i < PK_FX_EMIT; i++) any |= f->e[i].on;
    if (!any) memset(f->p, 0, sizeof(f->p));
}

static int slot(const PkFx *f)
{
    for (int i = 0; i < PK_FX_PART; i++) if (!f->p[i].kind) return i;
    return -1;
}

static float ramp(float x, float a, float b) { return x <= a ? 0.0f : x >= b ? 1.0f : (x - a) / (b - a); }

void pk_fx_tick(PkFx *f, float dt)
{
    for (int i = 0; i < PK_FX_PART; i++) {
        if (!f->p[i].kind) continue;
        if ((f->p[i].t += dt) >= f->p[i].life) { f->p[i].kind = 0; continue; }
        if (f->p[i].kind != 1) continue;
        float *p = f->p[i].p, *v = f->p[i].v, a = f->p[i].t / f->p[i].life;
        float r = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]), k = r > 1e-3f ? 100.0f * (0.6f + 0.4f * ramp(a, 0.0f, 0.5f)) / r : 0.0f;
        float d = 1.0f / (1.0f + ramp(a, 0.5f, 0.7f) * dt), ax = -p[1] * k, ay = p[0] * k;
        v[0] = (v[0] + ax * dt) * d;
        v[1] = (v[1] + ay * dt) * d;
        v[2] *= d;
        for (int j = 0; j < 3; j++) p[j] += v[j] * dt;
        f->p[i].acc = fminf(f->p[i].acc + 7.0f * dt, 2.0f);
        while (f->p[i].acc >= 1.0f) {
            int q = slot(f);
            f->p[i].acc -= 1.0f;
            if (q < 0) break;
            f->p[q] = f->p[i];
            f->p[q].t = 0.0f;
            f->p[q].life = rnd(f, 1.0f, 3.0f);
            f->p[q].size = rnd(f, 1.0f, 3.0f);
            f->p[q].kind = 2;
        }
    }
    for (int e = 0; e < PK_FX_EMIT; e++) {
        if (!f->e[e].on) continue;
        f->e[e].acc = fminf(f->e[e].acc + 10.0f * dt, 3.0f);
        for (int i; f->e[e].acc >= 1.0f && (i = slot(f)) >= 0; f->e[e].acc -= 1.0f) {
            float z = rnd(f, -1.0f, 1.0f), a = rnd(f, 0.0f, 6.2831853f), q = sqrtf(1.0f - z * z), r = 10.0f * cbrtf(rnd(f, 0.0f, 1.0f));
            memset(&f->p[i], 0, sizeof(f->p[i]));
            f->p[i].p[0] = q * cosf(a) * r;
            f->p[i].p[1] = q * sinf(a) * r;
            f->p[i].p[2] = z * r;
            f->p[i].v[2] = 30.0f;
            f->p[i].life = rnd(f, 2.0f, 5.0f);
            f->p[i].size = rnd(f, 2.0f, 5.0f);
            f->p[i].e = (short)e;
            f->p[i].kind = 1;
        }
    }
}

int pk_fx_points(PkFx *f, PkFxPoint *out, int max)
{
    /* (10,10,55) x alfa 0,3 x exposicao da partida 1/16 = (0,19; 0,19; 1,03) linear, em cor de tela */
    static const float col[3] = { 0.46f, 0.46f, 0.88f };
    /* ShaderLUT da curva de tamanho do rastro (46 valores, 1 a cada 5) */
    static const float k_trail[10] = { 0.0f, 0.9634f, 0.7916f, 0.5671f, 0.3849f, 0.2418f, 0.1348f, 0.0609f, 0.0170f, 0.0f };
    int n = 0;
    for (int i = 0; i < PK_FX_PART && n < max; i++) {
        if (!f->p[i].kind) continue;
        float a = f->p[i].t / f->p[i].life, u = ramp(a, 0.3f, 1.0f), s, al = 1.0f;
        if (f->p[i].kind == 1) {
            s = 1.0f - u * u * (3.0f - 2.0f * u);
            al = (1.0f - ramp(a, 0.5f, 1.0f)) * rnd(f, 0.8f, 1.0f);
        } else {
            float x = a * 9.0f;
            int k = x >= 8.0f ? 8 : (int)x;
            s = k_trail[k] + (k_trail[k + 1] - k_trail[k]) * (x - (float)k);
        }
        PkFxPoint *o = &out[n++];
        for (int j = 0; j < 3; j++) o->pos[j] = f->e[f->p[i].e].pos[j] + f->p[i].p[j];
        o->size = f->p[i].size * s;
        memcpy(o->color, col, sizeof(col));
        o->color[3] = al;
    }
    return n;
}
