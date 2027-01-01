#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#endif

#include "pk_schema_gen.h"
#include "pk_uprops.h" /* PKP_* are the on-disk EPropertyGenFlags IDs. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

/* UE 5.6 / AMD64 layout and discovery order: upstream tools/exe_reflect.py,
 * tools/exe_pe.py and tools/schema_pack.py at 363415f6fb0090e865e8eb30593229742457296f.
 * The LEA scan reads bytes as data; it never executes any part of the image. */
enum {
    MAX_SECTIONS = 96, MAX_TYPES = 32768, MAX_PROPS = 524288,
    MAX_NAMES = 262144, MAX_STRING_BYTES = 16 * 1024 * 1024,
    MAX_KEYS = 262144, MAX_PROBES = 256, MAX_TYPE_DEPTH = 256,
    MAX_IMAGE_BYTES = 1024 * 1024 * 1024, NAME_LEN = 256
};
#define NONE UINT32_MAX
#define NOT_FOUND (NONE - 1)

typedef struct { uint64_t va; uint32_t vsize, raw, disk, backed; } Section;
enum { TEXT, RDATA, DATA };
typedef struct {
    const uint8_t *b;
    size_t size;
    Section sec[MAX_SECTIONS];
    unsigned nsec, required[3];
} Pe;

typedef struct { uint64_t va; uint32_t id; } Entry;
typedef struct { Entry *slot; uint32_t count, cap; } AddrMap;

typedef struct {
    uint32_t off, hash, output, type[2];
} Name;
typedef struct {
    Name *name;
    uint32_t count, cap, slot_cap, *slot;
    char *blob;
    uint32_t bytes, blob_cap;
} Names;

typedef struct {
    uint32_t name, struct_name, kid[2];
    uint8_t gen, dim, nkids, underlying, hidden;
} Prop;
typedef struct {
    uint64_t va;
    uint32_t name, super, first;
    uint16_t nraw, nprops;
    uint8_t kind;
} Candidate;
enum { CLASS, STRUCT };

typedef struct {
    Pe pe;
    AddrMap registration, params, target;
    Names names;
    Candidate *candidate;
    Prop *prop;
    uint32_t ncandidate, candidate_cap, nprop, prop_cap;
    uint32_t *chosen, *strings;
    uint32_t ntypes, nstrings, string_bytes;
    const char *error;
} Gen;

static int fail(Gen *g, const char *why)
{
    g->error = why;
    return -1;
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32;
}

static int pe_map(Pe *p, const char *path)
{
#ifdef _WIN32
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return -1;
    LARGE_INTEGER n;
    if (GetFileSizeEx(f, &n) && n.QuadPart > 0 && n.QuadPart <= MAX_IMAGE_BYTES) {
        HANDLE map = CreateFileMappingA(f, NULL, PAGE_READONLY, 0, 0, NULL);
        if (map) {
            p->b = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
            p->size = (size_t)n.QuadPart;
            CloseHandle(map);
        }
    }
    CloseHandle(f);
#else
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 &&
        st.st_size <= MAX_IMAGE_BYTES) {
        p->size = (size_t)st.st_size;
        void *map = mmap(NULL, p->size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (map != MAP_FAILED) p->b = map;
    }
    close(fd);
#endif
    return p->b ? 0 : -1;
}

static const uint8_t *file_at(const Pe *p, size_t off, size_t n)
{
    return off <= p->size && n <= p->size - off ? p->b + off : NULL;
}

static int overlaps(uint64_t a, uint32_t na, uint64_t b, uint32_t nb)
{
    return na && nb && a < b + nb && b < a + na;
}

