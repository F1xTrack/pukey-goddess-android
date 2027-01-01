#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "android_files.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); failures++; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

static const char kData1[] = "synthetic file one: 0123456789abcdef";
static const char kData2[] = "second synthetic payload XYZ";

int main(void) {
    char tmpl1[] = "iotest-one-XXXXXX";
    char tmpl2[] = "iotest-two-XXXXXX";
    int fd1 = mkstemp(tmpl1);
    int fd2 = mkstemp(tmpl2);
    size_t size1 = strlen(kData1);
    size_t size2 = strlen(kData2);
    const char *paths1[] = {"a/one.bin", "two.bin"};
    int fds1[] = {fd1, fd2};
    char buf[128];
    PkFile *pf;
    PkFile *pf2;
    PkFile *old;
    PkFile *hs;
    int dummy = 0;
    int pipefd[2];

    CHECK(fd1 >= 0, "setup: mkstemp file1");
    CHECK(fd2 >= 0, "setup: mkstemp file2");
    if (fd1 >= 0) {
        unlink(tmpl1);
        CHECK(write(fd1, kData1, size1) == (ssize_t)size1, "setup: write file1");
    }
    if (fd2 >= 0) {
        unlink(tmpl2);
        CHECK(write(fd2, kData2, size2) == (ssize_t)size2, "setup: write file2");
    }

    CHECK(android_files_mount(paths1, fds1, 2) == 0, "mount: valid table");

    CHECK(lseek(fd1, 5, SEEK_SET) == 5, "setup: seek original fd1");
    pf = pk_file_open("a/one.bin");
    CHECK(pf != NULL, "open: relative path");
    CHECK(pk_file_read_at(pf, 0, buf, 4) == 0, "read_at: prefix bytes");
    CHECK(memcmp(buf, kData1, 4) == 0, "read_at: prefix content");
    CHECK(lseek(fd1, 0, SEEK_CUR) == 5, "read_at: original offset preserved");
    pk_file_close(pf);

    pf = pk_file_open("ux0:data/pukey/two.bin");
    CHECK(pf != NULL, "open: prefixed path");
    CHECK(pk_file_size(pf) == (int64_t)size2, "size: prefixed path");
    CHECK(pk_file_read_at(pf, 0, buf, size2) == 0, "read: full file");
    CHECK(memcmp(buf, kData2, size2) == 0, "read: full content");

    CHECK(pk_file_read_at(pf, -1, buf, 1) == -1, "read_at: negative offset");
    CHECK(pk_file_read_at(pf, (int64_t)size2, buf, 0) == 0, "read_at: zero len at EOF");
    CHECK(pk_file_read_at(pf, (int64_t)size2, buf, 1) == -1, "read_at: one byte at EOF");
    CHECK(pk_file_read_at(pf, (int64_t)size2 - 1, buf, 2) == -1, "read_at: partial beyond EOF");
    CHECK(pk_file_read_at(pf, (int64_t)size2 + 1, buf, 1) == -1, "read_at: beyond EOF");

    CHECK(pk_file_read_at(pf, 2, buf, 3) == 0, "read_at: offset 2");
    CHECK(memcmp(buf, kData2 + 2, 3) == 0, "read_at: offset 2 content");
    CHECK(pk_file_read_at(pf, 0, buf, 3) == 0, "read_at: rewind to 0");
    CHECK(memcmp(buf, kData2, 3) == 0, "read_at: rewind content");

    CHECK(pk_file_size(NULL) == -1, "size: null");
    CHECK(pk_file_open(NULL) == NULL, "open: null");
    CHECK(pk_file_open("") == NULL, "open: empty");
    CHECK(pk_file_open("nope") == NULL, "open: unmounted path");
    CHECK(pk_file_open("ux0:data/pukey/") == NULL, "open: prefix only");

    close(fd2);
    fd2 = -1;
    pf2 = pk_file_open("two.bin");
    CHECK(pf2 != NULL, "open: after original close");
    CHECK(pk_file_read_at(pf2, 0, buf, 4) == 0, "read: after original close");
    CHECK(memcmp(buf, kData2, 4) == 0, "read: after original close content");
    pk_file_close(pf2);
    pk_file_close(pf);

    CHECK(android_files_mount((const char *const *)0, fds1, 1) == -1, "mount: null paths rejected");
    /* paths1 is valid here; use a local valid path list for null-fd case */
    {
        const char *onepath[] = {"one.bin"};
        CHECK(android_files_mount(onepath, (const int *)0, 1) == -1, "mount: null fds rejected");
    }
    CHECK(android_files_mount(paths1, fds1, 0) == -1, "mount: zero count rejected");

    {
        const char *trav[] = {"a/../b"};
        CHECK(android_files_mount(trav, &dummy, 1) == -1, "mount: traversal rejected");
    }
    {
        const char *absp[] = {"/abs"};
        CHECK(android_files_mount(absp, &dummy, 1) == -1, "mount: absolute rejected");
    }
    {
        const char *emptyc[] = {"a//b"};
        CHECK(android_files_mount(emptyc, &dummy, 1) == -1, "mount: empty component rejected");
    }
    {
        const char *dotc[] = {"./a"};
        CHECK(android_files_mount(dotc, &dummy, 1) == -1, "mount: dot component rejected");
    }
    {
        const char *dupp[] = {"x", "x"};
        int dupfds[] = {0, 0};
        CHECK(android_files_mount(dupp, dupfds, 2) == -1, "mount: duplicate paths rejected");
    }

    CHECK(pipe(pipefd) == 0, "setup: pipe");
    {
        const char *pipepaths[] = {"pipe.bin"};
        CHECK(android_files_mount(pipepaths, pipefd, 1) == -1, "mount: pipe fd rejected");
    }
    close(pipefd[0]);
    close(pipefd[1]);

    old = pk_file_open("two.bin");
    CHECK(old != NULL, "remount: old table preserved");
    CHECK(pk_file_read_at(old, 0, buf, 4) == 0, "remount: old read succeeds");
    CHECK(memcmp(buf, kData2, 4) == 0, "remount: old data intact");
    pk_file_close(old);

    hs = pk_file_open("a/one.bin");
    CHECK(hs != NULL, "unmount: handle opens");
    android_files_unmount();
    CHECK(pk_file_read_at(hs, 0, buf, 4) == 0, "unmount: handle still reads");
    CHECK(memcmp(buf, kData1, 4) == 0, "unmount: handle data intact");
    pk_file_close(hs);

    if (fd1 >= 0) {
        close(fd1);
    }
    if (fd2 >= 0) {
        close(fd2);
    }

    printf("SUMMARY: failures=%d\n", failures);
    return failures ? 1 : 0;
}