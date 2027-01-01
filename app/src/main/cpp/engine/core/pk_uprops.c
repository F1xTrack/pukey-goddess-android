#include "pk_uprops.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pk_file.h"

#ifdef __vita__
#include "pk_log.h"
#define UP_LOG pk_logf
#else
#define UP_LOG(...) (fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
#endif

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }

/* structs com Serialize nativo (binario). Valores LWC em double (UE5). */
enum { BIN_NONE = 0, BIN_FIXED, BIN_SOFTPATH, BIN_TAGS, BIN_PERPLATFORM, BIN_PERQUALITY, BIN_INSTANCED, BIN_CURVE };
static const struct { const char *name; uint8_t kind; uint16_t size; } k_binary[] = {
    { "Vector", BIN_FIXED, 24 }, { "Vector3d", BIN_FIXED, 24 }, { "Rotator3d", BIN_FIXED, 24 }, { "Vector3f", BIN_FIXED, 12 },
    { "Rotator", BIN_FIXED, 24 }, { "Quat", BIN_FIXED, 32 }, { "Vector2D", BIN_FIXED, 16 },
    { "Vector4", BIN_FIXED, 32 }, { "Vector4f", BIN_FIXED, 16 }, { "IntPoint", BIN_FIXED, 8 },
    { "IntVector", BIN_FIXED, 12 }, { "Color", BIN_FIXED, 4 }, { "LinearColor", BIN_FIXED, 16 },
    { "Guid", BIN_FIXED, 16 }, { "Plane", BIN_FIXED, 32 }, { "Box", BIN_FIXED, 49 }, { "Box2D", BIN_FIXED, 33 },
    { "FrameNumber", BIN_FIXED, 4 }, { "DateTime", BIN_FIXED, 8 }, { "Timespan", BIN_FIXED, 8 },
    { "Vector_NetQuantize", BIN_FIXED, 24 }, { "Vector_NetQuantizeNormal", BIN_FIXED, 24 },
    { "Vector_NetQuantize10", BIN_FIXED, 24 }, { "Vector_NetQuantize100", BIN_FIXED, 24 },
    { "Sphere", BIN_FIXED, 32 }, { "Matrix", BIN_FIXED, 128 }, { "TwoVectors", BIN_FIXED, 48 },
    { "IntVector2", BIN_FIXED, 8 }, { "Vector2f", BIN_FIXED, 8 }, { "Rotator3f", BIN_FIXED, 12 },
    { "Quat4f", BIN_FIXED, 16 }, { "DeprecateSlateVector2D", BIN_FIXED, 8 },
    { "MovieSceneFrameRange", BIN_FIXED, 10 },   /* TRange<FFrameNumber>: (u8 tipo, i32) x2 */
    { "RichCurveKey", BIN_FIXED, 27 },           /* u8 interp, u8 tangente, u8 peso + 6 f32 (tempo, valor, tangentes/pesos) */
    /* curva do Sequencer (Serialize nativo): ver pk_curve_* e tools/uprops.py; bsize = tamanho do valor padrao */
    { "MovieSceneFloatChannel", BIN_CURVE, 4 }, { "MovieSceneDoubleChannel", BIN_CURVE, 8 },
    { "SoftObjectPath", BIN_SOFTPATH, 0 }, { "SoftClassPath", BIN_SOFTPATH, 0 },
    { "GameplayTagContainer", BIN_TAGS, 0 },
    { "InstancedStruct", BIN_INSTANCED, 0 },   /* i32 FPackageIndex do UScriptStruct, i32 tamanho, dados */
    { "PerPlatformInt", BIN_PERPLATFORM, 8 }, { "PerPlatformFloat", BIN_PERPLATFORM, 8 },
    { "PerPlatformBool", BIN_PERPLATFORM, 8 }, { "PerPlatformFrameRate", BIN_PERPLATFORM, 12 },
    { "PerQualityLevelInt", BIN_PERQUALITY, 0 }, { "PerQualityLevelFloat", BIN_PERQUALITY, 0 },
};

static uint32_t fnv(const char *s, int kind)
{
    uint32_t h = 2166136261u ^ (uint32_t)kind;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h;
}

enum {
    UP_DESC_DEPTH_MAX = 64,
    UP_MAX_SCHEMA_BYTES = 64u * 1024u * 1024u,
    UP_SO_MAX_POOL = 32u * 1024u * 1024u
};

static uint32_t count_desc(const uint8_t *b, size_t *o, size_t end, int depth, int *ok)
{
    if (!*ok) return 0;
    if (depth >= UP_DESC_DEPTH_MAX || *o > end || end - *o < 12) { *ok = 0; return 0; }
    uint8_t nk = b[*o + 6];
    *o += 12;
    uint64_t n = 1;
    for (int k = 0; k < nk && *ok; k++) {
        n += count_desc(b, o, end, depth + 1, ok);
        if (n > UINT32_MAX) { *ok = 0; return 0; }
    }
    return (uint32_t)n;
}