static int pe_headers(Gen *g)
{
    Pe *p = &g->pe;
    const uint8_t *dos = file_at(p, 0, 64);
    if (!dos || memcmp(dos, "MZ", 2)) return fail(g, "missing or truncated MZ header");
    const uint32_t peoff = rd32(dos + 0x3c);
    const uint8_t *coff = file_at(p, peoff, 24);
    if (peoff < 64 || !coff || memcmp(coff, "PE\0\0", 4)) return fail(g, "invalid PE signature/header");
    if (rd16(coff + 4) != 0x8664) return fail(g, "PE machine must be AMD64");
    p->nsec = rd16(coff + 6);
    const unsigned optsize = rd16(coff + 20);
    const size_t optoff = (size_t)peoff + 24;
    const uint8_t *opt = file_at(p, optoff, optsize);
    if (!opt || optsize < 112 || rd16(opt) != 0x20b ||
        rd32(opt + 108) > (optsize - 112) / 8)
        return fail(g, "invalid PE32+ optional header");

    const uint64_t base = rd64(opt + 24);
    const uint32_t image = rd32(opt + 56), headers = rd32(opt + 60);
    const size_t sec_off = optoff + optsize, sec_bytes = (size_t)p->nsec * 40;
    const uint8_t *h = file_at(p, sec_off, sec_bytes);
    if (!base || base > UINT64_MAX - image || !image || headers > image ||
        headers > p->size || !p->nsec || p->nsec > MAX_SECTIONS ||
        !h || sec_off + sec_bytes > headers)
        return fail(g, "invalid PE section table");

    const char section_names[3][8] = { ".text", ".rdata", ".data" };
    for (unsigned k = 0; k < 3; ++k) p->required[k] = MAX_SECTIONS;
    for (unsigned i = 0; i < p->nsec; ++i, h += 40) {
        Section *s = &p->sec[i];
        const uint32_t rva = rd32(h + 12);
        s->vsize = rd32(h + 8);
        s->disk = rd32(h + 16);
        s->raw = rd32(h + 20);
        s->backed = s->vsize < s->disk ? s->vsize : s->disk;
        if (rva > image || s->vsize > image - rva || (s->vsize && rva < headers) ||
            (s->disk && (s->raw < headers || !file_at(p, s->raw, s->disk))))
            return fail(g, "PE section outside image/file");
        s->va = base + rva;
        for (unsigned j = 0; j < i; ++j) {
            const Section *prior = &p->sec[j];
            if (overlaps(s->va, s->vsize, prior->va, prior->vsize) ||
                overlaps(s->raw, s->disk, prior->raw, prior->disk))
                return fail(g, "overlapping PE sections");
        }
        for (unsigned k = 0; k < 3; ++k) {
            if (memcmp(h, section_names[k], 8)) continue;
            if (p->required[k] != MAX_SECTIONS || !s->backed)
                return fail(g, "duplicate or unbacked required PE section");
            p->required[k] = i;
        }
    }
    for (unsigned k = 0; k < 3; ++k)
        if (p->required[k] == MAX_SECTIONS) return fail(g, "missing .text/.rdata/.data section");
    const Section *t = &p->sec[p->required[TEXT]];
    if (t->va + t->vsize > p->sec[p->required[RDATA]].va ||
        t->va + t->vsize > p->sec[p->required[DATA]].va)
        return fail(g, "unsupported PE section order");
    return 0;
}

static int in_sec(const Section *s, uint64_t va)
{
    return va >= s->va && va - s->va < s->vsize;
}

/* Return only file-backed bytes, never cross the end of one section. */
static const uint8_t *sec_at(const Pe *p, const Section *s, uint64_t va, size_t *avail)
{
    if (va < s->va || va - s->va >= s->backed) return NULL;
    const size_t off = (size_t)(va - s->va);
    *avail = s->backed - off;
    return p->b + s->raw + off;
}

static const uint8_t *at_va(const Pe *p, uint64_t va, size_t *avail)
{
    if (!va) return NULL;
    for (unsigned i = 0; i < p->nsec; ++i) {
        const uint8_t *b = sec_at(p, &p->sec[i], va, avail);
        if (b) return b;
    }
    return NULL;
}

static const uint8_t *span_va(const Pe *p, uint64_t va, size_t n)
{
    size_t avail;
    const uint8_t *b = at_va(p, va, &avail);
    return b && n <= avail ? b : NULL;
}

/* Bit masks encode the upstream aligned pointer-pattern scan. */
enum { Z = 1, T = 2, R = 4, D = 8, OTHER = 16 };
static unsigned pointer_kind(const Pe *p, uint64_t va)
{
    if (!va) return Z;
    if (in_sec(&p->sec[p->required[TEXT]], va)) return T;
    if (in_sec(&p->sec[p->required[RDATA]], va)) return R;
    if (in_sec(&p->sec[p->required[DATA]], va)) return D;
    return OTHER;
}

