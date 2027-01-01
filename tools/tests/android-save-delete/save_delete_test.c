#include "pk_save.h"

#ifdef __ANDROID__
#include "android_saves.h"
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
static int checks;
static const char *const suffixes[] = { "", ".tmp", ".bak", ".ruim" };

#define CHECK(expr, message) do {                                    \
    ++checks;                                                        \
    if (expr) printf("PASS: %s\n", message);                         \
    else { ++failures; printf("FAIL: %s\n", message); }               \
} while (0)

static void require(int ok, const char *step) {
    if (!ok) {
        fprintf(stderr, "fixture setup failed: %s\n", step);
        exit(2);
    }
}

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "wx");
    require(f != NULL, path);
    require(fputs(text, f) >= 0 && fclose(f) == 0, path);
}

static int has(const char *path, const char *text) {
    char bytes[32];
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(bytes, 1, sizeof(bytes), f);
    int ok = n == strlen(text) && memcmp(bytes, text, n) == 0 && !ferror(f);
    return fclose(f) == 0 && ok;
}

static int missing(const char *path) {
    struct stat st;
    return lstat(path, &st) == -1 && errno == ENOENT;
}

static void slot_path(char out[128], const char *base, size_t i) {
    int n = snprintf(out, 128, "%s%s", base, suffixes[i]);
    require(n >= 0 && n < 128, "slot path");
}

static void seed_slot(const char *base, const char *text) {
    for (size_t i = 0; i < 4; ++i) {
        char path[128];
        slot_path(path, base, i);
        put(path, text);
    }
}

static int slot_is(const char *base, const char *text) {
    for (size_t i = 0; i < 4; ++i) {
        char path[128];
        slot_path(path, base, i);
        if (!has(path, text)) return 0;
    }
    return 1;
}

static int slot_deleted(const char *base, const char *text) {
    for (size_t i = 0; i < 3; ++i) {
        char path[128];
        slot_path(path, base, i);
        if (!missing(path)) return 0;
    }
    char ruin[128];
    slot_path(ruin, base, 3);
    return has(ruin, text);
}

#ifdef __ANDROID__
static void android_delete(const char *base) {
    char root[4096], other[4096], invalid[4096];
    int n = snprintf(root, sizeof(root), "%s/root", base);
    require(n > 0 && (size_t)n < sizeof(root), "root path");
    n = snprintf(other, sizeof(other), "%s/other", base);
    require(n > 0 && (size_t)n < sizeof(other), "other root path");
    n = snprintf(invalid, sizeof(invalid), "%s/not-dir", base);
    require(n > 0 && (size_t)n < sizeof(invalid), "invalid root path");

    seed_slot("cwd/no-root.dat", "cwd");
    seed_slot("other/no-root.dat", "other");
    require(chdir("cwd") == 0, "enter synthetic cwd");
    pk_save_delete("no-root.dat");
    CHECK(slot_is("no-root.dat", "cwd"), "uninitialized root never deletes in cwd");
    CHECK(android_saves_set_dir("relative") == -1 &&
          android_saves_set_dir(root) == -1, "relative and nonexistent roots rejected");
    put(invalid, "not a directory");
    CHECK(android_saves_set_dir(invalid) == -1, "file root rejected");
    seed_slot("invalid.dat", "cwd");
    pk_save_delete("invalid.dat");
    CHECK(slot_is("invalid.dat", "cwd") && slot_is("../other/no-root.dat", "other"),
          "failed root setup never falls back to cwd or another root");

    require(mkdir(root, 0700) == 0, "create save root");
    require(android_saves_set_dir(root) == 0, "select save root");
    seed_slot("../root/save.dat", "root");
    seed_slot("save.dat", "cwd");
    seed_slot("../other/save.dat", "other");
    pk_save_delete("ux0:data/pukey/save.dat");
    CHECK(slot_deleted("../root/save.dat", "root"),
          "virtual slot removes primary/tmp/bak only from active root; keeps ruim");
    CHECK(slot_is("save.dat", "cwd") && slot_is("../other/save.dat", "other"),
          "virtual slot leaves cwd and other root untouched");

    seed_slot("../root/save_challenge.dat", "root");
    seed_slot("save_challenge.dat", "cwd");
    seed_slot("../other/save_challenge.dat", "other");
    pk_save_delete("save_challenge.dat");
    pk_save_delete("save_challenge.dat");
    pk_save_delete("missing.dat");
    CHECK(slot_deleted("../root/save_challenge.dat", "root"),
          "simple slot removes in active root and repeat/missing is harmless");
    CHECK(slot_is("save_challenge.dat", "cwd") &&
          slot_is("../other/save_challenge.dat", "other"),
          "simple slot never deletes cwd or other root sentinel");

    char absolute[4096];
    n = snprintf(absolute, sizeof(absolute), "%s/save.dat", other);
    require(n > 0 && (size_t)n < sizeof(absolute), "outside absolute slot path");
    pk_save_delete(absolute);
    pk_save_delete("../other/save_challenge.dat");
    CHECK(slot_is("../other/save.dat", "other") &&
          slot_is("../other/save_challenge.dat", "other"),
          "absolute outside and traversal are rejected");

    require(mkdir("../root/blocked.dat", 0700) == 0, "block primary with directory");
    put("../root/blocked.dat.tmp", "root");
    put("../root/blocked.dat.bak", "root");
    pk_save_delete("blocked.dat");
    struct stat st;
    CHECK(stat("../root/blocked.dat", &st) == 0 && S_ISDIR(st.st_mode) &&
          missing("../root/blocked.dat.tmp") && missing("../root/blocked.dat.bak"),
          "directory entry is not removed; failure does not stop sibling cleanup");

    require(symlink("../other/no-root.dat", "../root/link.dat") == 0, "leaf symlink");
    pk_save_delete("link.dat");
    CHECK(missing("../root/link.dat") && has("../other/no-root.dat", "other"),
          "leaf symlink unlink does not follow target");

    require(rename(root, "../parked") == 0, "move selected root away");
    pk_save_delete("save.dat");
    CHECK(slot_is("save.dat", "cwd") && slot_is("../other/save.dat", "other"),
          "disappeared root does not fall back");
    require(symlink(other, root) == 0, "replace root with symlink");
    pk_save_delete("save.dat");
    CHECK(slot_is("../other/save.dat", "other"), "replacement root symlink is rejected");

    require(android_saves_clear_dir() == 0, "clear root");
    pk_save_delete("save.dat");
    CHECK(slot_is("save.dat", "cwd"), "cleared root does not fall back");
}
#endif

int main(int argc, char **argv) {
    require(argc == 2 && argv[1][0] == '/', "absolute synthetic fixture path");
    require(chdir(argv[1]) == 0, "enter synthetic fixture");
    require(mkdir("cwd", 0700) == 0 && mkdir("other", 0700) == 0, "fresh fixture directories");
#ifdef __ANDROID__
    android_delete(argv[1]);
#else
    require(chdir("cwd") == 0, "enter legacy synthetic cwd");
    seed_slot("save.dat", "cwd");
    seed_slot("../other/save.dat", "other");
    pk_save_delete("save.dat");
    pk_save_delete("save.dat");
    CHECK(slot_deleted("save.dat", "cwd") && slot_is("../other/save.dat", "other"),
          "non-Android preserves native path removal, repeat and ruim");
#endif
    printf("SUMMARY: checks=%d failures=%d\n", checks, failures);
    return failures != 0;
}
