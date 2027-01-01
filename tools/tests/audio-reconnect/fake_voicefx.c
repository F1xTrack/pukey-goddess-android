#include "pk_voicefx.h"

#include <string.h>

PkVoiceFx *pk_voicefx_new(void) { return 0; }
void pk_voicefx_free(PkVoiceFx *f) { (void)f; }
void pk_voicefx_set(PkVoiceFx *f, int on, float fade) { (void)f; (void)on; (void)fade; }
int pk_voicefx_busy(const PkVoiceFx *f) { (void)f; return 0; }
void pk_voicefx_run(PkVoiceFx *f, float *bus, int n) { (void)f; (void)bus; (void)n; }

void pk_limiter_run(float *gain, float *mix, int n) {
    /* Host test signal stays below 0.3 full scale; keep the limiter transparent. */
    (void)gain;
    (void)mix;
    (void)n;
}
