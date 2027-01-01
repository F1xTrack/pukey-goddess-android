/* Android ARM64 port of upstream src/gfx/pk_msgscreen.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * No framebuffer/ctrl/display: logs the install warning and keeps the last text for the Android UI overlay. */
#include "pk_msgscreen.h"
#include "pk_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char g_last_text[2048];
static int g_last_hard;

static const char *kind_name(int kind)
{
    switch (kind) {
    case PK_INST_MISSING: return "falta";
    case PK_INST_SIZE: return "tamanho diferente";
    case PK_INST_IOERR: return "erro de leitura";
    case PK_INST_BAD: return "estragado";
    default: return "?";
    }
}

static void appendf(char *b, size_t cap, size_t *off, const char *fmt, ...)
{
    va_list ap;
    int n;

    if (*off >= cap) return;
    va_start(ap, fmt);
    n = vsnprintf(b + *off, cap - *off, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= cap - *off) *off = cap - 1;
    else *off += (size_t)n;
}

static void log_items(const PkInstall *in)
{
    for (int i = 0; i < in->n; i++) {
        const PkInstItem *t = &in->it[i];
        pk_logf("[INST] %s: %s%s (tem %lld, esperado %lld, 0x%08X)",
                t->path, kind_name(t->kind), t->hard ? ", obrigatorio" : "",
                (long long)t->have, (long long)t->want, (unsigned)t->err);
    }
}

static void keep_text(const PkInstall *in, const char *prefix)
{
    size_t off = 0;

    g_last_text[0] = '\0';
    g_last_hard = in->hard;
    appendf(g_last_text, sizeof(g_last_text), &off, "%s: %d item(s)", prefix, in->n);
    for (int i = 0; i < in->n; i++) {
        const PkInstItem *t = &in->it[i];
        appendf(g_last_text, sizeof(g_last_text), &off, "\n%s: %s%s",
                t->path, kind_name(t->kind), t->hard ? " (obrigatorio)" : "");
    }
}

const char *pk_msgscreen_last_text(void) { return g_last_text; }
int pk_msgscreen_last_hard(void) { return g_last_hard; }
void pk_msgscreen_clear(void) { g_last_text[0] = '\0'; g_last_hard = 0; }

void pk_msgscreen_release(void)
{
    /* No Vita framebuffer/memblock to release on Android. */
}

void pk_msgscreen_install(void)
{
    PkInstall in;
    const char *dir = getenv("PK_DATA_DIR");

    if (!dir || !dir[0]) dir = ".";
    pk_install_check(&in, dir, NULL);
    if (in.optional[0]) pk_logf("[INST] opcionais ausentes em conv/: %s", in.optional);
    if (in.n == 0) { pk_msgscreen_clear(); return; }

    log_items(&in);
    keep_text(&in, in.hard ? "Instalacao incompleta" : "Aviso de instalacao");
    pk_logf("[INST] %s", g_last_text);
}

void pk_msgscreen_fatal(const char *path, int group)
{
    PkInstall in;
    const char *p = path ? path : "(null)";

    memset(&in, 0, sizeof(in));
    pk_install_add(&in, p, PK_INST_BAD, 1, group ? group : PK_INST_CONV);
    log_items(&in);
    keep_text(&in, "Falha fatal");
    pk_logf("[INST] %s", g_last_text);
    pk_log_flush();

    /* Keep the process alive (and the message readable by the Android overlay) instead of exiting. */
    for (;;) {
        struct timespec ts = { 1, 0 };
        nanosleep(&ts, NULL);
    }
}