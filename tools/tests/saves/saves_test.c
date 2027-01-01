#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "android_saves.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); ++failures; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

static int file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

int main(void) {
    char cwd[PATH_MAX];
    char template_name[] = "savestest-XXXXXX";
    char *tmp;
    char abs_dir[PATH_MAX * 2];
    char path[PATH_MAX * 2];
    const char *marker = "marker";
    const char *first = "first-data";
    const char *second = "second-data";
    const char *prefixed = "prefixed-data";
    const char *large = "0123456789";
    void *buf = NULL;
    size_t size = 0;

    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        printf("FAIL: getcwd\n");
        return 1;
    }
    tmp = mkdtemp(template_name);
    if (tmp == NULL) {
        printf("FAIL: mkdtemp\n");
        return 1;
    }
    if (snprintf(abs_dir, sizeof(abs_dir), "%s/%s", cwd, tmp) < 0 ||
        (size_t)snprintf(abs_dir, sizeof(abs_dir), "%s/%s", cwd, tmp) >=
            sizeof(abs_dir)) {
        printf("FAIL: abs_dir\n");
        return 1;
    }

    CHECK(android_saves_set_dir(NULL) == -1, "set_dir: NULL rejected");
    CHECK(android_saves_set_dir("relative/path") == -1,
          "set_dir: relative rejected");
    CHECK(snprintf(path, sizeof(path), "%s/missing-dir", abs_dir) >= 0 &&
              (size_t)snprintf(path, sizeof(path), "%s/missing-dir", abs_dir) <
                  sizeof(path),
          "setup: nonexist path buffer");
    CHECK(android_saves_set_dir(path) == -1, "set_dir: missing dir rejected");

    if (snprintf(path, sizeof(path), "%s/not-a-dir", abs_dir) >= 0 &&
        (size_t)snprintf(path, sizeof(path), "%s/not-a-dir", abs_dir) <
            sizeof(path)) {
        int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd >= 0) {
            close(fd);
        }
    }
    CHECK(snprintf(path, sizeof(path), "%s/not-a-dir", abs_dir) >= 0,
          "setup: file path buffer");
    CHECK(android_saves_set_dir(path) == -1, "set_dir: file rejected");

    CHECK(android_saves_set_dir(abs_dir) == 0, "set_dir: valid dir");
    CHECK(pk_file_replace("state.dat", marker, strlen(marker)) == 0,
          "replace: initial state");
    CHECK(pk_save_read("state.dat", &buf, &size, 100) == 0,
          "read: initial state");
    CHECK(size == strlen(marker) && buf != NULL &&
              memcmp(buf, marker, strlen(marker)) == 0,
          "read: initial content");
    free(buf);
    buf = NULL;

    CHECK(android_saves_set_dir(path) == -1, "set_dir: invalid does not corrupt");
    CHECK(pk_save_read("state.dat", &buf, &size, 100) == 0,
          "read: state survives invalid set_dir");
    CHECK(size == strlen(marker) && buf != NULL &&
              memcmp(buf, marker, strlen(marker)) == 0,
          "read: state content survives invalid set_dir");
    free(buf);
    buf = NULL;

    CHECK(pk_file_replace("save.dat", first, strlen(first)) == 0,
          "replace: first write");
    CHECK(pk_save_read("save.dat", &buf, &size, 100) == 0, "read: first write");
    CHECK(size == strlen(first) && buf != NULL &&
              memcmp(buf, first, strlen(first)) == 0,
          "read: first content");
    free(buf);
    buf = NULL;

    CHECK(pk_file_replace("save.dat", second, strlen(second)) == 0,
          "replace: overwrite");
    CHECK(pk_save_read("save.dat", &buf, &size, 100) == 0, "read: overwrite");
    CHECK(size == strlen(second) && buf != NULL &&
              memcmp(buf, second, strlen(second)) == 0,
          "read: overwrite content");
    free(buf);
    buf = NULL;

    CHECK(snprintf(path, sizeof(path), "%s/save.dat.tmp", abs_dir) >= 0,
          "setup: tmp path buffer");
    CHECK(!file_exists(path), "replace: no residual .tmp");

    CHECK(pk_file_replace("ux0:data/pukey/prefix.dat", prefixed,
                          strlen(prefixed)) == 0,
          "replace: prefixed name");
    CHECK(pk_save_read("prefix.dat", &buf, &size, 100) == 0,
          "read: prefixed name");
    CHECK(size == strlen(prefixed) && buf != NULL &&
              memcmp(buf, prefixed, strlen(prefixed)) == 0,
          "read: prefixed content");
    free(buf);
    buf = NULL;

    CHECK(pk_file_replace("../escape", first, strlen(first)) == -1,
          "replace: traversal ../ rejected");
    CHECK(pk_file_replace("/etc/x", first, strlen(first)) == -1,
          "replace: absolute-ish name rejected");
    CHECK(pk_file_replace("sub/a", first, strlen(first)) == -1,
          "replace: subdir rejected");
    CHECK(pk_file_replace("ux0:data/pukey/../escape", first, strlen(first)) ==
              -1,
          "replace: prefixed traversal rejected");
    CHECK(pk_save_read("../escape", &buf, &size, 100) == -1,
          "read: traversal rejected");
    CHECK(pk_save_read("/etc/x", &buf, &size, 100) == -1,
          "read: absolute-ish name rejected");
    CHECK(pk_save_read("sub/a", &buf, &size, 100) == -1,
          "read: subdir rejected");

    CHECK(pk_file_replace("empty.dat", NULL, 0) == 0, "replace: zero length");
    CHECK(pk_save_read("empty.dat", &buf, &size, 10) == 0,
          "read: zero length");
    CHECK(size == 0 && buf != NULL, "read: zero-length buffer");
    free(buf);
    buf = NULL;

    CHECK(pk_file_replace("limit.dat", large, strlen(large)) == 0,
          "replace: limit fixture");
    CHECK(pk_save_read("limit.dat", &buf, &size, 3) == -1,
          "read: size over max rejected");
    CHECK(pk_save_read("limit.dat", &buf, &size, strlen(large)) == 0,
          "read: size within max");
    CHECK(size == strlen(large) && buf != NULL &&
              memcmp(buf, large, strlen(large)) == 0,
          "read: limit content");
    free(buf);
    buf = NULL;

    CHECK(android_saves_clear_dir() == 0, "clear_dir: success");
    CHECK(pk_file_replace("after.dat", first, strlen(first)) == -1,
          "replace: after clear rejected");
    CHECK(pk_save_read("save.dat", &buf, &size, 100) == -1,
          "read: after clear rejected");

    if (snprintf(path, sizeof(path), "%s/state.dat", abs_dir) >= 0) {
        remove(path);
    }
    if (snprintf(path, sizeof(path), "%s/save.dat", abs_dir) >= 0) {
        remove(path);
    }
    if (snprintf(path, sizeof(path), "%s/prefix.dat", abs_dir) >= 0) {
        remove(path);
    }
    if (snprintf(path, sizeof(path), "%s/empty.dat", abs_dir) >= 0) {
        remove(path);
    }
    if (snprintf(path, sizeof(path), "%s/limit.dat", abs_dir) >= 0) {
        remove(path);
    }
    if (snprintf(path, sizeof(path), "%s/not-a-dir", abs_dir) >= 0) {
        remove(path);
    }
    CHECK(rmdir(abs_dir) == 0, "cleanup: temp dir removed");

    printf("SUMMARY: failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