static int read_desc(PkSchema *s, const uint8_t *b, size_t *o, size_t end,
                     PkSProp *dst, PkSProp **pool, PkSProp *pool_end, int depth)
{
    if (depth >= UP_DESC_DEPTH_MAX || *o > end || end - *o < 12) return -1;
    uint32_t ni = rd32(b + *o);
    uint8_t type = b[*o + 4];
    uint8_t nk = b[*o + 6];
    uint8_t und = b[*o + 7];
    int32_t st = (int32_t)rd32(b + *o + 8);
    if (ni >= s->nstr || type > PKP_ANSI_STR || und > PKP_ANSI_STR) return -1;
    if (st < -1 || st >= (int32_t)s->ntypes) return -1;
    if (type == PKP_MAP) {
        if (nk != 2) return -1;
    } else if (type == PKP_ARRAY || type == PKP_SET || type == PKP_OPTIONAL) {
        if (nk != 1) return -1;
    } else if (nk != 0) {
        return -1;
    }
    dst->name = s->str[ni];
    dst->type = type;
    dst->dim = b[*o + 5];
    dst->nkids = nk;
    dst->underlying = und;
    dst->stype = st;
    *o += 12;
    dst->kids = NULL;
    if (nk) {
        if (*pool > pool_end || (size_t)nk > (size_t)(pool_end - *pool)) return -1;
        dst->kids = *pool;
        *pool += nk;
        for (int k = 0; k < nk; k++)
            if (read_desc(s, b, o, end, &dst->kids[k], pool, pool_end, depth + 1) != 0) return -1;
    }
    return 0;
}

static int cmp_u64(const void *a, const void *b2)   /* o hash e o 1o campo das entradas ordenadas */
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b2;
    return x < y ? -1 : x > y;
}

static size_t so_suffix_len(uint32_t num)
{
    size_t n = 1;   /* '_' */
    uint32_t v = num - 1;
    do { n++; v /= 10; } while (v);
    return n;
}

static void so_write_suffix(char *dst, uint32_t num)
{
    char tmp[10];
    size_t n = 0;
    uint32_t v = num - 1;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    *dst++ = '_';
    while (n) *dst++ = tmp[--n];
}

