/* Android library adaptation of Jenova776/pukey-goddess-vita
 * tools/pc/light_bake.c, texpack.h, mesh_simp.h and pvs.h,
 * revision 363415f6fb0090e865e8eb30593229742457296f (GPL-3.0-or-later).
 * Generated data belongs to the user's own copy, not to the source tree. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "pk_light_bake.h"

#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pk_dxt.h"
#include "pk_light.h"
#include "pk_material.h"
#include "pk_zen.h"

#ifdef __clang__
#pragma clang fp contract(off)
#endif

#define MAIN_MAP "/Game/Bacchus/Maps/Sandbox/MainGame/LV_Sandbox_MainGame"
#define FAM_MAP "/Game/Bacchus/Maps/Sandbox/MainGame/LV_Sandbox_SearchMode_Fam"
#define MAIN_TOC "Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.utoc"
#define GLOBAL_TOC "Paks/global.utoc"
#define SCHEMA_PATH "conv/schema.bin"

enum { MAX_WORKERS = 4, VERTEX_JOB = 256 };
typedef struct { const char *path; uint32_t t0; PkMeshData md; } BakeMesh;
typedef struct { char path[160]; int w, h; uint8_t *a; } AlphaTex;
typedef struct { float a[3], e1[3], e2[3], uv[3][2]; int sets, side, tex; } BakeTri;
typedef struct { float lo[3], hi[3]; uint32_t first, n; } BakeNode;
typedef struct { uint32_t instance, first, n; int set; } LightJob;

typedef struct Bake {
    PkScene scene;
    PkIoStore ios;
    PkSchema schema;
    PkBakeProgressFn progress;
    void *user;
    volatile int *cancel;
    int abort_jobs;
    char detail[192];
    char *conv;
    BakeMesh *mesh;
    uint32_t nmesh, *mesh_for;
    PkBakeInst *instances;
    PkMeshData *reduced;
    uint32_t **from;
    BakeTri *tri;
    uint32_t ntri, captri;
    BakeNode *node;
    uint32_t nnode;
    AlphaTex alpha[128];
    int nalpha;
    uint32_t vertices;
    uint8_t *rgba;
    LightJob *jobs;
} Bake;

_Static_assert(sizeof(PkBakeInst) == 12 && sizeof(PkBakeMesh) == 56 &&
               sizeof(PkMeshSection) == 20 && sizeof(PkPvsHead) == 120,
               "PKLB v3 ABI");

typedef int (*BakeJobFn)(Bake *, void *, uint64_t);

static int cancel_requested(const Bake *b)
{
    return b->cancel && __atomic_load_n(b->cancel, __ATOMIC_RELAXED) != 0;
}

static int bake_cancelled(const Bake *b)
{
    return cancel_requested(b) || __atomic_load_n(&b->abort_jobs, __ATOMIC_RELAXED);
}

static int notify(Bake *b, PkBakeStage stage, uint64_t done, uint64_t total)
{
    if (bake_cancelled(b)) return -1;
    if (b->progress) b->progress(stage, done, total, b->user);
    return bake_cancelled(b) ? -1 : 0;
}

typedef struct {
    Bake *b;
    void *ctx;
    BakeJobFn fn;
    uint64_t next, done, total;
    unsigned live;
    int stopped;
    pthread_mutex_t lock;
    pthread_cond_t update;
} Pool;

static void *job_worker(void *arg)
{
    Pool *p = arg;
    pthread_mutex_lock(&p->lock);
    while (!p->stopped && !bake_cancelled(p->b) && p->next < p->total) {
        uint64_t id = p->next++;
        pthread_mutex_unlock(&p->lock);
        int rc = p->fn(p->b, p->ctx, id);
        pthread_mutex_lock(&p->lock);
        if (rc) {
            p->stopped = 1;
            __atomic_store_n(&p->b->abort_jobs, 1, __ATOMIC_RELAXED);
        }
        else ++p->done;
        pthread_cond_signal(&p->update);
    }
    --p->live;
    pthread_cond_signal(&p->update);
    pthread_mutex_unlock(&p->lock);
    return NULL;
}

static int run_jobs(Bake *b, PkBakeStage stage, uint64_t total, BakeJobFn fn, void *ctx)
{
    if (notify(b, stage, 0, total)) return -1;
    if (!total) return 0;
    Pool p = {.b = b, .ctx = ctx, .fn = fn, .total = total};
    if (pthread_mutex_init(&p.lock, NULL)) return -1;
    if (pthread_cond_init(&p.update, NULL)) { pthread_mutex_destroy(&p.lock); return -1; }
    pthread_t workers[MAX_WORKERS];
    long cpus = sysconf(_SC_NPROCESSORS_ONLN);
    unsigned limit = (cpus > 0 && cpus < MAX_WORKERS) ? (unsigned)cpus : MAX_WORKERS;
    if (total < limit) limit = (unsigned)total;
    unsigned started = 0;
    uint64_t reported = 0;
    pthread_mutex_lock(&p.lock);
    for (; started < limit; ++started) {
        if (pthread_create(&workers[started], NULL, job_worker, &p)) {
            p.stopped = 1;
            __atomic_store_n(&b->abort_jobs, 1, __ATOMIC_RELAXED);
            break;
        }
        ++p.live;
    }
    while (p.live || reported != p.done) {
        if (reported != p.done) {
            reported = p.done;
            pthread_mutex_unlock(&p.lock);
            int rc = notify(b, stage, reported, total);
            pthread_mutex_lock(&p.lock);
            if (rc) p.stopped = 1;
        } else {
            pthread_cond_wait(&p.update, &p.lock);
        }
    }
    pthread_mutex_unlock(&p.lock);
    for (unsigned i = 0; i < started; ++i) pthread_join(workers[i], NULL);
    pthread_cond_destroy(&p.update);
    pthread_mutex_destroy(&p.lock);
    return p.stopped || p.done != total || bake_cancelled(b) ? -1 : 0;
}

static char *bake_path(const char *dir, const char *child)
{
    size_t n = strlen(dir), m = strlen(child);
    if (!n || n > SIZE_MAX - 2 || m > SIZE_MAX - n - 2) return NULL;
    char *path = malloc(n + m + 2);
    if (!path) return NULL;
    memcpy(path, dir, n);
    if (dir[n - 1] != '/') path[n++] = '/';
    memcpy(path + n, child, m + 1);
    return path;
}

static int bake_write(FILE *f, const void *buf, size_t count)
{
    return count && fwrite(buf, 1, count, f) != count ? -1 : 0;
}

static uint32_t mesh_index(const PkMeshData *m, size_t i)
{
    return m->is32 ? ((const uint32_t *)m->indices)[i] : ((const uint16_t *)m->indices)[i];
}

static void xform(const float m[16], const float *p, float o[3])
{
    for (int k = 0; k < 3; k++) o[k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
}

static void xnormal(const float m[16], const int8_t *n, float o[3])
{
    const float *X = m, *Y = m + 4, *Z = m + 8;
    float c[3][3] = { { Y[1] * Z[2] - Y[2] * Z[1], Y[2] * Z[0] - Y[0] * Z[2], Y[0] * Z[1] - Y[1] * Z[0] },
                      { Z[1] * X[2] - Z[2] * X[1], Z[2] * X[0] - Z[0] * X[2], Z[0] * X[1] - Z[1] * X[0] },
                      { X[1] * Y[2] - X[2] * Y[1], X[2] * Y[0] - X[0] * Y[2], X[0] * Y[1] - X[1] * Y[0] } };
    float det = X[0] * c[0][0] + X[1] * c[0][1] + X[2] * c[0][2], l = 0.0f;
    for (int k = 0; k < 3; k++) { o[k] = c[0][k] * n[0] + c[1][k] * n[1] + c[2][k] * n[2]; l += o[k] * o[k]; }
    l = l > 0.0f ? (det < 0.0f ? -1.0f : 1.0f) / sqrtf(l) : 0.0f;
    for (int k = 0; k < 3; k++) o[k] *= l;
}

static int alpha_tex(Bake *b, const char *tex, int *out);
static void alpha_free(Bake *b);
static int bake_pvs(Bake *b, FILE *file);
static int simplify_all(Bake *b);

static int finite_array(const float *p, size_t n)
{
    for (size_t i = 0; i < n; ++i) if (!isfinite(p[i])) return 0;
    return 1;
}

static int mesh_valid(const PkMeshData *m)
{
    if (!m->nverts || m->nverts > UINT32_MAX / 24 || m->nindices > INT32_MAX ||
        m->nindices % 3 || !m->pos || !m->normal || !m->uv ||
        m->is32 < 0 || m->is32 > 1 || (m->nindices && !m->indices) ||
        m->nmats < 0 || m->nmats > PK_SMESH_MAX_MATS ||
        m->nsections < 0 || (m->nsections && !m->sections) ||
        !finite_array(m->pos, (size_t)m->nverts * 3) || !finite_array(m->uv, (size_t)m->nverts * 2) ||
        !finite_array(m->bounds, 7)) return 0;
    for (int i = 0; i < m->nmats; ++i)
        if (!memchr(m->mats[i], 0, sizeof(m->mats[i]))) return 0;
    for (uint32_t i = 0; i < m->nindices; ++i)
        if (mesh_index(m, i) >= m->nverts) return 0;
    uint64_t end = 0;
    for (int i = 0; i < m->nsections; ++i) {
        const PkMeshSection *s = &m->sections[i];
        if (s->first_index < 0 || s->first_index % 3 || s->num_tris < 0 ||
            (uint64_t)s->first_index < end) return 0;
        end = (uint64_t)s->first_index + (uint64_t)s->num_tris * 3;
        if (end > m->nindices) return 0;
    }
    return 1;
}

static int get_mesh(Bake *b, const char *path, uint32_t *id)
{
    for (uint32_t g = 0; g < b->nmesh; ++g) {
        if (!strcmp(b->mesh[g].path, path)) { *id = g; return 0; }
    }
    *id = b->nmesh++;
    BakeMesh *mesh = &b->mesh[*id];
    mesh->path = path;
    char name[256];
    pk_game_path_to_ios(path, name, sizeof(name));
    int index = pk_ios_find(&b->ios, name);
    uint8_t *bytes = NULL;
    size_t size = 0;
    if (index < 0 || pk_ios_read_all(&b->ios, (uint32_t)index, &bytes, &size)) {
        snprintf(b->detail, sizeof(b->detail), "mesh unavailable: %.155s", path);
        return -1;
    }
    PkZenPackage pkg;
    int status = pk_zen_parse(&pkg, bytes, size);
    if (!status) status = pk_smesh_parse_pkg(&b->schema, &pkg, &mesh->md);
    pk_zen_free(&pkg);
    free(bytes);
    if (status || !mesh_valid(&mesh->md) || bake_cancelled(b)) {
        snprintf(b->detail, sizeof(b->detail), "invalid mesh: %.155s", path);
        return -1;
    }
    mesh->t0 = mesh->md.nindices / 3;
    float edge = pk_light_mesh_edge(&b->scene, path);
    if (!isfinite(edge) || edge <= 0.0f || pk_mesh_refine(&mesh->md, edge) || !mesh_valid(&mesh->md)) {
        snprintf(b->detail, sizeof(b->detail), "failed to refine mesh: %.155s", path);
        return -1;
    }
    return 0;
}

static BakeTri *push_triangle(Bake *b)
{
    if (b->ntri == b->captri) {
        uint64_t cap = b->captri ? (uint64_t)b->captri + b->captri / 2 : 8192;
        if (cap > INT32_MAX || cap > SIZE_MAX / sizeof(*b->tri)) return NULL;
        BakeTri *t = realloc(b->tri, (size_t)cap * sizeof(*t));
        if (!t) return NULL;
        b->tri = t;
        b->captri = (uint32_t)cap;
    }
    return &b->tri[b->ntri++];
}

static int add_casters(Bake *b, const PkSceneMesh *m, const PkMeshData *d)
{
    const float *X = m->m, *Y = X + 4, *Z = X + 8;
    int side = X[0] * (Y[1] * Z[2] - Y[2] * Z[1]) + X[1] * (Y[2] * Z[0] - Y[0] * Z[2]) +
               X[2] * (Y[0] * Z[1] - Y[1] * Z[0]) < 0.0f ? -1 : 1;
    int sets = 0;
    for (int k = 0; k < PKL_SETS; k++) sets |= pk_light_level_in_set(&b->scene, m->level, k) << k;
    for (int se = 0; se < d->nsections; se++) {
        if (bake_cancelled(b)) return -1;
        const PkMeshSection *s = &d->sections[se];
        int mi = s->material;
        const char *mat = mi >= 0 && mi < m->nover && m->over[mi][0] ? m->over[mi]
                        : mi >= 0 && mi < d->nmats ? d->mats[mi] : "";
        PkMaterial M;
        int known = mat[0] && pk_mat_resolve(&b->ios, &b->schema, mat, &M) == 0;
        if (known && (M.blend_mode >= 2 || strstr(mat, "Movie"))) continue;
        if (known && strlen(M.root) > 10 && !strcmp(M.root + strlen(M.root) - 10, "/M_Outline")) continue;
        int alpha = -1;
        if (known && M.blend_mode == 1 && alpha_tex(b, M.base_tex, &alpha)) {
            snprintf(b->detail, sizeof(b->detail), "masked alpha unavailable: %.155s", M.base_tex);
            return -1;
        }
        for (int t = 0; t < s->num_tris; ++t) {
            if (!(t % 256) && bake_cancelled(b)) return -1;
            BakeTri *tri = push_triangle(b);
            if (!tri) return -1;
            float v[3][3];
            for (int k = 0; k < 3; ++k) {
                uint32_t i = mesh_index(d, (size_t)s->first_index + (size_t)t * 3 + (size_t)k);
                xform(m->m, &d->pos[i * 3], v[k]);
                if (!finite_array(v[k], 3)) return -1;
                memcpy(tri->uv[k], d->uv + i * 2, sizeof(tri->uv[k]));
            }
            for (int k = 0; k < 3; ++k) {
                tri->a[k] = v[0][k];
                tri->e1[k] = v[1][k] - v[0][k];
                tri->e2[k] = v[2][k] - v[0][k];
            }
            tri->sets = sets;
            tri->side = known && M.two_sided > 0 ? 0 : side;
            tri->tex = alpha;
        }
    }
    return 0;
}

static int prepare_geometry(Bake *b)
{
    PkScene *sc = &b->scene;
    if (sc->nmeshes <= 0) return -1;
    size_t n = (size_t)sc->nmeshes;
    if (notify(b, PK_BAKE_GEOMETRY, 0, n + 1)) return -1;
    b->mesh = calloc(n, sizeof(*b->mesh));
    b->mesh_for = calloc(n, sizeof(*b->mesh_for));
    b->instances = calloc(n, sizeof(*b->instances));
    if (!b->mesh || !b->mesh_for || !b->instances) return -1;

    int db = pk_scene_find_class(sc, "BP_DrinkBoard");
    int look = pk_scene_find_class(sc, "BP_LookPlayerCamera");
    for (size_t i = 0; i < n; ++i) {
        PkSceneMesh *m = &sc->meshes[i];
        if (m->nover < 0 || m->nover > PK_SCENE_MAX_OVER || !finite_array(m->m, 16) ||
            !memchr(m->mesh, 0, sizeof(m->mesh))) return -1;
        for (int j = 0; j < m->nover; ++j)
            if (!memchr(m->over[j], 0, sizeof(m->over[j]))) return -1;
        if (get_mesh(b, m->mesh, &b->mesh_for[i])) return -1;
        const PkMeshData *d = &b->mesh[b->mesh_for[i]].md;
        if (d->nverts > UINT32_MAX - b->vertices) return -1;
        b->instances[i] = (PkBakeInst){pk_light_hash(m->mesh), d->nverts, b->vertices};
        b->vertices += d->nverts;

        /* Bake the bottle shelf in its gameplay position; it is not a caster. */
        int shelf = db >= 0 && m->owner == sc->actors[db].id;
        if (shelf) m->m[14] -= 150.0f;
        if (!m->no_shadow && !shelf && !(look >= 0 && m->owner == sc->actors[look].id) &&
            add_casters(b, m, d)) return -1;
        if (notify(b, PK_BAKE_GEOMETRY, i + 1, n + 1)) return -1;
    }
    return 0;
}