static void *reserve(void *old, uint32_t *cap, uint32_t need, uint32_t limit, size_t width)
{
    if (need <= *cap) return old;
    if (need > limit) return NULL;
    uint32_t n = *cap ? *cap : 64;
    while (n < need) n *= 2;
    void *next = realloc(old, (size_t)n * width);
    if (next) *cap = n;
    return next;
}

static uint32_t addr_slot(uint64_t key, uint32_t cap)
{
    key ^= key >> 33;
    key *= UINT64_C(0xff51afd7ed558ccd);
    return (uint32_t)(key ^ (key >> 33)) & (cap - 1);
}

static uint32_t addr_get(const AddrMap *m, uint64_t va)
{
    if (!m->cap || !va) return NONE;
    uint32_t i = addr_slot(va, m->cap);
    for (unsigned probe = 0; probe < MAX_PROBES && m->slot[i].va; ++probe, i = (i + 1) & (m->cap - 1))
        if (m->slot[i].va == va) return m->slot[i].id;
    return NONE;
}

static int addr_place(Entry *slot, uint32_t cap, Entry e)
{
    uint32_t i = addr_slot(e.va, cap);
    for (unsigned probe = 0; probe < MAX_PROBES; ++probe, i = (i + 1) & (cap - 1)) {
        if (slot[i].va) continue;
        slot[i] = e;
        return 0;
    }
    return -1;
}

/* Call only for absent, nonzero keys. */
static int addr_add(Gen *g, AddrMap *m, uint64_t va, uint32_t id)
{
    if (m->count == MAX_KEYS) return fail(g, "reflection address limit exceeded");
    if (m->count * 2 >= m->cap) {
        const uint32_t n = m->cap ? m->cap * 2 : 128;
        Entry *slot = calloc(n, sizeof(*slot));
        if (!slot) return fail(g, "out of memory for reflection addresses");
        for (uint32_t i = 0; i < m->cap; ++i) {
            if (m->slot[i].va && addr_place(slot, n, m->slot[i])) {
                free(slot);
                return fail(g, "reflection address table saturated");
            }
        }
        free(m->slot);
        m->slot = slot;
        m->cap = n;
    }
    if (addr_place(m->slot, m->cap, (Entry){ va, id }))
        return fail(g, "reflection address table saturated");
    ++m->count;
    return 0;
}

static int name_place(uint32_t *slot, uint32_t cap, uint32_t hash, uint32_t id)
{
    uint32_t i = hash & (cap - 1);
    for (unsigned probe = 0; probe < MAX_PROBES; ++probe, i = (i + 1) & (cap - 1)) {
        if (slot[i]) continue;
        slot[i] = id + 1;
        return 0;
    }
    return -1;
}

static const char *name_text(const Names *n, uint32_t id)
{
    return n->blob + n->name[id].off;
}

static uint32_t name_intern(Gen *g, const char *s)
{
    Names *n = &g->names;
    uint32_t h = 2166136261u;
    for (const char *p = s; *p; ++p) h = (h ^ (uint8_t)*p) * 16777619u;
    if (n->slot_cap) {
        uint32_t i = h & (n->slot_cap - 1);
        for (unsigned probe = 0; probe < MAX_PROBES && n->slot[i]; ++probe, i = (i + 1) & (n->slot_cap - 1)) {
            const uint32_t id = n->slot[i] - 1;
            if (n->name[id].hash == h && !strcmp(name_text(n, id), s)) return id;
        }
    }
    if (n->count * 2 >= n->slot_cap && n->count < MAX_NAMES) {
        const uint32_t cap = n->slot_cap ? n->slot_cap * 2 : 128;
        uint32_t *slot = calloc(cap, sizeof(*slot));
        if (!slot) goto memory;
        for (uint32_t j = 0; j < n->count; ++j) {
            if (name_place(slot, cap, n->name[j].hash, j)) {
                free(slot);
                goto full;
            }
        }
        free(n->slot);
        n->slot = slot;
        n->slot_cap = cap;
    }
    const uint32_t len = (uint32_t)strlen(s) + 1;
    Name *names = reserve(n->name, &n->cap, n->count + 1, MAX_NAMES, sizeof(*names));
    if (!names) goto memory;
    n->name = names;
    char *blob = reserve(n->blob, &n->blob_cap, n->bytes + len, MAX_STRING_BYTES, 1);
    if (!blob) goto memory;
    n->blob = blob;
    if (name_place(n->slot, n->slot_cap, h, n->count)) goto full;
    memcpy(blob + n->bytes, s, len);
    n->name[n->count] = (Name){ n->bytes, h, NONE, { NONE, NONE } };
    n->bytes += len;
    return n->count++;
memory:
    fail(g, "reflection names exceed memory/size budget");
    return NONE;
full:
    fail(g, "reflection name table saturated");
    return NONE;
}