static int load_script_objects(PkSchema *s, PkIoStore *g)
{
    uint8_t *buf = NULL;
    size_t n = 0;
    if (!g || (g->chunk_count && !g->chunks)) return -1;
    size_t *noff = NULL;
    uint16_t *nlen = NULL;
    typedef struct { uint64_t h; uint32_t name, num; } E;
    E *e = NULL;
    uint64_t *so_hash = NULL;
    char **so_name = NULL;
    char *so_pool = NULL;
    int rc = -4;
    for (uint32_t i = 0; i < g->chunk_count; i++) {
        if (g->chunks[i].type != 5) continue;
        if (pk_ios_read_all(g, i, &buf, &n) != 0) return -1;
        break;
    }
    if (!buf) return -2;
    /* name batch + u32 n + FScriptObjectEntry[n] (FMappedName 8, GlobalIndex 8, Outer 8, CDOClass 8) */
    if (n < 16) goto out;
    uint32_t nn = rd32(buf), nbytes = rd32(buf + 4);
    (void)nbytes;
    if ((uint64_t)nn > (n - 16) / 8) goto out;
    size_t lens_off = 16 + (size_t)nn * 8;
    if ((uint64_t)nn * 2 > n - lens_off) goto out;
    size_t names_off = lens_off + (size_t)nn * 2;
    if (nn) {
        noff = calloc(nn, sizeof(*noff));
        nlen = calloc(nn, sizeof(*nlen));
        if (!noff || !nlen) { rc = -3; goto out; }
    }
    size_t cur = names_off;
    for (uint32_t i = 0; i < nn; i++) {
        size_t at = lens_off + (size_t)i * 2;
        uint16_t hv = (uint16_t)(buf[at] << 8 | buf[at + 1]);   /* bit 15 = UTF-16 */
        int32_t ln = (hv & 0x8000) ? -(int32_t)(hv & 0x7FFF) : (int32_t)hv;
        noff[i] = cur;
        nlen[i] = (uint16_t)(ln < 0 ? 0 : ln);   /* nomes de script sao ASCII */
        size_t add = ln < 0 ? (size_t)(-ln) * 2 : (size_t)ln;
        if (cur > n || add > n - cur) goto out;
        cur += add;
    }
    if (cur > n || n - cur < 4) goto out;
    uint32_t cnt = rd32(buf + cur);
    const uint8_t *ent = buf + cur + 4;
    if ((uint64_t)cnt * 32 > (uint64_t)(n - cur - 4)) goto out;
    if (cnt == 0) { rc = 0; goto out; }
    if (nn == 0) goto out;
    e = calloc(cnt, sizeof(*e));
    if (!e) { rc = -3; goto out; }
    size_t pool = 0;
    size_t pool_cap = n < UP_SO_MAX_POOL / 64 ? n * 64 + 4096 : UP_SO_MAX_POOL;
    if (pool_cap > UP_SO_MAX_POOL) pool_cap = UP_SO_MAX_POOL;
    for (uint32_t i = 0; i < cnt; i++) {
        const uint8_t *row = ent + (size_t)i * 32;
        uint32_t ni = rd32(row) & 0x3FFFFFFFu;
        e[i].h = rd64(row + 8);
        e[i].name = ni < nn ? ni : 0;
        e[i].num = rd32(row + 4);
        size_t add = nlen[e[i].name] + (e[i].num ? so_suffix_len(e[i].num) : 0) + 1;
        if (add > pool_cap - pool) goto out;
        pool += add;
    }
    qsort(e, cnt, sizeof(E), cmp_u64);
    so_hash = calloc(cnt, sizeof(*so_hash));
    so_name = calloc(cnt, sizeof(*so_name));
    so_pool = malloc(pool);
    if (!so_hash || !so_name || !so_pool) { rc = -3; goto out; }
    size_t pp = 0;
    for (uint32_t i = 0; i < cnt; i++) {
        size_t ln = nlen[e[i].name];
        size_t extra = e[i].num ? so_suffix_len(e[i].num) : 0;
        if (pp > pool || ln + extra + 1 > pool - pp) { rc = -4; goto out; }
        so_hash[i] = e[i].h;
        so_name[i] = so_pool + pp;
        if (ln) memcpy(so_pool + pp, buf + noff[e[i].name], ln);
        pp += ln;
        if (e[i].num) { so_write_suffix(so_pool + pp, e[i].num); pp += extra; }
        so_pool[pp++] = 0;
    }
    if (pp != pool) { rc = -4; goto out; }
    s->so_hash = so_hash;
    s->so_name = so_name;
    s->so_pool = so_pool;
    s->so_count = cnt;
    so_hash = NULL;
    so_name = NULL;
    so_pool = NULL;
    rc = 0;
out:
    free(noff);
    free(nlen);
    free(e);
    free(so_hash);
    free(so_name);
    free(so_pool);
    free(buf);
    return rc;
}

static int flatten_types(PkSchema *s)
{
    if (!s->ntypes) return 0;
    uint8_t *state = calloc(s->ntypes, 1);
    uint32_t *chain = calloc(s->ntypes, sizeof(*chain));
    int rc = -1;
    if (!state || !chain) goto done;
    /* Finish each ancestor once, including forward references. A visiting
     * ancestor is a cycle, not an excessively deep legitimate chain. */
    for (uint32_t t = 0; t < s->ntypes; ++t) {
        int32_t at = (int32_t)t;
        uint32_t count = 0;
        while (at >= 0 && !state[at]) {
            state[at] = 1;
            chain[count++] = (uint32_t)at;
            at = s->types[at].super;
        }
        if (at >= 0 && state[at] == 1) goto done;
        uint64_t total = at >= 0 ? s->types[at].nflat : 0;
        while (count) {
            uint32_t next = chain[--count];
            PkSType *type = &s->types[next];
            for (uint32_t k = 0; k < type->nprops; ++k)
                total += type->props[k].dim ? type->props[k].dim : 1;
            if (total > UINT32_MAX) goto done;
            type->nflat = (uint32_t)total;
            state[next] = 2;
        }
    }
    rc = 0;
done:
    free(chain);
    free(state);
    return rc;
}