static int tri_cmp(const BakeTri *a, const BakeTri *b, unsigned axis)
{
    float p = a->a[axis] * 3 + a->e1[axis] + a->e2[axis];
    float q = b->a[axis] * 3 + b->e1[axis] + b->e2[axis];
    return p < q ? -1 : p > q;
}

static int tri_x(const void *a, const void *b) { return tri_cmp(a, b, 0); }
static int tri_y(const void *a, const void *b) { return tri_cmp(a, b, 1); }
static int tri_z(const void *a, const void *b) { return tri_cmp(a, b, 2); }

static int build_node(Bake *b, uint32_t node, uint32_t first, uint32_t n)
{
    if (bake_cancelled(b)) return -1;
    BakeNode *nd = &b->node[node];
    for (int k = 0; k < 3; ++k) { nd->lo[k] = 1e30f; nd->hi[k] = -1e30f; }
    for (uint32_t i = first; i < first + n; ++i) {
        if (!(i % 1024) && bake_cancelled(b)) return -1;
        const BakeTri *t = &b->tri[i];
        for (int k = 0; k < 3; ++k) {
            float a = t->a[k], x = a + t->e1[k], y = a + t->e2[k];
            nd->lo[k] = fminf(nd->lo[k], fminf(a, fminf(x, y)));
            nd->hi[k] = fmaxf(nd->hi[k], fmaxf(a, fmaxf(x, y)));
        }
    }
    nd->first = first;
    nd->n = n;
    if (n <= 4) return 0;
    float e[3] = {nd->hi[0] - nd->lo[0], nd->hi[1] - nd->lo[1], nd->hi[2] - nd->lo[2]};
    qsort(b->tri + first, n, sizeof(*b->tri),
          e[0] > e[1] ? (e[0] > e[2] ? tri_x : tri_z) : (e[1] > e[2] ? tri_y : tri_z));
    nd->first = b->nnode;
    nd->n = 0;
    b->nnode += 2;
    return build_node(b, nd->first, first, n / 2) ||
           build_node(b, nd->first + 1, first + n / 2, n - n / 2) ? -1 : 0;
}

static int build_bvh(Bake *b)
{
    /* Equal splits guarantee a full-tree upper bound with at most four
     * triangles in a leaf; do not allocate two nodes per triangle. */
    if (b->ntri) {
        uint32_t max_leaf = b->ntri, leaves = 1;
        while (max_leaf > 4) { max_leaf = (max_leaf + 1) / 2; leaves *= 2; }
        b->node = calloc((size_t)leaves * 2 - 1, sizeof(*b->node));
        if (!b->node) return -1;
        b->nnode = 1;
        if (build_node(b, 0, 0, b->ntri)) return -1;
    }
    uint64_t n = (uint64_t)b->scene.nmeshes + 1;
    return notify(b, PK_BAKE_GEOMETRY, n, n);
}

static int solid_at(const Bake *b, const BakeTri *t, float u, float v)
{
    if (t->tex < 0) return 1;
    const AlphaTex *a = &b->alpha[t->tex];
    float x = t->uv[0][0] * (1 - u - v) + t->uv[1][0] * u + t->uv[2][0] * v;
    float y = t->uv[0][1] * (1 - u - v) + t->uv[1][1] * u + t->uv[2][1] * v;
    if (!isfinite(x) || !isfinite(y)) return 0;
    int i = (int)((x - floorf(x)) * (float)a->w);
    int j = (int)((y - floorf(y)) * (float)a->h);
    if (i >= a->w) i = a->w - 1;
    if (j >= a->h) j = a->h - 1;
    return a->a[(size_t)j * (size_t)a->w + (size_t)i] >= 85;
}

static int blocked(const Bake *b, const float o[3], const float d[3], float tmax, int set)
{
    if (!b->nnode) return 0;
    float inv[3];
    for (int k = 0; k < 3; k++) inv[k] = 1.0f / (fabsf(d[k]) > 1e-9f ? d[k] : 1e-9f);
    uint32_t st[64] = {0}, sp = 1, visited = 0;
    while (sp) {
        if (!(++visited % 256) && bake_cancelled(b)) return 0;
        const BakeNode *n = &b->node[st[--sp]];
        float t0 = 0.0f, t1 = tmax;
        for (int k = 0; k < 3; k++) {
            float a = (n->lo[k] - o[k]) * inv[k], z = (n->hi[k] - o[k]) * inv[k];
            t0 = fmaxf(t0, fminf(a, z));
            t1 = fminf(t1, fmaxf(a, z));
        }
        if (t0 > t1) continue;
        if (!n->n) { st[sp++] = n->first; st[sp++] = n->first + 1; continue; }
        for (uint32_t i = 0; i < n->n; i++) {
            const BakeTri *t = &b->tri[n->first + i];
            if (!(t->sets >> set & 1)) continue;
            float p[3] = { d[1] * t->e2[2] - d[2] * t->e2[1], d[2] * t->e2[0] - d[0] * t->e2[2], d[0] * t->e2[1] - d[1] * t->e2[0] };
            float det = t->e1[0] * p[0] + t->e1[1] * p[1] + t->e1[2] * p[2];
            if (fabsf(det) < 1e-9f) continue;
            float id = 1.0f / det, s[3] = { o[0] - t->a[0], o[1] - t->a[1], o[2] - t->a[2] };
            float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * id;
            if (u < 0.0f || u > 1.0f) continue;
            float q[3] = { s[1] * t->e1[2] - s[2] * t->e1[1], s[2] * t->e1[0] - s[0] * t->e1[2], s[0] * t->e1[1] - s[1] * t->e1[0] };
            float v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) * id;
            if (v < 0.0f || u + v > 1.0f) continue;
            float h = (t->e2[0] * q[0] + t->e2[1] * q[1] + t->e2[2] * q[2]) * id;
            if (h > 0.0f && h < tmax && det * (float)t->side >= 0.0f && solid_at(b, t, u, v)) return 1;
        }
    }
    return 0;
}

static float light_vis(const Bake *b, const float q[3], const float d[3], float dist, int dir, int set)
{
    if (dir) return blocked(b, q, d, dist - 1.0f, set) ? 0.0f : 1.0f;
    int a = fabsf(d[0]) < 0.6f ? 0 : 1, vis = 0;
    float x[3] = {0}, r[3], u[3], l = 0;
    x[a] = 1.0f;
    for (int k = 0; k < 3; k++) { r[k] = d[(k + 1) % 3] * x[(k + 2) % 3] - d[(k + 2) % 3] * x[(k + 1) % 3]; l += r[k] * r[k]; }
    l = 1.0f / sqrtf(l);
    for (int k = 0; k < 3; k++) r[k] *= l;
    for (int k = 0; k < 3; k++) u[k] = d[(k + 1) % 3] * r[(k + 2) % 3] - d[(k + 2) % 3] * r[(k + 1) % 3];
    for (int i = 0; i < 9 && !bake_cancelled(b); i++) {
        float t = (float)i * 2.399963f, ra = sqrtf((float)i / 8.0f), e[3], n = 0;
        for (int k = 0; k < 3; k++) { e[k] = d[k] * dist + (r[k] * cosf(t) + u[k] * sinf(t)) * ra; n += e[k] * e[k]; }
        n = sqrtf(n);
        for (int k = 0; k < 3; k++) e[k] /= n;
        vis += !blocked(b, q, e, dist - 1.0f, set);
    }
    return (float)vis / 9.0f;
}

static int light_job(Bake *b, void *ctx, uint64_t id)
{
    (void)ctx;
    const LightJob *j = &b->jobs[id];
    const PkSceneMesh *m = &b->scene.meshes[j->instance];
    const PkMeshData *md = &b->mesh[b->mesh_for[j->instance]].md;
    size_t base = (size_t)j->set * b->vertices + b->instances[j->instance].first;
    for (uint32_t v = j->first; v < j->first + j->n; ++v) {
        if (bake_cancelled(b)) return -1;
        float p[3], n[3], sum[3] = {0};
        xform(m->m, &md->pos[v * 3], p);
        xnormal(m->m, &md->normal[v * 4], n);
        if (!finite_array(p, 3) || !finite_array(n, 3)) return -1;
        for (int k = 0; k < b->scene.nlights; ++k) {
            const PkSceneLight *l = &b->scene.lights[k];
            float c[3], d[3], dist;
            if (!pk_light_level_in_set(&b->scene, l->level, j->set) || !pk_light_eval(l, p, n, c, d, &dist)) continue;
            if (c[0] + c[1] + c[2] < 1e-4f) continue;
            if (l->shadows) {
                float q[3];
                for (int k2 = 0; k2 < 3; ++k2) q[k2] = p[k2] + n[k2] * 0.5f + d[k2] * 0.5f;
                float vs = light_vis(b, q, d, dist, l->type == PK_LIGHT_DIRECTIONAL, j->set);
                if (vs <= 0.0f) continue;
                for (int k2 = 0; k2 < 3; ++k2) c[k2] *= vs;
            }
            for (int k2 = 0; k2 < 3; ++k2) sum[k2] += c[k2];
        }
        if (!finite_array(sum, 3)) return -1;
        uint8_t *q = b->rgba + (base + v) * 4;
        for (int k = 0; k < 3; ++k)
            q[k] = (uint8_t)fminf(powf(fmaxf(sum[k], 0.0f) / PK_LIGHT_MAX, 0.25f) * 255.0f + 0.5f, 255.0f);
        q[3] = 255;
    }
    return 0;
}

static int light_all(Bake *b)
{
    uint64_t count = 0;
    for (int i = 0; i < b->scene.nmeshes; ++i) {
        uint32_t n = b->instances[i].nverts;
        for (int k = 0; k < PKL_SETS; ++k)
            if (pk_light_level_in_set(&b->scene, b->scene.meshes[i].level, k)) count += (n + VERTEX_JOB - 1) / VERTEX_JOB;
    }
    if (count > SIZE_MAX / sizeof(*b->jobs) || (uint64_t)b->vertices * PKL_SETS > SIZE_MAX / 4) return -1;
    b->rgba = calloc((size_t)b->vertices * PKL_SETS, 4);
    b->jobs = calloc((size_t)count, sizeof(*b->jobs));
    if (!b->rgba || !b->jobs) return -1;
    size_t at = 0;
    for (int k = 0; k < PKL_SETS; ++k)
        for (int i = 0; i < b->scene.nmeshes; ++i) {
            if (!pk_light_level_in_set(&b->scene, b->scene.meshes[i].level, k)) continue;
            uint32_t n = b->instances[i].nverts;
            for (uint32_t v = 0; v < n; v += VERTEX_JOB) {
                uint32_t take = n - v < VERTEX_JOB ? n - v : VERTEX_JOB;
                b->jobs[at++] = (LightJob){(uint32_t)i, v, take, k};
            }
        }
    return run_jobs(b, PK_BAKE_LIGHTING, count, light_job, NULL);
}

static void release_shadow(Bake *b)
{
    free(b->jobs); b->jobs = NULL;
    free(b->node); b->node = NULL;
    free(b->tri); b->tri = NULL;
    b->nnode = b->ntri = b->captri = 0;
    alpha_free(b);
}

static void release_colors(Bake *b)
{
    free(b->rgba); b->rgba = NULL;
    if (b->from) {
        for (uint32_t g = 0; g < b->nmesh; ++g) free(b->from[g]);
        free(b->from);
        b->from = NULL;
    }
}

static int write_colors(Bake *b, FILE *f)
{
    uint8_t rgba[4096];
    for (int set = 0; set < PKL_SETS; ++set) {
        for (int i = 0; i < b->scene.nmeshes; ++i) {
            uint32_t g = b->mesh_for[i], n = b->reduced[g].nverts;
            size_t base = (size_t)set * b->vertices + b->instances[i].first;
            for (uint32_t v = 0; v < n;) {
                if (bake_cancelled(b)) return -1;
                uint32_t take = n - v;
                if (take > sizeof(rgba) / 4) take = sizeof(rgba) / 4;
                for (uint32_t j = 0; j < take; ++j) {
                    uint32_t from = b->from[g][v + j];
                    if (from >= b->instances[i].nverts) return -1;
                    memcpy(rgba + j * 4, b->rgba + (base + from) * 4, 4);
                }
                if (bake_write(f, rgba, (size_t)take * 4)) return -1;
                v += take;
            }
        }
    }
    return 0;
}

static uint64_t payload_size(const PkMeshData *m)
{
    uint64_t ind = (uint64_t)m->nindices * (m->is32 ? 4 : 2);
    return (uint64_t)m->nmats * 160 + (uint64_t)m->nsections * sizeof(PkMeshSection) +
           (uint64_t)m->nverts * 24 + ((ind + 3) & ~UINT64_C(3));
}

static int write_mesh(FILE *f, const PkMeshData *m)
{
    static const uint8_t pad[4];
    size_t n = (size_t)m->nindices * (m->is32 ? 4 : 2);
    return bake_write(f, m->mats, (size_t)m->nmats * 160) ||
           bake_write(f, m->sections, (size_t)m->nsections * sizeof(PkMeshSection)) ||
           bake_write(f, m->pos, (size_t)m->nverts * 12) ||
           bake_write(f, m->normal, (size_t)m->nverts * 4) ||
           bake_write(f, m->uv, (size_t)m->nverts * 8) ||
           bake_write(f, m->indices, n) || bake_write(f, pad, (4 - n % 4) % 4) ? -1 : 0;
}

