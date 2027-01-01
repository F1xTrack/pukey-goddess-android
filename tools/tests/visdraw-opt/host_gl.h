/* Host GL element-buffer model (see host_gl.c). */
#ifndef HOST_GL_H
#define HOST_GL_H

#include <stddef.h>

typedef struct {
    unsigned       id;
    unsigned char *data;
    size_t         size;
    int            alive;
    int            in_use;   /* drawn from since the last glBufferData (GPU still reads this storage) */
} HostBuf;

extern HostBuf g_hbuf[64];
extern int g_hbuf_n;
extern unsigned g_gl_gen_calls, g_gl_del_calls, g_gl_bind_calls, g_gl_data_calls, g_gl_sub_calls;
extern unsigned long long g_gl_bytes_data, g_gl_bytes_sub;
extern unsigned long long g_gl_model_copy_bytes;
extern unsigned g_gl_model_syncs;
extern int g_gl_model_on;
extern int g_gl_nocost;      /* accounting only: no allocation/copy in glBufferData/glBufferSubData (CPU timing) */
extern unsigned g_hdraws, g_gl_bad_draws;

const unsigned char *host_gl_data(unsigned id, size_t *size);
void host_gl_draw(unsigned ibo, size_t off_bytes, size_t n_bytes);
void host_gl_reset_counts(void);

#endif /* HOST_GL_H */
