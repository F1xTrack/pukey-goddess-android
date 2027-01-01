#include "pk_texture.h"
#include "pk_zen.h"
#include "pk_texlz.h"
#include "pk_oodle.h"
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #expr); exit(1); } } while (0)

enum { BLOCK = 65536, MAX_UPLOADS = 4 };
static const char asset[] = "Fixture/Content/T.uasset";
static uint8_t ucas[4 * BLOCK];
static PkIosChunk chunks[2];
static PkIosBlock blocks[4];
static PkIosFile files[] = {{asset, 0}, {"Fixture/Content/T.ubulk", 1}};
static PkIoStore ios = {.block_size = BLOCK, .chunk_count = 2, .block_count = 4, .file_count = 2,
                       .chunks = chunks, .blocks = blocks, .files = files};
static size_t mip_payload_offset;
static size_t bulk_reads, asset_reads;
static const uint8_t legacy_pktx[] = {'P','K','T','X',1,0,0,0,8,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0,79};
static const PkTexLzEntry legacy_entry = {.size = sizeof(legacy_pktx)};
static int loose, texlz;
static int prefetch_enabled;
static void *prefetch_entry;
static uint64_t prefetch_key;
static size_t prefetch_size;
struct PkFile { const uint8_t *bytes; size_t len; };
static PkFile fixture = {ucas, sizeof(ucas)}, pktx = {legacy_pktx, sizeof(legacy_pktx)};

PkFile *pk_file_open(const char *path) { return loose && strstr(path, "/conv/Tex/") ? &pktx : NULL; }
int64_t pk_file_size(PkFile *f) { return (int64_t)f->len; }
int pk_file_read_at(PkFile *f, int64_t off, void *dst, size_t n) {
    if (off < 0 || (uint64_t)off > f->len || n > f->len - (size_t)off) return -1;
    if (f == &fixture) {
        if (off >= 2 * BLOCK) bulk_reads += n;
        else asset_reads += n;
    }
    memcpy(dst, f->bytes + off, n);
    return 0;
}
void pk_file_close(PkFile *f) { (void)f; }
int pk_pf_read_file(PkFile *f, int64_t off, void *d, size_t n) { return pk_file_read_at(f, off, d, n); }
uint64_t pk_pf_key(const char *path, int arg) { (void)path; return (uint64_t)arg; }
void *pk_pf_take(uint64_t key, size_t *n) {
    if (!prefetch_entry || key != prefetch_key) return NULL;
    void *p = prefetch_entry;
    *n = prefetch_size;
    prefetch_entry = NULL;
    return p;
}
void pk_pf_put(uint64_t key, void *p, size_t n, int fixed) {
    CHECK(prefetch_enabled && !prefetch_entry && !fixed);
    prefetch_key = key;
    prefetch_entry = p;
    prefetch_size = n;
}
int pk_pf_has(uint64_t key) { return prefetch_entry && key == prefetch_key; }
void pk_pf_job(uint64_t key, void (*fn)(const char *, int), const char *path, int arg) {
    (void)key;
    if (prefetch_enabled) fn(path, arg);
}
uint32_t pk_light_hash(const char *s) { (void)s; return 0; }
const PkTexLzEntry *pk_texlz_find(int kind, uint32_t hash) {
    (void)hash; return texlz && kind == PK_LZ_PKTX ? &legacy_entry : NULL;
}
uint8_t *pk_texlz_read(const PkTexLzEntry *e, int sliced) {
    (void)e; (void)sliced;
    uint8_t *b = malloc(sizeof(legacy_pktx));
    CHECK(b);
    memcpy(b, legacy_pktx, sizeof(legacy_pktx));
    if (texlz == 2) b[0] = 0;
    return b;
}
int pk_oodle_decompress(const void *src, size_t src_len, void *dst, size_t dst_len) {
    (void)src; (void)src_len; (void)dst; (void)dst_len; return -1;
}
void pk_logf(const char *fmt, ...) { (void)fmt; }

static struct {
    int w, h, level, swizzle;
    GLenum format;
    uint8_t data[49152];
} uploads[MAX_UPLOADS];
static int upload_count, swizzle, deleted, unpack = 4;
static GLuint last_id;

