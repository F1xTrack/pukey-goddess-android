#define _POSIX_C_SOURCE 200809L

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
#include "pk_file.h"
#include "android_saves.h"
#include "android_pk_compat.h"
#include "pk_saver.h"
#include "pk_log.h"

static int g_failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); ++g_failures; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

static char g_save_dir[PATH_MAX * 2];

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

static int make_save_dir(void) {
    const char *env = getenv("SAVEFLOW_DIR");
    char cwd[PATH_MAX * 2];
    if (getcwd(cwd, sizeof(cwd)) == NULL) return -1;
    if (env && env[0]) {
        snprintf(g_save_dir, sizeof(g_save_dir), "%s", env);
    } else {
        snprintf(g_save_dir, sizeof(g_save_dir), "%s/build/host-saveflow/data", cwd);
    }
    /* ensure parents */
    char tmp[PATH_MAX * 2];
    snprintf(tmp, sizeof(tmp), "%s", g_save_dir);
    /* create build/host-saveflow if relative default */
    if (!env || !env[0]) {
        char b[PATH_MAX * 2];
        snprintf(b, sizeof(b), "%s/build", cwd);
        mkdir(b, 0777);
        snprintf(b, sizeof(b), "%s/build/host-saveflow", cwd);
        mkdir(b, 0777);
    }
    remove_tree(g_save_dir);
    if (mkdir(g_save_dir, 0777) != 0 && errno != EEXIST) return -1;
    return 0;
}

static int abs_path(char *out, size_t cap, const char *name) {
    if (snprintf(out, cap, "%s/%s", g_save_dir, name) >= (int)cap) return -1;
    return 0;
}

static int saves_equal_fields(const PkSave *a, const PkSave *b) {
    if (a->magic != b->magic) return 0;
    if (a->version != b->version) return 0;
    if (a->total_xp != b->total_xp) return 0;
    if (a->coins != b->coins) return 0;
    if (a->difficulty != b->difficulty) return 0;
    if (a->game_level != b->game_level) return 0;
    if (a->cleared_round != b->cleared_round) return 0;
    if (a->fam_won_once != b->fam_won_once) return 0;
    if (a->endings_mask != b->endings_mask) return 0;
    if (a->nhand != b->nhand) return 0;
    for (int i = 0; i < PK_SAVE_MAX_HAND; i++) if (a->hand_ids[i] != b->hand_ids[i]) return 0;
    for (int i = 0; i < PK_SAVE_MAX_SEEN; i++) if (a->skill_seen[i] != b->skill_seen[i]) return 0;
    if (a->lp1 != b->lp1) return 0;
    if (a->level_wins != b->level_wins) return 0;
    if (a->level_approved != b->level_approved) return 0;
    if (a->keys_owned != b->keys_owned) return 0;
    if (a->keys_ever != b->keys_ever) return 0;
    if (a->nunlocked != b->nunlocked) return 0;
    if (a->tips_mask != b->tips_mask) return 0;
    if (a->paintings_mask != b->paintings_mask) return 0;
    if (a->bar_pending != b->bar_pending) return 0;
    if (a->bar_used != b->bar_used) return 0;
    if (a->fam_in_room != b->fam_in_room) return 0;
    if (a->tips_seen != b->tips_seen) return 0;
    if (a->morning_talk != b->morning_talk) return 0;
    if (a->one_night != b->one_night) return 0;
    if (a->endings_run != b->endings_run) return 0;
    if (a->srch_on != b->srch_on) return 0;
    if (a->srch_win != b->srch_win) return 0;
    if (a->srch_left != b->srch_left) return 0;
    if (a->srch_fam_alc != b->srch_fam_alc) return 0;
    if (a->srch_docs != b->srch_docs) return 0;
    if (a->srch_nrab != b->srch_nrab) return 0;
    if (a->alc_bonus != b->alc_bonus) return 0;
    return 1;
}