static int write_geometry(Bake *b, FILE *f)
{
    uint32_t n = (uint32_t)b->scene.nmeshes;
    uint64_t progress_total = (uint64_t)b->nmesh + 1;
    if (notify(b, PK_BAKE_SERIALIZE, 0, progress_total)) return -1;
    uint64_t total = 0;
    for (uint32_t i = 0; i < n; ++i) total += b->reduced[b->mesh_for[i]].nverts;
    uint64_t table = PK_LIGHT_HEADER + (uint64_t)n * sizeof(PkBakeInst) + total * PKL_SETS * 4;
    uint64_t at = table + (uint64_t)b->nmesh * sizeof(PkBakeMesh), end = at;
    for (uint32_t g = 0; g < b->nmesh; ++g) {
        uint64_t bytes = payload_size(&b->reduced[g]);
        if (end > UINT32_MAX || bytes > UINT32_MAX - end) return -1;
        end += bytes;
    }
    uint32_t h[] = {0x424c4b50u, PK_LIGHT_VERSION, n, PKL_SETS, (uint32_t)total,
                    b->nmesh, (uint32_t)table, (uint32_t)end};
    if (bake_write(f, h, sizeof(h))) return -1;
    uint32_t first = 0;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t nv = b->reduced[b->mesh_for[i]].nverts;
        PkBakeInst inst = {b->instances[i].hash, nv, first};
        if (bake_write(f, &inst, sizeof(inst))) return -1;
        first += nv;
    }
    if (write_colors(b, f)) return -1;
    release_colors(b);
    if (notify(b, PK_BAKE_SERIALIZE, 1, progress_total)) return -1;

    for (uint32_t g = 0; g < b->nmesh; ++g) {
        const PkMeshData *m = &b->reduced[g];
        PkBakeMesh e = {pk_light_hash(b->mesh[g].path), m->nverts, m->nindices, (uint32_t)m->is32,
                        (uint32_t)m->nsections, (uint32_t)m->nmats, (uint32_t)at, {0}};
        memcpy(e.bounds, m->bounds, sizeof(e.bounds));
        if (bake_write(f, &e, sizeof(e))) return -1;
        at += payload_size(m);
    }
    for (uint32_t g = 0; g < b->nmesh; ++g)
        if (write_mesh(f, &b->reduced[g]) || notify(b, PK_BAKE_SERIALIZE, g + 2, progress_total)) return -1;
    return ftello(f) == (off_t)end ? 0 : -1;
}

static int load_inputs(Bake *b, const char *dir)
{
    PkIoStore global = {0};
    char *main_toc = bake_path(dir, MAIN_TOC);
    char *global_toc = bake_path(dir, GLOBAL_TOC);
    char *schema = bake_path(dir, SCHEMA_PATH);
    int rc = -1;
    if (!main_toc || !global_toc || !schema || notify(b, PK_BAKE_INPUT, 0, 3)) goto done;
#if defined(__ANDROID__) || defined(PK_BAKE_MOUNT_ROOT)
    /* These files are looked up relative to the engine file root, not cwd. */
    if (access(main_toc, R_OK) || access(global_toc, R_OK) || access(schema, R_OK) ||
        pk_ios_open(&b->ios, MAIN_TOC) || pk_ios_open(&global, GLOBAL_TOC) ||
        pk_schema_load(&b->schema, SCHEMA_PATH, &global)) goto done;
#else
    if (pk_ios_open(&b->ios, main_toc) || pk_ios_open(&global, global_toc) ||
        pk_schema_load(&b->schema, schema, &global)) goto done;
#endif
    if (!b->schema.so_count || notify(b, PK_BAKE_INPUT, 1, 3)) goto done;
    if (pk_scene_add_level(&b->scene, &b->ios, &b->schema, MAIN_MAP, PK_SCENE_ALWAYS_LOADED) ||
        pk_scene_add_level(&b->scene, &b->ios, &b->schema, FAM_MAP, 0) ||
        notify(b, PK_BAKE_INPUT, 2, 3)) goto done;
    if (pk_light_add_levels(&b->scene, &b->ios, &b->schema) || !b->scene.nlights ||
        notify(b, PK_BAKE_INPUT, 3, 3)) goto done;
    rc = 0;
done:
    pk_ios_close(&global);
    free(schema); free(global_toc); free(main_toc);
    return rc;
}

static void bake_free(Bake *b)
{
    if (!b) return;
    release_shadow(b);
    release_colors(b);
    for (uint32_t g = 0; g < b->nmesh; ++g) {
        pk_smesh_free(&b->mesh[g].md);
        if (b->reduced) pk_smesh_free(&b->reduced[g]);
    }
    free(b->reduced); free(b->instances); free(b->mesh_for); free(b->mesh); free(b->conv);
    pk_scene_free(&b->scene);
    pk_schema_free(&b->schema);
    pk_ios_close(&b->ios);
    free(b);
}

static int bake_output(Bake *b, const char **error)
{
    char *path = bake_path(b->conv, "light.bin");
    char *tmp = bake_path(b->conv, "light.bin.tmp.XXXXXX");
    FILE *f = NULL;
    int temp_created = 0, result = -1;
    *error = "cannot create temporary light.bin";
    if (!path || !tmp || bake_cancelled(b)) goto done;
    int fd = mkstemp(tmp);
    if (fd < 0) goto done;
    temp_created = 1;
    f = fdopen(fd, "wb");
    if (!f) { close(fd); goto done; }
    *error = "failed to serialize light.bin meshes and colors";
    if (write_geometry(b, f)) goto done;
    *error = "failed to bake embedded visibility";
    if (bake_pvs(b, f)) goto done;
    off_t size = ftello(f);
    *error = "failed to flush or publish light.bin";
    if (size < 0 || (uint64_t)size > UINT32_MAX || notify(b, PK_BAKE_OUTPUT, 0, 1) ||
        fflush(f) || fsync(fileno(f))) goto done;
    int closed = fclose(f);
    f = NULL;
    if (closed || notify(b, PK_BAKE_OUTPUT, 1, 1) || rename(tmp, path)) goto done;
    temp_created = 0;
    result = 0;
done:
    if (f) fclose(f);
    if (temp_created) unlink(tmp);
    free(tmp); free(path);
    return result;
}

/* pk_scene_add_level uses a shared template cache. Prevent overlapping bakes;
 * the caller also serializes against the game scene loader. */
static pthread_mutex_t bake_gate = PTHREAD_MUTEX_INITIALIZER;

int pk_light_bake_generate(const char *data_dir, PkBakeProgressFn progress_cb,
                           void *user_ctx, volatile int *cancel_flag,
                           char *err_buf, size_t err_cap)
{
    int result = PK_BAKE_ERROR, locked = 0;
    const char *error = "missing data_dir";
    Bake *b = NULL;
    if (err_buf && err_cap) err_buf[0] = '\0';
    if (cancel_flag && __atomic_load_n(cancel_flag, __ATOMIC_RELAXED)) {
        result = PK_BAKE_CANCELLED;
        goto done;
    }
    if (!data_dir || !*data_dir) goto done;
    error = "another light bake is running";
    if (pthread_mutex_trylock(&bake_gate)) goto done;
    locked = 1;
    error = "cannot allocate light bake context";
    b = calloc(1, sizeof(*b));
    if (!b) goto done;
    b->progress = progress_cb; b->user = user_ctx; b->cancel = cancel_flag;
    b->conv = bake_path(data_dir, "conv");
    if (!b->conv) goto done;
    error = "invalid or missing IoStore, schema or lighting levels";
    if (load_inputs(b, data_dir)) goto done;
    error = "cannot prepare mesh geometry, masked materials or shadow BVH";
    if (prepare_geometry(b) || build_bvh(b)) goto done;
    error = "failed to compute vertex lighting";
    if (light_all(b)) goto done;
    release_shadow(b);
    error = "failed to simplify meshes with baked lighting";
    if (simplify_all(b) || bake_output(b, &error)) goto done;
    result = PK_BAKE_OK;
done:
    if (result != PK_BAKE_OK && b && cancel_requested(b)) result = PK_BAKE_CANCELLED;
    if (err_buf && err_cap && result != PK_BAKE_OK)
        snprintf(err_buf, err_cap, "%s", result == PK_BAKE_CANCELLED ? "light bake cancelled" :
                 b && b->detail[0] ? b->detail : error);
    bake_free(b);
    if (locked) pthread_mutex_unlock(&bake_gate);
    return result;
}

/* Port of Jenova776/pukey-goddess-vita tools/pc/mesh_simp.h,
 * revision 363415f6fb0090e865e8eb30593229742457296f (GPL-3.0-or-later).
 * Appended by pk_light_bake.c in the same translation unit, after struct Bake and
 * bake_cancelled(): both are used as provided by the parent.
 *
 * Algorithm, order, math and the light-aware cost are the upstream ones. Changes:
 *  - PK_SIMP_WHY diagnostics and its getenv() switch are stripped.
 *  - Every allocation is checked; allocation failure or cancellation returns NULL with
 *    *o cleared and no memory leaked (upstream ignored allocation failures).
 *  - s_shown_init() is idempotent and thread-safe (pthread_once); the 257-entry table
 *    becomes read-only, so simultaneous mesh_simplify() calls share no mutable state.
 *  - s_shown() clamps x into [0,255]; upstream indexed the table out of bounds for x
 *    outside that domain. In-domain values are bit-identical to upstream.
 *  - SimpLim must be finite and > 0: with a zero/negative limit the upstream cost was NaN
 *    and the pass loop silently collapsed nothing or everything. Invalid arguments
 *    (null pointers, malformed shape, missing light channel, bad limits) are errors.
 *  - If all triangles disappear, retain the upstream empty baked mesh and the
 *    reader's normal fallback rather than silently changing the simplifier.
 *  - Ring growth and the pass convergence test use overflow-safe arithmetic; the qsort
 *    comparator keeps the (cost, vertex index) tie-break so ties are deterministic.
 *  - Weld still averages corner RGBA in place inside L->ch, exactly like upstream.
 *
 * mesh_simplify() returns from[new] = index of the original vertex (caller frees) or NULL
 * on error/cancel; *o is only defined on success. */
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "pk_light.h"

typedef struct { float geo, uv, nrm, light; } SimpLim;
typedef struct { uint8_t **ch; int nch; } SimpLight;   /* ch[i][v * 4 + 0..2] */

typedef struct { int *t; int n, cap; } SRing;
typedef struct {
    const PkMeshData *m;
    uint32_t (*tri)[3];
    uint8_t  *dead;
    uint32_t *pid;       /* vertex -> welded position (1st vertex with it) */
    SRing    *ring;      /* per position */
    float   (*acc)[4];
    const SimpLight *L;
    SimpLim   lim;
    float     uvcm;
} Simp;

static pthread_once_t s_shown_once = PTHREAD_ONCE_INIT;
static float s_shown_lut[257];

static void s_shown_fill(void)
{
    for (int i = 0; i < 257; i++) {
        float e = (float)i / 255.0f, c[3], o[3];
        c[0] = c[1] = c[2] = 0.4f * e * e * e * e * PK_LIGHT_MAX * pk_light_exposure(PKL_MAIN);
        pk_light_tonemap(c, o);
        s_shown_lut[i] = o[1] * 255.0f;
    }
}
static void s_shown_init(void) { pthread_once(&s_shown_once, s_shown_fill); }
static float s_shown(float x)
{
    s_shown_init();
    if (!(x > 0.0f)) x = 0.0f;   /* also catches NaN */
    if (x > 255.0f) x = 255.0f;
    int i = (int)x;              /* 0..255, s_shown_lut[i + 1] is in range */
    return s_shown_lut[i] + (s_shown_lut[i + 1] - s_shown_lut[i]) * (x - (float)i);
}

static void s_sub(const float *a, const float *b, float o[3]) { for (int k = 0; k < 3; k++) o[k] = a[k] - b[k]; }
static float s_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void s_cross(const float *a, const float *b, float o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}

/* point of the triangle closest to p (Ericson, Real-Time Collision Detection 5.1.5):
 * barycentrics in w; returns dist^2 */
static float s_closest(const float *p, const float *a, const float *b, const float *c, float w[3])
{
    float ab[3], ac[3], ap[3], bp[3], cp[3];
    s_sub(b, a, ab); s_sub(c, a, ac); s_sub(p, a, ap); s_sub(p, b, bp); s_sub(p, c, cp);
    float d1 = s_dot(ab, ap), d2 = s_dot(ac, ap), d3 = s_dot(ab, bp), d4 = s_dot(ac, bp), d5 = s_dot(ab, cp), d6 = s_dot(ac, cp);
    float vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4, v, u;
    if (d1 <= 0 && d2 <= 0) { v = 0; u = 0; }
    else if (d3 >= 0 && d4 <= d3) { v = 1; u = 0; }
    else if (vc <= 0 && d1 >= 0 && d3 <= 0) { v = d1 / (d1 - d3); u = 0; }
    else if (d6 >= 0 && d5 <= d6) { v = 0; u = 1; }
    else if (vb <= 0 && d2 >= 0 && d6 <= 0) { v = 0; u = d2 / (d2 - d6); }
    else if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { u = (d4 - d3) / (d4 - d3 + d5 - d6); v = 1 - u; }
    else { float s = va + vb + vc; if (s <= 0) { v = 0; u = 0; } else { v = vb / s; u = vc / s; } }
    w[0] = 1 - v - u; w[1] = v; w[2] = u;
    float q[3], e[3];
    for (int k = 0; k < 3; k++) q[k] = a[k] * w[0] + b[k] * w[1] + c[k] * w[2];
    s_sub(p, q, e);
    return s_dot(e, e);
}

#define SMAX 48
typedef struct { uint32_t p; int n; uint32_t wu[2], wn[2]; } SNb;   /* neighbour: 2 corners on each side */

static int s_neighbors(const Simp *s, uint32_t u, SNb *nb)
{
    int n = 0;
    const SRing *r = &s->ring[u];
    for (int i = 0; i < r->n; i++) {
        const uint32_t *t = s->tri[r->t[i]];
        int c = s->pid[t[0]] == u ? 0 : s->pid[t[1]] == u ? 1 : 2;
        for (int k = 1; k < 3; k++) {
            uint32_t w = t[(c + k) % 3], p = s->pid[w];
            int j = 0;
            while (j < n && nb[j].p != p) j++;
            if (j == n) {
                if (n == SMAX) return -1;
                nb[n++] = (SNb){ p, 0, { 0, 0 }, { 0, 0 } };
            }
            if (nb[j].n == 2) return -1;   /* more than 2 triangles on the edge */
            nb[j].wu[nb[j].n] = t[c];
            nb[j].wn[nb[j].n++] = w;
        }
    }
    return n;
}
static int s_crease(const SNb *e) { return e->n == 1 || e->wu[0] != e->wu[1] || e->wn[0] != e->wn[1]; }