void glGenTextures(GLsizei n, GLuint *ids) { CHECK(n == 1); *ids = ++last_id; }
void glBindTexture(GLenum target, GLuint id) { CHECK(target == GL_TEXTURE_2D && id); swizzle = 0; }
void glTexParameteri(GLenum target, GLenum name, GLint value) {
    CHECK(target == GL_TEXTURE_2D);
    if (name >= GL_TEXTURE_SWIZZLE_R && name <= GL_TEXTURE_SWIZZLE_A) {
        CHECK(value == (name == GL_TEXTURE_SWIZZLE_A ? GL_ONE : GL_RED));
        swizzle |= 1 << (name - GL_TEXTURE_SWIZZLE_R);
    }
}
void glPixelStorei(GLenum name, GLint value) { CHECK(name == GL_UNPACK_ALIGNMENT); unpack = value; }
void glTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h,
                  GLint border, GLenum format, GLenum type, const void *pixels) {
    CHECK(target == GL_TEXTURE_2D && border == 0 && type == GL_UNSIGNED_BYTE && unpack == 1);
    CHECK((internal == GL_R8 && format == GL_RED) || (internal == GL_RGBA8 && format == GL_RGBA));
    size_t n = (size_t)w * h * (format == GL_RED ? 1 : 4);
    CHECK(w > 0 && h > 0 && n <= sizeof(uploads[0].data) && upload_count < MAX_UPLOADS && pixels);
    uploads[upload_count].w = w;
    uploads[upload_count].h = h;
    uploads[upload_count].level = level;
    uploads[upload_count].swizzle = swizzle;
    uploads[upload_count].format = format;
    memcpy(uploads[upload_count++].data, pixels, n);
}
void glDeleteTextures(GLsizei n, const GLuint *ids) { CHECK(n == 1 && *ids); deleted++; }

static void put32(uint8_t *p, uint32_t x) {
    for (unsigned i = 0; i < 4; i++) p[i] = (uint8_t)(x >> (i * 8));
}

typedef struct { int w, h, external; const uint8_t *bytes; size_t len; } TestMip;

/* Minimal cooked Zen package: empty name batch + bulk map + one/two exports.
 * A non-texture export precedes array platform data, making inline offsets export-relative. */
static void make_fixture(const char *fmt, int slices, const TestMip *mips, int mips_count) {
    memset(ucas, 0, sizeof(ucas));
    upload_count = deleted = 0;
    bulk_reads = asset_reads = 0;
    size_t map = 80, export_map = map + (size_t)mips_count * 32;
    size_t export_count = slices > 1 ? 2 : 1, header = export_map + 72 * export_count;
    size_t start = header + (slices > 1 ? 24 : 0), o = start + 16;
    size_t bulk_pos = 13;
    put32(ucas + 4, (uint32_t)header);
    put32(ucas + 28, (uint32_t)export_map);
    put32(ucas + 32, (uint32_t)export_map);
    put32(ucas + 52, (uint32_t)header);
    put32(ucas + 72, (uint32_t)(export_map - map));
    if (slices > 1) put32(ucas + export_map + 8, 24);
    uint8_t *entry = ucas + export_map + (export_count - 1) * 72;
    put32(entry, (uint32_t)(start - header));
    size_t fmt_len = strlen(fmt) + 1;
    put32(ucas + start, mips[0].w);
    put32(ucas + start + 4, mips[0].h);
    put32(ucas + start + 8, (uint32_t)slices);
    put32(ucas + start + 12, (uint32_t)fmt_len);
    memcpy(ucas + o, fmt, fmt_len);
    o += fmt_len + 4;
    put32(ucas + o, (uint32_t)mips_count);
    o += 4;
    for (int i = 0; i < mips_count; i++) {
        const TestMip *m = &mips[i];
        uint8_t *bulk = ucas + map + (size_t)i * 32;
        put32(ucas + o, (uint32_t)i);
        o += 4;
        put32(bulk, (uint32_t)(m->external ? bulk_pos : o - start));
        put32(bulk + 16, (uint32_t)m->len);
        if (m->external) {
            put32(bulk + 24, PK_BULK_SEPARATE_FILE);
            memcpy(ucas + 2 * BLOCK + bulk_pos, m->bytes, m->len);
            bulk_pos += m->len;
        } else {
            mip_payload_offset = o;
            memcpy(ucas + o, m->bytes, m->len);
            o += m->len;
        }
        put32(ucas + o, (uint32_t)m->w);
        put32(ucas + o + 4, (uint32_t)m->h);
        put32(ucas + o + 8, (uint32_t)slices);
        o += 12;
    }
    o += 4;
    put32(entry + 8, (uint32_t)(o - start));
    chunks[0] = (PkIosChunk){ .length = o };
    chunks[1] = (PkIosChunk){ .offset = 2 * BLOCK, .length = bulk_pos };
    for (unsigned i = 0; i < 4; i++) blocks[i] = (PkIosBlock){ .offset = i * BLOCK, .usize = BLOCK, .csize = BLOCK };
    ios.ucas = &fixture;
}

