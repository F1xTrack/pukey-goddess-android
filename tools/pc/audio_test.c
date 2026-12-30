/* audio_test <utoc> [som.uasset]: efeito de voz (impulso) e busca de posicao no Bink Audio (pk_ueba_seek) */
#include "pk_ueba.h"
#include "pk_voicefx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int main(int argc, char **argv)
{
    int bad = 0;
    PkVoiceFx *f = pk_voicefx_new();
    if (!f) return 1;
    enum { N = 1024 };
    static float b[N * 2], out[200 * N];
    pk_voicefx_set(f, 1, 0.0f);
    for (int k = 0; k < 200; k++) {
        memset(b, 0, sizeof(b));
        if (!k) b[0] = b[1] = 1.0f;
        pk_voicefx_run(f, b, N);
        for (int i = 0; i < N; i++) out[k * N + i] = b[2 * i];
    }
    printf("[FX] seco %.4f (0.9829)\n", (double)out[0]);
    if (fabsf(out[0] - 0.98287886f) > 1e-3f) bad++;
    float pk = 0.0f;
    int at = 0;
    for (int i = 100; i < 200 * N; i++) if (fabsf(out[i]) > pk) { pk = fabsf(out[i]); at = i; }
    printf("[FX] 1a reflexao: pico %.4f em %.1f ms (83 ms + filtro)\n", (double)pk, at / 48.0);
    if (at < 83 * 48 || at > 84 * 48) bad++;
    double e0 = 0;
    for (int w = 0; w < 8; w++) {
        double e = 0;
        for (int i = 0; i < 9600; i++) { double v = out[9600 * (w + 1) + i]; e += v * v; }
        if (!w) e0 = e;
        printf("[FX] %4d ms: %.1f dB\n", 200 * (w + 1), 10 * log10(e / e0 + 1e-30));
    }
    for (int i = 0; i < 200 * N; i++) if (!(fabsf(out[i]) < 2.0f)) { bad++; break; }
    clock_t t0 = clock();
    for (int k = 0; k < 2000; k++) { for (int i = 0; i < N * 2; i++) b[i] = (float)(rand() % 200 - 100) * 0.001f; pk_voicefx_run(f, b, N); }
    printf("[FX] %.3f ms por bloco de 21,3 ms no PC\n", (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC / 2000);
    pk_voicefx_set(f, 0, -1.0f);
    int k = 0;
    for (; k < 1000 && pk_voicefx_busy(f); k++) { memset(b, 0, sizeof(b)); pk_voicefx_run(f, b, N); }
    printf("[FX] desligou em %.2f s\n", k * N / 48000.0);
    if (k >= 1000) bad++;
    pk_voicefx_free(f);

    PkIoStore ios;
    if (argc > 1 && pk_ios_open(&ios, argv[1]) == 0) {
        const char *p = argc > 2 ? argv[2] : "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Audio/BGM/bgm070.uasset";
        PkUeba a, c;
        if (pk_ueba_open(&a, &ios, p) || pk_ueba_open(&c, &ios, p)) { printf("nao abriu %s\n", p); return 1; }
        const int ch = a.channels;
        float *all = malloc(sizeof(float) * (size_t)(a.total_samples + 9600) * (size_t)ch);
        int tot = 0, n;
        while ((n = pk_ueba_read(&a, all + (size_t)tot * (size_t)ch, 4096)) > 0 && tot + 4096 < (int)a.total_samples + 9600) tot += n;
        for (int q = 1; q < 10; q++) {
            uint32_t want = a.total_samples / 10 * (uint32_t)q;
            float *o = calloc((size_t)8192 * (size_t)ch, sizeof(float));
            int rc = pk_ueba_seek(&c, want), got = 0;
            uint32_t from = c.produced;
            while (got < 8000 && (n = pk_ueba_read(&c, o + got * ch, 8000 - got)) > 0) got += n;
            double err = 0;
            for (int i = 2400 * ch; i < got * ch; i++) { double d = fabs((double)o[i] - (double)all[(size_t)from * (size_t)ch + (size_t)i]); if (d > err) err = d; }
            printf("[SEEK] pedido %u -> %u rc %d lidos %d erro max %.6f\n", want, from, rc, got, err);
            if (rc || got < 8000 || err > 1e-4 || from + 2000 < want || from > want) bad++;
            free(o);
        }
    }
    if (argc > 1) {   /* sons da contagem guardados na memoria: iguais aos decodificados na hora */
        size_t bytes = 0;
        for (int k = 0; k < 18; k++) {
            char q[160];
            snprintf(q, sizeof(q), "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Audio/SE/Baccuhs_Number%s_%d.uasset", k < 9 ? "Up" : "Down", k % 9 + 1);
            PkPcm m;
            PkUeba a, c;
            if (pk_ueba_decode_all(&ios, q, &m) || pk_ueba_open(&a, &ios, q)) { printf("[MEM] nao abriu %s\n", q); bad++; continue; }
            pk_ueba_open_pcm(&c, &m);
            float x[1024], y[1024], err = 0.0f;
            int n, t = 0;
            while ((n = pk_ueba_read(&a, x, 512)) > 0) {
                if (pk_ueba_read(&c, y, 512) != n) { bad++; break; }
                for (int i = 0; i < n * a.channels; i++) { float d = fabsf(x[i] - y[i]); if (d > err) err = d; }
                t += n;
            }
            if (pk_ueba_read(&c, y, 512) != 0 || err > 1.0f / 32767.0f || t != (int)a.total_samples || pk_ueba_prefetch(&c) != 0) { printf("[MEM] %s: erro %.6f\n", q, (double)err); bad++; }
            bytes += (size_t)m.samples * (size_t)m.channels * 2;
            pk_ueba_close(&a);
            pk_ueba_close(&c);
            free(m.data);
        }
        printf("[MEM] 18 sons, %u KB\n", (unsigned)(bytes >> 10));
    }
    {   /* limitador: igual (so atrasado) abaixo do maximo; acima, sem passar dele e sem degrau no volume */
        static float s[2048];
        static PkLimiter lm;
        float top = 0.0f, step = 0.0f, last = 1.0f;
        int touched = 0;
        for (int k = 0; k < 120; k++) {
            for (int i = 0; i < 1024; i++) {
                const int t = k * 1024 + i;
                s[2 * i] = s[2 * i + 1] = (t < 10000 ? 0.9f : t < 20000 ? 2.6f : 0.5f) * sinf((float)t * 0.03f);
            }
            pk_limiter_run(&lm, s, 1024);
            for (int i = 0; i < 1024; i++) {
                const int t = k * 1024 + i - PK_LIM_DELAY;
                if (t < 0) { if (s[2 * i] != 0.0f) touched++; continue; }
                const float w = (t < 10000 ? 0.9f : t < 20000 ? 2.6f : 0.5f) * sinf((float)t * 0.03f);
                if (t < 10000 - PK_LIM_DELAY - 64 && s[2 * i] != w) touched++;
                if (fabsf(s[2 * i]) > top) top = fabsf(s[2 * i]);
                if (fabsf(w) > 0.1f) { const float g = s[2 * i] / w; if (fabsf(g - last) > step) step = fabsf(g - last); last = g; }
            }
        }
        printf("[LIM] mexeu abaixo do maximo %d, topo %.4f, maior mudanca de volume %.5f, ganho final %.3f\n", touched, (double)top, (double)step, (double)lm.g);
        if (touched || top > 1.0f || step > 0.04f || lm.g != 1.0f) bad++;
    }
    printf("%d falha(s)\n", bad);
    return bad != 0;
}
