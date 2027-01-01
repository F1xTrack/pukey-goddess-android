#include "pk_light.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(PK_LIGHT_VERSION == 3 && PK_LIGHT_HEADER == 32 && PKL_SETS == 4, "PKLB v3");
_Static_assert(sizeof(PkBakeInst) == 12 && sizeof(PkBakeMesh) == 56, "PKLB tables");
_Static_assert(sizeof(PkMeshSection) == 20 && sizeof(PkPvsHead) == 120, "PKLB payload");

static int mesh_valid(const PkBakeMesh *e, const uint8_t *bytes, size_t limit)
{
    uint64_t indices = (uint64_t)e->nindices * (e->is32 ? 4 : 2);
    uint64_t payload = (uint64_t)e->nmats * 160 + (uint64_t)e->nsections * 20 +
                       (uint64_t)e->nverts * 24 + ((indices + 3) & ~UINT64_C(3));
    if (e->nmats > PK_SMESH_MAX_MATS || e->is32 > 1 || e->nindices % 3 ||
        e->offset > limit || payload > limit - e->offset ||
        pk_bake_mesh_size(e) != payload) return 0;
    if (!e->nverts) {
        if (e->nindices) return 0;
        const uint8_t *sections = bytes + e->offset + (size_t)e->nmats * 160;
        for (uint32_t i = 0; i < e->nsections; ++i) {
            PkMeshSection s;
            memcpy(&s, sections + i * sizeof(s), sizeof(s));
            if (s.first_index || s.num_tris) return 0;
        }
        return 1;
    }

    PkMeshData m;
    if (pk_bake_mesh_read(e, bytes + e->offset, &m)) return 0;
    int ok = 1;
    for (uint32_t i = 0; i < e->nsections && ok; ++i) {
        const PkMeshSection *s = &m.sections[i];
        ok = s->first_index >= 0 && s->num_tris >= 0 &&
             (uint64_t)s->first_index + (uint64_t)s->num_tris * 3 <= e->nindices;
    }
    for (uint32_t i = 0; i < e->nindices && ok; ++i) {
        uint32_t v = m.is32 ? ((const uint32_t *)m.indices)[i] : ((const uint16_t *)m.indices)[i];
        ok = v < e->nverts;
    }
    pk_smesh_free(&m);
    return ok;
}

static int pvs_valid(const uint8_t *pvs, size_t length, uint32_t ninst, uint32_t nsec)
{
    PkPvsHead h;
    if (length < sizeof(h)) return 0;
    memcpy(&h, pvs, sizeof(h));
    if (h.nview != PK_PVS_VIEWS || h.nsec != nsec) return 0;
    const uint64_t table = sizeof(h) + (uint64_t)ninst * 4;
    uint64_t cursor = table + (uint64_t)nsec * PK_PVS_VIEWS * 8;
    if (cursor > length) return 0;
    for (unsigned v = 0; v < PK_PVS_VIEWS; ++v) {
        if (h.nidx[v] % 3) return 0;
        cursor += ((uint64_t)h.nidx[v] * 2 + 3) & ~UINT64_C(3);
        if (cursor > length) return 0;
        for (uint32_t i = 0; i < nsec; ++i) {
            uint32_t entry[2];
            memcpy(entry, pvs + table + ((uint64_t)v * nsec + i) * 8, sizeof(entry));
            if (entry[1] != UINT32_MAX &&
                (entry[1] % 3 || (uint64_t)entry[0] + entry[1] > h.nidx[v])) return 0;
        }
    }
    return cursor == length;
}

/* Bounds-check offsets before calling the real mesh reader, whose input is
 * expected to be complete. This is a golden-layout test, not a runtime parser. */
static int validate(const uint8_t *bytes, size_t size)
{
    uint32_t h[8];
    if (size < sizeof(h)) return 0;
    memcpy(h, bytes, sizeof(h));
    if (h[0] != 0x424c4b50 || h[1] != PK_LIGHT_VERSION || h[3] != PKL_SETS) return 0;
    uint64_t mesh_start = sizeof(h) + (uint64_t)h[2] * sizeof(PkBakeInst) + (uint64_t)h[4] * PKL_SETS * 4;
    uint64_t cursor = mesh_start + (uint64_t)h[5] * sizeof(PkBakeMesh);
    if (mesh_start != h[6] || cursor > h[7] || h[7] > size) return 0;
    const uint8_t *meshes = bytes + h[6];
    for (uint32_t i = 0; i < h[5]; ++i) {
        PkBakeMesh e;
        memcpy(&e, meshes + i * sizeof(e), sizeof(e));
        if (e.offset != cursor || !mesh_valid(&e, bytes, h[7])) return 0;
        cursor += pk_bake_mesh_size(&e);
    }
    if (cursor != h[7]) return 0;

    uint64_t vertex = 0, section = 0;
    for (uint32_t i = 0; i < h[2]; ++i) {
        PkBakeInst inst;
        memcpy(&inst, bytes + sizeof(h) + i * sizeof(inst), sizeof(inst));
        if (inst.first != vertex) return 0;
        vertex += inst.nverts;
        PkBakeMesh e;
        uint32_t j;
        for (j = 0; j < h[5]; ++j) {
            memcpy(&e, meshes + j * sizeof(e), sizeof(e));
            if (inst.hash == e.hash) break;
        }
        if (j == h[5] || inst.nverts != e.nverts) return 0;
        uint64_t base = sizeof(PkPvsHead) + (uint64_t)i * 4;
        if (base + 4 > size - h[7]) return 0;
        uint32_t index;
        memcpy(&index, bytes + h[7] + base, sizeof(index));
        uint32_t sections = e.nverts ? e.nsections : 0;
        if (index != (sections ? section : 0)) return 0;
        section += sections;
    }
    return vertex == h[4] && section <= UINT32_MAX &&
           pvs_valid(bytes + h[7], size - h[7], h[2], (uint32_t)section);
}

