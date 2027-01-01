#include "pk_pak.h"
#include "pk_oodle.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct PkFile { FILE *stream; int64_t size; };

PkFile *pk_file_open(const char *path)
{
    FILE *stream = fopen(path, "rb");
    if (!stream) return NULL;
    PkFile *f = malloc(sizeof(*f));
    assert(f != NULL && fseeko(stream, 0, SEEK_END) == 0);
    f->stream = stream;
    f->size = ftello(stream);
    return f;
}

int64_t pk_file_size(PkFile *f) { return f->size; }

int pk_file_read_at(PkFile *f, int64_t off, void *dst, size_t len)
{
    return fseeko(f->stream, off, SEEK_SET) == 0 &&
           fread(dst, 1, len, f->stream) == len ? 0 : -1;
}

void pk_file_close(PkFile *f) { fclose(f->stream); free(f); }

int pk_oodle_decompress(const void *src, size_t csize, void *dst, size_t usize)
{
    (void)src; (void)csize; (void)dst; (void)usize;
    abort(); /* Opening raw ranges must never call a decompressor. */
}

extern void test_routes(PkPak *pak, const char *path);

#define MOVIES "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Movie/"

static void check_raw(PkPak *pak, const char *name, int64_t expected)
{
    int64_t off = -1, size = -1;
    char bytes[8];
    assert(pk_pak_find_raw_range(pak, name, &off, &size) == 1);
    assert(off == expected && size == 8);
    assert(pk_file_read_at(pak->f, off, bytes, sizeof(bytes)) == 0);
    assert(memcmp(bytes, "\0\0\0\x08" "ftyp", sizeof(bytes)) == 0);
}

static void check_rejected(const PkPak *pak, const char *name)
{
    int64_t off = -1, size = -2;
    assert(pk_pak_find_raw_range(pak, name, &off, &size) == 0);
    assert(off == -1 && size == -2);
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    PkPak pak;
    assert(pk_pak_open(&pak, argv[1]) == 0 && pak.version == 11);
    check_raw(&pak, MOVIES "Event/Event.mp4", INT64_C(0x100000000) + 53);
    check_rejected(&pak, MOVIES "Event/Absent.mp4");
    check_rejected(&pak, MOVIES "Logo/Compressed.mp4");
    check_rejected(&pak, MOVIES "Logo/Encrypted.mp4");
    check_rejected(&pak, MOVIES "Logo/BadHeader.mp4");
    check_rejected(&pak, MOVIES "Logo/PastEof.mp4");
    check_rejected(&pak, MOVIES "Logo/Overflow.mp4");
    test_routes(&pak, argv[1]);
    pk_pak_close(&pak);

    /* Legacy v8 uses a different directory index, not parsed by pk_pak_open.
     * Exercise the range helper against its v8B serialized entry and known index. */
    PkPakEntry v8 = { .path = MOVIES "Logo/Logo.mp4", .offset = 0, .size = 8, .csize = 8 };
    pak = (PkPak){ .f = pk_file_open(argv[2]), .version = 8, .count = 1, .entries = &v8 };
    assert(pak.f);
    check_raw(&pak, v8.path, 53);
    v8.offset = -1;
    check_rejected(&pak, v8.path);
    pk_file_close(pak.f);
    puts("PASS: raw ranges (v11 indexed, v8B entry), validation and JNI routes");
}