static void pixel(int upload, size_t i, const uint8_t *want) {
    size_t bpp = uploads[upload].format == GL_RED ? 1 : 4;
    if (memcmp(uploads[upload].data + i * bpp, want, bpp) != 0) {
        const uint8_t *got = uploads[upload].data + i * bpp;
        fprintf(stderr, "upload %d pixel %zu: got", upload, i);
        for (size_t c = 0; c < bpp; c++) fprintf(stderr, " %u", got[c]);
        fprintf(stderr, " expected");
        for (size_t c = 0; c < bpp; c++) fprintf(stderr, " %u", want[c]);
        fputc('\n', stderr);
        exit(1);
    }
}

/* Valid BC7 mode 6 with identical 7-bit endpoints/p-bits, and BC6H mode 11
 * with unsigned endpoints (448, 1023, 0); all indices select endpoint 0. */
static const uint8_t bc7[] = {0xC0,0x4A,0x45,0x24,0x72,0xB9,0x60,0x30,0,0,0,0,0,0,0,0};
static const uint8_t bc5[] = {128,0,0,0,0,0,0,0, 128,0,0,0,0,0,0,0};
static const uint8_t bc6[] = {0x03,0xB8,0xFF,0x01,0,0xEE,0x7F,0,0,0,0,0,0,0,0,0};
static const uint8_t red_dxt1[8] = {0,0xF8};
static const uint8_t float_rgba[] = {0,0x34, 0,0x40, 0,0xB8, 0,0x38};

static void single(const char *fmt, TestMip m, const uint8_t *want) {
    PkTexture t;
    make_fixture(fmt, 1, &m, 1);
    if (pk_texture_load(&ios, asset, 2048, &t) != 0) {
        fprintf(stderr, "%s: direct load failed without caches\n", fmt);
        exit(1);
    }
    CHECK(upload_count == 1 && t.w == m.w && t.h == m.h && t.levels == 1);
    CHECK(uploads[0].format == (!strcmp(fmt, "PF_R16F") || !strcmp(fmt, "PF_G8") ? GL_RED : GL_RGBA));
    CHECK(uploads[0].swizzle == (uploads[0].format == GL_RED ? 15 : 0));
    for (int i = 0; i < t.w * t.h; i++) pixel(0, (size_t)i, want);
    pk_texture_free(&t);
    CHECK(deleted == 1);
}

static void formats(void) {
    single("PF_BC7", (TestMip){3, 2, 0, bc7, sizeof(bc7)}, (uint8_t[]){42,68,92,96});
    single("PF_BC5", (TestMip){1, 3, 1, bc5, sizeof(bc5)}, (uint8_t[]){128,128,254,255});
    single("PF_BC6H", (TestMip){2, 1, 0, bc6, sizeof(bc6)}, (uint8_t[]){167,255,0,255});
    single("PF_FloatRGBA", (TestMip){1, 1, 0, float_rgba, sizeof(float_rgba)}, (uint8_t[]){136,255,0,128});
    single("PF_R16F", (TestMip){1, 1, 1, (uint8_t[]){0,0x38}, 2}, (uint8_t[]){128});
    single("PF_R16F", (TestMip){1, 1, 1, (uint8_t[]){1,0xFC}, 2}, (uint8_t[]){0});
    single("PF_R16F", (TestMip){1, 1, 1, (uint8_t[]){1,0x7C}, 2}, (uint8_t[]){255});
    single("PF_DXT1", (TestMip){3, 2, 0, red_dxt1, 8}, (uint8_t[]){255,0,0,255});
    single("PF_DXT5", (TestMip){1, 2, 1, (uint8_t[]){15,0,0,0,0,0,0,0,0,0xF8,0,0,0,0,0,0}, 16},
           (uint8_t[]){255,0,0,15});
    single("PF_B8G8R8A8", (TestMip){1, 1, 1, (uint8_t[]){3,2,1,4}, 4}, (uint8_t[]){1,2,3,4});
    single("PF_G8", (TestMip){1, 1, 0, (uint8_t[]){105}, 1}, (uint8_t[]){105});
}