int pk_schema_load(PkSchema *s, const char *path, PkIoStore *global_ios)
{
    if (!s) return -1;
    memset(s, 0, sizeof(*s));
    if (!path) return -1;
    int rc = -1;
    PkFile *f = pk_file_open(path);
    if (!f) { UP_LOG("[SCHEMA] nao abriu %s (gere com tools/exe_reflect.py + schema_pack.py)", path); return -1; }
    int64_t fsz = pk_file_size(f);
    uint8_t header[16];
    if (fsz < 20 || (uint64_t)fsz > SIZE_MAX || (uint64_t)fsz > UP_MAX_SCHEMA_BYTES ||
        pk_file_read_at(f, 0, header, sizeof(header))) {
        pk_file_close(f);
        return -2;
    }
    size_t n = (size_t)fsz;
    if (memcmp(header, "PKSC", 4) || rd32(header + 4) != 1) { pk_file_close(f); return -3; }
    uint32_t sbytes = rd32(header + 12);
    uint32_t nstr = rd32(header + 8);
    if (sbytes > n - 20 || nstr > sbytes) { pk_file_close(f); return -4; }
    s->file = malloc(n);
    if (!s->file) { pk_file_close(f); return -2; }
    memcpy(s->file, header, sizeof(header));
    int r = pk_file_read_at(f, sizeof(header), s->file + sizeof(header), n - sizeof(header));
    pk_file_close(f);
    if (r != 0) { rc = -2; goto fail; }
    const uint8_t *b = s->file;
    s->nstr = nstr;
    size_t str_end = 16 + (size_t)sbytes;
    if (s->nstr) {
        s->str = calloc(s->nstr, sizeof(*s->str));
        if (!s->str) { rc = -4; goto fail; }
    }
    size_t o = 16;
    for (uint32_t i = 0; i < s->nstr; i++) {
        if (o >= str_end) { rc = -4; goto fail; }
        const uint8_t *z = (const uint8_t *)memchr(b + o, 0, str_end - o);
        if (!z) { rc = -4; goto fail; }
        s->str[i] = (char *)b + o;
        o = (size_t)(z - b) + 1;
    }
    if (o != str_end) { rc = -4; goto fail; }
    if (n - str_end < 4) { rc = -5; goto fail; }
    s->ntypes = rd32(b + str_end);
    o = str_end + 4;
    if (s->ntypes > (uint32_t)INT32_MAX || (uint64_t)s->ntypes > (uint64_t)(n - o) / 12) { rc = -5; goto fail; }
    /* 1a passada: conta descritores */
    size_t o2 = o;
    uint32_t ndesc = 0;
    int ok = 1;
    for (uint32_t t = 0; t < s->ntypes && ok; t++) {
        if (o2 > n || n - o2 < 12) { ok = 0; break; }
        uint16_t np = (uint16_t)(b[o2 + 10] | b[o2 + 11] << 8);
        o2 += 12;
        for (uint32_t k = 0; k < np && ok; k++) {
            uint32_t c = count_desc(b, &o2, n, 0, &ok);
            if (!ok) break;
            if (ndesc > UINT32_MAX - c) { ok = 0; break; }
            ndesc += c;
        }
    }
    if (!ok || o2 != n) { rc = -5; goto fail; }
    if (s->ntypes) {
        s->types = calloc(s->ntypes, sizeof(PkSType));
        if (!s->types) { rc = -6; goto fail; }
    }
    s->types_cap = s->ntypes;
    s->pool = calloc(ndesc ? ndesc : 1, sizeof(PkSProp));
    if (!s->pool) { rc = -6; goto fail; }
    PkSProp *pool = s->pool;
    PkSProp *pool_end = s->pool + ndesc;
    for (uint32_t t = 0; t < s->ntypes; t++) {
        if (o > n || n - o < 12) { rc = -6; goto fail; }
        uint32_t ni = rd32(b + o);
        int32_t sup = (int32_t)rd32(b + o + 4);
        uint8_t kind = b[o + 8];
        uint16_t np = (uint16_t)(b[o + 10] | b[o + 11] << 8);
        if (ni >= s->nstr || sup < -1 || sup >= (int32_t)s->ntypes || kind > 1) { rc = -6; goto fail; }
        if (pool > pool_end || (size_t)np > (size_t)(pool_end - pool)) { rc = -6; goto fail; }
        PkSType *ty = &s->types[t];
        ty->name = s->str[ni];
        ty->super = sup;
        ty->kind = kind;
        ty->nprops = np;
        o += 12;
        /* props do tipo ficam contiguas no pool; filhos vao depois de todas as props do tipo */
        ty->props = pool;
        pool += np;
        for (uint32_t k = 0; k < np; k++)
            if (read_desc(s, b, &o, n, &ty->props[k], &pool, pool_end, 0) != 0) { rc = -6; goto fail; }
        if (ty->kind == 1)
            for (size_t k = 0; k < sizeof(k_binary) / sizeof(k_binary[0]); k++)
                if (!strcmp(ty->name, k_binary[k].name)) { ty->binary = k_binary[k].kind; ty->bsize = k_binary[k].size; }
    }
    if (o != n || pool != pool_end) { rc = -6; goto fail; }
    if (flatten_types(s)) { rc = -7; goto fail; }
    uint64_t need = (uint64_t)s->ntypes * 2;
    if (need > UINT32_MAX) { rc = -7; goto fail; }
    uint32_t cap = 1;
    while ((uint64_t)cap < need) {
        if (cap > UINT32_MAX / 2) { rc = -7; goto fail; }
        cap <<= 1;
    }
    s->hash_cap = cap;
    s->hash = calloc(cap, sizeof(*s->hash));
    if (!s->hash) { rc = -7; goto fail; }
    memset(s->hash, 0xFF, sizeof(int32_t) * cap);
    for (uint32_t t = 0; t < s->ntypes; t++) {
        uint32_t h = fnv(s->types[t].name, s->types[t].kind) & (s->hash_cap - 1);
        while (s->hash[h] >= 0) h = (h + 1) & (s->hash_cap - 1);
        s->hash[h] = (int32_t)t;
    }
    if (global_ios && load_script_objects(s, global_ios) != 0) UP_LOG("[SCHEMA] ScriptObjects do global.utoc falhou");
    UP_LOG("[SCHEMA] %u tipos, %u descritores, %u script objects", s->ntypes, ndesc, s->so_count);
    return 0;
fail:
    pk_schema_free(s);
    return rc;
}

