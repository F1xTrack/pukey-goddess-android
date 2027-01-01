/*
 * Android ARM64 port of upstream src/gfx/pk_texture.c
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f).
 * License: GNU GPL v3 or later (see upstream LICENSE). Authors: Jenova776/pukey-goddess-vita.
 *
 * Port changes (Android GLES 3.2):
 *  - no VitaGL / GXM texture objects and no GXM transfer calls (removed completely);
 *  - DXT1/DXT5 and BCn are decoded on the CPU with platform/android_dxt and bcdec, then uploaded as GL_RGBA8;
 *  - no legacy single-channel luminance format: G8 is uploaded as GL_R8 + GL_TEXTURE_SWIZZLE_* (R=G=B=L, A=1);
 *  - pack chains built for GXM (levels > 0, Morton swizzle) are skipped; textures load from the game package;
 *  - no Vita VRAM allocators: plain malloc/free.
 */
#include "pk_texture.h"
#include "pk_file.h"
#include "pk_light.h"
#include "pk_texpack.h"
#include "pk_convpath.h"
#include "pk_texlz.h"
#include "android_dxt.h"

#include <GLES3/gl3.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "pk_log.h"
#include "pk_oodle.h"
#include "pk_prefetch.h"
#include "pk_zen.h"

/* One implementation in the Android renderer TU; other users of bcdec are independent. */
#define BCDECDEF static __attribute__((unused))
#define BCDEC_IMPLEMENTATION
#include "../../third_party/bcdec/bcdec.h"
#undef BCDEC_IMPLEMENTATION
#undef BCDECDEF

enum {
    TEX_MAX_SIDE = 16384, TEX_MAX_2D = 2048, TEX_MAX_ARRAY = 960,
    TEX_MAX_PACKAGE = 128u << 20, TEX_MAX_SOURCE_SLICE = 64u << 20
};
typedef enum { DXT1, DXT5, BGRA8, G8, BC7, BC5, BC6H, FLOAT_RGBA, R16F, UNKNOWN } TexFormat;
static const struct { const char *name; int block, src_bpp, dst_bpp; } formats[] = {
    [DXT1] = {"PF_DXT1", 4, 8, 4}, [DXT5] = {"PF_DXT5", 4, 16, 4},
    [BGRA8] = {"PF_B8G8R8A8", 1, 4, 4}, [G8] = {"PF_G8", 1, 1, 1},
    [BC7] = {"PF_BC7", 4, 16, 4}, [BC5] = {"PF_BC5", 4, 16, 4},
    [BC6H] = {"PF_BC6H", 4, 16, 4}, [FLOAT_RGBA] = {"PF_FloatRGBA", 1, 8, 4},
    [R16F] = {"PF_R16F", 1, 2, 1}
};

static TexFormat tex_format(const char *name)
{
    for (int i = 0; i < UNKNOWN; i++) if (!strcmp(formats[i].name, name)) return (TexFormat)i;
    return UNKNOWN;
}

static size_t slice_bytes(TexFormat fmt, int w, int h)
{
    if (fmt == UNKNOWN || w <= 0 || h <= 0 || w > TEX_MAX_SIDE || h > TEX_MAX_SIDE) return 0;
    int block = formats[fmt].block;
    size_t n = (size_t)((w + block - 1) / block) * ((h + block - 1) / block) * formats[fmt].src_bpp;
    return n <= TEX_MAX_SOURCE_SLICE ? n : 0;
}

static uint8_t half_gamma[0x3c00], half_linear[0x3c00];
static pthread_once_t half_once = PTHREAD_ONCE_INIT;

static void init_half_quantization(void)
{
    /* Same clamp/gamma and rounding as tex_convert.c. In [0,1), half values are exact floats. */
    for (int i = 0; i < 0x3c00; i++) {
        int exponent = i >> 10, mantissa = i & 1023;
        float f = exponent ? ldexpf(1.0f + mantissa / 1024.0f, exponent - 15) : mantissa / 16777216.0f;
        half_gamma[i] = (uint8_t)(powf(f, 1.0f / 2.2f) * 255.0f + 0.5f);
        half_linear[i] = (uint8_t)(f * 255.0f + 0.5f);
    }
}

static uint8_t half_u8(uint16_t h, const uint8_t *table)
{
    if (h & 0x8000) return 0;
    return h >= 0x3c00 ? 255 : table[h];
}