static void arrays(void) {
    PkTexture t[3];
    uint8_t layers[3 * 16];
    memcpy(layers, bc7, 16);
    memset(layers + 16, 0, 16); /* reserved BC7 mode decodes transparent black */
    memcpy(layers + 32, bc7, 16);
    for (int external = 0; external <= 1; external++) {
        make_fixture("PF_BC7", 3, &(TestMip){3, 1, external, layers, sizeof(layers)}, 1);
        CHECK(pk_texture_load_array(&ios, asset, 960, t, 2) == 2 && upload_count == 2);
        CHECK(t[0].gl_id != t[1].gl_id && t[0].w == 3 && t[1].w == 3 && t[0].h == 1);
        pixel(0, 2, (uint8_t[]){42,68,92,96});
        pixel(1, 2, (uint8_t[]){0,0,0,0});
        pk_texture_free(&t[0]);
        pk_texture_free(&t[1]);
    }
    uint8_t wide[2 * 481 * 16];
    for (size_t o = 0; o < sizeof(wide); o += 16) memcpy(wide + o, bc7, 16);
    make_fixture("PF_BC7", 2, &(TestMip){1921, 1, 0, wide, sizeof(wide)}, 1);
    CHECK(pk_texture_load_array(&ios, asset, 2048, t, 2) == 2);
    CHECK(t[0].w == 960 && t[0].h == 1 && t[1].w == 960 && upload_count == 2);
    pixel(1, 959, (uint8_t[]){42,68,92,96});
    pk_texture_free(&t[0]);
    pk_texture_free(&t[1]);

    /* A 92 KiB inline payload forces the tail read; reduction must keep the 2:1 aspect per axis. */
    static uint8_t tail[2 * 480 * 6 * 16];
    for (size_t o = 0; o < sizeof(tail); o += 16) memcpy(tail + o, bc7, 16);
    make_fixture("PF_BC7", 2, &(TestMip){1920, 24, 0, tail, sizeof(tail)}, 1);
    CHECK(pk_texture_load_array(&ios, asset, 960, t, 2) == 2);
    CHECK(asset_reads == 2 * BLOCK && bulk_reads == 0);
    CHECK(t[0].w == 960 && t[0].h == 12 && t[1].h == 12);
    pixel(1, 960 * 12 - 1, (uint8_t[]){42,68,92,96});
    pk_texture_free(&t[0]);
    pk_texture_free(&t[1]);

    const uint8_t legacy_dxt_layers[16] = {0,0xF8,0,0,0,0,0,0, 0xE0,0x07,0,0,0,0,0,0};
    make_fixture("PF_DXT1", 2, &(TestMip){4, 4, 0, legacy_dxt_layers, sizeof(legacy_dxt_layers)}, 1);
    CHECK(pk_texture_load_array(&ios, asset, 2, t, 2) == 2 && t[0].w == 2 && t[0].h == 2);
    pixel(0, 3, (uint8_t[]){255,0,0,255});
    pixel(1, 3, (uint8_t[]){0,255,0,255});
    pk_texture_free(&t[0]);
    pk_texture_free(&t[1]);
}

static void edge_and_alpha(void) {
    PkTexture t;
    uint8_t edge[32] = {0};
    memcpy(edge + 16, bc7, 16);
    make_fixture("PF_BC7", 1, &(TestMip){5, 3, 0, edge, sizeof(edge)}, 1);
    CHECK(pk_texture_load(&ios, asset, 2048, &t) == 0);
    for (int y = 0; y < 3; y++) {
        pixel(0, (size_t)y * 5 + 3, (uint8_t[]){0,0,0,0});
        pixel(0, (size_t)y * 5 + 4, (uint8_t[]){42,68,92,96});
    }
    pk_texture_free(&t);
    const uint8_t alpha[] = {0,0x3C,0,0,0,0,0,0x3C, 0,0,0,0x3C,0,0,0,0};
    make_fixture("PF_FloatRGBA", 1, &(TestMip){2, 1, 0, alpha, sizeof(alpha)}, 1);
    CHECK(pk_texture_load(&ios, asset, 1, &t) == 0 && t.w == 1 && t.h == 1);
    pixel(0, 0, (uint8_t[]){255,0,0,128});
    pk_texture_free(&t);
}