static int hash_insert(PkSchema *s, uint32_t t)
{
    if ((t + 1) * 2 > s->hash_cap) {   /* cresce e reinsere tudo */
        uint32_t cap = s->hash_cap ? s->hash_cap * 2 : 64;
        int32_t *h = malloc(sizeof(int32_t) * cap);
        if (!h) return -1;
        memset(h, 0xFF, sizeof(int32_t) * cap);
        free(s->hash);
        s->hash = h;
        s->hash_cap = cap;
        for (uint32_t i = 0; i < t; i++) {
            uint32_t k = fnv(s->types[i].name, s->types[i].kind) & (cap - 1);
            while (s->hash[k] >= 0) k = (k + 1) & (cap - 1);
            s->hash[k] = (int32_t)i;
        }
    }
    uint32_t k = fnv(s->types[t].name, s->types[t].kind) & (s->hash_cap - 1);
    while (s->hash[k] >= 0) k = (k + 1) & (s->hash_cap - 1);
    s->hash[k] = (int32_t)t;
    return 0;
}

void pk_schema_own(PkSchema *s, void *block)
{
    if (!block) return;
    if (s->ndyn == s->dyn_cap) {
        uint32_t cap = s->dyn_cap ? s->dyn_cap * 2 : 64;
        void **d = realloc(s->dyn, sizeof(void *) * cap);
        if (!d) return;   /* vaza o bloco, mas o schema continua valido */
        s->dyn = d;
        s->dyn_cap = cap;
    }
    s->dyn[s->ndyn++] = block;
}

int pk_schema_add_type(PkSchema *s, const char *name, int kind, int super, PkSProp *props, int nprops)
{
    if (s->ntypes == s->types_cap || !s->types_cap) {
        uint32_t cap = s->ntypes + 64;
        PkSType *t = realloc(s->types, sizeof(PkSType) * cap);
        if (!t) return -1;
        s->types = t;
        s->types_cap = cap;
    }
    uint32_t i = s->ntypes;
    PkSType *ty = &s->types[i];
    memset(ty, 0, sizeof(*ty));
    ty->name = name;
    ty->super = super;
    ty->kind = (uint8_t)kind;
    ty->nprops = (uint16_t)nprops;
    ty->props = props;
    uint32_t total = 0;
    for (int k = 0; k < nprops; k++) total += props[k].dim ? props[k].dim : 1;
    if (super >= 0 && (uint32_t)super < s->ntypes) total += s->types[super].nflat;
    ty->nflat = total;
    s->ntypes++;
    if (hash_insert(s, i) != 0) { s->ntypes--; return -2; }
    return (int)i;
}

void pk_schema_free(PkSchema *s)
{
    for (uint32_t i = 0; i < s->ndyn; i++) free(s->dyn[i]);
    free(s->dyn);
    free(s->file); free(s->str); free(s->types); free(s->pool); free(s->hash);
    free(s->so_hash); free(s->so_name); free(s->so_pool);
    memset(s, 0, sizeof(*s));
}

int pk_schema_find(const PkSchema *s, const char *name, int is_struct)
{
    if (!s->hash) return -1;
    uint32_t h = fnv(name, is_struct) & (s->hash_cap - 1);
    while (s->hash[h] >= 0) {
        const PkSType *t = &s->types[s->hash[h]];
        if (t->kind == is_struct && !strcmp(t->name, name)) return s->hash[h];
        h = (h + 1) & (s->hash_cap - 1);
    }
    return -1;
}

const char *pk_schema_script_name(const PkSchema *s, uint64_t gi)
{
    uint32_t lo = 0, hi = s->so_count;
    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;
        if (s->so_hash[m] < gi) lo = m + 1; else hi = m;
    }
    return lo < s->so_count && s->so_hash[lo] == gi ? s->so_name[lo] : NULL;
}