static uint16_t read_half(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static void decode_block(TexFormat fmt, const uint8_t *src, uint8_t out[64])
{
    if (fmt == DXT1 || fmt == DXT5) {
        if (fmt == DXT1) {
            android_dxt1_decode_rgba8(src, 8, 4, 4, out, 64);
            for (int i = 3; i < 64; i += 4) out[i] = 255;
        } else android_dxt5_decode_rgba8(src, 16, 4, 4, out, 64);
        return;
    }
    /* bcdec reads 64-bit words; inline Zen offsets need not be aligned. */
    unsigned long long block[2];
    memcpy(block, src, sizeof(block));
    if (fmt == BC7) bcdec_bc7(block, out, 16);
    else if (fmt == BC5) {
        uint8_t rg[32];
        bcdec_bc5(block, rg, 8);
        for (int i = 0; i < 16; i++) {
            float nx = rg[2 * i] / 127.5f - 1.0f, ny = rg[2 * i + 1] / 127.5f - 1.0f;
            float nz = 1.0f - nx * nx - ny * ny;
            out[4 * i] = rg[2 * i];
            out[4 * i + 1] = rg[2 * i + 1];
            out[4 * i + 2] = (uint8_t)((sqrtf(nz > 0 ? nz : 0) * 0.5f + 0.5f) * 255.0f);
            out[4 * i + 3] = 255;
        }
    } else {
        unsigned short rgb[48];
        bcdec_bc6h_half(block, rgb, 12, 0);
        for (int i = 0; i < 16; i++) {
            for (int c = 0; c < 3; c++) out[4 * i + c] = half_u8(rgb[3 * i + c], half_gamma);
            out[4 * i + 3] = 255;
        }
    }
}

static void decode_pixel(TexFormat fmt, const uint8_t *src, uint8_t *out)
{
    if (fmt == G8) out[0] = src[0];
    else if (fmt == R16F) out[0] = half_u8(read_half(src), half_linear);
    else if (fmt == BGRA8) {
        out[0] = src[2]; out[1] = src[1]; out[2] = src[0]; out[3] = src[3];
    } else {
        for (int i = 0; i < 3; i++) out[i] = half_u8(read_half(src + 2 * i), half_gamma);
        out[3] = half_u8(read_half(src + 6), half_linear);
    }
}

typedef struct { int w, h, shift; size_t bytes; } DecodedMip;
static DecodedMip decoded_mip(TexFormat fmt, int w, int h, int max_dim)
{
    int shift = 0;
    while ((w >> shift) > max_dim || (h >> shift) > max_dim) shift++;
    w >>= shift;
    h >>= shift;
    if (!w) w = 1;
    if (!h) h = 1;
    return (DecodedMip){w, h, shift, (size_t)w * h * formats[fmt].dst_bpp};
}

typedef struct { uint64_t rgb[3], fallback[3], alpha; uint32_t count; } TexelSum;
static void add_texel(TexelSum *s, const uint8_t *p, int bpp)
{
    unsigned a = bpp == 4 ? p[3] : 1;
    for (int c = 0; c < (bpp == 4 ? 3 : 1); c++) {
        s->rgb[c] += p[c] * a;
        s->fallback[c] += p[c];
    }
    s->alpha += a;
    s->count++;
}

static void write_texels(uint8_t *out, const TexelSum *s, size_t pixels, int bpp)
{
    for (size_t i = 0; i < pixels; i++, out += bpp, s++) {
        for (int c = 0; c < (bpp == 4 ? 3 : 1); c++)
            out[c] = (uint8_t)(s->alpha ? (s->rgb[c] + s->alpha / 2) / s->alpha
                                      : (s->fallback[c] + s->count / 2) / s->count);
        if (bpp == 4) out[3] = (uint8_t)((s->alpha + s->count / 2) / s->count);
    }
}

/* A 4-row source stripe (or one taller output row) is enough for alpha-weighted box reduction.
 * The full-resolution RGBA image is never allocated and compressed blocks are decoded only once. */
static int decode_slice(TexFormat fmt, const uint8_t *src, size_t src_n, int w, int h,
                        const DecodedMip *m, uint8_t *dst, size_t dst_n)
{
    size_t expected = slice_bytes(fmt, w, h);
    if (!src || !dst || !expected || src_n != expected || dst_n < m->bytes) return -1;
    if (fmt == BC6H || fmt == FLOAT_RGBA || fmt == R16F) pthread_once(&half_once, init_half_quantization);
    int bpp = formats[fmt].dst_bpp, unit = formats[fmt].src_bpp, block = formats[fmt].block;
    if (!m->shift && fmt == DXT1) {
        int rc = android_dxt1_decode_rgba8(src, src_n, w, h, dst, dst_n);
        if (!rc) for (size_t i = 3; i < m->bytes; i += 4) dst[i] = 255;
        return rc;
    }
    if (!m->shift && fmt == DXT5) return android_dxt5_decode_rgba8(src, src_n, w, h, dst, dst_n);
    if (block == 1 && !m->shift) {
        if (fmt == G8) memcpy(dst, src, src_n);
        else for (size_t i = 0; i < (size_t)w * h; i++) decode_pixel(fmt, src + i * unit, dst + i * bpp);
        return 0;
    }
    int k = 1 << m->shift, stripe = k > block ? k : block;
    int sw = m->w * k < w ? m->w * k : w, sh = m->h * k < h ? m->h * k : h;
    int stride = (w + block - 1) / block;
    size_t sums = (size_t)m->w * (stripe >> m->shift);
    TexelSum *acc = m->shift ? calloc(sums, sizeof(*acc)) : NULL;
    if (m->shift && !acc) return -1;
    for (int sy = 0; sy < sh; sy += stripe) {
        int bottom = sy + stripe < sh ? sy + stripe : sh;
        if (acc) memset(acc, 0, sums * sizeof(*acc));
        for (int by = sy; by < bottom; by += block) {
            for (int bx = 0; bx < sw; bx += block) {
                uint8_t p[64];
                const uint8_t *s = src + ((size_t)(by / block) * stride + bx / block) * unit;
                if (block == 4) decode_block(fmt, s, p);
                else decode_pixel(fmt, s, p);
                int cols = bx + block <= sw ? block : sw - bx;
                int rows = by + block <= bottom ? block : bottom - by;
                for (int y = 0; y < rows; y++) {
                    if (acc) {
                        TexelSum *row = acc + (size_t)((by - sy + y) >> m->shift) * m->w;
                        for (int x = 0; x < cols; x++)
                            add_texel(row + ((bx + x) >> m->shift), p + (y * block + x) * bpp, bpp);
                    } else memcpy(dst + ((size_t)(by + y) * w + bx) * bpp,
                                  p + y * block * bpp, (size_t)cols * bpp);
                }
            }
        }
        if (acc) {
            int rows = (bottom - sy + k - 1) >> m->shift;
            write_texels(dst + (size_t)(sy >> m->shift) * m->w * bpp, acc, (size_t)rows * m->w, bpp);
        }
    }
    free(acc);
    return 0;
}

/* Textura convertida no PC (tools/pc/tex_convert.c): conv/Tex/<caminho sem "<Projeto>/Content/">.pktx,
 * com os niveis fundos juntados por '+' (pk_convpath.h) */
static void pktx_name(const char *path, char *fn, size_t cap)
{
    const char *rel = strstr(path, "/Content/");
    rel = rel ? rel + 9 : path;
    char cr[400];
    pk_conv_tex_rel(rel, cr, sizeof(cr));
    snprintf(fn, cap, PK_DATA_DIR "/conv/Tex/%s", cr);
}

/* arquivo inteiro na RAM (malloc); 0 ok */
static int read_pktx(const char *fn, uint8_t **out, size_t *size, int sliced)
{
    PkFile *f = pk_file_open(fn);
    if (!f) return -10;
    int64_t n = pk_file_size(f);
    uint8_t *b = n > 24 && n < (64 << 20) ? (uint8_t *)malloc((size_t)n) : NULL;
    int rc = b && (sliced ? pk_pf_read_file(f, 0, b, (size_t)n) : pk_file_read_at(f, 0, b, (size_t)n)) == 0 ? 0 : -12;
    pk_file_close(f);
    if (rc) { free(b); return rc; }
    *out = b;
    *size = (size_t)n;
    return 0;
}

/* Загрузка без привязки текстуры (вызывающий уже привязал tex). GL_UNPACK_ALIGNMENT = 1:
 * строки GL_R8/GL_RGBA8 не кратны 4 байтам (например, G8 шириной 105). After the call the default 4 is restored. */
static void tex_image_2d_level(GLint level, GLint internal, GLsizei w, GLsizei h, GLenum format, const void *px)
{
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, level, internal, w, h, 0, format, GL_UNSIGNED_BYTE, px);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

static void tex_image_2d(GLint internal, GLsizei w, GLsizei h, GLenum format, const void *px)
{
    tex_image_2d_level(0, internal, w, h, format, px);
}

/* Vita-формат luminance (R=G=B=L, A=1) -> GLES 3.0 GL_R8 + аппаратный swizzle (та же выборка). */
static void set_luminance_swizzle(void)
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_RED);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_RED);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
}

