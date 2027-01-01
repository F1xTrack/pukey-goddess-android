/* Android ARM64 port of upstream src/gfx/pk_shlab.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * Vita-only shader-lab diagnostic: compatibility stub with the exact upstream signatures. */
#include "pk_shlab.h"

int pk_shlab_run(void)
{
    return 0;
}

void pk_shlab_note(unsigned shader, const char *name)
{
    (void)shader;
    (void)name;
}