/* ---- leitura ---- */

static const uint8_t *skip_fstring(const uint8_t *p, const uint8_t *end)
{
    if (p + 4 > end) return NULL;
    int32_t n = (int32_t)rd32(p);
    p += 4;
    int64_t bytes = n >= 0 ? n : -2LL * n;
    if (bytes > end - p) return NULL;
    return p + bytes;
}

static const uint8_t *skip_text(const uint8_t *p, const uint8_t *end)
{
    if (p + 5 > end) return NULL;
    int8_t hist = (int8_t)p[4];
    p += 5;
    if (hist == -1) {
        if (p + 4 > end) return NULL;
        uint32_t has = rd32(p);
        p += 4;
        return has ? skip_fstring(p, end) : p;
    }
    if (hist == 0) {
        for (int k = 0; k < 3 && p; k++) p = skip_fstring(p, end);
        return p;
    }
    if (hist == 11) return p + 8 <= end ? skip_fstring(p + 8, end) : NULL;
    return NULL;   /* outros historicos de FText: nao vistos ainda */
}

static const uint8_t *skip_struct(const PkSchema *s, int st, const uint8_t *p, const uint8_t *end)
{
    if (st < 0 || (uint32_t)st >= s->ntypes) return NULL;
    const PkSType *t = &s->types[st];
    switch (t->binary) {
    case BIN_FIXED:
    case BIN_PERPLATFORM:
        return t->bsize <= end - p ? p + t->bsize : NULL;
    case BIN_SOFTPATH:
        return p + 16 <= end ? skip_fstring(p + 16, end) : NULL;
    case BIN_TAGS: {
        if (p + 4 > end) return NULL;
        int32_t n = (int32_t)rd32(p);
        if (n < 0 || (int64_t)n * 8 > end - p - 4) return NULL;
        return p + 4 + (size_t)n * 8;
    }
    case BIN_INSTANCED: {
        if (p + 8 > end) return NULL;
        int32_t n = (int32_t)rd32(p + 4);
        if (n < 0 || n > end - p - 8) return NULL;
        return p + 8 + n;
    }
    case BIN_CURVE: {
        /* u8 pre, u8 post, i32 4, TArray<i32> tempos, i32 tam, TArray<valor>, padrao, bool32, FFrameRate, bool32 */
        if (p + 10 > end) return NULL;
        int32_t n = (int32_t)rd32(p + 6);
        if (n < 0 || (int64_t)n * 4 > end - p - 10) return NULL;
        p += 10 + (size_t)n * 4;
        if (p + 8 > end) return NULL;
        int32_t es = (int32_t)rd32(p), m = (int32_t)rd32(p + 4);
        if (es <= 0 || es > 64 || m < 0 || (int64_t)es * m > end - p - 8) return NULL;
        p += 8 + (size_t)es * (size_t)m;
        size_t tail = (size_t)t->bsize + 4 + 8 + 4;
        return tail <= (size_t)(end - p) ? p + tail : NULL;
    }
    case BIN_PERQUALITY: {
        if (p + 12 > end) return NULL;
        int32_t n = (int32_t)rd32(p + 8);
        if (n < 0 || (int64_t)n * 8 > end - p - 12) return NULL;
        return p + 12 + (size_t)n * 8;
    }
    default: {
        int cnt;
        const char *err;
        return pk_uprops_read(s, st, p, end, NULL, 0, &cnt, &err);
    }
    }
}

