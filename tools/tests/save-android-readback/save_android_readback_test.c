#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "pk_save.h"
#include "pk_settings.h"
#include "pk_trophy.h"
#include "pk_file.h"
#include "android_saves.h"

static int g_failures = 0;
static char g_base[PATH_MAX];
static char g_save_dir[PATH_MAX];
static char g_cwd_dir[PATH_MAX];

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); ++g_failures; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

static void remove_tree(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) != NULL) {
                char child[PATH_MAX * 2];
                if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
                if (snprintf(child, sizeof(child), "%s/%s", path, e->d_name) < 0) continue;
                remove_tree(child);
            }
            closedir(d);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

static int abs_save(char *out, size_t cap, const char *name) {
    return snprintf(out, cap, "%s/%s", g_save_dir, name) >= (int)cap ? -1 : 0;
}

static int write_raw_file(const char *path, const void *data, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    int ok = (len == 0 || fwrite(data, 1, len, f) == len) && fclose(f) == 0;
    return ok ? 0 : -1;
}

static int read_all(const char *path, unsigned char **out, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz < 0) { fclose(f); return -1; }
    rewind(f);
    unsigned char *b = (unsigned char *)malloc((size_t)sz + 1);
    if (!b) { fclose(f); return -1; }
    size_t nr = sz > 0 ? fread(b, 1, (size_t)sz, f) : 0;
    fclose(f);
    if (nr != (size_t)sz) { free(b); return -1; }
    b[nr] = 0;
    *out = b;
    *len = nr;
    return 0;
}

static uint32_t hash_bytes(const unsigned char *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

typedef struct {
    char name[256];
    mode_t mode;
    long long size;
    long long mtime_s;
    long long mtime_ns;
    uint32_t hash;
} SnapEnt;

typedef struct {
    SnapEnt e[160];
    int n;
} Snap;

static int snap_cmp(const void *a, const void *b) {
    return strcmp(((const SnapEnt *)a)->name, ((const SnapEnt *)b)->name);
}

static int snapshot(const char *dir, Snap *s) {
    memset(s, 0, sizeof(*s));
    DIR *d = opendir(dir);
    if (!d) return -1;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (s->n >= (int)(sizeof(s->e) / sizeof(s->e[0]))) { closedir(d); return -1; }
        char p[PATH_MAX * 2];
        if (snprintf(p, sizeof(p), "%s/%s", dir, de->d_name) < 0) { closedir(d); return -1; }
        struct stat st;
        if (lstat(p, &st) != 0) { closedir(d); return -1; }
        SnapEnt *e = &s->e[s->n++];
        snprintf(e->name, sizeof(e->name), "%s", de->d_name);
        e->mode = st.st_mode;
        e->size = (long long)st.st_size;
        e->mtime_s = (long long)st.st_mtim.tv_sec;
        e->mtime_ns = (long long)st.st_mtim.tv_nsec;
        e->hash = 0;
        if (S_ISREG(st.st_mode)) {
            unsigned char *b = NULL; size_t n = 0;
            if (read_all(p, &b, &n) != 0) { closedir(d); return -1; }
            e->hash = hash_bytes(b, n);
            free(b);
        }
    }
    closedir(d);
    qsort(s->e, (size_t)s->n, sizeof(s->e[0]), snap_cmp);
    return 0;
}

static int snap_equal(const Snap *a, const Snap *b) {
    if (a->n != b->n) return 0;
    for (int i = 0; i < a->n; i++) {
        const SnapEnt *x = &a->e[i], *y = &b->e[i];
        if (strcmp(x->name, y->name) != 0 || x->mode != y->mode ||
            x->size != y->size || x->mtime_s != y->mtime_s ||
            x->mtime_ns != y->mtime_ns || x->hash != y->hash) return 0;
    }
    return 1;
}