/* cost (1 = at the limit) of moving position u to neighbour nb[vi]; err = accumulated error per mapped corner */
static float s_cost(const Simp *s, uint32_t u, const SNb *nb, int nn, int vi, float cut, uint32_t map[8][2], int *nmap, float err[8][4])
{
    const float *P = s->m->pos, *pu = &P[u * 3];
    uint32_t v = nb[vi].p;
    const SRing *r = &s->ring[u], *rv = &s->ring[v];
    int nc = 0, other = -1, nm = 0;
    for (int i = 0; i < nn; i++) if (s_crease(&nb[i])) { nc++; if (i != vi) other = i; }
    if (nc && (nc != 2 || !s_crease(&nb[vi]))) return 9;
    if (nc && nb[vi].n != nb[other].n) return 9;
    /* shared neighbours = triangles of the edge */
    int common = 0;
    for (int i = 0; i < nn; i++) {
        if (i == vi) continue;
        int f = 0;
        for (int j = 0; j < rv->n && !f; j++) for (int k = 0; k < 3; k++) f |= s->pid[s->tri[rv->t[j]][k]] == nb[i].p;
        common += f;
    }
    if (common != nb[vi].n) return 9;
    for (int i = 0; i < nb[vi].n; i++) {
        int j = 0;
        while (j < nm && map[j][0] != nb[vi].wu[i]) j++;
        if (j < nm) { if (map[j][1] != nb[vi].wn[i]) return 9; continue; }
        map[nm][0] = nb[vi].wu[i];
        map[nm++][1] = nb[vi].wn[i];
    }
    float gl = 0;
    if (nc) {   /* the border/seam moves: distance from u to the new segment */
        float w[3];
        gl = s_closest(pu, &P[v * 3], &P[nb[other].p * 3], &P[nb[other].p * 3], w);
    }
    float worst = 0;
    float bd[8], bw[8][3];
    uint32_t bt[8][3];
    for (int j = 0; j < nm; j++) bd[j] = 1e30f;
    for (int i = 0; i < r->n; i++) {
        const uint32_t *t = s->tri[r->t[i]];
        int c = s->pid[t[0]] == u ? 0 : s->pid[t[1]] == u ? 1 : 2;
        uint32_t a = t[(c + 1) % 3], b = t[(c + 2) % 3];
        if (s->pid[a] == v || s->pid[b] == v) continue;
        int j = 0;
        while (j < nm && map[j][0] != t[c]) j++;
        if (j == nm) return 9;
        float e1[3], e2[3], n0[3], n1[3];
        s_sub(&P[a * 3], pu, e1); s_sub(&P[b * 3], pu, e2); s_cross(e1, e2, n0);
        s_sub(&P[a * 3], &P[v * 3], e1); s_sub(&P[b * 3], &P[v * 3], e2); s_cross(e1, e2, n1);
        float l0 = s_dot(n0, n0), l1 = s_dot(n1, n1), d = s_dot(n0, n1), e3[3];
        s_sub(e1, e2, e3);
        float mx = fmaxf(s_dot(e1, e1), fmaxf(s_dot(e2, e2), s_dot(e3, e3)));
        if (l1 <= 1e-5f * mx * mx || (l0 > 0 && (d <= 0 || d * d < 0.25f * l0 * l1))) return 9;   /* sliver or > 60 degree turn */
        float w[3], q = s_closest(pu, &P[v * 3], &P[a * 3], &P[b * 3], w);
        if (q < bd[j]) { bd[j] = q; memcpy(bw[j], w, 12); bt[j][0] = map[j][1]; bt[j][1] = a; bt[j][2] = b; }
    }
    for (int j = 0; j < nm; j++) {
        uint32_t o = map[j][0];
        if (bd[j] > 1e29f) {   /* every triangle of the corner disappears: compare with the destination vertex */
            bw[j][0] = 1; bw[j][1] = bw[j][2] = 0;
            bt[j][0] = bt[j][1] = bt[j][2] = map[j][1];
            float e[3];
            s_sub(pu, &P[v * 3], e);
            bd[j] = s_dot(e, e);
        }
        float *E = err[j];
        E[0] = s->acc[o][0] + sqrtf(fmaxf(bd[j], gl));
        worst = fmaxf(worst, E[0] / s->lim.geo);
        if (worst > cut) return worst;
        float du[2] = { 0, 0 }, n[3] = { 0, 0, 0 };
        for (int k = 0; k < 2; k++) {
            for (int q = 0; q < 3; q++) du[k] += s->m->uv[bt[j][q] * 2 + (uint32_t)k] * bw[j][q];
            du[k] -= s->m->uv[o * 2 + (uint32_t)k];
        }
        E[1] = s->acc[o][1] + sqrtf(du[0] * du[0] + du[1] * du[1]) * s->uvcm;
        worst = fmaxf(worst, E[1] / s->lim.uv);
        if (worst > cut) return worst;
        float ln = 0, lo = 0, dt = 0;
        for (int k = 0; k < 3; k++) {
            for (int q = 0; q < 3; q++) n[k] += (float)s->m->normal[bt[j][q] * 4 + (uint32_t)k] * bw[j][q];
            float y = s->m->normal[o * 4 + (uint32_t)k];
            ln += n[k] * n[k]; lo += y * y; dt += n[k] * y;
        }
        E[2] = s->acc[o][2] + (ln > 0 && lo > 0 ? 1.0f - dt / sqrtf(ln * lo) : 0);
        worst = fmaxf(worst, E[2] / s->lim.nrm);
        float dl = 0, room = cut * s->lim.light - s->acc[o][3];
        for (int c = 0; c < s->L->nch && dl <= room; c++)
            for (int k = 0; k < 3; k++) {
                const uint8_t *l = s->L->ch[c] + k;
                float x = (float)l[bt[j][0] * 4] * bw[j][0] + (float)l[bt[j][1] * 4] * bw[j][1] + (float)l[bt[j][2] * 4] * bw[j][2];
                dl = fmaxf(dl, fabsf(s_shown(x) - s_shown((float)l[o * 4])));
            }
        E[3] = s->acc[o][3] + dl;
        worst = fmaxf(worst, E[3] / s->lim.light);
        if (worst > cut) return worst;
    }
    *nmap = nm;
    return worst;
}

typedef struct { float c; uint32_t u; } SCand;
static int s_cmp(const void *a, const void *b)
{
    const SCand *x = a, *y = b;
    return x->c < y->c ? -1 : x->c > y->c ? 1 : x->u < y->u ? -1 : x->u > y->u;
}

/* appends triangle t to a ring; 0 ok, -1 on overflow/OOM */
static int s_ring_push(SRing *r, int t)
{
    if (r->n < 0 || r->cap < r->n) return -1;
    if (r->n == r->cap) {
        if ((unsigned)r->cap > 0x3FFFFFFFu) return -1;
        int cap = r->cap ? r->cap * 2 : 8;
        int *nt = realloc(r->t, (size_t)cap * sizeof(*nt));
        if (!nt) return -1;
        r->t = nt;
        r->cap = cap;
    }
    r->t[r->n++] = t;
    return 0;
}

/* returns the new mesh in *o (vertices in order of use); from[new] = old vertex (malloc).
 * NULL on invalid input, allocation failure or cancel; *o is then cleared. */
static uint32_t *mesh_simplify(const Bake *b, const PkMeshData *m, const SimpLight *L, SimpLim lim, PkMeshData *o)
{
    if (!o) return NULL;
    memset(o, 0, sizeof(*o));
    if (!b || !m || !L) return NULL;
    uint32_t nv = m->nverts, nt = m->nindices / 3;
    if (!nv || !m->pos || !m->uv || !m->normal || (m->nindices && !m->indices) ||
        m->nindices % 3u || m->nindices > (uint32_t)INT32_MAX ||
        m->nsections < 0 || (m->nsections && !m->sections) ||
        L->nch < 0 || (L->nch && !L->ch) ||
        !(lim.geo > 0.0f) || !(lim.uv > 0.0f) || !(lim.nrm > 0.0f) || !(lim.light > 0.0f) ||
        !isfinite(lim.geo) || !isfinite(lim.uv) || !isfinite(lim.nrm) || !isfinite(lim.light)) return NULL;
    uint64_t nv64 = nv, nt64 = nt;
    if (nt64 > ((uint64_t)SIZE_MAX - 12) / 12 || nv64 > ((uint64_t)SIZE_MAX - 4) / 4 ||
        nv64 > (uint64_t)SIZE_MAX / sizeof(SRing) - 1 || nv64 > (uint64_t)SIZE_MAX / sizeof(SCand) - 1) return NULL;
    for (int c = 0; c < L->nch; c++) if (!L->ch[c]) return NULL;
    s_shown_init();

    Simp s;
    memset(&s, 0, sizeof(s));
    s.m = m; s.L = L; s.lim = lim;
    uint32_t *from = NULL, *to = NULL, *ix = NULL, *nxt = NULL, *rep = NULL, *cnt = NULL, *h = NULL;
    float *lsum = NULL, *pos = NULL, *uv = NULL;
    int8_t *normal = NULL;
    PkMeshSection *secs = NULL;
    SCand *cand = NULL;
    uint8_t *lock = NULL;

    s.tri = malloc((size_t)nt * 12 + 12);
    s.dead = calloc((size_t)nt + 1, 1);
    s.pid = malloc((size_t)nv * 4 + 4);
    s.ring = calloc((size_t)nv + 1, sizeof(SRing));
    s.acc = calloc((size_t)nv + 1, 16);
    if (!s.tri || !s.dead || !s.pid || !s.ring || !s.acc) goto fail;
    for (uint32_t i = 0; i < nt * 3; i++) {
        uint32_t v = m->is32 ? ((const uint32_t *)m->indices)[i] : ((const uint16_t *)m->indices)[i];
        if (v >= nv) goto fail;   /* parent validates indices; never trust a bad one */
        s.tri[i / 3][i % 3] = v;
    }
    uint32_t hn = 64;
    uint64_t need = nv64 * 2;
    while ((uint64_t)hn < need) {
        if (hn > 0x7FFFFFFFu) goto fail;
        hn *= 2;
    }
    h = calloc(hn, 4);
    if (!h) goto fail;
    for (uint32_t v = 0; v < nv; v++) {
        if (!(v & 0xFFu) && bake_cancelled(b)) goto fail;
        float p[3];
        for (uint32_t k = 0; k < 3; k++) p[k] = m->pos[v * 3 + k] + 0.0f;   /* -0 = 0 */
        uint32_t bts[3];
        memcpy(bts, p, 12);
        uint32_t i = (bts[0] * 73856093u ^ bts[1] * 19349663u ^ bts[2] * 83492791u);
        i = (i ^ i >> 15) & (hn - 1);
        while (h[i] && (m->pos[(h[i] - 1) * 3] != p[0] || m->pos[(h[i] - 1) * 3 + 1] != p[1] || m->pos[(h[i] - 1) * 3 + 2] != p[2])) i = (i + 1) & (hn - 1);
        if (!h[i]) h[i] = v + 1;
        s.pid[v] = h[i] - 1;
    }
    free(h); h = NULL;
    /* corners split only by the normal (unused by the Vita with baked light) merge into
     * one with the average light when their light is similar; a fully faceted mesh
     * (3 vertices per triangle) always merges. APPROXIMATION: smooth instead of faceted shading */
    int facet = nv64 > nt64 * 5 / 2;
    uint64_t lsum_n = (uint64_t)(L->nch ? L->nch : 1) * 3u * 64u;
    if (lsum_n > (uint64_t)SIZE_MAX / 4) goto fail;
    nxt = malloc((size_t)nv * 4 + 4);
    rep = malloc((size_t)nv * 4 + 4);
    cnt = calloc((size_t)nv + 1, 4);
    lsum = calloc((size_t)lsum_n, 4);
    if (!nxt || !rep || !cnt || !lsum) goto fail;
    for (uint32_t v = 0; v < nv; v++) {   /* list per position: pid -> next */
        rep[v] = v;
        nxt[v] = 0;
        if (s.pid[v] != v) { nxt[v] = nxt[s.pid[v]]; nxt[s.pid[v]] = v; }
    }
    const float *shown = s_shown_lut;
    for (uint32_t p = 0; p < nv; p++) {
        if (!(p & 0xFFu) && bake_cancelled(b)) goto fail;
        if (s.pid[p] != p || !nxt[p]) continue;
        uint32_t g[64];
        int ng = 0;
        for (uint32_t v = p, first = 1; first || v; v = nxt[v], first = 0) {
            int j = 0;
            for (; j < ng; j++) {
                uint32_t r = g[j];
                int ok = fabsf(m->uv[r * 2] - m->uv[v * 2]) + fabsf(m->uv[r * 2 + 1] - m->uv[v * 2 + 1]) < 1e-4f;
                if (!facet) for (int c = 0; c < L->nch && ok; c++) for (int k = 0; k < 3; k++) ok &= (abs(L->ch[c][r * 4 + (uint32_t)k] - L->ch[c][v * 4 + (uint32_t)k]) <= 48 || fabsf(shown[L->ch[c][r * 4 + (uint32_t)k]] - shown[L->ch[c][v * 4 + (uint32_t)k]]) < 24.0f);
                if (ok) break;
            }
            if (j == ng) {
                if (ng == 64) break;
                g[ng++] = v;
                memset(lsum + (size_t)j * (size_t)L->nch * 3, 0, (size_t)L->nch * 12);
            }
            rep[v] = g[j];
            cnt[g[j]]++;
            for (int c = 0; c < L->nch; c++) for (int k = 0; k < 3; k++) lsum[(j * L->nch + c) * 3 + k] += L->ch[c][v * 4 + (uint32_t)k];
        }
        for (int j = 0; j < ng; j++)
            for (int c = 0; c < L->nch; c++) for (int k = 0; k < 3; k++) L->ch[c][g[j] * 4 + (uint32_t)k] = (uint8_t)(lsum[(j * L->nch + c) * 3 + k] / (float)cnt[g[j]] + 0.5f);
    }
    for (uint32_t i = 0; i < nt * 3; i++) s.tri[i / 3][i % 3] = rep[s.tri[i / 3][i % 3]];
    free(nxt); nxt = NULL; free(rep); rep = NULL; free(cnt); cnt = NULL; free(lsum); lsum = NULL;
    double a3 = 0, a2 = 0;
    for (uint32_t t = 0; t < nt; t++) {
        if (!(t & 0xFFu) && bake_cancelled(b)) goto fail;
        const uint32_t *q = s.tri[t];
        uint32_t p[3] = { s.pid[q[0]], s.pid[q[1]], s.pid[q[2]] };
        if (p[0] == p[1] || p[1] == p[2] || p[0] == p[2]) { s.dead[t] = 1; continue; }
        float e1[3], e2[3], c[3];
        s_sub(&m->pos[q[1] * 3], &m->pos[q[0] * 3], e1); s_sub(&m->pos[q[2] * 3], &m->pos[q[0] * 3], e2); s_cross(e1, e2, c);
        a3 += sqrtf(s_dot(c, c));
        const float *A = &m->uv[q[0] * 2], *B = &m->uv[q[1] * 2], *C = &m->uv[q[2] * 2];
        a2 += fabsf((B[0] - A[0]) * (C[1] - A[1]) - (B[1] - A[1]) * (C[0] - A[0]));
        for (int k = 0; k < 3; k++)
            if (s_ring_push(&s.ring[p[k]], (int)t)) goto fail;
    }
    s.uvcm = a2 > 1e-12 ? (float)sqrt(a3 / a2) : 0;
    cand = malloc((size_t)nv * sizeof(*cand) + sizeof(*cand));
    lock = malloc((size_t)nv + 1);
    if (!cand || !lock) goto fail;
    uint32_t map[8][2];
    float err[8][4];
    int nm;
    for (int pass = 0; pass < 80; pass++) {
        if (bake_cancelled(b)) goto fail;
        float cut = fminf(1.0f, 0.1f * (float)(pass + 1));
        uint32_t nc = 0, done = 0;
        SNb nb[SMAX];
        for (uint32_t u = 0; u < nv; u++) {
            if (!(u & 0xFFu) && bake_cancelled(b)) goto fail;
            if (!s.ring[u].n) continue;
            int n = s_neighbors(&s, u, nb);
            float best = cut;
            int ok = 0;
            for (int i = 0; i < n; i++) {
                float c = s_cost(&s, u, nb, n, i, best, map, &nm, err);
                if (c <= best) { best = c; ok = 1; }
            }
            if (ok) cand[nc++] = (SCand){ best, u };
        }
        qsort(cand, nc, sizeof(*cand), s_cmp);
        memset(lock, 0, nv);
        for (uint32_t i = 0; i < nc; i++) {
            if (!(i & 0xFFu) && bake_cancelled(b)) goto fail;
            uint32_t u = cand[i].u;
            if (lock[u]) continue;
            int n = s_neighbors(&s, u, nb), bi = -1, held = 0;
            for (int k = 0; k < n; k++) held |= lock[nb[k].p];
            if (held || n < 0) continue;
            float best = cut;
            for (int k = 0; k < n; k++) {   /* tie: shortest edge */
                float c = s_cost(&s, u, nb, n, k, best, map, &nm, err), e[3], f[3];
                if (c > best) continue;
                if (bi >= 0 && c == best) {
                    s_sub(&m->pos[u * 3], &m->pos[nb[k].p * 3], e);
                    s_sub(&m->pos[u * 3], &m->pos[nb[bi].p * 3], f);
                    if (s_dot(e, e) >= s_dot(f, f)) continue;
                }
                best = c;
                bi = k;
            }
            if (bi < 0 || s_cost(&s, u, nb, n, bi, cut, map, &nm, err) > cut) continue;
            uint32_t v = nb[bi].p;
            for (int k = 0; k < n; k++) lock[nb[k].p] = 1;
            for (int j = 0; j < nm; j++)
                for (int k = 0; k < 4; k++) s.acc[map[j][1]][k] = fmaxf(s.acc[map[j][1]][k], err[j][k]);
            SRing *r = &s.ring[u];
            for (int q = 0; q < r->n; q++) {
                int t = r->t[q], gone = 0;
                for (int k = 0; k < 3; k++) gone |= s.pid[s.tri[t][k]] == v;
                if (gone) {
                    s.dead[t] = 1;
                    for (int k = 0; k < 3; k++) {
                        uint32_t p = s.pid[s.tri[t][k]];
                        if (p == u) continue;
                        SRing *x = &s.ring[p];
                        for (int y = 0; y < x->n; y++) if (x->t[y] == t) { x->t[y] = x->t[--x->n]; break; }
                    }
                    continue;
                }
                for (int k = 0; k < 3; k++)
                    for (int j = 0; j < nm; j++) if (s.tri[t][k] == map[j][0]) { s.tri[t][k] = map[j][1]; break; }
                if (s_ring_push(&s.ring[v], t)) goto fail;
            }
            r->n = 0;
            done++;
        }
        if (cut >= 1.0f && (uint64_t)done * 500 < (uint64_t)nc + 500) break;
    }

    from = calloc((size_t)nv + 1, 4);
    to = malloc((size_t)nv * 4 + 4);
    ix = malloc((size_t)nt * 12 + 12);
    secs = malloc((size_t)m->nsections * sizeof(PkMeshSection) + 1);
    if (!from || !to || !ix || !secs) goto fail;
    memset(to, 255, (size_t)nv * 4);
    uint32_t n = 0, k = 0;
    for (int e = 0; e < m->nsections; e++) {
        if (!(e & 0xFF) && bake_cancelled(b)) goto fail;
        PkMeshSection *q = &secs[e];
        *q = m->sections[e];
        uint32_t f = (uint32_t)q->first_index / 3, start = k;
        for (uint32_t t = f; t < f + (uint32_t)q->num_tris && t < nt; t++) {
            if (s.dead[t]) continue;
            for (int c = 0; c < 3; c++) {
                uint32_t v = s.tri[t][c];
                if (to[v] == 0xFFFFFFFFu) { to[v] = n; from[n++] = v; }
                ix[k++] = to[v];
            }
        }
        q->first_index = (int32_t)start;
        q->num_tris = (int32_t)((k - start) / 3);
    }
    int is32 = n > 65536;
    if (!is32) for (uint32_t i = 0; i < k; i++) ((uint16_t *)ix)[i] = (uint16_t)ix[i];
    pos = malloc((size_t)n * 12 + 1);
    uv = malloc((size_t)n * 8 + 1);
    normal = malloc((size_t)n * 4 + 1);
    if (!pos || !uv || !normal) goto fail;
    for (uint32_t i = 0; i < n; i++) {
        if (!(i & 0xFFu) && bake_cancelled(b)) goto fail;
        memcpy(&pos[i * 3], &m->pos[from[i] * 3], 12);
        memcpy(&uv[i * 2], &m->uv[from[i] * 2], 8);
        memcpy(&normal[i * 4], &m->normal[from[i] * 4], 4);
    }
    *o = *m;   /* keeps mats, nmats, bounds and lod like upstream */
    o->nverts = n;
    o->nindices = k;
    o->is32 = is32;
    o->indices = ix;
    o->pos = pos;
    o->uv = uv;
    o->normal = normal;
    o->sections = secs;
    free(to); free(cand); free(lock);
    for (uint32_t q = 0; q < nv; q++) free(s.ring[q].t);
    free(s.ring); free(s.tri); free(s.dead); free(s.pid); free(s.acc);
    return from;

fail:
    free(from); free(to); free(ix); free(secs); free(pos); free(uv); free(normal);
    free(nxt); free(rep); free(cnt); free(lsum); free(h); free(cand); free(lock);
    if (s.ring) {
        for (uint32_t q = 0; q < nv; q++) free(s.ring[q].t);
        free(s.ring);
    }
    free(s.tri); free(s.dead); free(s.pid); free(s.acc);
    return NULL;   /* *o stays cleared from entry */
}

