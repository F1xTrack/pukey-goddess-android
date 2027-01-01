/* Standalone host test for the PKSC v1 loader hardening in pk_uprops.c.
 * The test supplies its own in-memory PkFile backend and a mock
 * pk_ios_read_all() for the optional ScriptObjects chunk. Link only with
 * app/src/main/cpp/engine/core/pk_uprops.c. */
#include "pk_uprops.h"
#include "pk_iostore.h"
#include "pk_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

typedef struct {
    const char *path;
    const uint8_t *data;
    size_t len;
    int64_t report_size;
    int read_error;
} VirtualFile;

struct PkFile { const VirtualFile *v; };

#define MAX_VFILES 128
static VirtualFile g_files[MAX_VFILES];
static int g_nfiles;

static void set_file(const char *path, const uint8_t *data, size_t len, int64_t report_size, int read_error)
{
    for (int i = 0; i < g_nfiles; i++) {
        if (!strcmp(g_files[i].path, path)) {
            g_files[i].data = data;
            g_files[i].len = len;
            g_files[i].report_size = report_size;
            g_files[i].read_error = read_error;
            return;
        }
    }
    CHECK(g_nfiles < MAX_VFILES);
    VirtualFile *v = &g_files[g_nfiles++];
    v->path = path;
    v->data = data;
    v->len = len;
    v->report_size = report_size;
    v->read_error = read_error;
}

PkFile *pk_file_open(const char *path)
{
    if (!path) return NULL;
    for (int i = 0; i < g_nfiles; i++) {
        if (strcmp(g_files[i].path, path)) continue;
        PkFile *f = (PkFile *)malloc(sizeof(*f));
        CHECK(f);
        f->v = &g_files[i];
        return f;
    }
    return NULL;
}

int64_t pk_file_size(PkFile *f)
{
    return f && f->v ? f->v->report_size : -1;
}

int pk_file_read_at(PkFile *f, int64_t off, void *dst, size_t len)
{
    if (!f || !f->v || f->v->read_error || !dst) return -1;
    const VirtualFile *v = f->v;
    if (off < 0 || len > v->len || (uint64_t)off > (uint64_t)v->len - len) return -1;
    if (len) memcpy(dst, v->data + (size_t)off, len);
    return 0;
}

void pk_file_close(PkFile *f) { free(f); }

/* Optional ScriptObjects chunk mock. */
static const uint8_t *g_so_data;
static size_t g_so_len;
static int g_so_fail;
static uint32_t g_so_calls;

int pk_ios_read_all(PkIoStore *g, uint32_t toc_index, uint8_t **out, size_t *out_size)
{
    (void)g;
    (void)toc_index;
    g_so_calls++;
    if (g_so_fail || !out || !out_size) return -1;
    uint8_t *buf = (uint8_t *)malloc(g_so_len ? g_so_len : 1);
    if (!buf) return -1;
    if (g_so_len) memcpy(buf, g_so_data, g_so_len);
    *out = buf;
    *out_size = g_so_len;
    return 0;
}

typedef struct { uint8_t *p; size_t n, cap; } Buf;

static void buf_reserve(Buf *b, size_t extra)
{
    CHECK(extra <= SIZE_MAX - b->n);
    size_t need = b->n + extra;
    if (need <= b->cap) return;
    size_t cap = b->cap ? b->cap : 64;
    while (cap < need) {
        CHECK(cap <= SIZE_MAX / 2);
        cap *= 2;
    }
    uint8_t *p = (uint8_t *)realloc(b->p, cap);
    CHECK(p);
    b->p = p;
    b->cap = cap;
}

static void put_bytes(Buf *b, const void *src, size_t n)
{
    buf_reserve(b, n);
    if (n) memcpy(b->p + b->n, src, n);
    b->n += n;
}

