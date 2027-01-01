#include <assert.h>
#include <time.h>

#include "android_files.h"

/* Deliberately in the same TU to exercise the actual private pool without
 * exporting test hooks in the Android library. */
#include "pk_light_bake.c"

typedef struct {
    pthread_t caller;
    volatile int *cancel;
    uint64_t previous, last_total;
    unsigned calls;
    int cancel_at_start;
    PkBakeStage stage;
    uint64_t cancel_at_done;
} Probe;

static void progress(PkBakeStage stage, uint64_t done, uint64_t total, void *ctx)
{
    Probe *p = ctx;
    assert(pthread_equal(pthread_self(), p->caller));
    assert(stage == p->stage && done <= total);
    assert(!p->calls || (done >= p->previous && total == p->last_total));
    p->previous = done;
    p->last_total = total;
    ++p->calls;
    if (p->cancel_at_start || (p->cancel_at_done && done >= p->cancel_at_done))
        __atomic_store_n(p->cancel, 1, __ATOMIC_RELAXED);
}

typedef struct {
    pthread_t worker[32];
    unsigned visits[32];
} Jobs;

static int sample_job(Bake *b, void *ptr, uint64_t index)
{
    Jobs *jobs = ptr;
    assert(index < 32);
    if (bake_cancelled(b)) return -1;
    jobs->worker[index] = pthread_self();
    ++jobs->visits[index];
    const struct timespec delay = {0, 3 * 1000 * 1000};
    nanosleep(&delay, NULL);
    return 0;
}

static void test_pool(void)
{
    volatile int cancel = 0;
    Probe probe = {.caller = pthread_self(), .cancel = &cancel, .stage = PK_BAKE_LIGHTING};
    Bake b = {.progress = progress, .user = &probe, .cancel = &cancel};
    Jobs jobs = {0};
    assert(run_jobs(&b, PK_BAKE_LIGHTING, 32, sample_job, &jobs) == 0);
    assert(probe.calls >= 2 && probe.previous == 32);
    unsigned distinct = 0;
    for (unsigned i = 0; i < 32; ++i) {
        assert(jobs.visits[i] == 1 && !pthread_equal(jobs.worker[i], probe.caller));
        unsigned j = 0;
        while (j < i && !pthread_equal(jobs.worker[i], jobs.worker[j])) ++j;
        if (j == i) ++distinct;
    }
    assert(distinct >= 1 && distinct <= 4);
    printf("Bake pool: 32 jobs, %u workers, ordered caller progress\n", distinct);
    probe.calls = 0;
    probe.cancel_at_done = 1;
    assert(run_jobs(&b, PK_BAKE_LIGHTING, 32, sample_job, &jobs) != 0);
    assert(probe.previous > 0 && cancel_requested(&b));
    puts("Bake pool: callback cancellation during active work");
}