static int simplify_job(Bake *b, void *ctx, uint64_t id)
{
    (void)ctx;
    BakeMesh *mesh = &b->mesh[id];
    if (bake_cancelled(b)) return -1;
    uint32_t count = 0;
    SimpLight light = {0};
    for (int i = 0; i < b->scene.nmeshes; ++i) count += b->mesh_for[i] == id;
    if (!count || count > INT_MAX / PKL_SETS) return -1;
    light.ch = malloc((size_t)count * PKL_SETS * sizeof(*light.ch));
    if (!light.ch) return -1;
    for (int i = 0; i < b->scene.nmeshes; ++i) {
        if (b->mesh_for[i] != id) continue;
        for (int k = 0; k < PKL_SETS; ++k)
            if (pk_light_level_in_set(&b->scene, b->scene.meshes[i].level, k))
                light.ch[light.nch++] = b->rgba + ((size_t)k * b->vertices + b->instances[i].first) * 4;
    }
    float k2 = (uint64_t)count * mesh->t0 > 35000 && count > 1 ? 1.8f : 1.0f;
    float sc1 = PK_LIGHT_EDGE / pk_light_mesh_edge(&b->scene, mesh->path);
    b->from[id] = mesh_simplify(b, &mesh->md, &light,
                              (SimpLim){0.3f * k2 / sc1, 0.6f * k2 / sc1, 2.5f, 20.0f * k2},
                              &b->reduced[id]);
    free(light.ch);
    if (!b->from[id]) return -1;
    pk_smesh_free(&mesh->md);
    return 0;
}

static int simplify_all(Bake *b)
{
    b->reduced = calloc(b->nmesh, sizeof(*b->reduced));
    b->from = calloc(b->nmesh, sizeof(*b->from));
    if (!b->reduced || !b->from) return -1;
    return run_jobs(b, PK_BAKE_SIMPLIFY, b->nmesh, simplify_job, NULL);
}

/* Masked shadow alpha, including the upstream converted-texture fallback.
 *
 * Port fiel de upstream Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f:
 *   tools/pc/light_bake.c:92-121  (AlphaTex, alpha_tex)
 *   tools/pc/light_bake.c:123-130 (tri_solid fica no chamador; aqui o mapa guarda o alfa cru, limiar 85/255)
 *   tools/pc/texpack.h:10-92      (TpTex/tp_bytes/tp_read: mip escolhido, cadeia com swizzle, reducao, .pktx)
 * alpha_tex: 0 = sucesso, *out = -1 (opaco: caminho vazio, DXT1 ou pktx fmt 1) ou indice do slot em b->alpha
 * (mapa de alfa 8 bits com lados arredondados para cima em multiplos de 4); -1 = erro (textura masked
 * ausente/ilegivel, formato sem alfa suportado, memoria, cancelamento, slots cheios).
 * Diferenca deliberada em relacao ao upstream (light_bake.c:107), que no erro seguia com "bloqueia inteiro":
 * aqui e erro (.docs/architecture/android-light-bake.md:20-22). O slot so e ocupado em sucesso; falha nao
 * envenena o cache. Textura aceita e guardada por caminho do jogo (alpha[i].path), como no upstream.
 */
#include "pk_convpath.h"
#include "pk_oodle.h"
#include "pk_texpack.h"

#define ALP_DIM      1024        /* light_bake.c:107: tp_read(ios, g_conv, p, 1024, &t) */
#define ALP_CLIP     85          /* light_bake.c:129: OpacityMaskClipValue 0,3333 -> alfa >= 85/255 */
#define ALP_MAX_SIDE 16384       /* pk_texture.c:40: TEX_MAX_SIDE, maior lado aceito pelo motor */
#define ALP_PKTX_MAX (64u << 20) /* pk_texture.c:241: maior .pktx lido pelo motor */

/* resultado de leitura: DXT5 pronto (d != NULL) ou DXT1/sem alfa (dxt1 = 1, d = NULL) */
typedef struct { int w, h, dxt1; uint8_t *d; size_t size; } AlpTex;

static size_t alp_bytes(int w, int h, int dxt1)
{
    return (size_t)((w + 3) / 4) * (size_t)((h + 3) / 4) * (dxt1 ? 8u : 16u);   /* texpack.h:17 */
}

/* .pktx de conv/Tex (tools/pc/texpack.h:31-45; formato em tools/pc/tex_convert.c: cabecalho LE de 24 B:
 * "PKTX"(0x58544B50), versao 1, formato (1 = DXT1, 5 = DXT5, 8 = G8), w, h, bytes). So e tentado quando o
 * .uasset nao e DXT1/DXT5/B8G8R8A8/G8, como no tp_read. O payload DXT e linear em blocos (encode_dxt). */
static int alp_read_pktx(struct Bake *b, const char *tex, const char *ios_path, AlpTex *t)
{
    if (!b->conv || !b->conv[0]) { fprintf(stderr, "  masked sem DXT e sem pasta conv: %s\n", tex); return -1; }
    const char *rel = strstr(ios_path, "/Content/");
    char cr[400], child[416];
    pk_conv_tex_rel(rel ? rel + 9 : ios_path, cr, sizeof(cr));
    int cn = snprintf(child, sizeof(child), "Tex/%s", cr);
    if (cn < 0 || (size_t)cn >= sizeof(child)) return -1;
    char *fn = bake_path(b->conv, child);
    if (!fn) { fprintf(stderr, "  masked sem caminho pktx: %s\n", tex); return -1; }
    FILE *f = fopen(fn, "rb");
    free(fn);
    if (!f) { fprintf(stderr, "  masked sem DXT e sem pktx: %s\n", tex); return -1; }
    uint32_t h[6];
    memset(h, 0, sizeof(h));
    int rc = -1;
    uint8_t *d = NULL;
    if (fread(h, 4, 6, f) == 6 && h[0] == 0x58544B50u && h[1] == 1 && (h[2] == 1 || h[2] == 5) &&
        h[3] > 0 && h[4] > 0 && h[3] <= ALP_MAX_SIDE && h[4] <= ALP_MAX_SIDE) {
        if (h[2] == 1) {   /* DXT1 has no alpha mask; verify the declared payload without loading it. */
            size_t need = alp_bytes((int)h[3], (int)h[4], 1);
            if (h[5] >= need && h[5] <= ALP_PKTX_MAX && !fseeko(f, 0, SEEK_END) &&
                ftello(f) >= (off_t)(sizeof(h) + h[5])) {
                t->w = (int)h[3]; t->h = (int)h[4]; t->dxt1 = 1; t->d = NULL; t->size = 0;
                rc = 0;
            }
        } else {
            size_t need = alp_bytes((int)h[3], (int)h[4], 0);
            if (need && (size_t)h[5] >= need && h[5] <= ALP_PKTX_MAX) {
                d = malloc((size_t)h[5]);
                if (d && fread(d, 1, (size_t)h[5], f) == (size_t)h[5]) {
                    t->w = (int)h[3]; t->h = (int)h[4]; t->dxt1 = 0; t->d = d; t->size = (size_t)h[5];
                    d = NULL;
                    rc = 0;
                }
            }
        }
    }
    free(d);
    fclose(f);
    if (rc != 0) fprintf(stderr, "  masked pktx ausente/invalido: %s\n", tex);
    return rc;
}

/* Ramo DXT de tp_read (tools/pc/texpack.h:46-86) com dim = ALP_DIM (light_bake.c:107): escolhe o primeiro mip
 * com lado <= 1024 (ou o ultimo), volta para multiplo de 4, encadeia todos os mips com lado >= 4 quando o
 * primeiro e potencia de 2 (swizzle GXM, yfirst = 1), reduz com pk_dxt_reduce quando ainda passa de 1024,
 * senao copia. Tamanhos/offsets sao validados antes de cada leitura; no erro libera o que alocou. */