static int utf8_name(const uint8_t *s, size_t n)
{
    for (size_t i = 0; i < n;) {
        uint32_t v = s[i++];
        if (v < 0x80) {
            if (v < 0x20 || v == 0x7f) return 0;
            continue;
        }
        unsigned more;
        uint32_t min;
        if (v >= 0xc2 && v <= 0xdf) { v &= 0x1f; more = 1; min = 0x80; }
        else if (v >= 0xe0 && v <= 0xef) { v &= 0x0f; more = 2; min = 0x800; }
        else if (v >= 0xf0 && v <= 0xf4) { v &= 0x07; more = 3; min = 0x10000; }
        else return 0;
        if (more > n - i) return 0;
        for (; more; --more) {
            const uint8_t b = s[i++];
            if ((b & 0xc0) != 0x80) return 0;
            v = (v << 6) | (b & 0x3f);
        }
        if (v < min || v > 0x10ffff || (v >= 0x7f && v <= 0x9f) ||
            (v >= 0xd800 && v <= 0xdfff)) return 0;
    }
    return 1;
}

static const char *pe_name(const Pe *p, uint64_t va, size_t max)
{
    size_t avail;
    const uint8_t *b = at_va(p, va, &avail);
    if (!b) return NULL;
    const uint8_t *end = memchr(b, 0, avail < max ? avail : max);
    return end && end != b && utf8_name(b, (size_t)(end - b)) ? (const char *)b : NULL;
}

static int struct_name_ok(const char *s)
{
    if (!s) return 0;
    int alnum = 0;
    for (; *s; ++s) {
        if ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') ||
            (*s >= '0' && *s <= '9')) alnum = 1;
        else if (*s != '_') return 0;
    }
    return alnum;
}

static int class_name(const Pe *p, uint64_t va, char *out)
{
    size_t avail;
    const uint8_t *b = sec_at(p, &p->sec[p->required[RDATA]], va, &avail);
    if (!b || avail < 6 || (rd16(b) != 'U' && rd16(b) != 'A') ||
        rd16(b + 2) < 'A' || rd16(b + 2) > 'Z') return 0;
    for (size_t i = 1; i < NAME_LEN && i < avail / 2; ++i) {
        const uint16_t ch = rd16(b + i * 2);
        out[i - 1] = (char)ch;
        if (!ch) return 1;
        if (ch < 32 || ch > 126) return 0;
    }
    return 0;
}

static int scan_registrations(Gen *g)
{
    const Pe *p = &g->pe;
    for (unsigned k = RDATA; k <= DATA; ++k) {
        const Section *s = &p->sec[p->required[k]];
        const uint8_t *b = p->b + s->raw;
        for (size_t i = 0; i + 24 <= s->backed; i += 8) {
            const uint64_t f = rd64(b + i), w = rd64(b + i + 8);
            if (pointer_kind(p, f) != T || pointer_kind(p, w) != R ||
                pointer_kind(p, rd64(b + i + 16)) != D || addr_get(&g->registration, f) != NONE)
                continue;
            char name[NAME_LEN];
            if (!class_name(p, w, name)) continue;
            const uint32_t id = name_intern(g, name);
            if (id == NONE || addr_add(g, &g->registration, f, id)) return -1;
        }
    }
    return 0;
}

