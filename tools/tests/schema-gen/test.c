#include "pk_schema_gen.h"
#include "pk_uprops.h"
#include "pk_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* Only PkFile's storage backend is replaced. The PKSC parser is unmodified. */
struct PkFile { FILE *stream; };
PkFile *pk_file_open(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    PkFile *p = malloc(sizeof(*p));
    CHECK(p);
    p->stream = f;
    return p;
}
int64_t pk_file_size(PkFile *p)
{
    CHECK(fseek(p->stream, 0, SEEK_END) == 0);
    return ftell(p->stream);
}
int pk_file_read_at(PkFile *p, int64_t off, void *dst, size_t len)
{
    return fseek(p->stream, (long)off, SEEK_SET) == 0 && fread(dst, 1, len, p->stream) == len ? 0 : -1;
}
void pk_file_close(PkFile *p) { fclose(p->stream); free(p); }
int pk_ios_read_all(PkIoStore *g, uint32_t i, uint8_t **out, size_t *n)
{
    (void)g; (void)i; (void)out; (void)n;
    CHECK(0); /* global_ios == NULL for this fixture */
    return -1;
}

enum { PE = 0x80, OPT = PE + 24, SEC = OPT + 0xf0, END = 0x1200 };
static uint8_t fixture[END];
static const uint64_t base = UINT64_C(0x140000000);
static void put(size_t off, uint64_t v, size_t n)
{
    CHECK(off <= END && n <= END - off);
    for (size_t i = 0; i < n; ++i) fixture[off + i] = (uint8_t)(v >> (8 * i));
}
static size_t raw(unsigned rva)
{
    if (rva >= 0x3000) return 0x1000 + rva - 0x3000;
    if (rva >= 0x2000) return 0x600 + rva - 0x2000;
    return 0x400 + rva - 0x1000;
}
static void ptr(unsigned at, unsigned target) { put(raw(at), base + target, 8); }
static void str(unsigned at, const char *s) { memcpy(fixture + raw(at), s, strlen(s) + 1); }
static void wide(unsigned at, const char *s)
{
    for (size_t i = 0; i < strlen(s); ++i) put(raw(at) + i * 2, (uint8_t)s[i], 2);
}
static void section(size_t off, const char *name, unsigned rva, unsigned len, unsigned disk)
{
    memcpy(fixture + off, name, strlen(name));
    put(off + 8, len, 4);
    put(off + 12, rva, 4);
    put(off + 16, len, 4);
    put(off + 20, disk, 4);
}
static void prop(unsigned at, unsigned name, unsigned type, unsigned dim, unsigned fn)
{
    ptr(at, name);
    put(raw(at) + 24, type, 1);
    put(raw(at) + 48, dim, 2);
    if (fn) ptr(at + 56, fn);
}
static void image(void)
{
    memset(fixture, 0, sizeof(fixture));
    memcpy(fixture, "MZ", 2);
    put(0x3c, PE, 4);
    memcpy(fixture + PE, "PE", 2);
    put(PE + 4, 0x8664, 2);
    put(PE + 6, 3, 2);
    put(PE + 20, 0xf0, 2);
    put(OPT, 0x20b, 2);
    put(OPT + 24, base, 8);
    put(OPT + 32, 0x1000, 4);
    put(OPT + 36, 0x200, 4);
    put(OPT + 56, 0x4000, 4);
    put(OPT + 60, 0x400, 4);
    put(OPT + 108, 16, 4);
    section(SEC, ".text", 0x1000, 0x200, 0x400);
    section(SEC + 40, ".rdata", 0x2000, 0xa00, 0x600);
    section(SEC + 80, ".data", 0x3000, 0x200, 0x1000);

    /* Two compiled-in registrations, followed by class and struct parameters. */
    ptr(0x2000, 0x1000); ptr(0x2008, 0x2400); ptr(0x2010, 0x3000);
    ptr(0x2018, 0x1020); ptr(0x2020, 0x2420); ptr(0x2028, 0x3010);
    wide(0x2400, "UFixture"); wide(0x2420, "ABase");
    ptr(0x2040, 0x1000); ptr(0x2050, 0x3040); ptr(0x2058, 0x30a0);
    ptr(0x2068, 0x2120);
    put(raw(0x2078), 1 | (5u << 15), 4);
    ptr(0x2080, 0x1020); ptr(0x2090, 0x3040); ptr(0x2098, 0x30a8);
    put(raw(0x20b8), 1, 4);
    ptr(0x30a0, 0x1020); ptr(0x30a8, 0x1040);

    /* Reverse traversal sees Map -> key -> value Enum -> UnderlyingType. */
    ptr(0x2120, 0x2200); ptr(0x2128, 0x2240); ptr(0x2130, 0x2280);
    ptr(0x2138, 0x22c0); ptr(0x2140, 0x2300);
    prop(0x2200, 0x2470, PKP_STRUCT, 300, 0x1040);
    prop(0x2240, 0x2480, PKP_UINT16, 1, 0);
    prop(0x2280, 0x2490, PKP_ENUM, 1, 0);
    prop(0x22c0, 0x24a0, PKP_NAME, 1, 0);
    prop(0x2300, 0x24b0, PKP_MAP, 1, 0);
    str(0x2460, "Record"); str(0x2470, "Payload"); str(0x2480, "UnderlyingType");
    str(0x2490, "Value"); str(0x24a0, "Key"); str(0x24b0, "Entries");
    ptr(0x20c0, 0x1060); ptr(0x20d8, 0x2460);
    put(raw(0x20e8), UINT64_C(0x400100000), 8); /* align=4, size=16, n=0 */
    put(raw(0x1040), 0xe9, 1); put(raw(0x1041), 0x1060 - 0x1045, 4);
    put(raw(0x1060), 0x058d4c, 3); put(raw(0x1063), 0x20c0 - 0x1067, 4);

    /* A weaker duplicate class in .data must not replace the first candidate. */
    ptr(0x3100, 0x1000); ptr(0x3110, 0x3040); put(raw(0x3138), 1, 4);
}

