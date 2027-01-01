/* Android ARM64 port of upstream src/gfx/pk_shcache.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * No vitaGL binary cache: GLES 3.2 uses normal GLSL and the driver's own shader cache. */
#include "pk_shcache.h"

#include <GLES3/gl3.h>

static int g_hit, g_miss;

void pk_shader_compile(unsigned shader, int vertex, const char *src)
{
    GLuint s = (GLuint)shader;
    const GLchar *srcs[1];

    (void)vertex;
    g_miss++;
    if (!src) return;
    srcs[0] = (const GLchar *)src;
    glShaderSource(s, 1, srcs, NULL);
    glCompileShader(s);
}

void pk_shcache_stats(int *hits, int *misses)
{
    if (hits) *hits = g_hit;
    if (misses) *misses = g_miss;
}