const uint8_t *pk_uprops_skip(const PkSchema *s, const PkSProp *pr, const uint8_t *p, const uint8_t *end)
{
    if (!p) return NULL;
    size_t sz = 0;
    switch (pr->type) {
    case PKP_BYTE: case PKP_INT8: case PKP_BOOL: sz = 1; break;
    case PKP_INT16: case PKP_UINT16: sz = 2; break;
    case PKP_INT: case PKP_UINT32: case PKP_FLOAT: sz = 4; break;
    case PKP_INT64: case PKP_UINT64: case PKP_DOUBLE: case PKP_LWC_REAL: sz = 8; break;
    case PKP_ENUM: {
        PkSProp u = *pr;
        u.type = pr->underlying;
        return u.type == PKP_ENUM ? NULL : pk_uprops_skip(s, &u, p, end);
    }
    case PKP_NAME: sz = 8; break;
    case PKP_STR: case PKP_UTF8_STR: case PKP_ANSI_STR: return skip_fstring(p, end);
    case PKP_OBJECT: case PKP_CLASS: case PKP_WEAK_OBJECT: case PKP_LAZY_OBJECT: case PKP_INTERFACE: sz = 4; break;
    case PKP_SOFT_OBJECT: case PKP_SOFT_CLASS: return p + 16 <= end ? skip_fstring(p + 16, end) : NULL;
    case PKP_TEXT: return skip_text(p, end);
    case PKP_DELEGATE: sz = 12; break;
    case PKP_INLINE_MULTICAST: case PKP_SPARSE_MULTICAST: {
        if (p + 4 > end) return NULL;
        int32_t n = (int32_t)rd32(p);
        if (n < 0 || (int64_t)n * 12 > end - p - 4) return NULL;
        return p + 4 + (size_t)n * 12;
    }
    case PKP_FIELD_PATH: {
        if (p + 4 > end) return NULL;
        int32_t n = (int32_t)rd32(p);
        if (n < 0 || (int64_t)n * 8 + 4 > end - p - 4) return NULL;
        return p + 8 + (size_t)n * 8;
    }
    case PKP_ARRAY: {
        if (p + 4 > end || pr->nkids < 1) return NULL;
        int32_t n = (int32_t)rd32(p);
        p += 4;
        if (n < 0) return NULL;
        if (pr->kids[0].type == PKP_ENUM)   /* dentro de TArray o enum vai como FName (ChooserTable BoolColumn) */
            return (int64_t)n * 8 <= end - p ? p + (size_t)n * 8 : NULL;
        for (int32_t i = 0; i < n && p; i++) p = pk_uprops_skip(s, &pr->kids[0], p, end);
        return p;
    }
    case PKP_SET: case PKP_MAP: {
        int nk = pr->type == PKP_MAP ? 2 : 1;
        if (p + 4 > end || pr->nkids < nk) return NULL;
        int32_t rem = (int32_t)rd32(p);
        p += 4;
        if (rem < 0) return NULL;
        for (int32_t i = 0; i < rem && p; i++)
            p = pr->kids[0].type == PKP_ENUM ? (end - p >= 8 ? p + 8 : NULL) : pk_uprops_skip(s, &pr->kids[0], p, end);
        if (!p || p + 4 > end) return NULL;
        int32_t n = (int32_t)rd32(p);
        p += 4;
        if (n < 0) return NULL;
        for (int32_t i = 0; i < n && p; i++)
            for (int k = 0; k < nk && p; k++)
                p = pr->kids[k].type == PKP_ENUM ? (end - p >= 8 ? p + 8 : NULL) : pk_uprops_skip(s, &pr->kids[k], p, end);
        return p;
    }
    case PKP_STRUCT: return skip_struct(s, pr->stype, p, end);
    default:
        UP_LOG("[UNIMPLEMENTED] uprops: tipo de propriedade %u (%s)", pr->type, pr->name);
        return NULL;
    }
    return sz <= (size_t)(end - p) ? p + sz : NULL;
}

/* posicao idx do schema -> (prop, elemento): props do proprio tipo primeiro, depois as do super */
static const PkSProp *flat_prop(const PkSchema *s, int type, uint32_t idx, uint16_t *elem)
{
    for (int32_t c = type; c >= 0 && (uint32_t)c < s->ntypes; c = s->types[c].super) {
        const PkSType *t = &s->types[c];
        for (int k = 0; k < t->nprops; k++) {
            uint32_t d = t->props[k].dim ? t->props[k].dim : 1;
            if (idx < d) { *elem = (uint16_t)idx; return &t->props[k]; }
            idx -= d;
        }
    }
    return NULL;
}

const uint8_t *pk_uprops_read(const PkSchema *s, int type, const uint8_t *p, const uint8_t *end,
                              PkPropVal *out, int max, int *count, const char **err)
{
    *count = 0;
    *err = NULL;
    uint16_t frags[64];
    int nf = 0;
    uint32_t zero_num = 0;
    for (;;) {
        if (p + 2 > end || nf >= 64) { *err = "header"; return NULL; }
        uint16_t v = (uint16_t)(p[0] | p[1] << 8);
        p += 2;
        frags[nf++] = v;
        if (v & 0x80) zero_num += v >> 9;
        if (v & 0x100) break;
    }
    uint8_t mask[64];
    memset(mask, 0, sizeof(mask));
    if (zero_num) {
        size_t mb = zero_num <= 8 ? 1 : zero_num <= 16 ? 2 : ((zero_num + 31) / 32) * 4;
        if (mb > sizeof(mask) || p + mb > end) { *err = "mascara"; return NULL; }
        memcpy(mask, p, mb);
        p += mb;
    }
    uint32_t idx = 0, zbit = 0;
    for (int f = 0; f < nf; f++) {
        uint16_t v = frags[f];
        idx += v & 0x7F;
        uint32_t num = v >> 9;
        for (uint32_t k = 0; k < num; k++, idx++) {
            uint16_t elem = 0;
            const PkSProp *pr = flat_prop(s, type, idx, &elem);
            if (!pr) { *err = "indice fora do schema"; return NULL; }
            int zero = 0;
            if (v & 0x80) { zero = mask[zbit >> 3] >> (zbit & 7) & 1; zbit++; }
            const uint8_t *q = zero ? p : pk_uprops_skip(s, pr, p, end);
            if (!q) { *err = pr->name; return NULL; }
            if (out && *count < max) {
                PkPropVal *o = &out[*count];
                o->p = pr; o->elem = elem; o->zero = (uint8_t)zero; o->data = p; o->size = (uint32_t)(q - p);
            }
            (*count)++;
            p = q;
        }
    }
    return p;
}