static void save(const char *path, const uint8_t *b, size_t n)
{
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(b, 1, n, f) == n && fclose(f) == 0);
}
static void progress(int p, void *opaque)
{
    int *prev = opaque;
    CHECK(p > *prev && p <= 100);
    *prev = p;
}
static void reject(size_t len, const char *reason)
{
    char err[192];
    int prev = -1;
    save("fixture.exe", fixture, len);
    CHECK(pk_schema_generate_from_exe("fixture.exe", "schema.bin", progress, &prev, err, sizeof(err)) == -1);
    CHECK(prev < 100 && strstr(err, reason));
    FILE *f = fopen("schema.bin", "rb");
    CHECK(f && fgetc(f) == 'P');
    fclose(f);
    f = fopen("schema.bin.tmp", "rb");
    CHECK(!f);
}

static void check_bytes(void)
{
#define LE32(v) ((uint32_t)(v) & 255u), (((uint32_t)(v) >> 8) & 255u), \
                (((uint32_t)(v) >> 16) & 255u), (((uint32_t)(v) >> 24) & 255u)
    /* Hand-encoded reference: output fields and order specified by schema_pack.py. */
    static const uint8_t expected[] = {
        'P', 'K', 'S', 'C', LE32(1), LE32(7), LE32(46),
        'F','i','x','t','u','r','e',0, 'P','a','y','l','o','a','d',0,
        'E','n','t','r','i','e','s',0, 'K','e','y',0, 'V','a','l','u','e',0,
        'B','a','s','e',0, 'R','e','c','o','r','d',0,
        LE32(3),
        LE32(0), LE32(1), 0, 0, 2, 0,
        LE32(1), 25, 255, 0, 0, LE32(2),
        LE32(2), 23, 1, 2, 0, LE32(-1),
        LE32(3), 20, 1, 0, 0, LE32(-1),
        LE32(4), 30, 1, 0, 5, LE32(-1),
        LE32(5), LE32(-1), 0, 0, 0, 0,
        LE32(6), LE32(-1), 1, 0, 0, 0
    };
#undef LE32
    uint8_t got[sizeof(expected)];
    FILE *f = fopen("schema.bin", "rb");
    CHECK(f && fread(got, 1, sizeof(got), f) == sizeof(got));
    CHECK(!memcmp(got, expected, sizeof(got)) && fgetc(f) == EOF && !ferror(f));
    CHECK(fclose(f) == 0);
}