static int save_equal(const PkSave *a, const PkSave *b) {
    if (a->magic != b->magic || a->version != b->version ||
        a->total_xp != b->total_xp || a->coins != b->coins ||
        a->difficulty != b->difficulty || a->game_level != b->game_level ||
        a->cleared_round != b->cleared_round || a->fam_won_once != b->fam_won_once ||
        a->fam_rule_seen != b->fam_rule_seen || a->endings_mask != b->endings_mask ||
        a->nhand != b->nhand) return 0;
    for (int i = 0; i < PK_SAVE_MAX_HAND; i++) if (a->hand_ids[i] != b->hand_ids[i]) return 0;
    if (memcmp(a->skill_seen, b->skill_seen, sizeof(a->skill_seen)) != 0) return 0;
    if (a->lp1 != b->lp1 || a->level_wins != b->level_wins ||
        a->level_approved != b->level_approved || a->keys_owned != b->keys_owned ||
        a->keys_ever != b->keys_ever) return 0;
    if (memcmp(a->soul_hash, b->soul_hash, sizeof(a->soul_hash)) != 0) return 0;
    if (memcmp(a->soul_count, b->soul_count, sizeof(a->soul_count)) != 0) return 0;
    if (memcmp(a->pend_hash, b->pend_hash, sizeof(a->pend_hash)) != 0) return 0;
    if (memcmp(a->recent_hash, b->recent_hash, sizeof(a->recent_hash)) != 0) return 0;
    if (memcmp(a->skill_ranks, b->skill_ranks, sizeof(a->skill_ranks)) != 0) return 0;
    if (a->nunlocked != b->nunlocked) return 0;
    for (int i = 0; i < PK_SAVE_MAX_DRINKS; i++) if (a->unlocked_ids[i] != b->unlocked_ids[i]) return 0;
    if (a->tips_mask != b->tips_mask || a->paintings_mask != b->paintings_mask ||
        a->bar_pending != b->bar_pending || a->bar_used != b->bar_used ||
        a->fam_in_room != b->fam_in_room || a->tips_seen != b->tips_seen ||
        a->morning_talk != b->morning_talk || a->one_night != b->one_night ||
        a->endings_run != b->endings_run) return 0;
    if (a->srch_on != b->srch_on || a->srch_win != b->srch_win || a->srch_left != b->srch_left ||
        a->srch_fam_alc != b->srch_fam_alc || a->srch_docs != b->srch_docs ||
        a->srch_nrab != b->srch_nrab) return 0;
    if (memcmp(a->srch_soul, b->srch_soul, sizeof(a->srch_soul)) != 0) return 0;
    if (memcmp(a->srch_rab_spot, b->srch_rab_spot, sizeof(a->srch_rab_spot)) != 0) return 0;
    if (memcmp(a->srch_rab_memo, b->srch_rab_memo, sizeof(a->srch_rab_memo)) != 0) return 0;
    if (memcmp(a->srch_rab_found, b->srch_rab_found, sizeof(a->srch_rab_found)) != 0) return 0;
    if (a->alc_bonus != b->alc_bonus) return 0;
    if (memcmp(a->reserved, b->reserved, sizeof(a->reserved)) != 0) return 0;
    return 1;
}

static void make_save(PkSave *s, int xp, int coins) {
    pk_save_default(s);
    s->total_xp = xp;
    s->coins = coins;
    s->difficulty = 1;
    s->game_level = 5;
    s->cleared_round = 4;
    s->fam_won_once = 1;
    s->endings_mask = 0x2A;
    s->nhand = 2;
    s->hand_ids[0] = 11;
    s->hand_ids[1] = 22;
    s->skill_seen[1] = 3;
    s->lp1 = 9;
    s->level_wins = 4;
    s->level_approved = 1;
    s->keys_owned = 5;
    s->keys_ever = 7;
    s->nunlocked = 2;
    s->unlocked_ids[0] = 1;
    s->unlocked_ids[1] = 2;
    s->tips_mask = 0x123;
    s->paintings_mask = 7;
    s->bar_pending = 1;
    s->fam_in_room = 1;
    s->tips_seen = 0x456;
    s->morning_talk = 1;
    s->one_night = 2;
    s->endings_run = 3;
    s->srch_on = 1;
    s->srch_win = 1;
    s->srch_left = 3;
    s->srch_fam_alc = 1;
    s->srch_docs = 1;
    s->srch_nrab = 1;
    s->srch_rab_spot[0] = 4;
    s->srch_rab_memo[0] = 5;
    s->srch_rab_found[0] = 1;
    s->srch_soul[0] = 0xABCDEF;
    s->alc_bonus = 3;
    s->reserved[0] = 99;
}

static int load_slot(const char *name, PkSave *out) {
    memset(out, 0, sizeof(*out));
    return pk_save_load(out, name);
}