const PkPropVal *pk_uprops_find(const PkPropVal *v, int n, const char *name)
{
    for (int i = 0; i < n; i++)
        if (!strcmp(v[i].p->name, name)) return &v[i];
    return NULL;
}

int32_t pk_prop_i32(const PkPropVal *v)
{
    if (!v || v->zero) return 0;
    switch (v->size) {
    case 1: return (int32_t)v->data[0];
    case 2: return (int16_t)(v->data[0] | v->data[1] << 8);
    default: return (int32_t)rd32(v->data);
    }
}

float pk_prop_f32(const PkPropVal *v)
{
    if (!v || v->zero) return 0.0f;
    if (v->size == 8) { double d; memcpy(&d, v->data, 8); return (float)d; }
    float f;
    memcpy(&f, v->data, 4);
    return f;
}

int pk_prop_bool(const PkPropVal *v) { return v && !v->zero && v->data[0] != 0; }

void pk_prop_vec3(const PkPropVal *v, float out[3])
{
    out[0] = out[1] = out[2] = 0.0f;
    if (!v || v->zero || v->size < 24) return;
    for (int k = 0; k < 3; k++) { double d; memcpy(&d, v->data + 8 * k, 8); out[k] = (float)d; }
}

const char *pk_prop_name(const PkPropVal *v, const PkZenPackage *pkg, char *buf, size_t cap)
{
    if (!v || v->zero || v->size < 8) { snprintf(buf, cap, "None"); return buf; }
    uint32_t i = rd32(v->data), num = rd32(v->data + 4);
    const char *s = i < pkg->name_count ? pkg->names[i] : "?";
    if (num) snprintf(buf, cap, "%s_%u", s, num - 1); else snprintf(buf, cap, "%s", s);
    return buf;
}

int pk_prop_array(const PkSchema *s, const PkPropVal *v, const uint8_t **elems, int max)
{
    if (!v || v->zero) return 0;
    if (v->p->type != PKP_ARRAY || v->p->nkids < 1 || v->size < 4) return -1;
    const uint8_t *p = v->data, *end = v->data + v->size;
    int32_t n = (int32_t)rd32(p);
    p += 4;
    if (n < 0) return -1;
    for (int32_t i = 0; i < n; i++) {
        if (i < max && elems) elems[i] = p;
        p = v->p->kids[0].type == PKP_ENUM ? (end - p >= 8 ? p + 8 : NULL) : pk_uprops_skip(s, &v->p->kids[0], p, end);
        if (!p) return -2;
    }
    return n;
}

int pk_prop_map(const PkSchema *s, const PkPropVal *v, const uint8_t **keys, const uint8_t **vals, int max)
{
    if (!v || v->zero) return 0;
    if (v->p->type != PKP_MAP || v->p->nkids < 2 || v->size < 8) return -1;
    const uint8_t *p = v->data, *end = v->data + v->size;
    int32_t rem = (int32_t)rd32(p);
    p += 4;
    if (rem < 0) return -1;
    for (int32_t i = 0; i < rem; i++) {
        p = v->p->kids[0].type == PKP_ENUM ? (end - p >= 8 ? p + 8 : NULL) : pk_uprops_skip(s, &v->p->kids[0], p, end);
        if (!p) return -2;
    }
    if (p + 4 > end) return -2;
    int32_t n = (int32_t)rd32(p);
    p += 4;
    if (n < 0) return -1;
    for (int32_t i = 0; i < n; i++) {
        if (i < max && keys) keys[i] = p;
        p = v->p->kids[0].type == PKP_ENUM ? (end - p >= 8 ? p + 8 : NULL) : pk_uprops_skip(s, &v->p->kids[0], p, end);
        if (!p) return -2;
        if (i < max && vals) vals[i] = p;
        p = v->p->kids[1].type == PKP_ENUM ? (end - p >= 8 ? p + 8 : NULL) : pk_uprops_skip(s, &v->p->kids[1], p, end);
        if (!p) return -2;
    }
    return n;
}