static void put_u8(Buf *b, uint8_t v) { put_bytes(b, &v, 1); }
static void put_u16(Buf *b, uint16_t v)
{
    uint8_t t[2] = { (uint8_t)v, (uint8_t)(v >> 8) };
    put_bytes(b, t, 2);
}
static void put_u32(Buf *b, uint32_t v)
{
    uint8_t t[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    put_bytes(b, t, 4);
}
static void put_i32(Buf *b, int32_t v) { put_u32(b, (uint32_t)v); }
static void put_u64(Buf *b, uint64_t v)
{
    uint8_t t[8];
    for (int i = 0; i < 8; i++) t[i] = (uint8_t)(v >> (8 * i));
    put_bytes(b, t, 8);
}
static void put_be16(Buf *b, uint16_t v)
{
    uint8_t t[2] = { (uint8_t)(v >> 8), (uint8_t)v };
    put_bytes(b, t, 2);
}
static void put_cstr(Buf *b, const char *s) { put_bytes(b, s, strlen(s) + 1); }

static void put_desc(Buf *b, uint32_t name, uint8_t type, uint8_t dim, uint8_t nkids,
                     uint8_t underlying, int32_t stype)
{
    put_u32(b, name);
    put_u8(b, type);
    put_u8(b, dim);
    put_u8(b, nkids);
    put_u8(b, underlying);
    put_i32(b, stype);
}

static Buf make_pksc(void)
{
    static const char *const strs[] = {
        "Base", "Fixture", "Record", "Payload", "Entries", "Key", "Value", "Items", "Count"
    };
    Buf b = {0};
    uint32_t blob = 0;
    for (size_t i = 0; i < sizeof(strs) / sizeof(strs[0]); i++)
        blob += (uint32_t)strlen(strs[i]) + 1;
    put_bytes(&b, "PKSC", 4);
    put_u32(&b, 1);
    put_u32(&b, (uint32_t)(sizeof(strs) / sizeof(strs[0])));
    put_u32(&b, blob);
    for (size_t i = 0; i < sizeof(strs) / sizeof(strs[0]); i++) put_cstr(&b, strs[i]);
    put_u32(&b, 3);

    /* type 0: class Base, one INT prop with dim 2 */
    put_u32(&b, 0); put_i32(&b, -1); put_u8(&b, 0); put_u8(&b, 0); put_u16(&b, 1);
    put_desc(&b, 8, PKP_INT, 2, 0, 0, -1);

    /* type 1: class Fixture : Base, struct prop + map(NAME, ENUM) prop */
    put_u32(&b, 1); put_i32(&b, 0); put_u8(&b, 0); put_u8(&b, 0); put_u16(&b, 2);
    put_desc(&b, 3, PKP_STRUCT, 255, 0, 0, 2);
    put_desc(&b, 4, PKP_MAP, 1, 2, 0, -1);
    put_desc(&b, 5, PKP_NAME, 1, 0, 0, -1);
    put_desc(&b, 6, PKP_ENUM, 1, 0, PKP_UINT16, -1);

    /* type 2: struct Record, array of FLOAT with dim 4 */
    put_u32(&b, 2); put_i32(&b, -1); put_u8(&b, 1); put_u8(&b, 0); put_u16(&b, 1);
    put_desc(&b, 7, PKP_ARRAY, 4, 1, 0, -1);
    put_desc(&b, 7, PKP_FLOAT, 1, 0, 0, -1);
    CHECK(b.n == 198);
    return b;
}

static Buf make_so(void)
{
    static const char *const names[] = { "Actor", "Widget", "Thing" };
    uint32_t lens[] = { 5, 6, 5 };
    typedef struct { uint32_t ni, num; uint64_t hash; } Ent;
    static const Ent ents[] = {
        { 0, 0, 100 }, { 1, 2, 200 }, { 2, 0, 300 },
        { 2, 0xFFFFFFFFu, 400 }, { 999, 0, 500 }
    };
    Buf b = {0};
    uint32_t nbytes = 0;
    for (size_t i = 0; i < 3; i++) nbytes += lens[i];
    put_u32(&b, 3);
    put_u32(&b, nbytes);
    put_u32(&b, 0);
    put_u32(&b, 0);
    for (size_t i = 0; i < 3; i++) { put_u32(&b, 0); put_u32(&b, 0); }   /* nn * 8 bytes */
    for (size_t i = 0; i < 3; i++) put_be16(&b, (uint16_t)lens[i]);
    for (size_t i = 0; i < 3; i++) put_bytes(&b, names[i], lens[i]);
    put_u32(&b, (uint32_t)(sizeof(ents) / sizeof(ents[0])));
    for (size_t i = 0; i < sizeof(ents) / sizeof(ents[0]); i++) {
        put_u32(&b, ents[i].ni);
        put_u32(&b, ents[i].num);
        put_u64(&b, ents[i].hash);
        put_u64(&b, 0);
        put_u64(&b, 0);
    }
    return b;
}

static Buf copy_buf(const Buf *src)
{
    Buf b = {0};
    put_bytes(&b, src->p, src->n);
    return b;
}

static void reset_to(Buf *dst, const Buf *src)
{
    free(dst->p);
    *dst = copy_buf(src);
}

static void set_at(Buf *b, size_t off, const void *src, size_t n)
{
    CHECK(off <= b->n && n <= b->n - off);
    memcpy(b->p + off, src, n);
}
static void set_u8_at(Buf *b, size_t off, uint8_t v) { set_at(b, off, &v, 1); }
static void set_u32_at(Buf *b, size_t off, uint32_t v)
{
    uint8_t t[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    set_at(b, off, t, 4);
}
static void set_be16_at(Buf *b, size_t off, uint16_t v)
{
    uint8_t t[2] = { (uint8_t)(v >> 8), (uint8_t)v };
    set_at(b, off, t, 2);
}

static void check_zero_schema(const PkSchema *s)
{
    CHECK(s->file == NULL && s->str == NULL && s->types == NULL && s->pool == NULL);
    CHECK(s->hash == NULL && s->so_hash == NULL && s->so_name == NULL && s->so_pool == NULL);
    CHECK(s->ntypes == 0 && s->nstr == 0 && s->so_count == 0);
}

static void expect_reject(const char *path, const uint8_t *data, size_t len)
{
    set_file(path, data, len, (int64_t)len, 0);
    PkSchema s;
    int rc = pk_schema_load(&s, path, NULL);
    if (rc == 0) {
        fprintf(stderr, "unexpected accept: %s len=%zu\n", path, len);
        pk_schema_free(&s);
        exit(1);
    }
    check_zero_schema(&s);
    pk_schema_free(&s);
}

static void expect_ok(PkSchema *s, const char *path, const uint8_t *data, size_t len, PkIoStore *g)
{
    set_file(path, data, len, (int64_t)len, 0);
    int rc = pk_schema_load(s, path, g);
    if (rc != 0) {
        fprintf(stderr, "expected accept: %s len=%zu rc=%d\n", path, len, rc);
        exit(1);
    }
}

static void check_schema_fields(const PkSchema *s)
{
    CHECK(s->ntypes == 3 && s->nstr == 9);
    CHECK(pk_schema_find(s, "Base", 0) == 0);
    CHECK(pk_schema_find(s, "Fixture", 0) == 1);
    CHECK(pk_schema_find(s, "Record", 1) == 2);
    CHECK(pk_schema_find(s, "Record", 0) == -1);
    CHECK(pk_schema_find(s, "Fixture", 1) == -1);

    const PkSType *tb = &s->types[0];
    CHECK(!strcmp(tb->name, "Base") && tb->kind == 0 && tb->super == -1);
    CHECK(tb->nprops == 1 && tb->nflat == 2);
    CHECK(!strcmp(tb->props[0].name, "Count") && tb->props[0].type == PKP_INT);
    CHECK(tb->props[0].dim == 2 && tb->props[0].nkids == 0 && tb->props[0].stype == -1);

    const PkSType *tf = &s->types[1];
    CHECK(!strcmp(tf->name, "Fixture") && tf->kind == 0 && tf->super == 0);
    CHECK(tf->nprops == 2 && tf->nflat == 258);
    const PkSProp *p0 = &tf->props[0];
    CHECK(!strcmp(p0->name, "Payload") && p0->type == PKP_STRUCT && p0->dim == 255 && p0->stype == 2);
    CHECK(p0->nkids == 0 && p0->kids == NULL);
    const PkSProp *p1 = &tf->props[1];
    CHECK(!strcmp(p1->name, "Entries") && p1->type == PKP_MAP && p1->dim == 1 && p1->nkids == 2);
    CHECK(p1->kids != NULL);
    CHECK(!strcmp(p1->kids[0].name, "Key") && p1->kids[0].type == PKP_NAME && p1->kids[0].nkids == 0);
    CHECK(!strcmp(p1->kids[1].name, "Value") && p1->kids[1].type == PKP_ENUM);
    CHECK(p1->kids[1].underlying == PKP_UINT16 && p1->kids[1].nkids == 0);

    const PkSType *tr = &s->types[2];
    CHECK(!strcmp(tr->name, "Record") && tr->kind == 1 && tr->super == -1);
    CHECK(tr->nprops == 1 && tr->nflat == 4);
    const PkSProp *ar = &tr->props[0];
    CHECK(!strcmp(ar->name, "Items") && ar->type == PKP_ARRAY && ar->dim == 4 && ar->nkids == 1);
    CHECK(ar->kids != NULL && ar->kids[0].type == PKP_FLOAT && !strcmp(ar->kids[0].name, "Items"));
    CHECK(ar->kids[0].nkids == 0 && ar->kids[0].stype == -1);
}

static PkIoStore store_with_chunk(PkIosChunk *chunk, uint8_t type)
{
    memset(chunk, 0, sizeof(*chunk));
    chunk->type = type;
    PkIoStore g;
    memset(&g, 0, sizeof(g));
    g.chunks = chunk;
    g.chunk_count = 1;
    return g;
}

static void check_positive_schema_and_script(const Buf *base, const Buf *so)
{
    PkSchema s;
    expect_ok(&s, "ok.bin", base->p, base->n, NULL);
    check_schema_fields(&s);
    CHECK(pk_schema_script_name(&s, 100) == NULL);
    pk_schema_free(&s);

    g_so_data = so->p;
    g_so_len = so->n;
    g_so_fail = 0;
    g_so_calls = 0;
    PkIosChunk chunk;
    PkIoStore g = store_with_chunk(&chunk, 5);
    expect_ok(&s, "ok_so.bin", base->p, base->n, &g);
    check_schema_fields(&s);
    CHECK(g_so_calls == 1 && s.so_count == 5);
    const char *n;
    n = pk_schema_script_name(&s, 100); CHECK(n && !strcmp(n, "Actor"));
    n = pk_schema_script_name(&s, 200); CHECK(n && !strcmp(n, "Widget_1"));
    n = pk_schema_script_name(&s, 300); CHECK(n && !strcmp(n, "Thing"));
    n = pk_schema_script_name(&s, 400); CHECK(n && !strcmp(n, "Thing_4294967294"));
    n = pk_schema_script_name(&s, 500); CHECK(n && !strcmp(n, "Actor"));
    CHECK(pk_schema_script_name(&s, 150) == NULL);
    CHECK(pk_schema_script_name(&s, 501) == NULL);
    pk_schema_free(&s);
}

static void check_empty_schema(void)
{
    static const uint8_t empty[] = {
        'P', 'K', 'S', 'C', 1, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0
    };
    PkSchema s;
    expect_ok(&s, "empty.bin", empty, sizeof(empty), NULL);
    CHECK(s.ntypes == 0 && s.nstr == 0 && s.so_count == 0);
    CHECK(pk_schema_find(&s, "Missing", 0) == -1);
    CHECK(pk_schema_script_name(&s, 1) == NULL);
    pk_schema_free(&s);
}

static void check_forward_inheritance(void)
{
    enum { TYPES = 300 };
    Buf b = {0};
    put_bytes(&b, "PKSC", 4);
    put_u32(&b, 1);
    put_u32(&b, TYPES + 1);
    put_u32(&b, TYPES * 5 + 2);
    for (unsigned i = 0; i < TYPES; ++i) {
        char name[5];
        CHECK(snprintf(name, sizeof(name), "T%03u", i) == 4);
        put_cstr(&b, name);
    }
    put_cstr(&b, "x");
    put_u32(&b, TYPES);
    for (unsigned i = 0; i < TYPES; ++i) {
        put_u32(&b, i);
        put_i32(&b, i + 1 < TYPES ? (int32_t)i + 1 : -1);
        put_u8(&b, 0); put_u8(&b, 0); put_u16(&b, 1);
        put_desc(&b, TYPES, PKP_INT, 2, 0, 0, -1);
    }
    PkSchema s;
    expect_ok(&s, "chain.bin", b.p, b.n, NULL);
    CHECK(s.types[0].nflat == TYPES * 2 && s.types[TYPES - 1].nflat == 2);
    pk_schema_free(&s);
    free(b.p);
}

static void check_single_bit_mutations(const Buf *base)
{
    uint8_t *bytes = malloc(base->n);
    CHECK(bytes);
    memcpy(bytes, base->p, base->n);
    set_file("mutation.bin", bytes, base->n, (int64_t)base->n, 0);
    for (size_t i = 0; i < base->n; ++i) {
        for (unsigned bit = 0; bit < 8; ++bit) {
            PkSchema s;
            bytes[i] = (uint8_t)(base->p[i] ^ (1u << bit));
            if (pk_schema_load(&s, "mutation.bin", NULL)) check_zero_schema(&s);
            pk_schema_free(&s);
        }
        bytes[i] = base->p[i];
    }
    free(bytes);
}

static void check_pksc_negatives(const Buf *base)
{
    PkSchema s;
    CHECK(pk_schema_load(&s, "missing.bin", NULL) < 0);
    check_zero_schema(&s);
    pk_schema_free(&s);

    set_file("size_neg.bin", base->p, base->n, -1, 0);
    CHECK(pk_schema_load(&s, "size_neg.bin", NULL) < 0);
    check_zero_schema(&s);
    pk_schema_free(&s);

    set_file("size_big.bin", base->p, base->n, (int64_t)(64u * 1024u * 1024u) + 1, 0);
    CHECK(pk_schema_load(&s, "size_big.bin", NULL) < 0);
    check_zero_schema(&s);
    pk_schema_free(&s);

    set_file("read_err.bin", base->p, base->n, (int64_t)base->n, 1);
    CHECK(pk_schema_load(&s, "read_err.bin", NULL) < 0);
    check_zero_schema(&s);
    pk_schema_free(&s);

    for (size_t cut = 0; cut < base->n; cut++) expect_reject("trunc.bin", base->p, cut);

    Buf c = copy_buf(base);
    set_u8_at(&c, 0, 'X');
    expect_reject("magic.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 4, 2);
    expect_reject("version.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 12, 0xFFFFFFFFu);
    expect_reject("sbytes.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 8, 1000);
    expect_reject("nstr.bin", c.p, c.n);
    reset_to(&c, base);
    set_u8_at(&c, 73, 'X');
    expect_reject("nonul.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 12, 59);
    expect_reject("str_trail.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 74, 0xFFFFFFFFu);
    expect_reject("ntypes_huge.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 74, 0x80000000u);
    expect_reject("ntypes_int32.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 74, 2);
    expect_reject("ntypes_low.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 74, 4);
    expect_reject("ntypes_high.bin", c.p, c.n);
    reset_to(&c, base);
    put_u8(&c, 0);
    expect_reject("trailing.bin", c.p, c.n);

    reset_to(&c, base);
    set_u32_at(&c, 78, 99);
    expect_reject("type_name.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 82, 3);
    expect_reject("super_high.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 82, 0xFFFFFFFEu);
    expect_reject("super_low.bin", c.p, c.n);
    reset_to(&c, base);
    set_u8_at(&c, 86, 2);
    expect_reject("kind.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 82, 0);
    expect_reject("super_self.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 82, 1);
    set_u32_at(&c, 106, 0);
    expect_reject("super_cycle.bin", c.p, c.n);

    reset_to(&c, base);
    set_u32_at(&c, 90, 99);
    expect_reject("prop_name.bin", c.p, c.n);
    reset_to(&c, base);
    set_u8_at(&c, 94, (uint8_t)(PKP_ANSI_STR + 1));
    expect_reject("prop_type.bin", c.p, c.n);
    reset_to(&c, base);
    set_u8_at(&c, 157, 255);
    expect_reject("prop_under.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 122, 99);
    expect_reject("prop_stype_high.bin", c.p, c.n);
    reset_to(&c, base);
    set_u32_at(&c, 122, 0xFFFFFFFEu);
    expect_reject("prop_stype_low.bin", c.p, c.n);
    reset_to(&c, base);
    set_u8_at(&c, 132, 1);
    expect_reject("map_kids.bin", c.p, c.n);
    reset_to(&c, base);
    set_u8_at(&c, 180, 0);
    expect_reject("array_kids.bin", c.p, c.n);
    reset_to(&c, base);
    set_u8_at(&c, 96, 1);
    expect_reject("prim_kids.bin", c.p, c.n);

    /* 70 nested ARRAY descriptors exceed the 64-level descriptor bound. */
    Buf deep = {0};
    put_bytes(&deep, "PKSC", 4);
    put_u32(&deep, 1);
    put_u32(&deep, 2);
    put_u32(&deep, 11);
    put_cstr(&deep, "Root");
    put_cstr(&deep, "Inner");
    put_u32(&deep, 1);
    put_u32(&deep, 0);
    put_i32(&deep, -1);
    put_u8(&deep, 0);
    put_u8(&deep, 0);
    put_u16(&deep, 1);
    for (int i = 0; i < 70; i++) put_desc(&deep, 1, PKP_ARRAY, 1, 1, 0, -1);
    put_desc(&deep, 1, PKP_INT, 1, 0, 0, -1);
    expect_reject("deep.bin", deep.p, deep.n);
    free(deep.p);
    free(c.p);
}

static void check_script_negative_ignored(const Buf *base, const char *label,
                                          const uint8_t *so, size_t so_len)
{
    (void)label;
    g_so_data = so;
    g_so_len = so_len;
    g_so_fail = 0;
    g_so_calls = 0;
    PkIosChunk chunk;
    PkIoStore g = store_with_chunk(&chunk, 5);
    PkSchema s;
    expect_ok(&s, "opt_so.bin", base->p, base->n, &g);
    CHECK(g_so_calls == 1 && s.so_count == 0);
    CHECK(pk_schema_script_name(&s, 100) == NULL);
    check_schema_fields(&s);
    pk_schema_free(&s);
}

static void check_script_negatives(const Buf *base, const Buf *so)
{
    /* Missing type-5 chunk and failing chunk read leave the schema usable. */
    PkIosChunk chunk;
    PkIoStore g = store_with_chunk(&chunk, 1);
    g_so_calls = 0;
    PkSchema s;
    expect_ok(&s, "no_so.bin", base->p, base->n, &g);
    CHECK(g_so_calls == 0 && s.so_count == 0);
    CHECK(pk_schema_script_name(&s, 100) == NULL);
    check_schema_fields(&s);
    pk_schema_free(&s);

    g = store_with_chunk(&chunk, 5);
    g_so_fail = 1;
    g_so_calls = 0;
    expect_ok(&s, "so_fail.bin", base->p, base->n, &g);
    CHECK(g_so_calls == 1 && s.so_count == 0);
    check_schema_fields(&s);
    pk_schema_free(&s);
    g_so_fail = 0;

    /* Empty IoStore. */
    memset(&g, 0, sizeof(g));
    expect_ok(&s, "so_empty_store.bin", base->p, base->n, &g);
    CHECK(s.so_count == 0);
    pk_schema_free(&s);

    static const size_t cuts[] = { 0, 15, 16, 39, 40, 45, 46, 61, 62, 65, 66, 100, 225 };
    for (size_t i = 0; i < sizeof(cuts) / sizeof(cuts[0]); i++)
        check_script_negative_ignored(base, "so_cut", so->p, cuts[i]);

    Buf c = copy_buf(so);
    set_u32_at(&c, 0, 0xFFFFFFFFu);
    check_script_negative_ignored(base, "so_nn_huge", c.p, c.n);

    reset_to(&c, so);
    set_be16_at(&c, 40, 0x7FFFu);
    check_script_negative_ignored(base, "so_name_long", c.p, c.n);

    reset_to(&c, so);
    set_u32_at(&c, 62, 0xFFFFFFFFu);
    check_script_negative_ignored(base, "so_cnt_huge", c.p, c.n);

    /* nn == 0 with a non-zero entry count is invalid. */
    Buf z = {0};
    put_u32(&z, 0);
    put_u32(&z, 0);
    put_u32(&z, 0);
    put_u32(&z, 0);
    put_u32(&z, 1);
    put_u32(&z, 0); put_u32(&z, 0); put_u64(&z, 1); put_u64(&z, 0); put_u64(&z, 0);
    check_script_negative_ignored(base, "so_nn0", z.p, z.n);

    /* Duplicate long names would expand the name pool beyond its input bound. */
    Buf p = {0};
    put_u32(&p, 1);
    put_u32(&p, 30000);
    put_u32(&p, 0);
    put_u32(&p, 0);
    put_u32(&p, 0); put_u32(&p, 0);
    put_be16(&p, 30000);
    for (int i = 0; i < 30000; i++) put_u8(&p, 'A');
    put_u32(&p, 1000);
    for (uint32_t i = 0; i < 1000; i++) {
        put_u32(&p, 0); put_u32(&p, 0); put_u64(&p, (uint64_t)i + 1);
        put_u64(&p, 0); put_u64(&p, 0);
    }
    check_script_negative_ignored(base, "so_pool", p.p, p.n);

    free(p.p);
    free(z.p);
    free(c.p);
}

int main(void)
{
    Buf base = make_pksc();
    Buf so = make_so();
    check_empty_schema();
    check_forward_inheritance();
    check_positive_schema_and_script(&base, &so);
    check_pksc_negatives(&base);
    check_single_bit_mutations(&base);
    check_script_negatives(&base, &so);
    free(base.p);
    free(so.p);
    puts("PASS schema hardening: PKSC v1 positive/negative and optional ScriptObjects");
    return 0;
}
