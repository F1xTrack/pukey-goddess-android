/* Host model of the GL element buffers used by pk_visdraw.c (counting + tiny "GPU still reads it"
 * model). Not real GL: only enough to (1) keep the uploaded indices so the test can compare them
 * with the reference algorithm, (2) count GL calls, (3) estimate the driver work the old
 * per-section glBufferSubData on an in-use IBO imposed. */
#include "host_gl.h"

#include <GLES3/gl3.h>
#include <stdlib.h>
#include <string.h>

HostBuf g_hbuf[64];
int g_hbuf_n;
unsigned g_gl_gen_calls, g_gl_del_calls, g_gl_bind_calls, g_gl_data_calls, g_gl_sub_calls;
unsigned long long g_gl_bytes_data, g_gl_bytes_sub;
unsigned long long g_gl_model_copy_bytes;   /* whole-buffer copies the driver is modelled to do */
unsigned g_gl_model_syncs;                  /* SubData on a buffer still read by a draw */
int g_gl_model_on = 1;
int g_gl_nocost;
unsigned g_hdraws, g_gl_bad_draws;
static GLuint g_bound;

static HostBuf *find(unsigned id)
{
    for (int i = 0; i < g_hbuf_n; i++) if (g_hbuf[i].id == id) return &g_hbuf[i];
    return NULL;
}

static HostBuf *slot(unsigned id)
{
    HostBuf *b = find(id);
    if (!b && g_hbuf_n < (int)(sizeof(g_hbuf) / sizeof(g_hbuf[0]))) {
        b = &g_hbuf[g_hbuf_n++];
        memset(b, 0, sizeof(*b));
        b->id = id;
    }
    return b;
}

static unsigned g_next_id = 1;

void glGenBuffers(GLsizei n, GLuint *buffers)
{
    g_gl_gen_calls++;
    for (int i = 0; i < (int)n; i++) {
        HostBuf *b = slot(g_next_id);
        if (b) { b->alive = 1; b->size = 0; b->in_use = 0; free(b->data); b->data = NULL; }
        buffers[i] = g_next_id++;
    }
}

void glDeleteBuffers(GLsizei n, const GLuint *buffers)
{
    g_gl_del_calls++;
    for (int i = 0; i < (int)n; i++) {
        HostBuf *b = find(buffers[i]);
        if (b) { free(b->data); b->data = NULL; b->size = 0; b->alive = 0; b->in_use = 0; }
    }
}

void glBindBuffer(GLenum target, GLuint buffer)
{
    (void)target;
    g_gl_bind_calls++;
    g_bound = buffer;
}

void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    (void)target; (void)usage;
    g_gl_data_calls++;
    g_gl_bytes_data += (unsigned long long)size;
    HostBuf *b = slot(g_bound);
    if (!b) return;
    if (g_gl_nocost) { b->in_use = 0; return; }   /* call accounting only: CPU timing of the gather code */
    free(b->data);
    b->data = NULL;
    b->size = 0;
    b->in_use = 0;            /* new storage: the GPU keeps reading the old one, no sync */
    b->alive = 1;
    if (size > 0) {
        b->data = (unsigned char *)calloc(1, (size_t)size);
        b->size = (size_t)size;
        if (b->data && data) memcpy(b->data, data, (size_t)size);
    }
}

void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
    (void)target;
    g_gl_sub_calls++;
    g_gl_bytes_sub += (unsigned long long)size;
    HostBuf *b = find(g_bound);
    if (!b || (!g_gl_nocost && !b->data)) return;
    if (g_gl_nocost) {   /* call accounting only */
        if (g_gl_model_on && b->in_use) {
            g_gl_model_syncs++;
            g_gl_model_copy_bytes += (unsigned long long)b->size;
        }
        return;
    }
    if ((size_t)offset + (size_t)size > b->size) return;
    if (g_gl_model_on && b->in_use) {
        g_gl_model_syncs++;
        g_gl_model_copy_bytes += (unsigned long long)b->size;   /* driver backs up/copies the whole buffer */
    }
    if (data && size > 0) memcpy(b->data + offset, data, (size_t)size);
}

const unsigned char *host_gl_data(unsigned id, size_t *size)
{
    HostBuf *b = find(id);
    if (!b) { if (size) *size = 0; return NULL; }
    if (size) *size = b->size;
    return b->data;
}

void host_gl_draw(unsigned ibo, size_t off_bytes, size_t n_bytes)
{
    HostBuf *b = find(ibo);
    if (!b || !b->data) return;
    if (off_bytes + n_bytes > b->size) { g_gl_bad_draws++; return; }
    b->in_use = 1;            /* a draw referencing this buffer is queued: GPU reads it */
    g_hdraws++;
}

void host_gl_reset_counts(void)
{
    g_gl_bind_calls = g_gl_data_calls = g_gl_sub_calls = 0;
    g_gl_bytes_data = g_gl_bytes_sub = 0;
    g_gl_model_copy_bytes = 0;
    g_gl_model_syncs = 0;
}
