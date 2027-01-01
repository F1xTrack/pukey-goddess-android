/* Host shim for PkFile (stdio), used by host C tests. */
#include "pk_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct PkFile {
    FILE *f;
    int64_t size;
};

PkFile *pk_file_open(const char *path) {
    if (!path) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    PkFile *pf = (PkFile *)calloc(1, sizeof(*pf));
    if (!pf) { fclose(f); return NULL; }
    pf->f = f;
    _fseeki64(f, 0, SEEK_END);
    pf->size = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    return pf;
}

int64_t pk_file_size(PkFile *f) {
    return f ? f->size : 0;
}

int pk_file_read_at(PkFile *f, int64_t off, void *dst, size_t len) {
    if (!f || !f->f || !dst) return -1;
    if (off < 0 || (size_t)off > (size_t)f->size) return -1;
    if (_fseeki64(f->f, off, SEEK_SET) != 0) return -1;
    size_t r = fread(dst, 1, len, f->f);
    return r == len ? 0 : -1;
}

void pk_file_close(PkFile *f) {
    if (!f) return;
    if (f->f) fclose(f->f);
    free(f);
}