static void test_lighting(void)
{
    Bake b = {0};
    PkSceneMesh sm = {.m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
    float position[3] = {0, 0, 0};
    int8_t normal[4] = {0, 0, 127, 0};
    BakeMesh mesh = {.md = {.nverts = 1, .pos = position, .normal = normal}};
    PkBakeInst inst = {.nverts = 1};
    uint32_t mesh_for = 0;
    LightJob job = {.n = 1};
    uint8_t rgba[4] = {0}, alpha = 84;
    BakeTri tri = {.a = {-2, -2, 2}, .e1 = {6, 0, 0}, .e2 = {0, 6, 0},
                   .sets = 1, .tex = 0};
    BakeNode node = {.lo = {-2, -2, 2}, .hi = {4, 4, 2}, .n = 1};
    b.scene.meshes = &sm;
    b.scene.nlights = 1;
    b.scene.lights[0] = (PkSceneLight){.type = PK_LIGHT_DIRECTIONAL, .dir = {0, 0, -1},
        .rgb = {1, 1, 1}, .intensity = 3.14159265f, .shadows = 1};
    b.mesh = &mesh; b.mesh_for = &mesh_for; b.instances = &inst;
    b.vertices = 1; b.rgba = rgba; b.jobs = &job;
    b.node = &node; b.nnode = 1; b.tri = &tri;
    b.alpha[0] = (AlphaTex){.w = 1, .h = 1, .a = &alpha};

    assert(!light_job(&b, NULL, 0));
    assert(rgba[0] == 64 && rgba[1] == 64 && rgba[2] == 64 && rgba[3] == 255);
    alpha = 85;
    assert(!light_job(&b, NULL, 0));
    assert(rgba[0] == 0 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 255);
    puts("Bake lighting: exact RGBA encoding and alpha clip at 85/255");
}

static void test_degenerate_simplification(void)
{
    Bake b = {0};
    float positions[9] = {0};
    float uv[6] = {0};
    int8_t normals[12] = {0};
    uint16_t indices[3] = {0, 1, 2};
    PkMeshSection section = {.num_tris = 1, .max_vertex = 2};
    PkMeshData src = {.nverts = 3, .nindices = 3, .nsections = 1, .sections = &section,
        .pos = positions, .normal = normals, .uv = uv, .indices = indices};
    PkMeshData reduced;
    SimpLight light = {0};
    uint32_t *from = mesh_simplify(&b, &src, &light, (SimpLim){0.3f, 0.6f, 2.5f, 20.0f}, &reduced);
    assert(from && !reduced.nverts && !reduced.nindices && reduced.nsections == 1);
    assert(reduced.sections[0].num_tris == 0);
    free(from);
    pk_smesh_free(&reduced);
    puts("Bake simplifier: preserves upstream empty result for a degenerate section");
}

static void test_output_cancel(void)
{
    char tmp[] = "./output-test.XXXXXX";
    assert(mkdtemp(tmp));
    char *old = bake_path(tmp, "light.bin");
    FILE *f = fopen(old, "wb");
    assert(f && fwrite("old", 1, 3, f) == 3 && fclose(f) == 0);
    volatile int cancel = 0;
    Probe p = {.caller = pthread_self(), .cancel = &cancel, .cancel_at_start = 1, .stage = PK_BAKE_SERIALIZE};
    Bake b = {.conv = tmp, .progress = progress, .user = &p, .cancel = &cancel};
    const char *why;
    assert(bake_output(&b, &why) != 0 && p.calls == 1 && cancel);
    f = fopen(old, "rb");
    char check[3];
    assert(f && fread(check, 1, sizeof(check), f) == sizeof(check) && fclose(f) == 0);
    assert(!memcmp(check, "old", 3));
    assert(unlink(old) == 0 && rmdir(tmp) == 0); /* no leftover temporary file */
    free(old);
    puts("Bake output: cancellation preserved the existing file and removed the temporary file");
}

static void report_stage(PkBakeStage stage, uint64_t done, uint64_t total, void *ctx)
{
    if (!done || done == total) {
        const struct timespec *start = ctx;
        struct timespec now;
        assert(!clock_gettime(CLOCK_MONOTONIC, &now));
        double sec = (double)(now.tv_sec - start->tv_sec) + (double)(now.tv_nsec - start->tv_nsec) / 1e9;
        fprintf(stderr, "stage %d: %llu/%llu (%.2f s)\n", stage, (unsigned long long)done,
                (unsigned long long)total, sec);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2) {
        char err[160];
        if (android_files_set_root_dir(argv[1])) return 2;
        struct timespec start;
        assert(!clock_gettime(CLOCK_MONOTONIC, &start));
        int rc = pk_light_bake_generate(argv[1], report_stage, &start, NULL, err, sizeof(err));
        android_files_clear_root_dir();
        if (rc) fprintf(stderr, "Bake failed: %s\n", err);
        return rc ? 1 : 0;
    }
    assert(argc == 1);
    volatile int cancel = 1;
    char err[160];
    assert(pk_light_bake_generate("missing-bake-data", NULL, NULL, &cancel, err, sizeof(err)) == PK_BAKE_CANCELLED);
    __atomic_store_n(&cancel, 0, __ATOMIC_RELAXED);
    Probe p = {.caller = pthread_self(), .cancel = &cancel, .cancel_at_start = 1, .stage = PK_BAKE_INPUT};
    assert(pk_light_bake_generate("missing-bake-data", progress, &p, &cancel, err, sizeof(err)) == PK_BAKE_CANCELLED);
    assert(p.calls == 1 && p.previous == 0);
    assert(pk_light_bake_generate("missing-bake-data", NULL, NULL, NULL, err, sizeof(err)) == PK_BAKE_ERROR);
    assert(err[0]);
    test_pool();
    test_lighting();
    test_degenerate_simplification();
    test_output_cancel();
    puts("Bake API: pre-cancel, callback cancel, missing inputs");
    return 0;
}