static int param_array(const Pe *p, uint64_t arr, unsigned n)
{
    if (!n) return !arr;
    const unsigned sample = n < 3 ? n : 3;
    const uint8_t *a = span_va(p, arr, sample * 8);
    if (!a) return 0;
    for (unsigned j = 0; j < sample; ++j) {
        const uint8_t *q = span_va(p, rd64(a + j * 8), 8);
        if (!q || !pe_name(p, rd64(q), 200)) return 0;
    }
    return 1;
}

static int add_candidate(Gen *g, uint64_t va, uint32_t name, unsigned kind, unsigned n)
{
    Candidate *c = reserve(g->candidate, &g->candidate_cap, g->ncandidate + 1, MAX_TYPES, sizeof(*c));
    if (!c) return fail(g, "reflection types exceed memory/size budget");
    g->candidate = c;
    c[g->ncandidate] = (Candidate){ va, name, NONE, 0, (uint16_t)n, 0, (uint8_t)kind };
    if (addr_add(g, &g->params, va, g->ncandidate)) return -1;
    ++g->ncandidate;
    return 0;
}

static int scan_params(Gen *g)
{
    const Pe *p = &g->pe;
    for (unsigned k = RDATA; k <= DATA; ++k) {
        const Section *s = &p->sec[p->required[k]];
        const uint8_t *b = p->b + s->raw;
        for (size_t i = 0; i + 48 <= s->backed; i += 8) {
            const uint8_t *q = b + i;
            const uint64_t f = rd64(q);
            if (pointer_kind(p, f) != T) continue;
            const unsigned k1 = pointer_kind(p, rd64(q + 8)), k2 = pointer_kind(p, rd64(q + 16));
            const unsigned k3 = pointer_kind(p, rd64(q + 24)), k4 = pointer_kind(p, rd64(q + 32));
            if (i + 64 <= s->backed && (k1 & (Z | R)) && (k2 & (R | D)) &&
                (k3 & (D | Z)) && (k4 & (Z | R | D)) &&
                (pointer_kind(p, rd64(q + 40)) & (Z | R | D)) &&
                (pointer_kind(p, rd64(q + 48)) & (Z | R | D))) {
                const uint32_t id = addr_get(&g->registration, f);
                const uint32_t bits = rd32(q + 56);
                const unsigned n = (bits >> 15) & 0x7ff;
                if (id != NONE && (bits & 15) && param_array(p, rd64(q + 40), n) &&
                    add_candidate(g, s->va + i, id, CLASS, n)) return -1;
            }
            if ((k1 & (T | Z)) && (k2 & (T | Z)) && k3 == R && (k4 & (R | D | Z))) {
                const unsigned n = rd16(q + 40), align = q[44];
                if (!align || (align & (align - 1)) || align > 64 || !rd16(q + 42) || n > 2000)
                    continue;
                const char *name = pe_name(p, rd64(q + 24), 128);
                if (!struct_name_ok(name) || !param_array(p, rd64(q + 32), n)) continue;
                const uint32_t id = name_intern(g, name);
                if (id == NONE || add_candidate(g, s->va + i, id, STRUCT, n)) return -1;
            }
        }
    }
    return g->ncandidate ? 0 : fail(g, "no supported UE reflection tables in PE");
}

static uint64_t rel32(uint64_t next, const uint8_t *imm)
{
    const uint32_t d = rd32(imm);
    if (d & UINT32_C(0x80000000)) {
        const uint32_t back = 0u - d;
        return back <= next ? next - back : 0;
    }
    return d <= UINT64_MAX - next ? next + d : 0;
}