int main(void)
{
    char err[192];
    int prev = -1;
    image();
    save("fixture.exe", fixture, sizeof(fixture));
    save("schema.bin", (const uint8_t *)"previous", 8);
    int rc = pk_schema_generate_from_exe("fixture.exe", "schema.bin", progress, &prev, err, sizeof(err));
    if (rc) fprintf(stderr, "generation failed: %s\n", err);
    CHECK(rc == 0 && prev == 100 && !err[0]);
    check_bytes();

    PkSchema s;
    CHECK(pk_schema_load(&s, "schema.bin", NULL) == 0);
    CHECK(s.ntypes == 3 && s.nstr == 7);
    int f = pk_schema_find(&s, "Fixture", 0);
    CHECK(f == 0 && s.types[f].super == pk_schema_find(&s, "Base", 0) && s.types[f].super == 1);
    CHECK(s.types[f].nprops == 2 && s.types[f].nflat == 256);
    const PkSProp *p = s.types[f].props;
    CHECK(!strcmp(p[0].name, "Payload") && p[0].type == PKP_STRUCT && p[0].dim == 255);
    CHECK(p[0].stype == pk_schema_find(&s, "Record", 1) && p[0].stype == 2);
    CHECK(!strcmp(p[1].name, "Entries") && p[1].type == PKP_MAP && p[1].nkids == 2);
    CHECK(!strcmp(p[1].kids[0].name, "Key") && p[1].kids[0].type == PKP_NAME);
    CHECK(!strcmp(p[1].kids[1].name, "Value") && p[1].kids[1].type == PKP_ENUM);
    CHECK(p[1].kids[1].underlying == PKP_UINT16);
    CHECK(!strcmp(s.str[0], "Fixture") && !strcmp(s.str[1], "Payload") &&
          !strcmp(s.str[2], "Entries") && !strcmp(s.str[3], "Key") &&
          !strcmp(s.str[4], "Value") && !strcmp(s.str[5], "Base") && !strcmp(s.str[6], "Record"));
    pk_schema_free(&s);

    fixture[0] = 0; reject(sizeof(fixture), "MZ");
    image(); reject(0xa0, "optional");
    image(); reject(END - 1, "section");
    image(); put(PE + 4, 0xaa64, 2); reject(sizeof(fixture), "AMD64");
    image(); put(SEC + 12, 0xfffffff0, 4); reject(sizeof(fixture), "section");
    image(); ptr(0x2140, 0xfffffff0); reject(sizeof(fixture), "property");
    image(); ptr(0x2300, 0x29ff); fixture[raw(0x29ff)] = 'X'; reject(sizeof(fixture), "property name");
    image(); put(raw(0x2200) + 24, 63, 1); reject(sizeof(fixture), "generation flag");
    image(); ptr(0x30a0, 0x1000); reject(sizeof(fixture), "cycle");

    image();
    save("fixture.exe", fixture, sizeof(fixture));
    save("schema.bin.tmp", (const uint8_t *)"busy", 4);
    CHECK(pk_schema_generate_from_exe("fixture.exe", "schema.bin", NULL, NULL, err, sizeof(err)) == -1);
    CHECK(strstr(err, ".tmp"));
    FILE *tmp = fopen("schema.bin.tmp", "rb");
    CHECK(tmp && fgetc(tmp) == 'b' && fclose(tmp) == 0 && remove("schema.bin.tmp") == 0);
    check_bytes();

    static const uint8_t unary[] = { PKP_ARRAY, PKP_SET, PKP_OPTIONAL };
    for (size_t i = 0; i < sizeof(unary); ++i) {
        image();
        put(raw(0x2078), 1 | (4u << 15), 4);
        ptr(0x2138, 0x2300);
        put(raw(0x2300) + 24, unary[i], 1);
        save("fixture.exe", fixture, sizeof(fixture));
        CHECK(pk_schema_generate_from_exe("fixture.exe", "schema.bin", NULL, NULL, NULL, 0) == 0);
        CHECK(pk_schema_load(&s, "schema.bin", NULL) == 0);
        f = pk_schema_find(&s, "Fixture", 0);
        CHECK(f == 0 && s.types[f].nprops == 2);
        p = &s.types[f].props[1];
        CHECK(p->type == unary[i] && p->nkids == 1 && p->kids[0].type == PKP_ENUM &&
              p->kids[0].underlying == PKP_UINT16);
        pk_schema_free(&s);
    }
    CHECK(remove("fixture.exe") == 0 && remove("schema.bin") == 0);
    puts("PASS schema-gen: PKSC v1 and malformed PE cases");
    return 0;
}