static int alp_read_dxt_pkg(struct Bake *b, const char *ios_path, const uint8_t *raw, size_t raw_n, const PkTexInfo *ti,
                            int dxt1, AlpTex *t)
{
    PkIoStore *ios = &b->ios;
    uint8_t *own = NULL;
    int rc = -1;
    if (ti->mip_count < 1 || ti->mip_count > PK_TEX_MAX_MIPS) return -1;
    int m = 0;
    while (m + 1 < ti->mip_count && (ti->mips[m].w > ALP_DIM || ti->mips[m].h > ALP_DIM)) m++;
    while (m > 0 && (ti->mips[m].w % 4 || ti->mips[m].h % 4)) m--;
    const PkTexMip *mp = &ti->mips[m];
    int want = 1;
    if (mp->w > 0 && mp->h > 0 && mp->w <= ALP_DIM && mp->h <= ALP_DIM)
        while (m + want < ti->mip_count && ti->mips[m + want].w >= 4 && ti->mips[m + want].h >= 4) want++;
    int chain = want > 1 && !(mp->w & (mp->w - 1)) && !(mp->h & (mp->h - 1));
    if (!chain) want = 1;
    size_t total = 0;
    for (int i = 0; i < want; i++) {
        const PkTexMip *q = &ti->mips[m + i];
        if (q->w <= 0 || q->h <= 0 || q->w > ALP_MAX_SIDE || q->h > ALP_MAX_SIDE) return -1;
        size_t qb = alp_bytes(q->w, q->h, dxt1);
        if (!qb || qb > (size_t)-1 - total) return -1;
        total += qb;
    }
    if (!total) return -1;
    uint8_t *d = malloc(total);
    if (!d) return -1;
    t->w = mp->w; t->h = mp->h; t->dxt1 = dxt1; t->d = d; t->size = total;
    char ub[512];
    size_t pl = strlen(ios_path);
    int un = pl >= 7 ? snprintf(ub, sizeof(ub), "%.*s.ubulk", (int)(pl - 7), ios_path) : -1;   /* texpack.h:62-63 */
    if (un < 0 || (size_t)un >= sizeof(ub)) { free(t->d); t->d = NULL; t->size = 0; return -1; }
    size_t at = 0;
    for (int i = 0; i < want; i++) {
        const PkTexMip *q = &ti->mips[m + i];
        size_t qb = alp_bytes(q->w, q->h, dxt1);
        if ((int64_t)qb != q->size) goto fail;   /* texpack.h:67 */
        const uint8_t *px;
        if (q->inline_offset >= 0) {
            if ((uint64_t)q->inline_offset > (uint64_t)raw_n || qb > raw_n - (size_t)q->inline_offset) goto fail;
            px = raw + (size_t)q->inline_offset;
        } else {
            int bi = pk_ios_find(ios, ub);
            if (bi < 0 || q->bulk_offset < 0) goto fail;
            own = malloc(qb + PK_OODLE_SAFE_SPACE);   /* pk_oodle.h:10-12 */
            if (!own) goto fail;
            if (pk_ios_read(ios, (uint32_t)bi, (uint64_t)q->bulk_offset, own, qb) != 0) goto fail;   /* texpack.h:70-74 */
            px = own;
        }
        if (bake_cancelled(b)) goto fail;
        if (chain) {
            unsigned bw = (unsigned)(q->w + 3) / 4, bh = (unsigned)(q->h + 3) / 4;
            if ((bw & (bw - 1)) || (bh & (bh - 1)) || qb > t->size - at) goto fail;
            pk_swizzle_blocks(t->d + at, px, bw, bh, dxt1 ? 8u : 16u, 1);
            at += qb;
        } else if (q->w > ALP_DIM || q->h > ALP_DIM) {
            /* chain e falso neste ramo => want == 1, o laco termina aqui (texpack.h:76-82) */
            int nw = 0, nh = 0;
            size_t nb = 0;
            uint8_t *red = pk_dxt_reduce(px, q->w, q->h, dxt1, pk_dxt_reduce_factor(q->w, q->h, ALP_DIM), &nw, &nh, &nb);
            free(t->d);
            t->d = red;
            t->size = red ? nb : 0;
            if (!red) goto fail;
            if (nw <= 0 || nh <= 0 || nw > ALP_MAX_SIDE || nh > ALP_MAX_SIDE || nb != alp_bytes(nw, nh, dxt1)) goto fail;
            t->w = nw; t->h = nh;
        } else {
            if (qb > t->size) goto fail;
            memcpy(t->d, px, qb);   /* texpack.h:83 */
        }
        free(own);
        own = NULL;
    }
    rc = 0;
fail:
    free(own);
    if (rc != 0 && t->d) { free(t->d); t->d = NULL; t->size = 0; t->w = t->h = 0; }
    return rc;
}

/* Replica tp_read (texpack.h:20-92) para o alfa: .uasset do IoStore, export 0 em pk_zen_texture_info
 * (texpack.h:29), DXT5 -> cadeia/reducao, DXT1 -> opaco, outros formatos (menos B8G8R8A8/G8) tentam o .pktx.
 * Qualquer falha e erro; nada de "bloqueia inteiro". */
static int alp_read_tex(struct Bake *b, const char *tex, const char *ios_path, AlpTex *t)
{
    PkIoStore *ios = &b->ios;
    uint8_t *raw = NULL;
    size_t raw_n = 0;
    PkZenPackage z;
    PkTexInfo ti;
    int rc = -1;
    int idx = pk_ios_find(ios, ios_path);
    if (idx < 0) { fprintf(stderr, "  masked ausente no IoStore: %s (%s)\n", tex, ios_path); return -1; }
    if (pk_ios_read_all(ios, (uint32_t)idx, &raw, &raw_n) != 0) {
        fprintf(stderr, "  masked ilegivel no IoStore: %s (%s)\n", tex, ios_path);
        return -1;
    }
    if (bake_cancelled(b)) { free(raw); return -1; }
    memset(&z, 0, sizeof(z));
    if (pk_zen_parse(&z, raw, raw_n) != 0) {
        pk_zen_free(&z);   /* parse zera e pode ter alocado names/imports antes de falhar; liberar mesmo assim */
        fprintf(stderr, "  masked .uasset invalido: %s\n", tex);
        free(raw);
        return -1;
    }
    if (pk_zen_texture_info(&z, 0, &ti) == 0) {
        if (!strcmp(ti.pixel_format, "PF_DXT1")) {
            t->w = t->h = 0; t->dxt1 = 1; t->d = NULL; t->size = 0;   /* DXT1 sem alfa: opaco */
            rc = 0;
        } else if (!strcmp(ti.pixel_format, "PF_DXT5")) {
            rc = alp_read_dxt_pkg(b, ios_path, raw, raw_n, &ti, 0, t);
            if (rc != 0) fprintf(stderr, "  masked DXT5 ilegivel: %s (%s)\n", tex, ios_path);
        } else if (strcmp(ti.pixel_format, "PF_B8G8R8A8") && strcmp(ti.pixel_format, "PF_G8")) {
            rc = alp_read_pktx(b, tex, ios_path, t);   /* texpack.h:31-45 */
        } else {
            fprintf(stderr, "  masked em formato sem DXT (%s): %s\n", ti.pixel_format, tex);
        }
    } else fprintf(stderr, "  masked sem FTexturePlatformData: %s\n", tex);
    pk_zen_free(&z);
    free(raw);
    return rc;
}

/* light_bake.c:96-121. 0 = sucesso (*out = -1 opaco ou indice do slot), -1 = erro. */
static int alpha_tex(struct Bake *b, const char *tex, int *out)
{
    if (!b || !out) return -1;
    if (!tex) tex = "";
    if (!tex[0]) { *out = -1; return 0; }                        /* light_bake.c:98: sem textura = opaco */
    int slots = (int)(sizeof(b->alpha) / sizeof(b->alpha[0]));
    if (b->nalpha < 0 || b->nalpha > slots) return -1;
    for (int i = 0; i < b->nalpha; i++)
        if (!strcmp(b->alpha[i].path, tex)) { *out = b->alpha[i].a ? i : -1; return 0; }   /* light_bake.c:99 */
    if (b->nalpha == slots) { fprintf(stderr, "[ERRO] texturas masked demais\n"); return -1; }   /* upstream: exit(1) */
    if (bake_cancelled(b)) return -1;
    char ios_path[256];                                          /* light_bake.c:103,106 */
    pk_game_path_to_ios(tex, ios_path, sizeof(ios_path));
    AlpTex t;
    memset(&t, 0, sizeof(t));
    if (alp_read_tex(b, tex, ios_path, &t) != 0) { free(t.d); return -1; }
    uint8_t *a = NULL;
    int aw = 0, ah = 0;
    if (!t.dxt1) {                                               /* light_bake.c:108-119: so DXT5 tem alfa */
        int bw = (t.w + 3) / 4, bh = (t.h + 3) / 4;
        if (t.w <= 0 || t.h <= 0 || t.w > ALP_MAX_SIDE || t.h > ALP_MAX_SIDE || bw <= 0 || bh <= 0 || !t.d ||
            t.size < (size_t)bw * (size_t)bh * 16) { free(t.d); return -1; }
        aw = bw * 4;
        ah = bh * 4;
        a = malloc((size_t)aw * (size_t)ah);
        if (!a) { free(t.d); return -1; }
        long solid = 0;
        size_t blocks = (size_t)bw * (size_t)bh;
        for (size_t blk = 0; blk < blocks; blk++) {
            if ((blk & 255) == 0 && bake_cancelled(b)) { free(a); free(t.d); return -1; }
            uint8_t c[16][4];
            pk_dxt_decode_block(t.d + blk * 16, 0, c);           /* light_bake.c:115: DXT5, blocos na ordem de t.d */
            for (int k = 0; k < 16; k++)
                solid += (a[((blk / (size_t)bw * 4 + (size_t)(k / 4)) * (size_t)aw) + (blk % (size_t)bw) * 4 + (size_t)(k % 4)] =
                              c[k][3]) >= ALP_CLIP;
        }
        printf("  masked %s: %.0f%% opaco\n", tex, 100.0 * (double)solid / ((double)aw * (double)ah));   /* light_bake.c:118 */
    }
    free(t.d);
    int n = b->nalpha;
    AlphaTex *A = &b->alpha[n];
    memset(A, 0, sizeof(*A));
    snprintf(A->path, sizeof(A->path), "%s", tex);               /* light_bake.c:102 */
    A->w = aw;
    A->h = ah;
    A->a = a;                                                    /* NULL = opaco (DXT1/sem alfa) */
    b->nalpha = n + 1;
    *out = a ? n : -1;                                           /* light_bake.c:121 */
    return 0;
}

/* Libera os mapas de alfa e zera o cache. Idempotente: pode ser chamada duas vezes (o contador volta a 0). */
static void alpha_free(struct Bake *b)
{
    if (!b) return;
    int slots = (int)(sizeof(b->alpha) / sizeof(b->alpha[0]));
    if (b->nalpha < 0) b->nalpha = 0;
    if (b->nalpha > slots) b->nalpha = slots;
    for (int i = 0; i < b->nalpha; i++) {
        free(b->alpha[i].a);
        b->alpha[i].a = NULL;
        b->alpha[i].w = 0;
        b->alpha[i].h = 0;
        b->alpha[i].path[0] = 0;
    }
    b->nalpha = 0;
}

/* ==========================================================================================
 * PVS: triangulos que podem aparecer nas cameras fixas da partida.
 *
 * Porte do upstream tools/pc/pvs.h (Jenova776/pukey-goddess-vita @
 * 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later), lido de
 * build/work/light-bake/pvs.h (git blob 660f0b18ebdec20c94e67ced391198dc5b046076, 14256 bytes).
 * Mantem: 4 vistas = cameras fixas da partida (k_main_rig do main.c), 54 posicoes de jitter por
 * vista (27 x 2 direcoes; a 2a metade com ate 0,06 grau de giro), recorte de perto de 15 cm,
 * escolha de oclusores (opaco/masked DXT1 sem alfa, malha fixa e comum a todos os conjuntos, sem
 * atores/chaves/Outline/Movie), vizinhos por 2 cantos em comum, as 48 cameras de conferencia
 * (tolerancia 0,99999, 960x544; divergencia e so medida, nao falha; upstream 59/1321534) e o
 * bloco PKLB de pk_light.h (PkPvsHead, base por instancia, tabela [vista][secao] e indices u16
 * alinhados a 4).
 *
 * Diferencas de execucao, sem mudar o resultado: sem OpenMP; cada vista roda as suas 54 posicoes
 * de jitter num unico trabalho (cada vista tem o seu vetor seen; no upstream as tarefas de jitter
 * da mesma vista disputavam o mesmo bit) e as 48 conferencias rodam em trabalhos proprios; sem
 * estado global mutavel nem cache estatico (tolerancia e parametro, cache de DXT1 e do contexto);
 * cancelamento conferido dentro dos lacos (inclusive por linha do raster), memoria e indices
 * checados, falha nunca e silenciosa.
 * ========================================================================================== */
#include "pk_material.h"   /* PkMaterial/pk_mat_resolve (a guarda de inclusao torna isto inofensivo) */

enum {
    PV_NEAR_CM = 15,        /* recorte de perto do upstream (cm) */
    PV_JIT = 54,            /* 27 posicoes x 2 direcoes por vista */
    PV_W = 2880, PV_H = 1632,   /* 3x a resolucao do Vita */
    PV_CHECKS = 48,         /* cameras sorteadas dentro da folga */
    PV_CW = 960, PV_CH = 544,
    PV_ATEX_MAX = 256       /* cache de "DXT1 sem alfa" por textura (limite do upstream) */
};
#define PV_TOL_RUN   0.998f    /* g_pv_tol do upstream nas 4 vistas */
#define PV_TOL_CHECK 0.99999f  /* g_pv_tol do upstream na conferencia */

/* falhas: cada trabalho escreve no proprio slot (nada de estado compartilhado) */
enum { PV_E_NONE = 0, PV_E_MEM, PV_E_INDEX, PV_E_CANCEL, PV_E_IO, PV_E_RANGE, PV_E_SEQ };

typedef struct { int inst, sec, occ; uint32_t tri0, n; } pv_sec;   /* inst = instancia, sec = seccao, tri0 = 1o triangulo em tri[] */
typedef struct { float p[3][3]; } pv_tri;
typedef struct { const PkScene *sc; pv_sec *sec; int nsec; pv_tri *tri; uint32_t ntri; float (*bs)[4]; } pv_world;
typedef struct { float eye[3], ax[3][3], tx, ty; int w, h; float *z; } pv_cam;   /* ax = frente, direita, cima */
typedef struct { char name[160]; int8_t val; } pv_atex;

typedef struct {
    Bake *b;
    pv_world P;
    const PkScene *sc;
    const PkMeshData *reduced;
    const uint32_t *mesh_for;
    const float *pw_m;                 /* matriz do ator BP_Drinker_Player */
    float rot[3];
    float rig[4][4];
    PkPvsHead H;
    uint8_t *full;                     /* secoes que vao inteiras para todas as vistas */
    uint8_t *seen, *kp;                /* seen[vista * ntri + t]; kp = entrou na lista (conferencia) */
    uint32_t (*tab)[2];                /* [vista * nsec + secao] { 1o indice, quantidade } */
    uint16_t *ix[PK_PVS_VIEWS];        /* indices de cada vista */
    size_t ixcap;                      /* capacidade de ix[v] em u16 */
    uint32_t *base;                    /* 1a seccao de cada instancia */
    uint32_t kept[PK_PVS_VIEWS], all[PK_PVS_VIEWS];
    uint32_t ctot[PV_CHECKS], cmiss[PV_CHECKS];
    uint8_t verr[PK_PVS_VIEWS], cerr[PV_CHECKS];
    pv_atex cache[PV_ATEX_MAX];
    int ncache;
} pv_ctx;