static uint32_t construct_target(Gen *g, uint64_t fn)
{
    const Section *t = &g->pe.sec[g->pe.required[TEXT]];
    size_t avail;
    const uint8_t *b = sec_at(&g->pe, t, fn, &avail);
    if (!b) return NONE;
    uint32_t id = addr_get(&g->target, fn);
    if (id != NONE) return id == NOT_FOUND ? NONE : id;

    const uint64_t key = fn;
    if (b[0] == 0xe9 && avail >= 5) {
        fn = rel32(fn + 5, b + 1);
        b = sec_at(&g->pe, t, fn, &avail);
    }
    if (b) {
        /* Upstream examines starts 0..152 (span 160), bounded here to .text. */
        for (size_t i = 0; i < 153 && i + 7 <= avail; ++i) {
            if ((b[i] != 0x48 && b[i] != 0x4c) || b[i + 1] != 0x8d || (b[i + 2] & 0xc7) != 5)
                continue;
            id = addr_get(&g->params, rel32(fn + i + 7, b + i + 3));
            if (id != NONE) break;
        }
    }
    if (addr_add(g, &g->target, key, id == NONE ? NOT_FOUND : id)) return NONE;
    return id;
}

static uint32_t super_name(Gen *g, const Candidate *c, const uint8_t *q)
{
    if (c->kind == STRUCT) {
        const uint32_t t = construct_target(g, rd64(q + 8));
        return t == NONE ? NONE : g->candidate[t].name;
    }
    const unsigned n = rd32(q + 56) & 15;
    const uint8_t *deps = span_va(&g->pe, rd64(q + 24), n * 8);
    if (!deps) return NONE;
    for (unsigned k = 0; k < n; ++k) {
        const uint64_t f = rd64(deps + k * 8);
        const uint32_t name = addr_get(&g->registration, f);
        if (name != NONE) return name;
        const uint32_t t = construct_target(g, f);
        if (t != NONE && g->candidate[t].kind == CLASS) return g->candidate[t].name;
    }
    return NONE;
}

static int read_prop(Gen *g, Prop *p, uint64_t va)
{
    const uint8_t *q = span_va(&g->pe, va, 50);
    if (!q) return fail(g, "invalid property parameter address");
    const char *name = pe_name(&g->pe, rd64(q), NAME_LEN);
    if (!name) return fail(g, "invalid property name");
    const uint32_t id = name_intern(g, name);
    if (id == NONE) return -1;
    const unsigned gen = q[24] & 0x3f, dim = rd16(q + 48);
    if (gen > PKP_ANSI_STR) return fail(g, "unsupported property generation flag");
    *p = (Prop){ .name = id, .struct_name = NONE, .gen = (uint8_t)gen,
                 .dim = (uint8_t)(dim > 255 ? 255 : dim) };
    if (gen == PKP_STRUCT) {
        q = span_va(&g->pe, va, 64);
        if (!q) return fail(g, "truncated struct property parameter");
        const uint32_t t = construct_target(g, rd64(q + 56));
        if (g->error) return -1;
        if (t != NONE) p->struct_name = g->candidate[t].name;
    }
    return 0;
}

static void take_underlying(const Gen *g, Prop *p, Prop *base, unsigned *n)
{
    if (p->gen == PKP_ENUM && *n && !strcmp(name_text(&g->names, base[*n - 1].name), "UnderlyingType")) {
        --*n;
        p->underlying = base[*n].gen;
        base[*n].hidden = 1;
    }
}

static int read_candidate(Gen *g, Candidate *c)
{
    const uint8_t *q = span_va(&g->pe, c->va, c->kind == CLASS ? 64 : 48);
    if (!q) return fail(g, "invalid reflection table address");
    c->super = super_name(g, c, q);
    if (g->error) return -1;
    c->first = g->nprop;
    if (!c->nraw) return 0;
    const uint8_t *array = span_va(&g->pe, rd64(q + (c->kind == CLASS ? 40 : 32)), c->nraw * 8u);
    if (!array) return fail(g, "truncated property array");
    Prop *props = reserve(g->prop, &g->prop_cap, g->nprop + c->nraw, MAX_PROPS, sizeof(*props));
    if (!props) return fail(g, "reflection properties exceed memory/size budget");
    g->prop = props;
    Prop *base = props + c->first;
    g->nprop += c->nraw;
    for (unsigned i = 0; i < c->nraw; ++i)
        if (read_prop(g, &base[i], rd64(array + i * 8))) return -1;

    /* Reverse declaration order, consuming direct inner descriptors of a container
     * as upstream does. Shape and order are retained without copying subtrees. */
    for (unsigned n = c->nraw; n;) {
        Prop *p = &base[--n];
        take_underlying(g, p, base, &n);
        const unsigned kids = p->gen == PKP_MAP ? 2 :
            (p->gen == PKP_ARRAY || p->gen == PKP_SET || p->gen == PKP_OPTIONAL);
        for (unsigned i = 0; i < kids; ++i) {
            if (!n) return fail(g, "missing child property parameter");
            Prop *child = &base[--n];
            p->kid[i] = c->first + n;
            child->hidden = 1;
            take_underlying(g, child, base, &n);
        }
        p->nkids = (uint8_t)kids;
        ++c->nprops;
    }
    return 0;
}

