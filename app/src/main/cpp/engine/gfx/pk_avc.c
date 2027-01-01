/* Android ARM64 port of upstream src/gfx/pk_avc.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 *
 * Stage 1 stub: Vita SceAvcdec/SceKernelThreadMgr are removed. pk_avc_start()
 * reports failure without creating threads or touching VRAM; frames report
 * inactive with no buffer so callers fall back to the pk_video stub and skip
 * the clip. Stage 2 replaces this file body with Android MediaCodec. */

#include "pk_avc.h"

#include "pk_log.h"

static int g_running;

int pk_avc_start(PkAvcAlloc a, PkAvcFree f, PkAvcLog log)
{
    (void)a;
    (void)f;
    (void)log;
    g_running = 0;
    pk_logf("[AVC] Android Stage 1 stub: H.264 decoder unavailable (MediaCodec in Stage 2)");
    return -1;
}

void pk_avc_stop(void)
{
    g_running = 0;
}

int pk_avc_running(void)
{
    return g_running;
}

int pk_avc_error_is_file(void)
{
    return 0;
}

void pk_avc_play(const char *path, int loop)
{
    (void)path;
    (void)loop;
}

float pk_avc_length(void)
{
    return 0.0f;
}

int pk_avc_frame(const void **buf, int *fresh)
{
    if (buf != NULL) {
        *buf = 0;
    }
    if (fresh != NULL) {
        *fresh = 0;
    }
    return -1;
}

const void *pk_avc_keep(int on)
{
    (void)on;
    return 0;
}

unsigned pk_avc_wait_ms(void)
{
    return 0;
}

int pk_avc_index(void)
{
    return -1;
}