int main(void) {
    pk_log_init();

    if (make_save_dir() != 0) {
        printf("FAIL: cannot create save dir %s\n", g_save_dir);
        return 1;
    }
    CHECK(android_saves_set_dir(g_save_dir) == 0, "android_saves_set_dir: valid host dir");
    CHECK(chdir(g_save_dir) == 0, "setup: chdir save dir");

    /* ---- 1. New profile defaults ---- */
    PkSave sv;
    pk_save_default(&sv);
    CHECK(sv.magic == PK_SAVE_MAGIC, "new profile: magic");
    CHECK(sv.version == PK_SAVE_VERSION, "new profile: version");
    CHECK(sv.coins == 100, "new profile: coins default 100");
    CHECK(sv.game_level == 1, "new profile: game_level 1");
    CHECK(sv.total_xp == 0, "new profile: total_xp 0");
    CHECK(sv.cleared_round == 0, "new profile: cleared_round 0");
    CHECK(sv.difficulty == 0, "new profile: difficulty 0");
    CHECK(sv.nhand == 0, "new profile: nhand 0");

    /* ---- 2. Populate and save ---- */
    PkSave a = sv;
    a.total_xp = 4242;
    a.coins = 77;
    a.difficulty = 1;
    a.game_level = 5;
    a.cleared_round = 4;
    a.fam_won_once = 1;
    a.endings_mask = 0x2A;
    a.nhand = 2;
    a.hand_ids[0] = 11;
    a.hand_ids[1] = 22;
    a.skill_seen[1] = 3;
    a.lp1 = 9;
    a.level_wins = 4;
    a.level_approved = 1;
    a.keys_owned = 0x5;
    a.keys_ever = 0x7;
    a.nunlocked = 2;
    a.unlocked_ids[0] = 1;
    a.unlocked_ids[1] = 2;
    a.tips_mask = 0x123;
    a.paintings_mask = 0x7;
    a.bar_pending = 1;
    a.bar_used = 0;
    a.fam_in_room = 1;
    a.tips_seen = 0x456;
    a.morning_talk = 1;
    a.one_night = 2;
    a.endings_run = 0x3;
    a.srch_on = 1;
    a.srch_win = 1;
    a.srch_left = 3;
    a.srch_fam_alc = 1;
    a.srch_docs = 1;
    a.srch_nrab = 1;
    a.srch_rab_spot[0] = 4;
    a.srch_rab_memo[0] = 5;
    a.srch_rab_found[0] = 1;
    a.srch_soul[0] = 0xABCDEF;
    a.alc_bonus = 3;
    a.reserved[0] = 99;

    CHECK(pk_save_write(&a, "save.dat") == 0, "save: write new profile returns 0");

    /* ---- 3. Reload and verify fields (simulates new process) ---- */
    PkSave b;
    memset(&b, 0, sizeof(b));
    int lr = pk_save_load(&b, "save.dat");
    CHECK(lr == 0, "reload: pk_save_load returns 0");
    CHECK(pk_save_source() == 0, "reload: source is primary (0)");
    CHECK(saves_equal_fields(&a, &b), "reload: all fields match");
    /* Continue availability condition: save_load == 0 */
    CHECK(lr == 0, "Continue: available when slot loads (g_has_save condition)");

    /* ---- 4. Missing slot ---- */
    PkSave m;
    memset(&m, 0, sizeof(m));
    int mr = pk_save_load(&m, "missing.dat");
    CHECK(mr == -2, "missing slot: returns -2 (not exists)");
    CHECK(m.magic == PK_SAVE_MAGIC && m.coins == 100 && m.game_level == 1,
          "missing slot: sv filled with defaults");
    CHECK(mr != 0, "Continue: unavailable for missing slot");

    /* ---- 5. Truncated slot ---- */
    CHECK(pk_file_replace("truncated.dat", "ABCD", 4, NULL) == 0, "truncated: create 4-byte file");
    PkSave t;
    memset(&t, 0, sizeof(t));
    int tr = pk_save_load(&t, "truncated.dat");
    CHECK(tr == -3, "truncated slot: returns -3");
    CHECK(t.magic == PK_SAVE_MAGIC && t.coins == 100, "truncated slot: defaults");

    /* ---- 6. Unsupported version (version too high) ---- */
    PkSave badv = a;
    badv.version = PK_SAVE_VERSION + 1;
    CHECK(pk_file_replace("badver.dat", &badv, sizeof(badv), NULL) == 0, "badver: write raw");
    PkSave bv;
    memset(&bv, 0, sizeof(bv));
    CHECK(pk_save_load(&bv, "badver.dat") == -4, "unsupported version: returns -4");

    /* ---- 7. Bad magic ---- */
    PkSave badm = a;
    badm.magic = 0;
    CHECK(pk_file_replace("badmagic.dat", &badm, sizeof(badm), NULL) == 0, "badmagic: write raw");
    PkSave bm;
    memset(&bm, 0, sizeof(bm));
    CHECK(pk_save_load(&bm, "badmagic.dat") == -4, "bad magic: returns -4");

    /* ---- 8. Checksum mismatch ---- */
    CHECK(pk_save_write(&a, "checksum.dat") == 0, "checksum: write valid");
    void *cbuf = NULL;
    size_t csize = 0;
    CHECK(pk_save_read("checksum.dat", &cbuf, &csize, 1 << 20) == 0, "checksum: read back");
    if (cbuf && csize > 16) {
        ((unsigned char *)cbuf)[10] ^= 0xFF; /* corrupt body byte */
        CHECK(pk_file_replace("checksum.dat", cbuf, csize, NULL) == 0, "checksum: write corrupted");
    }
    PkSave cv;
    memset(&cv, 0, sizeof(cv));
    CHECK(pk_save_load(&cv, "checksum.dat") == -5, "checksum mismatch: returns -5");
    free(cbuf);
    cbuf = NULL;

    /* ---- 9. .tmp fallback ---- */
    PkSave tmpsv = a;
    tmpsv.total_xp = 7777;
    CHECK(pk_save_write(&tmpsv, "fallback_tmp.dat.tmp") == 0, "tmpfallback: write .tmp file");
    PkSave ft;
    memset(&ft, 0, sizeof(ft));
    int fr = pk_save_load(&ft, "fallback_tmp.dat");
    CHECK(fr == 0 && ft.total_xp == 7777 && pk_save_source() == 1,
          "tmp fallback: loads from .tmp (source=1)");

    /* ---- 10. .bak fallback ---- */
    PkSave baksv = a;
    baksv.total_xp = 8888;
    CHECK(pk_save_write(&baksv, "fallback_bak.dat.bak") == 0, "bakfallback: write .bak file");
    PkSave fb;
    memset(&fb, 0, sizeof(fb));
    int br = pk_save_load(&fb, "fallback_bak.dat");
    CHECK(br == 0 && fb.total_xp == 8888 && pk_save_source() == 2,
          "bak fallback: loads from .bak (source=2)");

    /* ---- 11. Repeated write + .bak retains previous ---- */
    PkSave first = a;
    first.total_xp = 1001;
    CHECK(pk_save_write(&first, "repeat.dat") == 0, "repeat: first write");
    PkSave second = a;
    second.total_xp = 2002;
    CHECK(pk_save_write(&second, "repeat.dat") == 0, "repeat: second write");
    PkSave rl;
    memset(&rl, 0, sizeof(rl));
    int rr = pk_save_load(&rl, "repeat.dat");
    CHECK(rr == 0 && rl.total_xp == 2002, "repeat: latest data wins");
    /* remove main only, recover previous from .bak */
    char rpath[PATH_MAX * 2];
    abs_path(rpath, sizeof(rpath), "repeat.dat");
    remove(rpath);
    PkSave ro;
    memset(&ro, 0, sizeof(ro));
    int rro = pk_save_load(&ro, "repeat.dat");
    CHECK(rro == 0 && ro.total_xp == 1001 && pk_save_source() == 2,
          "repeat: previous version recoverable from .bak");

    /* ---- 12. pk_save_delete removes slot + copies ---- */
    CHECK(pk_save_write(&a, "delete.dat") == 0, "delete: write");
    pk_save_delete("delete.dat");
    PkSave dx;
    memset(&dx, 0, sizeof(dx));
    CHECK(pk_save_load(&dx, "delete.dat") == -2, "delete: slot gone");

    /* ---- 13. pk_save_new_run keeps persistent fields ---- */
    PkSave base = sv;
    base.total_xp = 1234;
    base.endings_mask = 0x55;
    base.tips_mask = 0xAA;
    base.tips_seen = 0xBB;
    base.paintings_mask = 0x7;
    base.one_night = 2;
    base.skill_seen[2] = 4;
    base.reserved[0] = 9;
    base.coins = 50;
    base.game_level = 4;
    base.cleared_round = 3;
    base.nhand = 2;
    base.hand_ids[0] = 7;
    PkSave run = base;
    pk_save_new_run(&run, 1);
    CHECK(run.total_xp == 1234, "new_run: total_xp kept");
    CHECK(run.endings_mask == base.endings_mask, "new_run: endings_mask kept");
    CHECK(run.tips_mask == base.tips_mask, "new_run: tips_mask kept");
    CHECK(run.tips_seen == base.tips_seen, "new_run: tips_seen kept");
    CHECK(run.paintings_mask == base.paintings_mask, "new_run: paintings_mask kept");
    CHECK(run.one_night == base.one_night, "new_run: one_night kept");
    CHECK(run.skill_seen[2] == 4, "new_run: skill_seen kept");
    CHECK(run.reserved[0] == base.reserved[0], "new_run: reserved kept");
    CHECK(run.difficulty == 1, "new_run: difficulty set");
    CHECK(run.coins == 100, "new_run: coins reset to 100");
    CHECK(run.game_level == 1, "new_run: game_level reset to 1");
    CHECK(run.cleared_round == 0, "new_run: cleared_round reset");
    CHECK(run.nhand == 0, "new_run: hand reset");

    /* ---- 14. Async saver chain (pk_saver) ---- */
    PkSave asv = sv;
    asv.total_xp = 31415;
    pk_saver_write(&asv, "async.dat");
    pk_saver_wait();
    CHECK(pk_saver_error() == 0, "async: no saver error");
    PkSave al;
    memset(&al, 0, sizeof(al));
    CHECK(pk_save_load(&al, "async.dat") == 0 && al.total_xp == 31415,
          "async: data persisted");
    CHECK(pk_saver_done() >= 1, "async: done counter incremented");

    /* repeated async writes */
    for (int i = 0; i < 3; i++) {
        PkSave v = sv;
        v.total_xp = 1000 + i;
        pk_saver_write(&v, "async2.dat");
        pk_saver_wait();
    }
    PkSave al2;
    memset(&al2, 0, sizeof(al2));
    CHECK(pk_save_load(&al2, "async2.dat") == 0 && al2.total_xp == 1002,
          "async: last of repeated writes wins");

    /* ---- 15. Platform backend basic (host) ---- */
    CHECK(android_saves_set_dir(g_save_dir) == 0, "platform: set_dir valid");
    CHECK(pk_file_replace("../escape", "x", 1, NULL) == -1, "platform: traversal rejected");
    CHECK(pk_file_replace("sub/a", "x", 1, NULL) == -1, "platform: subdir rejected");

    /* ---- cleanup ---- */
    remove_tree(g_save_dir);

    printf("SUMMARY: failures=%d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
