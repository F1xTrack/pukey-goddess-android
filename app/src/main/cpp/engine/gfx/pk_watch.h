/* Imported from Jenova776/pukey-goddess-vita at 363415f6fb0090e865e8eb30593229742457296f
 * (GPL-3.0-or-later). */
#ifndef PK_WATCH_H
#define PK_WATCH_H
/* Vigia de travamento (so Vita): PK_AT marca o ponto em que a thread principal esta (custo: gravar um ponteiro). Se o quadro nao andar
 * por 15 s, uma thread propria escreve "[TRAVOU]" com o ponto no log.txt. Comeca no 1o pk_watch_beat. */
#include <stdatomic.h>
extern _Atomic(const char *) g_pk_at;
#define PK_AT(s) atomic_store_explicit(&g_pk_at, (s), memory_order_relaxed)
void pk_watch_beat(void);      /* uma vez por quadro */
/* Session owner calls after the last beat. 1: stopped or never started;
 * 0: timeout/join failure, may retry stop. */
int pk_watch_stop(void);
#endif