static float pv_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void pv_sub(const float *a, const float *b, float o[3]) { for (int k = 0; k < 3; k++) o[k] = a[k] - b[k]; }

/* RND do upstream (LCG). A ordem das chamadas e explicita: no upstream as duas chamadas dentro do
 * inicializador de r[3] nao tinham sequencia definida entre si (C11 6.7.9); aqui e a mesma ordem
 * da esquerda para a direita que o GCC usou para gerar o arquivo de referencia. */
static float pv_rnd(uint32_t *h)
{
    *h = *h * 1664525u + 1013904223u;
    return (float)(*h >> 8) / 8388608.0f - 1.0f;
}

static const char *pv_err_text(int e)
{
    switch (e) {
    case PV_E_MEM: return "sem memoria";
    case PV_E_INDEX: return "indice fora da malha";
    case PV_E_CANCEL: return "cancelado";
    case PV_E_IO: return "erro de escrita";
    case PV_E_RANGE: return "limite do formato PKLB";
    default: return "falha na visibilidade";
    }
}

/* masked com textura DXT1 (sem alfa): o pk_world desenha como opaco (get_tex). Cache do contexto
 * (o upstream usava estaticos globais). Devolve 0/1, ou -1 se cancelado. */
static int pv_no_alpha(Bake *b, pv_ctx *x, const char *tex)
{
    for (int i = 0; i < x->ncache; i++) if (!strcmp(x->cache[i].name, tex)) return x->cache[i].val;
    int r = 0;
    char p[256];
    pk_game_path_to_ios(tex, p, sizeof(p));
    int idx = tex[0] ? pk_ios_find(&b->ios, p) : -1;
    uint8_t *buf = NULL;
    size_t sz = 0;
    if (idx >= 0 && pk_ios_read_all(&b->ios, (uint32_t)idx, &buf, &sz) == 0) {
        for (size_t i = 0; i + 7 < sz && !r; i++) {
            if (!(i & 0x3FFFFu) && bake_cancelled(b)) { free(buf); return -1; }
            r = !memcmp(buf + i, "PF_DXT1", 8);
        }
    }
    free(buf);
    if (x->ncache < PV_ATEX_MAX) {
        snprintf(x->cache[x->ncache].name, 160, "%s", tex);
        x->cache[x->ncache].val = (int8_t)r;
        x->ncache++;
    }
    return r;
}

/* rasteriza um triangulo; test = 0 grava 1/z, 1 = devolve 1 se algum pixel passa.
 * Devolve 0/1 (ou -1 se cancelado). */
static int pv_raster(const Bake *b, pv_cam *c, const pv_tri *t, int test, float tol)
{
    float v[3][3], q[4][3];
    int in = 0, n = 0;
    for (int i = 0; i < 3; i++) {
        float d[3];
        for (int k = 0; k < 3; k++) d[k] = t->p[i][k] - c->eye[k];
        for (int a = 0; a < 3; a++) v[i][a] = d[0] * c->ax[a][0] + d[1] * c->ax[a][1] + d[2] * c->ax[a][2];
        in += v[i][0] >= PV_NEAR_CM;
    }
    if (!in) return 0;
    for (int i = 0; i < 3; i++) {
        const float *a = v[i], *bb = v[(i + 1) % 3];
        if (a[0] >= PV_NEAR_CM) memcpy(q[n++], a, 12);
        if ((a[0] >= PV_NEAR_CM) != (bb[0] >= PV_NEAR_CM)) {
            float s = (PV_NEAR_CM - a[0]) / (bb[0] - a[0]);
            for (int k = 0; k < 3; k++) q[n][k] = a[k] + (bb[k] - a[k]) * s;
            n++;
        }
    }
    float s[4][3];
    for (int i = 0; i < n; i++) {
        s[i][2] = 1.0f / q[i][0];
        s[i][0] = (q[i][1] * s[i][2] / c->tx + 1.0f) * 0.5f * (float)c->w;
        s[i][1] = (1.0f - q[i][2] * s[i][2] / c->ty) * 0.5f * (float)c->h;
    }
    for (int f = 2; f < n; f++) {
        const float *A = s[0], *B = s[f - 1], *C = s[f];
        double area = ((double)B[0] - A[0]) * ((double)C[1] - A[1]) - ((double)B[1] - A[1]) * ((double)C[0] - A[0]);
        if (fabs(area) < 1e-9) continue;
        float x0 = fminf(A[0], fminf(B[0], C[0])), x1 = fmaxf(A[0], fmaxf(B[0], C[0]));
        float y0 = fminf(A[1], fminf(B[1], C[1])), y1 = fmaxf(A[1], fmaxf(B[1], C[1]));
        if (x1 < 0 || y1 < 0 || x0 > (float)c->w || y0 > (float)c->h) continue;
        int ix0 = (int)fmaxf(ceilf(x0 - 0.5f), 0), ix1 = (int)fminf(floorf(x1 - 0.5f), (float)(c->w - 1));
        int iy0 = (int)fmaxf(ceilf(y0 - 0.5f), 0), iy1 = (int)fminf(floorf(y1 - 0.5f), (float)(c->h - 1));
        double k = 1.0 / area;
        for (int y = iy0; y <= iy1; y++) {
            double py = y + 0.5;
            float *z = c->z + (size_t)y * (size_t)c->w;
            if (bake_cancelled(b)) return -1;
            for (int x = ix0; x <= ix1; x++) {
                double px = x + 0.5;
                double wb = ((px - A[0]) * ((double)C[1] - A[1]) - (py - A[1]) * ((double)C[0] - A[0])) * k;
                double wc = (((double)B[0] - A[0]) * (py - A[1]) - ((double)B[1] - A[1]) * (px - A[0])) * k;
                if (wb < 0 || wc < 0 || wb + wc > 1) continue;
                float iz = (float)(A[2] + (B[2] - A[2]) * wb + (C[2] - A[2]) * wc);
                if (test) { if (iz >= z[x] * tol) return 1; }
                else if (iz > z[x]) z[x] = iz;
            }
        }
    }
    return 0;
}

/* 2 passadas: 0 enche o z so com os oclusores; 1 marca em seen o que passa no teste de profundidade.
 * Devolve 0 ok, -1 cancelado. */
static int pv_view(const Bake *b, const pv_world *P, pv_cam *c, uint8_t *seen, float tol)
{
    if (bake_cancelled(b)) return -1;
    memset(c->z, 0, (size_t)c->w * (size_t)c->h * 4);
    float nx = 1.0f / sqrtf(1 + c->tx * c->tx), ny = 1.0f / sqrtf(1 + c->ty * c->ty);
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < P->nsec; i++) {
            const pv_sec *e = &P->sec[i];
            if ((!pass && !e->occ) || !e->n) continue;
            if (bake_cancelled(b)) return -1;
            float d[3], v[3], r = P->bs[i][3];
            for (int k = 0; k < 3; k++) d[k] = P->bs[i][k] - c->eye[k];
            for (int a = 0; a < 3; a++) v[a] = pv_dot(d, c->ax[a]);
            if (v[0] + r < 15 || (fabsf(v[1]) - v[0] * c->tx) * nx > r || (fabsf(v[2]) - v[0] * c->ty) * ny > r) continue;
            for (uint32_t t = e->tri0; t < e->tri0 + e->n; t++) {
                if (!pass) {
                    if (pv_raster(b, c, &P->tri[t], 0, tol) < 0) return -1;
                } else if (!seen[t]) {
                    int rc = pv_raster(b, c, &P->tri[t], 1, tol);
                    if (rc < 0) return -1;
                    if (rc) seen[t] = 1;
                }
            }
        }
    return 0;
}

/* Monta as secoes, os triangulos no mundo (xform) e as esferas (centro + raio) como no upstream.
 * Devolve PV_E_NONE ou o codigo da falha. */
static int pv_prepare(pv_ctx *x)
{
    Bake *b = x->b;
    const PkScene *sc = &b->scene;
    pv_world *P = &x->P;
    uint32_t cap = 0;
    for (int i = 0; i < sc->nmeshes; i++) {
        if (bake_cancelled(b)) return PV_E_CANCEL;
        const PkSceneMesh *m = &sc->meshes[i];
        const PkMeshData *d = &b->reduced[b->mesh_for[i]];
        int dyn = d->is32, common = 1;
        for (int a = 0; a < sc->nactors; a++) dyn |= m->owner && sc->actors[a].id == m->owner;
        for (int k = 0; k < m->nover; k++) dyn |= strstr(m->over[k], "MI_KEY_I_") != NULL;   /* chaves: sw_keys_tick esconde */
        for (int k = 0; k < PKL_SETS; k++) common &= pk_light_level_in_set(sc, m->level, k);
        for (int e = 0; e < (d->nverts ? d->nsections : 0); e++) {
            if (bake_cancelled(b)) return PV_E_CANCEL;
            const PkMeshSection *q = &d->sections[e];
            if (q->first_index < 0 || q->num_tris < 0 ||
                (uint64_t)(uint32_t)q->first_index + (uint64_t)(uint32_t)q->num_tris * 3u > (uint64_t)d->nindices) return PV_E_INDEX;
            const char *mat = q->material >= 0 && q->material < m->nover && m->over[q->material][0] ? m->over[q->material]
                              : q->material >= 0 && q->material < d->nmats ? d->mats[q->material] : "";
            PkMaterial M;
            memset(&M, 0, sizeof(M));
            int known = mat[0] && pk_mat_resolve(&b->ios, &b->schema, mat, &M) == 0;
            int occ = 0;
            if (known) {
                if (M.blend_mode == 0) occ = 1;
                else if (M.blend_mode == 1) {
                    int na = pv_no_alpha(b, x, M.base_tex);
                    if (na < 0) return PV_E_CANCEL;
                    occ = na;
                }
            }
            size_t n1 = (size_t)P->nsec + 1;
            pv_sec *ns = (pv_sec *)realloc(P->sec, n1 * sizeof(*ns));
            if (!ns) return PV_E_MEM;
            P->sec = ns;
            float (*nb)[4] = (float (*)[4])realloc(P->bs, n1 * sizeof(*nb));
            if (!nb) return PV_E_MEM;
            P->bs = nb;
            uint8_t *nf = (uint8_t *)realloc(x->full, n1);
            if (!nf) return PV_E_MEM;
            x->full = nf;
            pv_sec *S = &P->sec[P->nsec];
            *S = (pv_sec){ i, e, occ && !dyn && common && !strstr(mat, "Movie"), P->ntri, (uint32_t)q->num_tris };
            x->full[P->nsec] = (uint8_t)(dyn || strstr(mat, "Outline") != NULL || strstr(mat, "Movie") != NULL);
            float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
            for (int t = 0; t < q->num_tris; t++) {
                if (!(t & 255) && bake_cancelled(b)) return PV_E_CANCEL;
                if (P->ntri == cap) {
                    uint32_t ncap = cap ? cap * 2 : 65536;
                    if (ncap <= cap) return PV_E_MEM;   /* estouro ao dobrar */
#if SIZE_MAX < UINT64_MAX
                    if ((size_t)ncap > SIZE_MAX / sizeof(pv_tri)) return PV_E_MEM;
#endif
                    pv_tri *nt = (pv_tri *)realloc(P->tri, (size_t)ncap * sizeof(pv_tri));
                    if (!nt) return PV_E_MEM;
                    P->tri = nt;
                    cap = ncap;
                }
                pv_tri *T = &P->tri[P->ntri++];
                for (int k = 0; k < 3; k++) {
                    unsigned v = mesh_index(d, (size_t)(uint32_t)q->first_index + (size_t)t * 3 + (size_t)k);
                    if ((size_t)v >= (size_t)d->nverts) return PV_E_INDEX;
                    xform(m->m, &d->pos[(size_t)v * 3], T->p[k]);
                    for (int a = 0; a < 3; a++) { lo[a] = fminf(lo[a], T->p[k][a]); hi[a] = fmaxf(hi[a], T->p[k][a]); }
                }
            }
            float h[3];
            pv_sub(hi, lo, h);
            for (int a = 0; a < 3; a++) P->bs[P->nsec][a] = (lo[a] + hi[a]) * 0.5f;
            P->bs[P->nsec++][3] = sqrtf(pv_dot(h, h)) * 0.5f;
        }
    }
    return PV_E_NONE;
}

/* Trabalho de uma vista: as 54 posicoes de jitter (serial dentro da vista: o seen da vista e so
 * deste trabalho) e, em seguida, os vizinhos (2 cantos usados) e a tabela [vista][secao]. */
