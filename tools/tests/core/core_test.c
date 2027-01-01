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

#include "android_files.h"
#include "android_saves.h"
#include "pk_file.h"
#include "pk_pak.h"
#include "pk_iostore.h"
#include "pk_install.h"
#include "pk_bmfont.h"
#include "pk_convpath.h"
#include "pk_save.h"
#include "pk_settings.h"
#include "pk_trophy.h"
#include "pk_lz4.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); ++failures; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

static int make_temp(const void *data, size_t size) {
    char template_name[] = "coretest-XXXXXX";
    int fd = mkstemp(template_name);
    if (fd < 0) {
        return -1;
    }
    unlink(template_name);
    if (size != 0 && write(fd, data, size) != (ssize_t)size) {
        close(fd);
        return -1;
    }
    return fd;
}

int main(void) {
    const unsigned char short_data[16] = { 0 };
    const unsigned char truncated_data[100] = { 0 };
    int fds[7];
    const char *paths[7] = {
        "core/empty.pak", "core/bad.pak", "core/short.pak",
        "core/empty.utoc", "core/bad.utoc", "core/short.utoc",
        "core/empty.ucas"
    };
    PkPak pak;
    PkIoStore ios;
    PkInstall install;
    char conv_out[128];
    char temp_dir[] = "coretestdir-XXXXXX";
    char *dir;

    fds[0] = make_temp(NULL, 0);
    fds[1] = make_temp(short_data, sizeof(short_data));
    fds[2] = make_temp(truncated_data, sizeof(truncated_data));
    fds[3] = make_temp(NULL, 0);
    fds[4] = make_temp(short_data, sizeof(short_data));
    fds[5] = make_temp(truncated_data, sizeof(truncated_data));
    fds[6] = make_temp(NULL, 0);

    CHECK(fds[0] >= 0 && fds[1] >= 0 && fds[2] >= 0, "setup: pak temp files");
    CHECK(fds[3] >= 0 && fds[4] >= 0 && fds[5] >= 0 && fds[6] >= 0,
          "setup: iostore temp files");
    if (fds[0] < 0 || fds[1] < 0 || fds[2] < 0 || fds[3] < 0 ||
        fds[4] < 0 || fds[5] < 0 || fds[6] < 0) {
        return 1;
    }

    CHECK(android_files_mount((const char *const *)paths, fds, 7) == 0,
          "mount: synthetic core files");
    for (int i = 0; i < 7; ++i) {
        close(fds[i]);
    }

    memset(&pak, 0, sizeof(pak));
    CHECK(pk_pak_open(&pak, "core/empty.pak") == -1,
          "pk_pak_open: empty file rejected");
    pk_pak_close(&pak);

    memset(&pak, 0, sizeof(pak));
    CHECK(pk_pak_open(&pak, "core/bad.pak") == -1,
          "pk_pak_open: invalid buffer rejected");
    pk_pak_close(&pak);

    memset(&pak, 0, sizeof(pak));
    CHECK(pk_pak_open(&pak, "core/short.pak") == -1,
          "pk_pak_open: truncated file rejected");
    pk_pak_close(&pak);

    memset(&ios, 0, sizeof(ios));
    CHECK(pk_ios_open(&ios, "core/empty.utoc") == -1,
          "pk_ios_open: empty file rejected");
    pk_ios_close(&ios);

    memset(&ios, 0, sizeof(ios));
    CHECK(pk_ios_open(&ios, "core/bad.utoc") == -1,
          "pk_ios_open: invalid buffer rejected");
    pk_ios_close(&ios);

    memset(&ios, 0, sizeof(ios));
    CHECK(pk_ios_open(&ios, "core/short.utoc") == -1,
          "pk_ios_open: truncated file rejected");
    pk_ios_close(&ios);

    memset(&pak, 0, sizeof(pak));
    pk_pak_close(&pak);
    memset(&ios, 0, sizeof(ios));
    pk_ios_close(&ios);
    CHECK(1, "close: zeroed structs safe");

    pk_conv_tex_rel("Foo/Bar/Baz.uasset", conv_out, sizeof(conv_out));
    CHECK(strcmp(conv_out, "Foo/Bar/Baz.pktx") == 0,
          "pk_conv_tex_rel: simple path");

    pk_conv_tex_rel("a/b/c/d/e/f/g.uasset", conv_out, sizeof(conv_out));
    CHECK(strcmp(conv_out, "a/b/c/d/e/f+g.pktx") == 0,
          "pk_conv_tex_rel: slash limit");

    dir = mkdtemp(temp_dir);
    CHECK(dir != NULL, "setup: install temp dir");
    if (dir != NULL) {
        pk_install_check(&install, dir, NULL);
        /* 5 k_paks + 5 k_conv (sem texlz.bin); SHACC so entra no Vita ou em fake */
        CHECK(install.n == 10, "pk_install_check: missing entries counted");
        CHECK(install.hard == 1, "pk_install_check: install marked hard");
        CHECK(install.groups == (PK_INST_PAKS | PK_INST_CONV),
              "pk_install_check: groups");
        rmdir(dir);
    }

    {
        uint32_t fb[64 * 32];
        memset(fb, 0, sizeof(fb));
        CHECK(pk_bmfont_draw(fb, 64, 64, 32, 0, 0, 1, 0xFFFFFFFFu, "A") > 0,
              "pk_bmfont_draw: draws glyph");
        int nonzero = 0;
        for (size_t i = 0; i < sizeof(fb) / sizeof(fb[0]); ++i) {
            nonzero += fb[i] != 0;
        }
        CHECK(nonzero > 0 && nonzero < (int)(sizeof(fb) / sizeof(fb[0])),
              "pk_bmfont_draw: bounded pixel output");
    }

    /* ---- pk_save / pk_settings / adapter / pk_trophy / pk_lz4 ---- */
    {
        char savedir_tmpl[] = "coresave-XXXXXX";
        char abs_dir[PATH_MAX];
        char save_abs[PATH_MAX + 64];
        char *savedir = mkdtemp(savedir_tmpl);

        CHECK(savedir != NULL, "setup: save temp dir");
        if (savedir != NULL) {
            CHECK(chdir(savedir) == 0 && getcwd(abs_dir, sizeof(abs_dir)) != NULL,
                  "setup: chdir save dir");
            CHECK(android_saves_set_dir(abs_dir) == 0,
                  "android_saves_set_dir: temp dir");

            {
                PkSave s1, s2, s3, nr;
                void *bak = NULL;
                size_t bak_len = 0;

                pk_save_default(&s1);
                CHECK(s1.magic == PK_SAVE_MAGIC && s1.version == PK_SAVE_VERSION,
                      "pk_save_default: magic/version");
                s1.coins = 321;
                s1.total_xp = 777;
                CHECK(pk_save_write(&s1, "save.dat") == 0,
                      "pk_save_write: first write");
                CHECK(access("save.dat", F_OK) == 0,
                      "pk_save_write: file present");
                s1.coins = 654;
                CHECK(pk_save_write(&s1, "save.dat") == 0,
                      "pk_save_write: overwrite with backup");
                CHECK(access("save.dat.bak", F_OK) == 0,
                      "pk_save_write: .bak created");
                CHECK(access("save.dat.tmp", F_OK) != 0,
                      "pk_save_write: no residual .tmp");

                CHECK(pk_save_read("save.dat.bak", &bak, &bak_len, 65536) == 0 &&
                      bak_len == sizeof(PkSave),
                      "adapter: backup readable");
                if (bak != NULL && bak_len == sizeof(PkSave)) {
                    PkSave b;
                    memcpy(&b, bak, sizeof(b));
                    CHECK(b.coins == 321,
                          "adapter: backup holds previous save");
                }
                free(bak);

                memset(&s2, 0, sizeof(s2));
                CHECK(pk_save_load(&s2, "save.dat") == 0,
                      "pk_save_load: relative path");
                CHECK(s2.coins == 654 && s2.total_xp == 777,
                      "pk_save_load: values");
                CHECK(pk_save_source() == 0, "pk_save_source: main file");

                snprintf(save_abs, sizeof(save_abs), "%s/save.dat", abs_dir);
                memset(&s3, 0, sizeof(s3));
                CHECK(pk_save_load(&s3, save_abs) == 0 && s3.coins == 654,
                      "pk_save_load: absolute path");

                pk_save_delete("save.dat");
                CHECK(access("save.dat", F_OK) != 0 &&
                      access("save.dat.bak", F_OK) != 0,
                      "pk_save_delete: removes copies");

                pk_save_default(&nr);
                nr.total_xp = 42;
                nr.endings_mask = 0x2u;
                nr.coins = 999;
                pk_save_new_run(&nr, 1);
                CHECK(nr.total_xp == 42 && nr.difficulty == 1 &&
                      nr.coins == 100 && (nr.endings_mask & 0x2u) != 0,
                      "pk_save_new_run: keeps persistent fields");
            }

            {
                PkUserSettings u, u2;
                static const char clamp_ini[] =
                    "[PukeyVita]\nSearchFieldOfView=999\nLookSensitivity=1\n";

                pk_settings_defaults(&u);
                CHECK(u.v[PK_SET_FOV] == 80 &&
                      u.v[PK_SET_VOL_MASTER] == 100,
                      "pk_settings_defaults: values");
                u.v[PK_SET_FOV] = 110;
                u.v[PK_SET_TEXT_SPEED] = 3;
                CHECK(pk_settings_save(&u, "settings.ini") == 0,
                      "pk_settings_save");
                CHECK(access("settings.ini", F_OK) == 0,
                      "pk_settings_save: file present");
                pk_settings_defaults(&u2);
                CHECK(pk_settings_load(&u2, "settings.ini") == 0,
                      "pk_settings_load");
                CHECK(u2.v[PK_SET_FOV] == 110 &&
                      u2.v[PK_SET_TEXT_SPEED] == 3,
                      "pk_settings_load: values");
                CHECK(strcmp(pk_settings_culture(PK_LANG_DEFAULT), "en") == 0,
                      "pk_settings_culture: default");

                CHECK(pk_file_replace("clamp.ini", clamp_ini,
                                      strlen(clamp_ini), NULL) == 0,
                      "adapter: write settings fixture");
                pk_settings_defaults(&u2);
                CHECK(pk_settings_load(&u2, "clamp.ini") == 0 &&
                      u2.v[PK_SET_FOV] == 110 &&
                      u2.v[PK_SET_LOOK_SENS] == 1,
                      "pk_settings_load: clamps values");
            }

            {
                void *cb = NULL;
                size_t cbl = 0;

                CHECK(pk_file_replace("compat.bin", "first", 5, ".bak") == 0,
                      "adapter: write keep_ext without old");
                CHECK(access("compat.bin.bak", F_OK) != 0,
                      "adapter: no backup when target absent");
                CHECK(pk_file_replace("compat.bin", "second", 6, ".bak") == 0,
                      "adapter: overwrite keep_ext");
                CHECK(pk_save_read("compat.bin.bak", &cb, &cbl, 64) == 0 &&
                      cbl == 5 && cb != NULL &&
                      memcmp(cb, "first", 5) == 0,
                      "adapter: backup content");
                free(cb);
                CHECK(pk_file_replace("../escape.dat", "x", 1, NULL) != 0,
                      "adapter: traversal rejected");
                CHECK(pk_file_replace("sub/dir.dat", "x", 1, NULL) != 0,
                      "adapter: subdir rejected");
            }

            {
                PkSave tsv;
                void *tf = NULL;
                size_t tfl = 0;

                pk_save_default(&tsv);
                pk_trophy_enable(1);
                pk_trophy_open("trophies.dat");
                CHECK(pk_trophy_total() == 0, "pk_trophy_open: empty start");

                tsv.fam_won_once = 1;
                tsv.endings_mask = 1u << 1;
                CHECK(pk_trophy_from_save(&tsv) == 2,
                      "pk_trophy_from_save: unlocks");
                CHECK(pk_trophy_has(2) && pk_trophy_has(5),
                      "pk_trophy_has: imported ids");
                CHECK(pk_trophy_unlock(1) == 1, "pk_trophy_unlock: new");
                CHECK(pk_trophy_unlock(1) == 0,
                      "pk_trophy_unlock: repeat ignored");
                CHECK(pk_trophy_total() == 3, "pk_trophy_total: count");
                CHECK(pk_trophy_date(1) != 0 && pk_trophy_date(1) != 1,
                      "pk_trophy_date: POSIX date");
                CHECK(pk_trophy_notice_pop() == 1,
                      "pk_trophy_notice_pop: unlock notice");
                CHECK(pk_trophy_notice_pop() == 0,
                      "pk_trophy_notice_pop: empty");

                CHECK(pk_trophy_store() == 0, "pk_trophy_store");
                CHECK(access("trophies.dat", F_OK) == 0,
                      "pk_trophy_store: file present");
                CHECK(access("trophies.dat.tmp", F_OK) != 0,
                      "pk_trophy_store: no residual .tmp");

                CHECK(pk_save_read("trophies.dat", &tf, &tfl, 65536) == 0 &&
                      tf != NULL && tfl > 0,
                      "pk_trophy_store: readable");
                if (tf != NULL && tfl > 0) {
                    int tfd = make_temp(tf, tfl);
                    const char *tpaths[1] = { "trophies.dat" };
                    int tfds[1] = { tfd };

                    CHECK(tfd >= 0 &&
                          android_files_mount(tpaths, tfds, 1) == 0,
                          "mount: trophies.dat");
                    if (tfd >= 0) {
                        close(tfd);
                    }
                    pk_trophy_open("trophies.dat");
                    CHECK(pk_trophy_total() == 3 && pk_trophy_has(1) &&
                          pk_trophy_date(1) != 0,
                          "pk_trophy_open: reload from mount");
                    android_files_unmount();
                }
                free(tf);
            }

            {
                uint8_t src[64], enc[256], dec[64];
                uint8_t bad[1] = { 0xF0 };

                for (int i = 0; i < 64; ++i) {
                    src[i] = (uint8_t)(i % 7);
                }
                size_t en = pk_lz4_encode(src, sizeof(src), enc, sizeof(enc));
                CHECK(en > 0 && en <= sizeof(enc), "pk_lz4_encode");
                CHECK(pk_lz4_decode(enc, en, dec, sizeof(dec)) == 0 &&
                      memcmp(src, dec, sizeof(src)) == 0,
                      "pk_lz4_decode: roundtrip");
                CHECK(pk_lz4_decode(bad, sizeof(bad), dec, sizeof(dec)) < 0,
                      "pk_lz4_decode: truncated rejected");
            }

            (void)unlink("settings.ini");
            (void)unlink("clamp.ini");
            (void)unlink("compat.bin");
            (void)unlink("compat.bin.bak");
            (void)unlink("trophies.dat");
            android_saves_clear_dir();
            CHECK(chdir("..") == 0, "setup: return to parent dir");
            (void)rmdir(savedir);
        }
    }

    android_files_unmount();

    printf("SUMMARY: failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