static void mip_and_cache(void) {
    PkTexture t;
    uint8_t top[2 * 481 * 16];
    memcpy(top, bc7, 16);
    memset(top + 16, 0, sizeof(top) - 16);
    make_fixture("PF_BC7", 2, (TestMip[]){{1921, 1, 1, top, sizeof(top)}, {3, 1, 0, top, 32}}, 2);
    PkTexture layers[2];
    CHECK(pk_texture_load_array(&ios, asset, 960, layers, 2) == 2);
    CHECK(bulk_reads == 0 && layers[0].w == 3 && layers[1].w == 3);
    pixel(1, 0, (uint8_t[]){0,0,0,0});
    pk_texture_free(&layers[0]);
    pk_texture_free(&layers[1]);
    make_fixture("PF_BC7", 1, (TestMip[]){{1921, 1, 1, top, sizeof(top) / 2}, {3, 1, 0, bc7, 16}}, 2);
    chunks[0].length = 2 * BLOCK; /* All texture metadata fits in the prefix. */
    CHECK(pk_texture_load(&ios, asset, 960, &t) == 0 && t.w == 3 && bulk_reads == 0);
    CHECK(asset_reads == BLOCK);
    pk_texture_free(&t);
    const uint8_t dxt[32] = {0,0xF8,0,0,0,0,0,0, 0,0xF8,0,0,0,0,0,0,
                             0,0xF8,0,0,0,0,0,0, 0,0xF8,0,0,0,0,0,0};
    make_fixture("PF_DXT1", 1, (TestMip[]){{8, 8, 0, dxt, sizeof(dxt)}, {4, 4, 1, red_dxt1, 8}}, 2);
    CHECK(pk_texture_load_ex(&ios, asset, 2048, 1, &t) == 0);
    CHECK(t.levels == 2 && upload_count == 2 && uploads[1].level == 1 && uploads[1].w == 4);
    pixel(1, 15, (uint8_t[]){255,0,0,255});
    pk_texture_free(&t);
    for (int mode = 1; mode <= 3; mode++) {
        make_fixture("PF_BC7", 1, &(TestMip){3, 1, 0, bc7, 16}, 1);
        loose = mode == 1;
        texlz = mode == 2 ? 1 : mode == 3 ? 2 : 0;
        CHECK(pk_texture_load(&ios, asset, 2048, &t) == 0);
        CHECK(upload_count == 1 && t.w == (mode == 3 ? 3 : 1));
        if (mode == 3) pixel(0, 0, (uint8_t[]){42,68,92,96});
        else pixel(0, 0, (uint8_t[]){79});
        pk_texture_free(&t);
    }
    loose = texlz = 0;
}

static void malformed(void) {
    PkTexture t[2];
    const TestMip bad[] = {{0, 1, 0, bc7, 16}, {1, 1, 0, bc7, 0}, {1, 1, 0, bc7, 15},
                           {1, 1, 1, bc7, 15}, {2147483647,2147483647,0,bc7,16}};
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
        make_fixture("PF_BC7", 1, &bad[i], 1);
        CHECK(pk_texture_load(&ios, asset, 2048, t) < 0 && upload_count == 0 && !t[0].gl_id);
    }
    make_fixture("PF_BC7", 1, &(TestMip){1, 1, 1, bc7, 16}, 1);
    chunks[1].length--;
    CHECK(pk_texture_load(&ios, asset, 2048, t) < 0 && upload_count == 0);
    make_fixture("PF_BC7", 1, &(TestMip){1, 1, 0, bc7, 16}, 1);
    chunks[0].length = mip_payload_offset + 15;
    CHECK(pk_texture_load(&ios, asset, 2048, t) < 0 && upload_count == 0);
    make_fixture("PF_BC7", 2, &(TestMip){1, 1, 0, bc7, 16}, 1);
    CHECK(pk_texture_load_array(&ios, asset, 960, t, 2) < 0 && upload_count == 0);
}

static void prefetch_without_caches(void) {
    PkTexture t;
    make_fixture("PF_BC7", 1, &(TestMip){3, 1, 0, bc7, 16}, 1);
    CHECK(unsetenv("PK_PF") == 0);
    CHECK(pk_texture_ready(asset, 2048)); /* the default Android world feeder can load synchronously */
    CHECK(setenv("PK_PF", "1", 1) == 0);
    prefetch_enabled = 1;
    CHECK(!pk_texture_ready(asset, 2048));
    pk_texture_prefetch(&ios, asset, 2048);
    CHECK(pk_texture_ready(asset, 2048));
    CHECK(asset_reads == BLOCK);
    CHECK(pk_texture_load(&ios, asset, 2048, &t) == 0 && asset_reads == BLOCK);
    CHECK(!pk_texture_ready(asset, 2048));
    pixel(0, 0, (uint8_t[]){42,68,92,96});
    pk_texture_free(&t);
    prefetch_enabled = 0;
    CHECK(unsetenv("PK_PF") == 0);
}

int main(void) {
    formats();
    arrays();
    edge_and_alpha();
    mip_and_cache();
    malformed();
    prefetch_without_caches();
    puts("ANDROID_BCDEC_OK: formats, GLES bytes/swizzle, Zen arrays, mip limits, caches, malformed sizes");
    return 0;
}