static int pv_job_view(Bake *b, void *ptr, uint64_t vi)
{
    pv_ctx *x = (pv_ctx *)ptr;
    const pv_world *P = &x->P;
    int err = PV_E_NONE;
    float *z = NULL;
    if (vi >= (uint64_t)PK_PVS_VIEWS) return -1;
    int v = (int)vi;
    if (bake_cancelled(b)) { x->verr[v] = PV_E_CANCEL; return -1; }
    z = (float *)malloc((size_t)PV_W * (size_t)PV_H * 4);
    if (!z) { x->verr[v] = PV_E_MEM; return -1; }
    uint8_t *sn = x->seen + (size_t)v * (size_t)P->ntri;
    for (int j = 0; j < PV_JIT; j++) {
        if (bake_cancelled(b)) { err = PV_E_CANCEL; break; }
        /* a 2a metade repete as posicoes com ate 0,06 grau de giro (outros pixels do mesmo lugar) */
        float w = j >= 27 ? 0.06f : 0.0f;
        float r[3];
        r[0] = x->rot[0] + w * sinf((float)j * 2.4f);
        r[1] = x->rot[1] + x->rig[v][3] + w * cosf((float)j * 2.4f);
        r[2] = x->rot[2];
        float one[3] = { 1, 1, 1 }, m[16], z3[3] = { 0, 0, 0 };
        pk_ue_transform(z3, r, one, m);
        pv_cam c;
        for (int k = 0; k < 3; k++) {
            float p = x->pw_m[12 + k] + (k == 1 ? 50.0f : k == 2 ? 10.0f : 0.0f) + x->rig[v][k];
            if (!j) x->H.pos[v][k] = p;
            c.eye[k] = p + 0.25f * (float)((k == 0 ? j : k == 1 ? j / 3 : j / 9 % 3) % 3 - 1);
            for (int a = 0; a < 3; a++) c.ax[a][k] = m[a * 4 + k];
            if (!j) x->H.fwd[v][k] = m[k];
        }
        c.tx = tanf(35.0f / 57.29578f) * 1.01f;
        c.ty = c.tx * PV_H / PV_W;
        c.w = PV_W;
        c.h = PV_H;
        c.z = z;
        if (pv_view(b, P, &c, sn, PV_TOL_RUN) != 0) { err = PV_E_CANCEL; break; }
    }
    free(z);   /* um buffer de profundidade por trabalho, liberado antes dos vizinhos */
    if (err == PV_E_NONE) {
        uint32_t n = 0, all = 0, kept = 0;
        for (int i = 0; i < P->nsec && err == PV_E_NONE; i++) {
            if (bake_cancelled(b)) { err = PV_E_CANCEL; break; }
            const pv_sec *e = &P->sec[i];
            const PkMeshData *d = &x->reduced[x->mesh_for[e->inst]];
            const PkMeshSection *q = &d->sections[e->sec];
            uint32_t *T = x->tab[(size_t)v * (size_t)P->nsec + (size_t)i];
            uint32_t first = n;
            all += e->n;
            if (x->full[i]) { memset(x->kp + (size_t)v * (size_t)P->ntri + e->tri0, 1, e->n); T[1] = 0xFFFFFFFFu; kept += e->n; continue; }
            if (d->is32) { err = PV_E_INDEX; break; }   /* seccao nao-cheia nunca vem de malha com indices de 32 bits (!dyn) */
            uint8_t *used = (uint8_t *)calloc((size_t)d->nverts + 1, 1);
            if (!used) { err = PV_E_MEM; break; }
            size_t fb = (size_t)(uint32_t)q->first_index;
            for (uint32_t t = 0; t < e->n; t++) {
                if (!(t & 255u) && bake_cancelled(b)) { err = PV_E_CANCEL; break; }
                if (!sn[e->tri0 + t]) continue;
                for (int k = 0; k < 3; k++) {
                    unsigned u = mesh_index(d, fb + (size_t)t * 3 + (size_t)k);
                    if ((size_t)u >= (size_t)d->nverts) { err = PV_E_INDEX; break; }
                    used[u] = 1;
                }
                if (err != PV_E_NONE) break;
            }
            for (uint32_t t = 0; t < e->n && err == PV_E_NONE; t++) {
                if (!(t & 255u) && bake_cancelled(b)) { err = PV_E_CANCEL; break; }
                unsigned c0 = mesh_index(d, fb + (size_t)t * 3);
                unsigned c1 = mesh_index(d, fb + (size_t)t * 3 + 1);
                unsigned c2 = mesh_index(d, fb + (size_t)t * 3 + 2);
                if ((size_t)c0 >= (size_t)d->nverts || (size_t)c1 >= (size_t)d->nverts || (size_t)c2 >= (size_t)d->nverts) { err = PV_E_INDEX; break; }
                /* vizinho so entra se divide uma aresta com um visto: 2 cantos usados */
                if (!sn[e->tri0 + t] && used[c0] + used[c1] + used[c2] < 2) continue;
                if ((size_t)n + 3 > x->ixcap) { err = PV_E_RANGE; break; }
                x->kp[(size_t)v * (size_t)P->ntri + e->tri0 + t] = 1;
                x->ix[v][n] = (uint16_t)c0;
                x->ix[v][n + 1] = (uint16_t)c1;
                x->ix[v][n + 2] = (uint16_t)c2;
                n += 3;
            }
            free(used);
            if (err != PV_E_NONE) break;
            T[0] = first;
            T[1] = n - first;
            if (T[1] == e->n * 3) { T[1] = 0xFFFFFFFFu; n = first; }
            kept += T[1] == 0xFFFFFFFFu ? e->n : T[1] / 3;
        }
        x->kept[v] = kept;
        x->all[v] = all;
        x->H.nidx[v] = n;
    }
    x->verr[v] = (uint8_t)err;
    return err == PV_E_NONE ? 0 : -1;
}

/* Trabalho de conferencia: uma das 48 cameras sorteadas dentro da folga, na resolucao do Vita e
 * com outra tolerancia. So mede: divergencia nao e falha. */
static int pv_job_check(Bake *b, void *ptr, uint64_t qi)
{
    pv_ctx *x = (pv_ctx *)ptr;
    const pv_world *P = &x->P;
    if (qi >= (uint64_t)PV_CHECKS) return -1;
    int q = (int)qi;
    if (bake_cancelled(b)) { x->cerr[q] = PV_E_CANCEL; return -1; }
    float *z = (float *)malloc((size_t)PV_CW * (size_t)PV_CH * 4);
    if (!z) { x->cerr[q] = PV_E_MEM; return -1; }
    uint8_t *sn = (uint8_t *)calloc((size_t)P->ntri + 1, 1);
    if (!sn) { free(z); x->cerr[q] = PV_E_MEM; return -1; }
    int v = q % 4;
    uint32_t h = (uint32_t)q * 2654435761u + 12345u;
    float ra = pv_rnd(&h) * 0.05f;
    float rb = pv_rnd(&h) * 0.05f;
    float r[3];
    r[0] = x->rot[0] + ra;
    r[1] = x->rot[1] + x->rig[v][3] + rb;
    r[2] = x->rot[2];
    float one[3] = { 1, 1, 1 }, m[16], z3[3] = { 0, 0, 0 };
    pk_ue_transform(z3, r, one, m);
    pv_cam c;
    for (int k = 0; k < 3; k++) {
        c.eye[k] = x->H.pos[v][k] + 0.25f * pv_rnd(&h);
        for (int a = 0; a < 3; a++) c.ax[a][k] = m[a * 4 + k];
    }
    c.tx = tanf(35.0f / 57.29578f);
    c.ty = c.tx * 544.0f / 960.0f;
    c.w = PV_CW;
    c.h = PV_CH;
    c.z = z;
    int err = pv_view(b, P, &c, sn, PV_TOL_CHECK) != 0 ? PV_E_CANCEL : PV_E_NONE;
    uint32_t tot = 0, miss = 0;
    if (err == PV_E_NONE) {
        const uint8_t *kp = x->kp + (size_t)v * (size_t)P->ntri;
        for (uint32_t t = 0; t < P->ntri; t++) {
            if (!(t & 0xFFFFu) && bake_cancelled(b)) { err = PV_E_CANCEL; break; }
            if (sn[t]) { tot++; miss += !kp[t]; }
        }
    }
    free(sn);
    free(z);
    x->ctot[q] = tot;
    x->cmiss[q] = miss;
    x->cerr[q] = (uint8_t)err;
    return err == PV_E_NONE ? 0 : -1;
}

/* erro do primeiro trabalho que falhou; um erro real tem prioridade sobre cancelamento
 * (outro trabalho pode ter cancelado depois de o pai marcar abort_jobs) */
static int pv_first_err(const uint8_t *e, int n)
{
    int first = PV_E_NONE;
    for (int i = 0; i < n; i++) {
        if (!e[i]) continue;
        if (e[i] != PV_E_CANCEL) return e[i];
        if (!first) first = e[i];
    }
    return first;
}

static void pv_free(pv_ctx *x)
{
    if (!x) return;
    free(x->P.sec);
    free(x->P.tri);
    free(x->P.bs);
    free(x->full);
    free(x->seen);
    free(x->kp);
    free(x->tab);
    for (int v = 0; v < PK_PVS_VIEWS; v++) free(x->ix[v]);
    free(x->base);
    free(x);
}

/* Fase completa de PVS: monta, calcula as 4 vistas e as 48 conferencias e grava o bloco no fim do
 * light.bin (equivalente a pv_bake do upstream). Devolve 0, ou -1 (cancelado ou falha). */
static int bake_pvs(Bake *b, FILE *file)
{
    pv_ctx *x = (pv_ctx *)calloc(1, sizeof(*x));
    if (!x) { fprintf(stderr, "PVS: sem memoria (contexto)\n"); return -1; }
    x->b = b;
    x->sc = &b->scene;
    x->reduced = b->reduced;
    x->mesh_for = b->mesh_for;
    x->P.sc = x->sc;
    pv_world *P = &x->P;
    const PkScene *sc = x->sc;
    int rc = -1, err = PV_E_NONE;

    /* 1) secoes, triangulos no mundo e esferas */
    err = pv_prepare(x);
    if (err != PV_E_NONE) goto out;

    if (sc->nmeshes < 0 || P->nsec < 0) { err = PV_E_RANGE; goto out; }
    err = PV_E_RANGE;
    if ((uint64_t)P->nsec > UINT32_MAX) goto out;
    /* cameras da partida: main_camera (main.c) = BP_Drinker_Player + (0,50,10) + k_main_rig */
    int pidx = pk_scene_find_class(sc, "BP_Drinker_Player");
    if (pidx < 0 || pidx >= sc->nactors) {
        fprintf(stderr, "PVS: ator BP_Drinker_Player ausente na cena\n");
        err = PV_E_RANGE;
        goto out;
    }
    err = PV_E_NONE;
    const PkSceneActor *pw = &sc->actors[pidx];
    x->pw_m = pw->m;
    pk_ue_rotator(pw->m, x->rot);
    {
        const float rig[4][4] = { { 0, 10, -10, 0 }, { 0, -28, -15, 0 }, { 60, -93, -5, 0 }, { 0, 10, -10, -15 } };
        memcpy(x->rig, rig, sizeof(rig));
    }
    x->H.nview = PK_PVS_VIEWS;
    x->H.nsec = (uint32_t)P->nsec;

    /* 2) buffers: seen/kp por vista, tabela [vista][secao] e indices u16 por vista */
#if SIZE_MAX < UINT64_MAX
    if ((size_t)P->ntri > (SIZE_MAX - 6) / 6 || (size_t)P->nsec > (SIZE_MAX / 8 - 1) / PK_PVS_VIEWS) { err = PV_E_RANGE; goto out; }
#endif
    x->ixcap = (size_t)P->ntri * 3 + 3;
    x->seen = (uint8_t *)calloc((size_t)P->ntri + 1, PK_PVS_VIEWS);
    x->kp = (uint8_t *)calloc((size_t)P->ntri + 1, PK_PVS_VIEWS);
    x->tab = (uint32_t (*)[2])calloc((size_t)P->nsec * PK_PVS_VIEWS + 1, 8);
    if (!x->seen || !x->kp || !x->tab) { err = PV_E_MEM; goto out; }
    for (int v = 0; v < PK_PVS_VIEWS; v++) {
        x->ix[v] = (uint16_t *)malloc(x->ixcap * 2);
        if (!x->ix[v]) { err = PV_E_MEM; goto out; }
    }

    /* 3) as 4 vistas (54 posicoes de jitter + vizinhos por vista) */
    if (run_jobs(b, PK_BAKE_VISIBILITY, PK_PVS_VIEWS, pv_job_view, x) != 0) {
        err = pv_first_err(x->verr, PK_PVS_VIEWS);
        if (err == PV_E_NONE) err = bake_cancelled(b) ? PV_E_CANCEL : PV_E_SEQ;
        goto out;
    }

    /* 4) resumo por vista (na ordem das vistas, como no upstream) */
    for (int v = 0; v < PK_PVS_VIEWS; v++) {
        printf("  vista %d: %u de %u triangulos (%u indices proprios)\n", v, (unsigned)x->kept[v], (unsigned)x->all[v], (unsigned)x->H.nidx[v]);
    }
    free(x->seen); x->seen = NULL;

    /* 5) 48 cameras de conferencia: nenhum triangulo visto pode faltar (divergencia so e medida) */
    if (run_jobs(b, PK_BAKE_VISIBILITY_CHECK, PV_CHECKS, pv_job_check, x) != 0) {
        err = pv_first_err(x->cerr, PV_CHECKS);
        if (err == PV_E_NONE) err = bake_cancelled(b) ? PV_E_CANCEL : PV_E_SEQ;
        goto out;
    }
    {
        uint32_t miss = 0, tot = 0;
        for (int q = 0; q < PV_CHECKS; q++) { tot += x->ctot[q]; miss += x->cmiss[q]; }
        printf("  conferencia: %u vistos em 48 cameras sorteadas, %u fora da lista\n", (unsigned)tot, (unsigned)miss);
    }
    free(x->kp); x->kp = NULL;
    free(P->tri); P->tri = NULL;
    free(P->bs); P->bs = NULL;

    /* 6) gravacao do bloco (pk_light.h: PkPvsHead; 1a secao de cada instancia; [vista][secao]; u16 por vista) */
    x->base = (uint32_t *)calloc((size_t)sc->nmeshes + 1, 4);
    if (!x->base) { err = PV_E_MEM; goto out; }
    for (int i = P->nsec - 1; i >= 0; i--) x->base[P->sec[i].inst] = (uint32_t)i;
    uint64_t total = (uint64_t)sizeof(x->H);
    total += (uint64_t)(uint32_t)sc->nmeshes * 4u;
#if SIZE_MAX < UINT64_MAX
    if ((uint64_t)P->nsec * PK_PVS_VIEWS * 8u > (uint64_t)SIZE_MAX) { err = PV_E_RANGE; goto out; }
#endif
    total += (uint64_t)P->nsec * PK_PVS_VIEWS * 8u;
    for (int v = 0; v < PK_PVS_VIEWS; v++) {
        if ((uint64_t)x->H.nidx[v] * 2u > UINT32_MAX) { err = PV_E_RANGE; goto out; }
        total += ((uint64_t)x->H.nidx[v] * 2u + 3u) & ~(uint64_t)3u;
    }
    if (total > UINT32_MAX) { err = PV_E_RANGE; goto out; }
    int64_t start = (int64_t)ftello(file);
    if (start >= 0 && (uint64_t)start + total > (uint64_t)UINT32_MAX) { err = PV_E_RANGE; goto out; }
    const uint8_t pad[4] = { 0, 0, 0, 0 };
    uint64_t w = 0;
    if (bake_cancelled(b)) { err = PV_E_CANCEL; goto out; }
    if (bake_write(file, &x->H, sizeof(x->H)) != 0) { err = PV_E_IO; goto out; }
    w += (uint64_t)sizeof(x->H);
    if (sc->nmeshes > 0) {
        if (bake_write(file, x->base, (size_t)sc->nmeshes * 4u) != 0) { err = PV_E_IO; goto out; }
        w += (uint64_t)(uint32_t)sc->nmeshes * 4u;
    }
    if (P->nsec > 0) {
        if (bake_write(file, x->tab, (size_t)P->nsec * PK_PVS_VIEWS * 8u) != 0) { err = PV_E_IO; goto out; }
        w += (uint64_t)P->nsec * PK_PVS_VIEWS * 8u;
    }
    for (int v = 0; v < PK_PVS_VIEWS; v++) {
        uint64_t nb = (uint64_t)x->H.nidx[v] * 2u, pn = (4u - nb % 4u) % 4u;
        if (bake_cancelled(b)) { err = PV_E_CANCEL; goto out; }
        if (nb && bake_write(file, x->ix[v], (size_t)nb) != 0) { err = PV_E_IO; goto out; }
        if (pn && bake_write(file, pad, (size_t)pn) != 0) { err = PV_E_IO; goto out; }
        w += nb + pn;
    }
    if (w != total) { err = PV_E_SEQ; goto out; }
    if (start >= 0 && (uint64_t)ftello(file) != (uint64_t)start + total) { err = PV_E_IO; goto out; }
    rc = 0;

out:
    if (rc != 0 && err != PV_E_CANCEL)
        fprintf(stderr, "PVS: %s\n", pv_err_text(err));
    pv_free(x);
    return rc;
}
