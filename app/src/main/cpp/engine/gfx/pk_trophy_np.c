/* Android ARM64 port of upstream src/gfx/pk_trophy_np.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * Local stub: Android has no PSN Trophy service; the engine's own trophies.dat (pk_trophy.c) keeps working. */
#include "pk_trophy_np.h"
#include "pk_log.h"

int pk_trophy_np_check(void)
{
    return 0;
}

void pk_trophy_np_open(void)
{
}

void pk_trophy_np_start(void)
{
    pk_logf("[TROFEU] Android: local trophies (no PSN)");
}

int pk_trophy_np_on(void)
{
    return 0;
}

void pk_trophy_np_finish(void)
{
}