static uint32_t type_id(const Gen *g, uint32_t name, unsigned kind)
{
    return name != NONE ? g->names.name[name].type[kind] : NONE;
}

static int choose_types(Gen *g)
{
    g->chosen = malloc(g->ncandidate * sizeof(*g->chosen));
    if (!g->chosen) return fail(g, "out of memory for schema types");
    for (uint32_t i = 0; i < g->ncandidate; ++i)
        if (read_candidate(g, &g->candidate[i])) return -1;

    /* Dict insertion order: all classes before structs, first slot retained
     * when a candidate is replaced. Class score: has super, then top-level count. */
    for (unsigned kind = CLASS; kind <= STRUCT; ++kind) {
        for (uint32_t i = 0; i < g->ncandidate; ++i) {
            const Candidate *c = &g->candidate[i];
            if (c->kind != kind) continue;
            uint32_t *id = &g->names.name[c->name].type[kind];
            if (*id == NONE) {
                *id = g->ntypes++;
                g->chosen[*id] = i;
                continue;
            }
            const Candidate *old = &g->candidate[g->chosen[*id]];
            if (kind == STRUCT || (c->super != NONE && old->super == NONE) ||
                ((c->super != NONE) == (old->super != NONE) && c->nprops > old->nprops))
                g->chosen[*id] = i;
        }
    }
    /* The existing reader walks each super chain without cycle detection. */
    for (uint32_t i = 0; i < g->ntypes; ++i) {
        uint32_t id = i;
        for (unsigned depth = 0; id != NONE; ++depth) {
            if (depth == MAX_TYPE_DEPTH) return fail(g, "reflection inheritance cycle or excessive depth");
            const Candidate *c = &g->candidate[g->chosen[id]];
            id = type_id(g, c->super, c->kind);
        }
    }
    return 0;
}

static void output_name(Gen *g, uint32_t name)
{
    Name *n = &g->names.name[name];
    if (n->output != NONE) return;
    n->output = g->nstrings;
    g->strings[g->nstrings++] = name;
    g->string_bytes += (uint32_t)strlen(name_text(&g->names, name)) + 1;
}

static int index_strings(Gen *g)
{
    g->strings = malloc(g->names.count * sizeof(*g->strings));
    if (!g->strings) return fail(g, "out of memory for PKSC string order");
    for (uint32_t t = 0; t < g->ntypes; ++t) {
        const Candidate *c = &g->candidate[g->chosen[t]];
        output_name(g, c->name);
        for (unsigned j = 0; j < c->nraw; ++j) {
            const Prop *p = &g->prop[c->first + j];
            if (p->hidden) continue;
            output_name(g, p->name);
            for (unsigned k = 0; k < p->nkids; ++k) output_name(g, g->prop[p->kid[k]].name);
        }
    }
    return 0;
}

static void wr32(uint8_t *b, uint32_t u)
{
    b[0] = (uint8_t)u; b[1] = (uint8_t)(u >> 8); b[2] = (uint8_t)(u >> 16); b[3] = (uint8_t)(u >> 24);
}

static int write_prop(const Gen *g, FILE *out, const Prop *p)
{
    uint8_t b[12];
    wr32(b, g->names.name[p->name].output);
    b[4] = p->gen; b[5] = p->dim; b[6] = p->nkids; b[7] = p->underlying;
    wr32(b + 8, type_id(g, p->struct_name, STRUCT));
    if (fwrite(b, 1, sizeof(b), out) != sizeof(b)) return -1;
    for (unsigned i = 0; i < p->nkids; ++i)
        if (write_prop(g, out, &g->prop[p->kid[i]])) return -1;
    return 0;
}