typedef struct {
    uint32_t header[8];
    PkBakeInst instance;
    uint8_t rgba[4][3][4];
    PkBakeMesh mesh;
    /* No materials, one section; positions, normals, UVs, then padded u16. */
    PkMeshSection section;
    float position[9];
    int8_t normal[12];
    float uv[6];
    uint16_t index[4];
    PkPvsHead pvs;
    uint32_t base;
    uint32_t table[4][2];
    uint16_t visible[4];
} Fixture;

static void check_fixture(void)
{
    Fixture f = {
        .header = {0x424c4b50, 3, 1, 4, 3, 1, offsetof(Fixture, mesh), offsetof(Fixture, pvs)},
        .instance = {0xabbc, 3, 0},
        .mesh = {.hash = 0xabbc, .nverts = 3, .nindices = 3, .nsections = 1,
                 .offset = offsetof(Fixture, section)},
        .section = {-1, 0, 1, 0, 2},
        .position = {0, 0, 0, 1, 0, 0, 0, 1, 0},
        .normal = {0, 0, 127, 0, 0, 0, 127, 0, 0, 0, 127, 0},
        .uv = {0, 0, 1, 0, 0, 1},
        .index = {0, 1, 2, 0},
        .pvs = {.nview = 4, .nsec = 1, .nidx = {3, 0, 0, 0}},
        .table = {{0, 3}, {0, UINT32_MAX}, {0, UINT32_MAX}, {0, UINT32_MAX}},
        .visible = {0, 1, 2, 0},
    };
    const uint8_t *data = (const uint8_t *)&f;
    assert(validate(data, sizeof(f)));
    PkMeshData decoded;
    assert(pk_bake_mesh_read(&f.mesh, data + f.mesh.offset, &decoded) == 0);
    assert(decoded.nverts == 3 && decoded.nsections == 1 && decoded.nindices == 3);
    assert(decoded.pos[3] == 1 && decoded.normal[2] == 127 && decoded.uv[5] == 1);
    pk_smesh_free(&decoded);
    assert(!validate(data, 0));
    assert(!validate(data, sizeof(f) - 1));
    f.header[1] = 4;
    assert(!validate(data, sizeof(f)));
    f.header[1] = 3;
    f.header[4] = UINT32_MAX;
    assert(!validate(data, sizeof(f)));
    f.header[4] = 3;
    f.header[7] = 0;
    assert(!validate(data, sizeof(f)));
    f.header[7] = offsetof(Fixture, pvs);
    f.instance.hash++;
    assert(!validate(data, sizeof(f)));
    f.instance.hash--;
    f.mesh.offset++;
    assert(!validate(data, sizeof(f)));
    f.mesh.offset--;
    f.index[2] = 3;
    assert(!validate(data, sizeof(f)));
    f.index[2] = 2;
    f.table[0][0] = 1;
    assert(!validate(data, sizeof(f)));
    f.table[0][0] = 0;
    f.pvs.nidx[0] = 6;
    assert(!validate(data, sizeof(f)));
    f.pvs.nidx[0] = 3;
    assert(validate(data, sizeof(f)));
    puts("PKLB fixture: accepted valid v3; rejected truncation, invalid ranges, hash mismatch and vertex index");
}

int main(int argc, char **argv)
{
    check_fixture();
    if (argc == 1) return 0;
    if (argc != 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    assert(fseek(f, 0, SEEK_END) == 0);
    long length = ftell(f);
    assert(length > 0 && (unsigned long)length <= UINT32_MAX);
    assert(fseek(f, 0, SEEK_SET) == 0);
    uint8_t *bytes = malloc((size_t)length);
    assert(bytes && fread(bytes, 1, (size_t)length, f) == (size_t)length);
    assert(fclose(f) == 0);
    assert(validate(bytes, (size_t)length));
    printf("PKLB reference: validated mesh payloads and PVS layout (%ld bytes)\n", length);
    free(bytes);
    return 0;
}