/* DXT1/DXT5 -> RGBA8 (platform/android_dxt) -> GL_RGBA8 на уровне mip. Возвращает 1 при успехе.
 * GLES 3.0 не гарантирует аппаратное сжатие DXT, поэтому декодируем на CPU; временный буфер освобождается сразу после glTexImage2D. */
static int dxt_upload_level(GLuint tex, int dxt1, int level, int w, int h, const uint8_t *px, size_t n)
{
    if (w <= 0 || h <= 0 || !px) return 0;
    size_t dst_n = (size_t)w * (size_t)h * 4u;
    uint8_t *rgba = (uint8_t *)malloc(dst_n);
    if (!rgba) return 0;
    int rc = dxt1 ? android_dxt1_decode_rgba8(px, n, w, h, rgba, dst_n)
                  : android_dxt5_decode_rgba8(px, n, w, h, rgba, dst_n);
    if (rc != 0) { free(rgba); return 0; }
    if (dxt1) {
        /* как в Vita-пути: DXT1 непрозрачен (3-цветный блок = RGB, альфа 255; у android_dxt там альфа 0) */
        for (size_t i = 3; i < dst_n; i += 4) rgba[i] = 255;
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    tex_image_2d_level(level, GL_RGBA8, w, h, GL_RGBA, rgba);
    free(rgba);
    return 1;
}

/* DXT de um nivel, na textura ja criada; px pode ser liberado na volta. */
static void dxt_upload(GLuint tex, int dxt1, int w, int h, const uint8_t *px, size_t n, PkTexture *out)
{
    (void)out;
    if (!dxt_upload_level(tex, dxt1, 0, w, h, px, n))
        pk_logf("[TEX] DXT %dx%d: decode falhou (textura sem imagem)", w, h);
}

/* sobe e libera o arquivo lido */
static int upload_pktx(const char *path, uint8_t *b, size_t size, PkTexture *out)
{
    uint32_t h[6];
    if (size < sizeof(h)) { free(b); return -12; }
    memcpy(h, b, sizeof(h));
    if (h[0] != 0x58544B50u || h[1] != 1) { free(b); return -11; }
    TexFormat fmt = h[2] == 1 ? DXT1 : h[2] == 5 ? DXT5 : h[2] == 8 ? G8 : UNKNOWN;
    if (h[3] > TEX_MAX_SIDE || h[4] > TEX_MAX_SIDE) { free(b); return -12; }
    size_t bytes = slice_bytes(fmt, (int)h[3], (int)h[4]);
    if (!bytes || h[5] < bytes || h[5] > size - sizeof(h)) { free(b); return -12; }
    const uint8_t *data = b + 24;
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (fmt == G8) {
        set_luminance_swizzle();
        tex_image_2d(GL_R8, (GLsizei)h[3], (GLsizei)h[4], GL_RED, data);
    } else if (!dxt_upload_level(tex, fmt == DXT1, 0, (int)h[3], (int)h[4], data, h[5])) {
        glDeleteTextures(1, &tex);
        free(b);
        return -12;
    }
    free(b);
    out->gl_id = tex;
    out->levels = 1;
    out->w = (int32_t)h[3];
    out->h = (int32_t)h[4];
    snprintf(out->pixel_format, sizeof(out->pixel_format), "pktx%u", (unsigned)h[2]);
    pk_logf("[TEX] %s: convertida (pktx fmt %u) %ux%u", path, (unsigned)h[2], (unsigned)h[3], (unsigned)h[4]);
    return 0;
}

/* .pktx dentro do texlz.bin (so existe para formato que o Vita nao le) ou NULL */
static const PkTexLzEntry *pktx_lz(const char *path)
{
    char cr[400];
    const char *rel = strstr(path, "/Content/");
    pk_conv_tex_rel(rel ? rel + 9 : path, cr, sizeof(cr));
    return pk_texlz_find(PK_LZ_PKTX, pk_light_hash(cr));
}

static int load_loose_pktx(const char *path, PkTexture *out)
{
    char fn[512];
    uint8_t *b;
    size_t n;
    pktx_name(path, fn, sizeof(fn));
    int rc = read_pktx(fn, &b, &n, 0);
    return rc ? rc : upload_pktx(path, b, n, out);
}

#define PKG_HEAD 65536u
static int read_pkg_head(PkIoStore *ios, int idx, uint8_t **out, size_t *size)
{
    uint64_t total = ios->chunks[idx].length;
    size_t n = total > PKG_HEAD ? PKG_HEAD : (size_t)total;
    if (!n) return -1;
    uint8_t *b = (uint8_t *)malloc(n + PK_OODLE_SAFE_SPACE);
    if (!b) return -1;
    if (pk_ios_read(ios, (uint32_t)idx, 0, b, n) != 0) { free(b); return -1; }
    *out = b;
    *size = n;
    return 0;
}

static int read_pkg_tail(PkIoStore *ios, int idx, uint8_t **buf, size_t *size)
{
    uint64_t total = ios->chunks[idx].length;
    if (total <= *size || total > TEX_MAX_PACKAGE) return -1;
    size_t n = (size_t)total;
    uint8_t *b = realloc(*buf, n + PK_OODLE_SAFE_SPACE);
    if (!b) return -1;
    *buf = b;
    if (pk_ios_read(ios, (uint32_t)idx, *size, b + *size, n - *size) != 0) return -1;
    *size = n;
    return 0;
}

static int texture_info(const uint8_t *buf, size_t size, int partial, int array, PkTexInfo *t)
{
    PkZenPackage z;
    memset(t, 0, sizeof(*t));
    int rc = partial ? pk_zen_parse_partial(&z, buf, size) : pk_zen_parse(&z, buf, size);
    if (!rc) {
        rc = -1;
        /* Texture2DArray may follow BCS_TextureArrayFrameMap (export 0). */
        for (uint32_t i = 0; i < z.export_count && (array || i == 0); i++) {
            rc = pk_zen_texture_info(&z, i, t);
            if (!rc && t->mip_count > 0) break;
            rc = -1;
        }
    }
    pk_zen_free(&z);
    return rc;
}

static int legacy_format(const PkTexInfo *t)
{
    return tex_format(t->pixel_format) <= G8;
}

static int select_mip(const PkTexInfo *t, int max_dim)
{
    int m = 0;
    while (m + 1 < t->mip_count && (t->mips[m].w > max_dim || t->mips[m].h > max_dim)) m++;
    return m;
}

typedef struct {
    PkIoStore *ios;
    const uint8_t *pkg;
    size_t pkgsize;
    const char *path;
    int bulk;
    uint8_t *raw, *decoded;
    size_t raw_cap, decoded_cap;
} TextureRead;

static int reserve(uint8_t **buf, size_t *cap, size_t bytes)
{
    if (*cap >= bytes) return 0;
    uint8_t *next = realloc(*buf, bytes);
    if (!next) return -1;
    *buf = next;
    *cap = bytes;
    return 0;
}

static int find_bulk(TextureRead *r)
{
    char name[512];
    size_t len = strlen(r->path);
    if (len < 7 || len >= sizeof(name) || strcmp(r->path + len - 7, ".uasset")) return -1;
    snprintf(name, sizeof(name), "%.*s.ubulk", (int)(len - 7), r->path);
    return pk_ios_find(r->ios, name);
}

static const uint8_t *read_slice(TextureRead *r, const PkTexMip *mp, size_t bytes, int slice, int slices)
{
    if (!bytes || slice < 0 || slice >= slices || (uint64_t)mp->size != (uint64_t)bytes * slices) return NULL;
    size_t displacement = (size_t)slice * bytes;
    if (mp->inline_offset >= 0) {
        uint64_t offset = (uint64_t)mp->inline_offset;
        if (offset > r->pkgsize || (uint64_t)mp->size > r->pkgsize - offset) return NULL;
        return r->pkg + offset + displacement;
    }
    if (mp->bulk_offset < 0) return NULL;
    if (r->bulk == -2) r->bulk = find_bulk(r);
    if (r->bulk < 0) return NULL;
    uint64_t offset = (uint64_t)mp->bulk_offset, length = r->ios->chunks[r->bulk].length;
    if (offset > length || (uint64_t)mp->size > length - offset) return NULL;
    if (reserve(&r->raw, &r->raw_cap, bytes + PK_OODLE_SAFE_SPACE) != 0) return NULL;
    if (pk_ios_read(r->ios, (uint32_t)r->bulk, offset + displacement, r->raw, bytes) != 0) return NULL;
    return r->raw;
}

static int read_decoded(TextureRead *r, TexFormat fmt, const PkTexMip *mp, const DecodedMip *d, int slice, int slices)
{
    size_t bytes = slice_bytes(fmt, mp->w, mp->h);
    const uint8_t *src = read_slice(r, mp, bytes, slice, slices);
    if (!src || reserve(&r->decoded, &r->decoded_cap, d->bytes) != 0) return -1;
    return decode_slice(fmt, src, bytes, mp->w, mp->h, d, r->decoded, r->decoded_cap);
}

static GLuint create_direct_texture(TexFormat fmt)
{
    GLuint tex = 0;
    glGenTextures(1, &tex);
    if (!tex) return 0;
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (formats[fmt].dst_bpp == 1) set_luminance_swizzle();
    return tex;
}

static void upload_direct_level(TexFormat fmt, int level, const DecodedMip *d, const uint8_t *pixels)
{
    int luminance = formats[fmt].dst_bpp == 1;
    tex_image_2d_level(level, luminance ? GL_R8 : GL_RGBA8, d->w, d->h, luminance ? GL_RED : GL_RGBA, pixels);
}

static int is_pot(int v) { return v > 0 && !(v & (v - 1)); }

/* No Android nao ha swizzle GXM: DXT decodificado na CPU em RGBA8 e sobe como GL_RGBA8.
 * Funcao mantida (assinatura do pk_texture.h), autoteste nao se aplica: sempre 0. */
int pk_texture_swizzle_selftest(void)
{
    pk_logf("[TEX] swizzle GXM nao se aplica no Android: DXT decodificado na CPU (android_dxt), GL_RGBA8");
    return 0;
}

int pk_texture_load(PkIoStore *ios, const char *path, int max_dim, PkTexture *out) {
    return pk_texture_load_ex(ios, path, max_dim, 0, out);
}

/* Pacotes de texturas prontas (pk_texpack.h): 0 = worldtex.bin, 1 = smalltex.bin */
typedef struct {
    PkFile         *f;
    PkTexPackEntry *e;
    PkTexPackMat   *m;
    uint32_t        n, dim, nm;
} TexPack;
static TexPack g_pack, g_small;
static int g_lz_on;

static void pack_close(TexPack *p)
{
    if (p->f) pk_file_close(p->f);
    free(p->e);
    free(p->m);
    memset(p, 0, sizeof(*p));
}

static void pack_open(TexPack *p, const char *path, const char *mode)
{
    uint32_t h[PK_TEXPACK_HEADER / 4];
    pack_close(p);
    p->f = pk_file_open(path);
    if (!p->f) { pk_logf("[TEX] sem %s: texturas lidas do jogo (carga mais lenta)", path); return; }
    if (pk_file_read_at(p->f, 0, h, sizeof(h)) != 0 || h[0] != PK_TEXPACK_MAGIC || h[1] != PK_TEXPACK_VERSION || !h[3] || h[3] > 4096 ||
        h[4] > 4096 || h[5] != sizeof(*p->m) || !(p->m = malloc((h[4] + 1) * sizeof(*p->m))) ||
        pk_file_read_at(p->f, (int64_t)(sizeof(h) + h[3] * sizeof(*p->e)), p->m, h[4] * sizeof(*p->m)) != 0 ||
        !(p->e = malloc(h[3] * sizeof(*p->e))) || pk_file_read_at(p->f, sizeof(h), p->e, h[3] * sizeof(*p->e)) != 0) {
        pk_logf("[TEX] %s recusado: rodar o light_bake %s de novo", path, mode);
        pack_close(p);
        return;
    }
    p->dim = h[2];
    p->n = h[3];
    p->nm = h[4];
    pk_logf("[TEX] %s: %u texturas e %u materiais prontos", path, (unsigned)p->n, (unsigned)p->nm);
}

void pk_texture_pack_open(const char *path) { pack_open(&g_pack, path, "TEXPACK"); }
void pk_texture_pack_close(void) { pack_close(&g_pack); }
void pk_texture_small_open(const char *path) { pack_open(&g_small, path, "TEXSMALL"); }
int pk_texture_lz_on(void) { return g_lz_on; }
void pk_texture_lz_open(const char *path)
{
    int rc = pk_texlz_open(path);
    g_lz_on = rc == 0;
    pk_logf(rc == 0 ? "[TEX] %s: texturas comprimidas" : rc == -1 ? "[TEX] sem %s: texturas lidas dos outros arquivos (carga mais lenta)"
                                                                 : "[TEX] %s recusado: rodar o light_bake TEXLZ de novo", path);
}

const PkMaterial *pk_texture_pack_mat(const char *game_path)
{
    uint32_t hash = pk_light_hash(game_path);
    for (uint32_t i = 0; i < g_pack.nm; i++) if (g_pack.m[i].hash == hash) return &g_pack.m[i].m;
    return NULL;
}

/* onde esta a textura: no pacote (e) e/ou comprimida no texlz.bin (z) */
typedef struct { PkTexPackEntry e; const PkTexLzEntry *z; int raw; } TexSrc;

static int pack_find(const TexPack *p, const char *path, TexSrc *s)
{
    uint32_t hash = pk_light_hash(path);
    s->raw = 0;
    for (uint32_t i = 0; i < p->n && !s->raw; i++) if (p->e[i].hash == hash) { s->e = p->e[i]; s->raw = 1; }
    const PkTexLzEntry *z = s->z = pk_texlz_find(p == &g_small ? PK_LZ_SMALL : PK_LZ_WORLD, hash);
    if (!z) return s->raw;
    if (s->raw) {   /* arquivos de geracoes diferentes: vale o pacote */
        if (z->size != s->e.size || z->w != s->e.w || z->h != s->e.h || z->levels != s->e.levels || z->dxt1 != s->e.dxt1) s->z = NULL;
        return 1;
    }
    s->e = (PkTexPackEntry){ .hash = hash, .size = z->size, .w = z->w, .h = z->h, .levels = z->levels, .dxt1 = z->dxt1 };
    memcpy(s->e.fmt, z->fmt, sizeof(s->e.fmt));
    return 1;
}

static int small_on(void) { return g_small.f || g_lz_on; }

/* bytes da textura (malloc) ou NULL */
static uint8_t *src_read(const TexPack *p, const TexSrc *s, int sliced)
{
    uint8_t *d = s->z ? pk_texlz_read(s->z, sliced) : NULL;
    if (d || !s->raw || !(d = (uint8_t *)malloc(s->e.size))) return d;
    if ((sliced ? pk_pf_read_file(p->f, s->e.offset, d, s->e.size) : pk_file_read_at(p->f, s->e.offset, d, s->e.size)) == 0) return d;
    free(d);
    return NULL;
}

/* ---- leitura adiantada (pk_prefetch.h): so le do cartao para a RAM; quem sobe a textura continua sendo a thread do jogo */
#define KIND_SMALL 1
#define KIND_PKTX  2
#define KIND_DIRECT 4
static PkIoStore *g_pf_ios;

static void small_job(const char *key, int arg)
{
    (void)arg;
    TexSrc s;
    uint8_t *d = pack_find(&g_small, key, &s) ? src_read(&g_small, &s, 1) : NULL;
    if (d) pk_pf_put(pk_pf_key(key, KIND_SMALL), d, s.e.size, 0);
}

static void tex_job(const char *path, int arg)
{
    (void)arg;
    uint8_t *b;
    size_t n;
    const PkTexLzEntry *z = pktx_lz(path);
    if (z && (b = pk_texlz_read(z, 1))) {
        pk_pf_put(pk_pf_key(path, KIND_PKTX), b, z->size, 0);
        return;
    }
    int idx = pk_ios_find(g_pf_ios, path);
    if (idx < 0 || read_pkg_head(g_pf_ios, idx, &b, &n) != 0) return;
    PkTexInfo t;
    (void)texture_info(b, n, g_pf_ios->chunks[idx].length > n, 0, &t);
    if (*t.pixel_format && !legacy_format(&t)) {
        char fn[512];
        uint8_t *pktx;
        size_t size;
        pktx_name(path, fn, sizeof(fn));
        if (read_pktx(fn, &pktx, &size, 1) == 0) {
            free(b);
            pk_pf_put(pk_pf_key(path, KIND_PKTX), pktx, size, 0);
            return;
        }
    }
    /* World feed waits for a ready entry even without converted data. Cache the package prefix
     * under the existing prefetch budget; large inline tails and ubulk stay on demand. */
    pk_pf_put(pk_pf_key(path, KIND_DIRECT), b, n, 0);
}

void pk_texture_prefetch(PkIoStore *ios, const char *path, int max_dim)
{
    char key[400];
    TexSrc s;
    g_pf_ios = ios;
    snprintf(key, sizeof(key), "%s@%d", path, max_dim);
    if (small_on() && pack_find(&g_small, key, &s)) pk_pf_job(pk_pf_key(key, KIND_SMALL), small_job, key, 0);
    else if (!pk_pf_has(pk_pf_key(path, KIND_DIRECT))) pk_pf_job(pk_pf_key(path, KIND_PKTX), tex_job, path, 0);
}

int pk_texture_ready(const char *path, int max_dim)
{
    /* With Android's prefetch disabled pk_pf_job is a no-op, so world feed must load synchronously. */
    const char *prefetch = getenv("PK_PF");
    if (!prefetch || *prefetch != '1') return 1;
    char key[400];
    snprintf(key, sizeof(key), "%s@%d", path, max_dim);
    return pk_pf_has(pk_pf_key(key, KIND_SMALL)) || pk_pf_has(pk_pf_key(path, KIND_PKTX)) || pk_pf_has(pk_pf_key(path, KIND_DIRECT));
}

static void head_job(const char *path, int arg)
{
    int idx = pk_ios_find(g_pf_ios, path);
    if (idx >= 0) pk_pf_head((uint32_t)idx, (uint32_t)arg);
}

void pk_texture_prefetch_array(PkIoStore *ios, const char *path, int max_dim, int max_slices)
{
    char key[400];
    TexSrc s;
    g_pf_ios = ios;
    pk_pf_job(pk_pf_key(path, 3), head_job, path, PKG_HEAD);   /* mapa quadro -> fatia */
    for (int i = 0; small_on() && i < max_slices; i++) {
        snprintf(key, sizeof(key), "%s#%d@%d", path, i, max_dim);
        if (!pack_find(&g_small, key, &s)) return;
        pk_pf_job(pk_pf_key(key, KIND_SMALL), small_job, key, 0);
    }
}

/* 0 ok; -1 nao esta no pacote; outro <0 = falhou (ja logado).
 * Entradas com levels > 0 sao cadeias DXT com swizzle GXM (Vita): no GLES nao servem, devolve -1 e a textura
 * carrega do pacote do jogo. Entradas de 1 nivel (levels == 0) sao DXT/RGBA8 lineares e sobem normalmente. */
static int pack_load(const TexPack *p, const char *path, PkTexture *out)
{
    TexSrc s;
    if (!pack_find(p, path, &s) || s.e.levels) return -1;
    const PkTexPackEntry *e = &s.e;
    size_t rn = 0;
    uint8_t *ram = p == &g_small ? (uint8_t *)pk_pf_take(pk_pf_key(path, KIND_SMALL), &rn) : NULL;
    if (ram && rn != e->size) { free(ram); ram = NULL; }
    if (!ram && s.z) ram = src_read(p, &s, 0);
    if (!ram && !s.raw) { pk_logf("[TEX] %s: leitura do texlz.bin falhou, vai pelo jogo", path); return -3; }
    uint8_t *d = ram ? ram : (uint8_t *)malloc(e->size);
    if (!d) { free(ram); return -2; }
    if (!ram && pk_file_read_at(p->f, e->offset, d, e->size) != 0) {
        pk_logf("[TEX] %s: leitura do pacote falhou, vai pelo jogo", path);
        free(d);
        return -3;
    }
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (e->dxt1 == 2) tex_image_2d(GL_RGBA8, e->w, e->h, GL_RGBA, d);
    else dxt_upload(tex, e->dxt1 == 1, e->w, e->h, d, e->size, out);
    free(d);
    out->gl_id = tex;
    out->levels = 1;
    out->w = e->w;
    out->h = e->h;
    snprintf(out->pixel_format, sizeof(out->pixel_format), "%s", e->fmt);
    return 0;
}

int pk_texture_load_ex(PkIoStore *ios, const char *path, int max_dim, int mips, PkTexture *out) {
    memset(out, 0, sizeof(*out));
    if (g_pack.f && mips && max_dim == (int)g_pack.dim && pack_load(&g_pack, path, out) == 0) return 0;
    if (small_on()) {
        char key[400];
        snprintf(key, sizeof(key), "%s@%d", path, max_dim);
        if (pack_load(&g_small, key, out) == 0) return 0;
    }
    int idx = pk_ios_find(ios, path);
    if (idx < 0) { pk_logf("[TEX] nao achei %s", path); return -1; }

    size_t pkgsize = 0;
    uint8_t *ram = (uint8_t *)pk_pf_take(pk_pf_key(path, KIND_PKTX), &pkgsize);
    if (ram && upload_pktx(path, ram, pkgsize, out) == 0) return 0;
    const PkTexLzEntry *z = pktx_lz(path);
    if (z && z->size > 24 && (ram = pk_texlz_read(z, 0)) && upload_pktx(path, ram, z->size, out) == 0) return 0;

    uint8_t *pkg = pk_pf_take(pk_pf_key(path, KIND_DIRECT), &pkgsize);
    if (!pkg && read_pkg_head(ios, idx, &pkg, &pkgsize) != 0) return -2;
    PkTexInfo t;
    int partial = ios->chunks[idx].length > pkgsize;
    int rc = texture_info(pkg, pkgsize, partial, 0, &t);
    int tried_loose = *t.pixel_format && !legacy_format(&t);
    if (tried_loose && load_loose_pktx(path, out) == 0) { free(pkg); return 0; }
    if (rc && partial && read_pkg_tail(ios, idx, &pkg, &pkgsize) == 0) {
        rc = texture_info(pkg, pkgsize, 0, 0, &t);
        if (!tried_loose && *t.pixel_format && !legacy_format(&t) && load_loose_pktx(path, out) == 0) {
            free(pkg);
            return 0;
        }
    }

    TexFormat fmt = tex_format(t.pixel_format);
    if (rc || fmt == UNKNOWN) {
        pk_logf("[TEX] %s: pacote ou formato %s nao suportado", path, t.pixel_format);
        free(pkg);
        return -3;
    }
    if (max_dim <= 0 || max_dim > TEX_MAX_2D) max_dim = TEX_MAX_2D;
    int m = select_mip(&t, max_dim);
    const PkTexMip *mp = &t.mips[m];
    if (!slice_bytes(fmt, mp->w, mp->h)) { free(pkg); return -5; }

    DecodedMip base = decoded_mip(fmt, mp->w, mp->h, max_dim);
    TextureRead r = {.ios = ios, .path = path, .pkg = pkg, .pkgsize = pkgsize, .bulk = -2};
    GLuint tex = 0;
    int levels = 0;
    if (read_decoded(&r, fmt, mp, &base, 0, 1) == 0 && (tex = create_direct_texture(fmt))) {
        upload_direct_level(fmt, levels++, &base, r.decoded);
        /* Preserve the native DXT mip path; a reduced base cannot use cooked lower levels. */
        if (mips && (fmt == DXT1 || fmt == DXT5) && !base.shift && is_pot(base.w) && is_pot(base.h)) {
            int w = base.w, h = base.h;
            for (int i = m + 1; i < t.mip_count; i++) {
                w /= 2;
                h /= 2;
                const PkTexMip *q = &t.mips[i];
                if (w < 4 || h < 4 || q->w != w || q->h != h) break;
                DecodedMip d = decoded_mip(fmt, w, h, max_dim);
                if (read_decoded(&r, fmt, q, &d, 0, 1) != 0) break;
                upload_direct_level(fmt, levels++, &d, r.decoded);
            }
            if (levels > 1) {
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            }
        }
    }
    free(r.raw);
    free(r.decoded);
    free(pkg);
    if (!levels) {
        pk_logf("[TEX] %s: falha no mip %d (%s)", path, m, t.pixel_format);
        return -6;
    }
    *out = (PkTexture){.gl_id = tex, .levels = levels, .w = base.w, .h = base.h};
    memcpy(out->pixel_format, t.pixel_format, sizeof(out->pixel_format));
    pk_logf("[TEX] %s: %s %dx%d (mip %d/%d, %d niveis, %s)", path, t.pixel_format, base.w, base.h, m, t.mip_count, levels,
            mp->inline_offset >= 0 ? "inline" : "ubulk");
    return 0;
}

unsigned int g_pk_texture_gen;

void pk_texture_free(PkTexture *t) {
    if (t->gl_id) g_pk_texture_gen++;
    if (t->gl_id) glDeleteTextures(1, &t->gl_id);
    memset(t, 0, sizeof(*t));
}

int pk_texture_load_array(PkIoStore *ios, const char *path, int max_dim, PkTexture *out, int max_slices)
{
    if (max_slices <= 0) return 0;
    if (small_on()) {
        int got = 0, rs = 0;
        for (; got < max_slices; got++) {
            char key[400];
            snprintf(key, sizeof(key), "%s#%d@%d", path, got, max_dim);
            memset(&out[got], 0, sizeof(out[got]));
            if ((rs = pack_load(&g_small, key, &out[got])) != 0) break;
        }
        if (got && (!rs || rs == -1)) { pk_logf("[TEX] %s: %d fatias prontas %dx%d", path, got, (int)out[0].w, (int)out[0].h); return got; }
        while (got > 0) pk_texture_free(&out[--got]);
    }
    int idx = pk_ios_find(ios, path);
    if (idx < 0) { pk_logf("[TEX] nao achei %s", path); return -1; }
    uint8_t *pkg = NULL;
    size_t pkgsize = 0;
    if (read_pkg_head(ios, idx, &pkg, &pkgsize) != 0) return -2;
    PkTexInfo t;
    int partial = ios->chunks[idx].length > pkgsize;
    int rc = texture_info(pkg, pkgsize, partial, 1, &t);
    if (rc && partial && read_pkg_tail(ios, idx, &pkg, &pkgsize) == 0)
        rc = texture_info(pkg, pkgsize, 0, 1, &t);
    if (rc) { free(pkg); return -3; }
    if (max_dim <= 0 || max_dim > TEX_MAX_ARRAY) max_dim = TEX_MAX_ARRAY;
    int m = select_mip(&t, max_dim), slices = (int)(t.packed & 0x3FFFFFFFu);
    TexFormat fmt = tex_format(t.pixel_format);
    const PkTexMip *mp = &t.mips[m];
    if (!slices || !slice_bytes(fmt, mp->w, mp->h)) { free(pkg); return -5; }

    DecodedMip d = decoded_mip(fmt, mp->w, mp->h, max_dim);
    TextureRead r = {.ios = ios, .path = path, .pkg = pkg, .pkgsize = pkgsize, .bulk = -2};
    int n = 0;
    for (; n < slices && n < max_slices; n++) {
        if (read_decoded(&r, fmt, mp, &d, n, slices) != 0) break;
        GLuint tex = create_direct_texture(fmt);
        if (!tex) break;
        upload_direct_level(fmt, 0, &d, r.decoded);
        out[n] = (PkTexture){.gl_id = tex, .levels = 1, .w = d.w, .h = d.h};
        memcpy(out[n].pixel_format, t.pixel_format, sizeof(out[n].pixel_format));
    }
    free(r.raw);
    free(r.decoded);
    free(pkg);
    pk_logf("[TEX] %s: Texture2DArray %s mip %d %dx%d -> %dx%d, %d/%d fatias (%s)",
            path, t.pixel_format, m, mp->w, mp->h, d.w, d.h, n, slices, mp->inline_offset >= 0 ? "inline" : "ubulk");
    return n ? n : -6;
}

/* um canal BC4 (8 B) em dst[passo 4], linhas de 'pitch' bytes */
static void bc4_block(const uint8_t *b, uint8_t *dst, int pitch)
{
    int p[8] = { b[0], b[1] };
    for (int i = 1; i < 7; i++)
        if (b[0] > b[1]) p[i + 1] = ((7 - i) * b[0] + i * b[1] + 3) / 7;
        else p[i + 1] = i < 5 ? ((5 - i) * b[0] + i * b[1] + 2) / 5 : i == 5 ? 0 : 255;
    uint64_t bits = 0;
    for (int i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << (8 * i);
    for (int i = 0; i < 16; i++) dst[(i / 4) * pitch + (i % 4) * 4] = (uint8_t)p[(bits >> (3 * i)) & 7];
}

int pk_texture_load_bc5(PkIoStore *ios, const char *path, PkTexture *out)
{
    memset(out, 0, sizeof(*out));
    int idx = pk_ios_find(ios, path), rc = -1;
    uint8_t *pkg = NULL, *raw = NULL, *px = NULL;
    size_t size = 0;
    PkZenPackage z;
    PkTexInfo t;
    if (idx < 0 || pk_ios_read_all(ios, (uint32_t)idx, &pkg, &size) != 0) { pk_logf("[TEX] nao li %s", path); return -1; }
    if (pk_zen_parse(&z, pkg, size) != 0) { free(pkg); return -2; }
    if (pk_zen_texture_info(&z, 0, &t) != 0 || strcmp(t.pixel_format, "PF_BC5")) goto end;
    const PkTexMip *m = &t.mips[0];
    if (m->w % 4 || m->h % 4 || m->size != (int64_t)m->w * m->h) goto end;
    px = malloc((size_t)m->w * (size_t)m->h * 4);
    raw = malloc((size_t)m->size + PK_OODLE_SAFE_SPACE);
    if (!px || !raw) goto end;
    if (m->inline_offset >= 0) memcpy(raw, pkg + m->inline_offset, (size_t)m->size);
    else {
        char ub[512];
        snprintf(ub, sizeof(ub), "%.*s.ubulk", (int)(strlen(path) - 7), path);
        int bi = pk_ios_find(ios, ub);
        if (bi < 0 || pk_ios_read(ios, (uint32_t)bi, (uint64_t)m->bulk_offset, raw, (size_t)m->size) != 0) goto end;
    }
    memset(px, 255, (size_t)m->w * (size_t)m->h * 4);
    for (int y = 0; y < m->h / 4; y++)
        for (int x = 0; x < m->w / 4; x++) {
            const uint8_t *b = raw + (size_t)(y * (m->w / 4) + x) * 16;
            uint8_t *d = px + ((size_t)y * 4 * (size_t)m->w + (size_t)x * 4) * 4;
            bc4_block(b, d, m->w * 4);
            bc4_block(b + 8, d + 1, m->w * 4);
        }
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    tex_image_2d(GL_RGBA8, m->w, m->h, GL_RGBA, px);
    out->gl_id = tex;
    out->w = m->w;
    out->h = m->h;
    out->levels = 1;
    snprintf(out->pixel_format, sizeof(out->pixel_format), "PF_BC5");
    pk_logf("[TEX] %s: BC5 %dx%d aberta em RGBA8", path, m->w, m->h);
    rc = 0;
end:
    if (rc) pk_logf("[TEX] %s: BC5 ilegivel", path);
    free(px);
    free(raw);
    pk_zen_free(&z);
    free(pkg);
    return rc;
}