static int write_schema(const Gen *g, FILE *out)
{
    uint8_t b[16] = { 'P', 'K', 'S', 'C', 1 };
    wr32(b + 8, g->nstrings);
    wr32(b + 12, g->string_bytes);
    if (fwrite(b, 1, sizeof(b), out) != sizeof(b)) return -1;
    for (uint32_t i = 0; i < g->nstrings; ++i) {
        const char *s = name_text(&g->names, g->strings[i]);
        const size_t n = strlen(s) + 1;
        if (fwrite(s, 1, n, out) != n) return -1;
    }
    wr32(b, g->ntypes);
    if (fwrite(b, 1, 4, out) != 4) return -1;
    for (uint32_t t = 0; t < g->ntypes; ++t) {
        const Candidate *c = &g->candidate[g->chosen[t]];
        wr32(b, g->names.name[c->name].output);
        wr32(b + 4, type_id(g, c->super, c->kind));
        b[8] = c->kind; b[9] = 0;
        b[10] = (uint8_t)c->nprops; b[11] = (uint8_t)(c->nprops >> 8);
        if (fwrite(b, 1, 12, out) != 12) return -1;
        for (unsigned i = 0; i < c->nraw; ++i) {
            const Prop *p = &g->prop[c->first + i];
            if (!p->hidden && write_prop(g, out, p)) return -1;
        }
    }
    return 0;
}

static int publish(Gen *g, const char *path)
{
    const size_t len = strlen(path);
    if (len > SIZE_MAX - 5) return fail(g, "invalid PKSC output path");
    char *tmp = malloc(len + 5);
    if (!tmp) return fail(g, "out of memory for PKSC output path");
    memcpy(tmp, path, len);
    memcpy(tmp + len, ".tmp", 5);
    FILE *f = fopen(tmp, "wbx"); /* Do not follow symlinks or overwrite a concurrent temp. */
    if (!f) {
        free(tmp);
        return fail(g, "cannot exclusively create PKSC .tmp");
    }
    int rc = write_schema(g, f);
    if (fclose(f) != 0) rc = -1;
    if (!rc) {
#ifdef _WIN32
        rc = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
#else
        rc = rename(tmp, path);
#endif
    }
    if (rc) remove(tmp);
    free(tmp);
    return rc ? fail(g, "cannot write or publish PKSC") : 0;
}

static int generate(Gen *g, const char *in, const char *out, PkSchemaProgressFn cb, void *ctx)
{
    if (!in || !out || !*in || !*out || !strcmp(in, out)) return fail(g, "invalid schema generation paths");
    if (cb) cb(0, ctx);
    if (pe_map(&g->pe, in)) return fail(g, "cannot map input PE file (empty, inaccessible or over 1 GiB)");
    if (pe_headers(g)) return -1;
    if (cb) cb(10, ctx);
    if (scan_registrations(g)) return -1;
    if (cb) cb(30, ctx);
    if (scan_params(g)) return -1;
    if (cb) cb(55, ctx);
    if (choose_types(g) || index_strings(g)) return -1;
    if (cb) cb(85, ctx);
    if (publish(g, out)) return -1;
    if (cb) cb(100, ctx);
    return 0;
}

int pk_schema_generate_from_exe(const char *exe_path, const char *out_schema_path,
                                PkSchemaProgressFn progress_cb, void *user_ctx,
                                char *err_buf, size_t err_cap)
{
    Gen g = {0};
    const int rc = generate(&g, exe_path, out_schema_path, progress_cb, user_ctx);
    if (err_buf && err_cap) snprintf(err_buf, err_cap, "%s", g.error ? g.error : "");
    free(g.registration.slot); free(g.params.slot); free(g.target.slot);
    free(g.names.name); free(g.names.slot); free(g.names.blob);
    free(g.candidate); free(g.prop); free(g.chosen); free(g.strings);
    if (g.pe.b) {
#ifdef _WIN32
        UnmapViewOfFile(g.pe.b);
#else
        munmap((void *)g.pe.b, g.pe.size);
#endif
    }
    return rc;
}