static int read_slot_bytes(const char *name, unsigned char **buf, size_t *len) {
    char p[PATH_MAX * 2];
    if (abs_save(p, sizeof(p), name) != 0) return -1;
    return read_all(p, buf, len);
}

int main(void) {
    char tmpl[] = "/tmp/save-readback-XXXXXX";
    char *base = mkdtemp(tmpl);
    CHECK(base != NULL, "setup: mkdtemp");
    if (!base) return 1;
    snprintf(g_base, sizeof(g_base), "%s", base);
    snprintf(g_save_dir, sizeof(g_save_dir), "%s/saves", g_base);
    snprintf(g_cwd_dir, sizeof(g_cwd_dir), "%s/cwd", g_base);
    CHECK(mkdir(g_save_dir, 0700) == 0 && mkdir(g_cwd_dir, 0700) == 0, "setup: dirs");
    CHECK(chdir(g_cwd_dir) == 0, "setup: chdir to separate cwd");
    CHECK(android_saves_set_dir(g_save_dir) == 0, "set_dir: save dir != cwd");

    /* Decoys in cwd that must never be read/written by the save layer. */
    CHECK(write_raw_file("save.dat", "CWD-DECOY", 9) == 0, "setup: cwd save decoy");
    {
        const char *sdecoy = "SearchFieldOfView=70\n";
        CHECK(write_raw_file("settings.ini", sdecoy, strlen(sdecoy)) == 0, "setup: cwd settings decoy");
    }
    CHECK(mkdir("pukey_data", 0700) == 0, "setup: decoy data root");

    PkSave a, b, c, got;
    make_save(&a, 1001, 77);
    make_save(&b, 2002, 88);
    make_save(&c, 3003, 99);

    /* 1. Write via real android_saves/compat, cwd mismatch, reinit, reload. */
    CHECK(pk_save_write(&a, "ux0:data/pukey/save.dat") == 0, "write: virtual path to save-dir");
    char pbuf[PATH_MAX * 2];
    CHECK(abs_save(pbuf, sizeof(pbuf), "save.dat") == 0 && access(pbuf, F_OK) == 0,
          "write: file exists in save_dir");
    CHECK(access("save.dat", F_OK) == 0, "setup: cwd decoy still isolated");
    {
        unsigned char *cwd_data = NULL; size_t cwd_len = 0;
        CHECK(read_all("save.dat", &cwd_data, &cwd_len) == 0 && cwd_len == 9 &&
              memcmp(cwd_data, "CWD-DECOY", 9) == 0, "write: cwd decoy untouched");
        free(cwd_data);
        cwd_data = NULL;
    }
    CHECK(android_saves_clear_dir() == 0 && android_saves_set_dir(g_save_dir) == 0,
          "reinit: clear + set save_dir");
    CHECK(load_slot("ux0:data/pukey/save.dat", &got) == 0 && save_equal(&got, &a) && pk_save_source() == 0,
          "reload after reinit: virtual path, data equal, source=0");
    CHECK(load_slot("save.dat", &got) == 0 && save_equal(&got, &a), "reload: simple name");
    snprintf(pbuf, sizeof(pbuf), "%s/save.dat", g_save_dir);
    CHECK(load_slot(pbuf, &got) == 0 && save_equal(&got, &a),
          "reload: absolute path inside save_dir (legacy core-test path)");

    /* 2. Reading does not modify/delete files in save_dir. */
    Snap s1, s2;
    CHECK(snapshot(g_save_dir, &s1) == 0, "snapshot: before reads");
    CHECK(load_slot("ux0:data/pukey/save.dat", &got) == 0 && save_equal(&got, &a), "read-only: load main");
    CHECK(load_slot("ux0:data/pukey/missing.dat", &got) == -2, "read-only: missing slot -2");
    CHECK(snapshot(g_save_dir, &s2) == 0 && snap_equal(&s1, &s2), "read-only: directory unchanged after load");

    /* 3. Repeated write -> .bak sees real previous data, no .tmp. */
    CHECK(pk_save_write(&a, "repeat.dat") == 0, "repeat: first write");
    CHECK(pk_save_write(&b, "repeat.dat") == 0, "repeat: second write");
    CHECK(abs_save(pbuf, sizeof(pbuf), "repeat.dat.bak") == 0 && access(pbuf, F_OK) == 0,
          "repeat: .bak created (old data readable)");
    CHECK(abs_save(pbuf, sizeof(pbuf), "repeat.dat.tmp") == 0 && access(pbuf, F_OK) != 0,
          "repeat: no residual .tmp");
    CHECK(abs_save(pbuf, sizeof(pbuf), "repeat.dat.ruim") == 0 && access(pbuf, F_OK) != 0,
          "repeat: no .ruim on healthy save");
    CHECK(load_slot("repeat.dat", &got) == 0 && save_equal(&got, &b), "repeat: main is latest");
    snprintf(pbuf, sizeof(pbuf), "%s/repeat.dat", g_save_dir);
    char hold[PATH_MAX * 2];
    snprintf(hold, sizeof(hold), "%s/repeat.dat.hold", g_save_dir);
    CHECK(rename(pbuf, hold) == 0, "repeat: hide main");
    CHECK(load_slot("repeat.dat", &got) == 0 && save_equal(&got, &a) && pk_save_source() == 2,
          "repeat: fallback .bak has previous data (source=2)");
    CHECK(rename(hold, pbuf) == 0, "repeat: restore main");

    /* 4. .tmp fallback (interrupted replacement). */
    CHECK(pk_save_write(&a, "tmpcase.dat") == 0, "tmpfallback: write main");
    snprintf(pbuf, sizeof(pbuf), "%s/tmpcase.dat", g_save_dir);
    snprintf(hold, sizeof(hold), "%s/tmpcase.dat.tmp", g_save_dir);
    CHECK(rename(pbuf, hold) == 0, "tmpfallback: move main to .tmp");
    CHECK(load_slot("tmpcase.dat", &got) == 0 && save_equal(&got, &a) && pk_save_source() == 1,
          "tmpfallback: loads from .tmp (source=1)");

    /* 5. Corruption / truncated / bad magic / bad version; .ruim never auto-restored. */
    CHECK(pk_save_write(&a, "bad.dat") == 0, "corrupt: write valid");
    {
        unsigned char *raw = NULL; size_t raw_len = 0;
        CHECK(read_slot_bytes("bad.dat", &raw, &raw_len) == 0 && raw_len == sizeof(PkSave), "corrupt: read bytes");
        if (raw && raw_len > 12) {
            raw[10] ^= 0xFF;
            CHECK(pk_file_replace("bad.dat", raw, raw_len, NULL) == 0, "corrupt: flip checksum byte");
            CHECK(load_slot("bad.dat", &got) == -5, "corrupt: checksum mismatch -5");
            CHECK(abs_save(pbuf, sizeof(pbuf), "bad.dat") == 0 && access(pbuf, F_OK) == 0,
                  "corrupt: load does not delete bad main");
        }
        free(raw);
    }
    CHECK(pk_file_replace("short.dat", "ABCD", 4, NULL) == 0, "truncated: create 4-byte file");
    CHECK(load_slot("short.dat", &got) == -3, "truncated: returns -3");
    CHECK(pk_save_write(&a, "badmagic.dat") == 0, "bad magic: write valid");
    {
        unsigned char *raw = NULL; size_t raw_len = 0;
        CHECK(read_slot_bytes("badmagic.dat", &raw, &raw_len) == 0, "bad magic: read");
        if (raw && raw_len >= 4) {
            raw[0] ^= 0xFF;
            CHECK(pk_file_replace("badmagic.dat", raw, raw_len, NULL) == 0, "bad magic: mutate");
            CHECK(load_slot("badmagic.dat", &got) == -4, "bad magic: returns -4");
        }
        free(raw);
    }
    CHECK(pk_save_write(&a, "badver.dat") == 0, "bad version: write valid");
    {
        unsigned char *raw = NULL; size_t raw_len = 0;
        CHECK(read_slot_bytes("badver.dat", &raw, &raw_len) == 0 && raw_len >= 8, "bad version: read");
        if (raw && raw_len >= 8) {
            uint32_t v = PK_SAVE_VERSION + 1;
            memcpy(raw + 4, &v, sizeof(v));
            CHECK(pk_file_replace("badver.dat", raw, raw_len, NULL) == 0, "bad version: mutate");
            CHECK(load_slot("badver.dat", &got) == -4, "bad version: returns -4");
        }
        free(raw);
    }
    CHECK(pk_save_write(&a, "ruin.dat") == 0, "ruim: write valid source");
    {
        unsigned char *raw = NULL; size_t raw_len = 0;
        CHECK(read_slot_bytes("ruin.dat", &raw, &raw_len) == 0, "ruim: read valid bytes");
        CHECK(raw != NULL && pk_file_replace("ruin.dat.ruim", raw, raw_len, NULL) == 0, "ruim: create .ruim");
        free(raw);
        char rp[PATH_MAX * 2];
        CHECK(abs_save(rp, sizeof(rp), "ruin.dat") == 0 && unlink(rp) == 0, "ruim: remove primary");
        CHECK(load_slot("ruin.dat", &got) == -2, "ruim: no automatic restore from .ruim");
        CHECK(access(rp, F_OK) != 0 && abs_save(pbuf, sizeof(pbuf), "ruin.dat.ruim") == 0 && access(pbuf, F_OK) == 0,
              "ruim: .ruim left untouched");
    }

    /* Scrollback fallback from corrupt main to valid .bak; load read-only. */
    CHECK(pk_save_write(&a, "fb.dat") == 0 && pk_save_write(&b, "fb.dat") == 0, "fb: two writes (bak=a)");
    {
        unsigned char *raw = NULL; size_t raw_len = 0;
        CHECK(read_slot_bytes("fb.dat", &raw, &raw_len) == 0 && raw_len == sizeof(PkSave), "fb: read main");
        if (raw) {
            raw[raw_len - 1] ^= 0xFF;
            CHECK(pk_file_replace("fb.dat", raw, raw_len, NULL) == 0, "fb: corrupt main checksum");
        } else {
            CHECK(0, "fb: read main bytes");
        }
        free(raw);
        CHECK(snapshot(g_save_dir, &s1) == 0, "fb: snapshot before fallback load");
        CHECK(load_slot("fb.dat", &got) == 0 && save_equal(&got, &a) && pk_save_source() == 2,
              "fb: corrupt main -> valid .bak loaded (source=2)");
        CHECK(snapshot(g_save_dir, &s2) == 0 && snap_equal(&s1, &s2), "fb: fallback load modifies nothing");
    }

    /* 6. Trailing bytes ignored like fread (size semantics preserved). */
    CHECK(pk_save_write(&a, "trail.dat") == 0, "trail: write valid");
    {
        unsigned char *raw = NULL; size_t raw_len = 0;
        CHECK(read_slot_bytes("trail.dat", &raw, &raw_len) == 0 && raw_len == sizeof(PkSave), "trail: read");
        if (raw) {
            unsigned char *big = (unsigned char *)malloc(raw_len + 5);
            if (big) {
                memcpy(big, raw, raw_len);
                memset(big + raw_len, 0xAA, 5);
                CHECK(pk_file_replace("trail.dat", big, raw_len + 5, NULL) == 0, "trail: append 5 bytes");
                free(big);
            } else CHECK(0, "trail: alloc");
        }
        free(raw);
        CHECK(load_slot("trail.dat", &got) == 0 && save_equal(&got, &a), "trail: valid prefix still loads");
    }

    /* 7. Failed write cannot destroy last valid copy; corrupt main keeps valid .bak. */
    CHECK(pk_save_write(&a, "protect.dat") == 0 && pk_save_write(&b, "protect.dat") == 0,
          "protect: main=b, bak=a");
    {
        char blocked[PATH_MAX * 2];
        CHECK(abs_save(blocked, sizeof(blocked), "protect.dat.tmp") == 0 && mkdir(blocked, 0700) == 0,
              "protect: create blocking .tmp dir");
        CHECK(pk_save_write(&c, "protect.dat") != 0, "protect: write fails when .tmp blocked");
        CHECK(rmdir(blocked) == 0, "protect: remove blocking dir");
        CHECK(load_slot("protect.dat", &got) == 0 && save_equal(&got, &b),
              "protect: main still valid after failed write");
        snprintf(pbuf, sizeof(pbuf), "%s/protect.dat", g_save_dir);
        CHECK(rename(pbuf, hold) == 0 && load_slot("protect.dat", &got) == 0 && save_equal(&got, &b) &&
              pk_save_source() == 2, "protect: backup is valid too");
        CHECK(rename(hold, pbuf) == 0, "protect: restore");
    }
    CHECK(pk_save_write(&a, "corruptbak.dat") == 0 && pk_save_write(&b, "corruptbak.dat") == 0,
          "corruptbak: setup main=b, bak=a");
    {
        unsigned char *raw = NULL; size_t raw_len = 0;
        CHECK(read_slot_bytes("corruptbak.dat", &raw, &raw_len) == 0 && raw_len == sizeof(PkSave), "corruptbak: read main");
        unsigned char corrupt_copy[sizeof(PkSave)];
        if (raw && raw_len == sizeof(PkSave)) {
            memcpy(corrupt_copy, raw, raw_len);
            corrupt_copy[raw_len - 1] ^= 0xFF;
            CHECK(pk_file_replace("corruptbak.dat", corrupt_copy, raw_len, NULL) == 0, "corruptbak: corrupt main");
        }
        free(raw);
        CHECK(pk_save_write(&c, "corruptbak.dat") == 0, "corruptbak: write new over corrupt main");
        char rp[PATH_MAX * 2];
        CHECK(abs_save(rp, sizeof(rp), "corruptbak.dat.ruim") == 0 && access(rp, F_OK) == 0,
              "corruptbak: corrupt main preserved as .ruim (not auto-deleted)");
        CHECK(abs_save(rp, sizeof(rp), "corruptbak.dat.bak") == 0 && access(rp, F_OK) == 0,
              "corruptbak: .bak exists");
        CHECK(load_slot("corruptbak.dat", &got) == 0 && save_equal(&got, &c), "corruptbak: new main loaded");
        CHECK(abs_save(rp, sizeof(rp), "corruptbak.dat") == 0 && unlink(rp) == 0, "corruptbak: hide new main");
        CHECK(load_slot("corruptbak.dat", &got) == 0 && save_equal(&got, &a) && pk_save_source() == 2,
              "corruptbak: valid .bak survived (previous good data a)");
    }

    /* 8. Negative paths: traversal, outside absolute, symlink, directory, bad args. */
    {
        unsigned char *raw = NULL; size_t raw_len = 0;
        CHECK(read_slot_bytes("save.dat", &raw, &raw_len) == 0, "neg: read valid bytes");
        char outside[PATH_MAX * 2];
        snprintf(outside, sizeof(outside), "%s/outside.dat", g_base);
        CHECK(raw && write_raw_file(outside, raw, raw_len) == 0, "neg: write valid save outside save_dir");
        CHECK(load_slot("../escape.dat", &got) == -2, "neg: traversal rejected");
        CHECK(load_slot("sub/dir.dat", &got) == -2, "neg: subdir rejected");
        CHECK(load_slot(outside, &got) == -2, "neg: absolute path outside save_dir rejected");
        CHECK(load_slot("ux0:data/pukey/../escape.dat", &got) == -2, "neg: prefixed traversal rejected");
        void *nb = NULL; size_t nlen = 0, nnr = 0; unsigned char nib[16];
        CHECK(pk_save_read("../escape", &nb, &nlen, 64) == -1, "neg: pk_save_read traversal");
        CHECK(pk_save_read("sub/a", &nb, &nlen, 64) == -1, "neg: pk_save_read subdir");
        CHECK(pk_save_read(outside, &nb, &nlen, 64) == -1, "neg: pk_save_read outside absolute");
        CHECK(pk_save_read_prefix("../escape", nib, sizeof(nib), &nnr) == -1, "neg: prefix traversal");
        CHECK(pk_save_read_prefix(outside, nib, sizeof(nib), &nnr) == -1, "neg: prefix outside absolute");
        CHECK(pk_save_read(NULL, &nb, &nlen, 64) == -1, "neg: read NULL");
        CHECK(pk_save_read_prefix(NULL, nib, sizeof(nib), &nnr) == -1, "neg: prefix NULL");
        CHECK(pk_save_read_prefix("save.dat", NULL, 0, &nnr) == 0 && nnr == 0, "prefix: cap=0 opened, 0 bytes");
        CHECK(pk_save_read_prefix("save.dat", nib, sizeof(nib), NULL) == -1, "neg: prefix out_nr NULL");

        char linkp[PATH_MAX * 2], target[PATH_MAX * 2];
        CHECK(abs_save(linkp, sizeof(linkp), "link.dat") == 0 &&
              abs_save(target, sizeof(target), "save.dat") == 0 &&
              symlink(target, linkp) == 0, "neg: symlink fixture");
        CHECK(load_slot("link.dat", &got) == -2, "neg: symlink rejected by load");
        CHECK(pk_save_read("link.dat", &nb, &nlen, 64) == -1, "neg: symlink rejected by read");
        CHECK(pk_save_read_prefix("link.dat", nib, sizeof(nib), &nnr) == -1, "neg: symlink rejected by prefix");
        unlink(linkp);

        char dirp[PATH_MAX * 2];
        CHECK(abs_save(dirp, sizeof(dirp), "dir.dat") == 0 && mkdir(dirp, 0700) == 0, "neg: dir fixture");
        CHECK(load_slot("dir.dat", &got) == -2, "neg: directory rejected by load");
        CHECK(pk_save_read("dir.dat", &nb, &nlen, 64) == -1, "neg: directory rejected by read");
        rmdir(dirp);
        free(raw);
    }

    /* 9. Settings read/write through save-dir, .tmp fallback, clamping, negatives. */
    {
        PkUserSettings u, u2;
        pk_settings_defaults(&u);
        CHECK(pk_settings_load(&u2, "ux0:data/pukey/settings.ini") == -1 &&
              u2.v[PK_SET_FOV] == 80 && u2.v[PK_SET_VOL_MASTER] == 100,
              "settings: missing -> -1 and defaults");
        u.v[PK_SET_FOV] = 110;
        u.v[PK_SET_TEXT_SPEED] = 3;
        u.v[PK_SET_VOL_MASTER] = 75;
        u.v[PK_SET_LANGUAGE] = 5;
        CHECK(pk_settings_save(&u, "ux0:data/pukey/settings.ini") == 0, "settings: save virtual path");
        CHECK(abs_save(pbuf, sizeof(pbuf), "settings.ini") == 0 && access(pbuf, F_OK) == 0,
              "settings: file in save_dir, not cwd");
        CHECK(android_saves_clear_dir() == 0 && android_saves_set_dir(g_save_dir) == 0, "settings: reinit");
        CHECK(pk_settings_load(&u2, "ux0:data/pukey/settings.ini") == 0 &&
              u2.v[PK_SET_FOV] == 110 && u2.v[PK_SET_TEXT_SPEED] == 3 &&
              u2.v[PK_SET_VOL_MASTER] == 75 && u2.v[PK_SET_LANGUAGE] == 5,
              "settings: reload after reinit, values match");
        /* CWD settings decoy must not interfere. */
        {
            const char *sdecoy = "SearchFieldOfView=70\n";
            unsigned char *cd = NULL; size_t cl = 0;
            CHECK(read_all("settings.ini", &cd, &cl) == 0 && cl == strlen(sdecoy) &&
                  memcmp(cd, sdecoy, strlen(sdecoy)) == 0, "settings: cwd decoy untouched");
            free(cd);
        }
        /* .tmp fallback */
        snprintf(pbuf, sizeof(pbuf), "%s/settings.ini", g_save_dir);
        snprintf(hold, sizeof(hold), "%s/settings.ini.tmp", g_save_dir);
        CHECK(rename(pbuf, hold) == 0, "settings: move main to .tmp");
        CHECK(pk_settings_load(&u2, "ux0:data/pukey/settings.ini") == 0 && u2.v[PK_SET_FOV] == 110 &&
              u2.v[PK_SET_TEXT_SPEED] == 3, "settings: loads .tmp fallback");
        /* clamping preserved */
        static const char clamp_ini[] = "[PukeyVita]\nSearchFieldOfView=999\nLookSensitivity=1\n";
        CHECK(pk_file_replace("clamp.ini", clamp_ini, strlen(clamp_ini), NULL) == 0, "settings: clamp fixture");
        CHECK(pk_settings_load(&u2, "clamp.ini") == 0 && u2.v[PK_SET_FOV] == 110 &&
              u2.v[PK_SET_LOOK_SENS] == 1, "settings: clamps preserved");
        CHECK(pk_settings_load(&u2, "../settings.ini") == -1, "settings: traversal rejected");
        CHECK(pk_settings_load(&u2, "sub/settings.ini") == -1, "settings: subdir rejected");
        CHECK(pk_settings_load(&u2, NULL) == -1, "settings: NULL rejected");
        char d[PATH_MAX * 2];
        CHECK(abs_save(d, sizeof(d), "setdir") == 0 && mkdir(d, 0700) == 0, "settings: dir fixture");
        CHECK(pk_settings_load(&u2, "setdir") == -1, "settings: directory rejected");
        rmdir(d);
    }

    /* 10. Trophies read/write through save-dir, .bak fallback, corrupt main, read-only. */
    {
        pk_trophy_enable(1);
        pk_trophy_open("ux0:data/pukey/trophies.dat");
        CHECK(pk_trophy_total() == 0, "trophies: missing file -> empty");
        CHECK(abs_save(pbuf, sizeof(pbuf), "trophies.dat") == 0 && access(pbuf, F_OK) != 0,
              "trophies: open does not create file");
        CHECK(pk_trophy_unlock(1) == 1 && pk_trophy_unlock(2) == 1 && pk_trophy_unlock(3) == 1,
              "trophies: unlock 1..3");
        CHECK(pk_trophy_store() == 0, "trophies: store #1");
        CHECK(access(pbuf, F_OK) == 0, "trophies: file in save_dir");
        CHECK(abs_save(pbuf, sizeof(pbuf), "trophies.dat.tmp") == 0 && access(pbuf, F_OK) != 0,
              "trophies: no residual .tmp");
        CHECK(android_saves_clear_dir() == 0 && android_saves_set_dir(g_save_dir) == 0, "trophies: reinit");
        pk_trophy_open("ux0:data/pukey/trophies.dat");
        CHECK(pk_trophy_total() == 3 && pk_trophy_has(1) && pk_trophy_has(2) && pk_trophy_has(3) &&
              pk_trophy_date(1) != 0, "trophies: reload after reinit");
        CHECK(pk_trophy_unlock(4) == 1 && pk_trophy_store() == 0, "trophies: store #2 (with .bak)");
        CHECK(abs_save(pbuf, sizeof(pbuf), "trophies.dat.bak") == 0 && access(pbuf, F_OK) == 0,
              "trophies: .bak created");
        CHECK(abs_save(pbuf, sizeof(pbuf), "trophies.dat") == 0 && unlink(pbuf) == 0, "trophies: hide primary");
        CHECK(snapshot(g_save_dir, &s1) == 0, "trophies: snapshot before fallback read");
        pk_trophy_open("ux0:data/pukey/trophies.dat");
        CHECK(pk_trophy_total() == 3 && pk_trophy_has(1) && pk_trophy_has(2) && pk_trophy_has(3) &&
              !pk_trophy_has(4), "trophies: .bak fallback loads previous 3");
        CHECK(snapshot(g_save_dir, &s2) == 0 && snap_equal(&s1, &s2), "trophies: fallback read modifies nothing");
        /* Corrupt primary must fall back to valid .bak; no auto delete/recover .ruim. */
        CHECK(pk_trophy_unlock(4) == 1 && pk_trophy_store() == 0, "trophies: store restores primary 4");
        CHECK(pk_file_replace("trophies.dat", "BAD", 3, NULL) == 0, "trophies: corrupt primary");
        CHECK(snapshot(g_save_dir, &s1) == 0, "trophies: snapshot before corrupt fallback");
        pk_trophy_open("ux0:data/pukey/trophies.dat");
        CHECK(pk_trophy_total() == 3 && pk_trophy_has(1) && !pk_trophy_has(4),
              "trophies: corrupt primary -> valid .bak (3)");
        CHECK(snapshot(g_save_dir, &s2) == 0 && snap_equal(&s1, &s2), "trophies: corrupt fallback modifies nothing");
    }

    /* Final: reads did not touch cwd decoys or save dir unexpectedly. */
    CHECK(access("save.dat", F_OK) == 0 && access("settings.ini", F_OK) == 0,
          "final: cwd decoys still exist");
    {
        unsigned char *cd = NULL; size_t cl = 0;
        CHECK(read_all("save.dat", &cd, &cl) == 0 && cl == 9 && memcmp(cd, "CWD-DECOY", 9) == 0,
              "final: cwd save decoy unchanged");
        free(cd);
    }

    CHECK(chdir("/tmp") == 0, "cleanup: leave temp tree");
    remove_tree(g_base);
    printf("SUMMARY: failures=%d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
