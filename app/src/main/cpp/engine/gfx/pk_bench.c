/* Android ARM64 port of upstream src/gfx/pk_bench.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * Vita-only debug benchmark: compatibility stub with the exact upstream signatures. */
#include "pk_bench.h"

#include <string.h>

PkBench g_bench;
const char *g_bench_report;

void pk_bench_start(void)
{
    memset(&g_bench, 0, sizeof(g_bench));
}

void pk_bench_mark(int stage)
{
    (void)stage;
}

int pk_bench_view(void)
{
    return 0;
}

int pk_bench_frame(uint32_t cpu, uint32_t gpu, uint32_t ui, int draws, int tris)
{
    (void)cpu;
    (void)gpu;
    (void)ui;
    (void)draws;
    (void)tris;
    return 0;
}