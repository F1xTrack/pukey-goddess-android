/* Host-only: exercise the real menu with a minimal widget tree and in-memory saves. */
#include "pk_settings.h"
#include "pk_check.h"
#include "android_saves.h"
#include "android_pk_compat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static PkWNode value, *child = &value, row, defaults;
static char label[64], saved[1024];
static const char *read_path = "settings.ini";
static int fps_lookups;

const char *pk_text_get(const PkText *text, const char *key)
{
    if (!strcmp(key, "SYS_05BTN_SET_083")) {
        fps_lookups++;
        return "V-Sync";
    }
    if (!strcmp(key, "SYS_05BTN_SET_081") || !strcmp(key, "SYS_05BTN_SET_082"))
        fps_lookups++;
    return text->lang; /* Deliberately wrong for either numeric option. */
}

int pk_widget_init(PkWidgetSys *ws, PkSchema *s, PkIoStore *ios, const PkText *t, const PkWHost *h) { return 0; }
int pk_widget_load(PkWidgetSys *ws, const char *path)
{
    row.nkids = 1;
    row.kids = &child;
    label[0] = 0;
    return 0;
}
PkWNode *pk_widget_find(PkWidgetSys *ws, const char *name)
{
    if (!strcmp(name, "DefaultButton")) return &defaults;
    return !strcmp(name, "Row_FrameRate") ? &row : NULL;
}
PkWNode *pk_widget_find_in(PkWNode *n, const char *name) { return n == child && !strcmp(name, "ValueText") ? &value : NULL; }
void pk_widget_set_text(PkWidgetSys *ws, PkWNode *n, const char *s)
{
    if (n == &value) snprintf(label, sizeof(label), "%s", s);
}
PkWNode *pk_widget_instantiate(PkWidgetSys *ws, const char *path) { return NULL; }
int pk_widget_add_child(PkWidgetSys *ws, PkWNode *p, PkWNode *k, int r, int c) { return -1; }
void pk_glyph_set(PkWidgetSys *ws, PkWNode *n, const char *glyph) {}
void pk_widget_layout(PkWidgetSys *ws, float w, float h) {}
void pk_widget_free(PkWidgetSys *ws) {}
void pk_confirm_close(PkConfirmDlg *d) {}
int pk_widget_hit(PkWidgetSys *ws, const char *name, float x, float y) { return 0; }
int pk_confirm_open(PkConfirmDlg *d, PkSchema *s, PkIoStore *ios, const PkText *t, const PkWHost *h,
                    const char *msg, const char *id) { return 0; }
int pk_confirm_input(PkConfirmDlg *d, float dt, int dir, int confirm, int cancel, int tap, float x, float y)
{
    return confirm ? PK_DLG_CONFIRM : PK_DLG_NONE;
}

int pk_android_file_replace(const char *path, const void *data, size_t len, const char *ext)
{
    if (len >= sizeof(saved)) return -1;
    memcpy(saved, data, len);
    saved[len] = 0;
    return 0;
}

int pk_save_read(const char *path, void **buf, size_t *len, size_t cap)
{
    if (!read_path || strcmp(path, read_path)) return -1;
    *len = strlen(saved);
    if (*len > cap || !(*buf = malloc(*len + 1))) return -1;
    memcpy(*buf, saved, *len);
    return 0;
}

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "FAIL %s: %s (ValueText='%s')\n", text.lang, #expr, label); return 1; \
} } while (0)

int main(void)
{
    const int fps[] = {30, 60, 120};
    const char *labels[] = {"30 FPS", "60 FPS", "120 FPS"};
    PkText text = {0};
    PkSettingsMenu menu;
    PkUserSettings user;
    pk_settings_defaults(&user);
    CHECK(user.v[PK_SET_FRAME_RATE] == 1 && pk_settings_target_fps() == 60);
    const char *bad_paths[] = {"settings.ini", NULL, ""};
    for (int i = 2; i >= 0; i--) {
        user.v[PK_SET_FRAME_RATE] = i;
        user.v[PK_SET_VOL_MASTER] = 45;
        CHECK(pk_settings_save(&user, "settings.ini") == 0);
        for (int j = 0; j < 3; j++) {
            read_path = "settings.ini.tmp";
            CHECK(pk_settings_load(&user, "settings.ini") == 0);
            CHECK(user.v[PK_SET_FRAME_RATE] == i && pk_settings_target_fps() == fps[i]);
            CHECK(user.v[PK_SET_VOL_MASTER] == 45);
            read_path = NULL;
            int rc = pk_settings_load(&user, bad_paths[j]);
            if (!j) printf("after %d missing rc=%d index=%d target=%d\n",
                           fps[i], rc, user.v[PK_SET_FRAME_RATE], pk_settings_target_fps());
            CHECK(rc == -1 && user.v[PK_SET_FRAME_RATE] == 1 && pk_settings_target_fps() == 60);
        }
    }
    read_path = "settings.ini";
    snprintf(saved, sizeof(saved), "FrameLimit=2\nVolumeMaster=35\n");
    CHECK(pk_settings_load(&user, read_path) == 0 && pk_settings_target_fps() == 120);
    CHECK(user.v[PK_SET_VOL_MASTER] == 35);
    pk_settings_defaults(&user);
    CHECK(pk_settings_target_fps() == 120); /* Building defaults must not change the live target. */
    snprintf(saved, sizeof(saved), "VolumeMaster=40\n");
    CHECK(pk_settings_load(&user, read_path) == 0 && user.v[PK_SET_VOL_MASTER] == 40);
    CHECK(user.v[PK_SET_FRAME_RATE] == 1 && pk_settings_target_fps() == 60);
    saved[0] = 0;
    CHECK(pk_settings_load(&user, read_path) == 0 && user.v[PK_SET_VOL_MASTER] == 100);
    CHECK(user.v[PK_SET_FRAME_RATE] == 1 && pk_settings_target_fps() == 60);
    for (int lang = 0; lang < PK_LANG_COUNT; lang++) {
        snprintf(text.lang, sizeof(text.lang), "%s", pk_settings_culture(lang));
        pk_settings_defaults(&user);
        user.v[PK_SET_LANGUAGE] = lang;
        CHECK(pk_settings_menu_open(&menu, NULL, NULL, &text, NULL, &user, 0) == 0);
        for (int i = 2; i >= 0; i--) {
            pk_settings_menu_input(&menu, 0, i == 2 ? 4 : 3, 0, 0, 0, 0, 0, 0);
            CHECK(!strcmp(label, labels[i]));
            pk_settings_menu_input(&menu, 0, 0, 0, 0, 1, 0, 0, 0);
            CHECK(pk_settings_menu_input(&menu, 0, 0, 0, 1, 0, 0, 0, 0) == PK_SETMENU_CLOSED);
            CHECK(pk_settings_save(&menu.cur, "settings.ini") == 0);
            CHECK(pk_settings_target_fps() == fps[i]);
            pk_settings_menu_close(&menu);
            char line[32];
            snprintf(line, sizeof(line), "FrameLimit=%d\n", i);
            CHECK(strstr(saved, line));
            CHECK(pk_settings_load(&user, "settings.ini") == 0);
            CHECK(user.v[PK_SET_LANGUAGE] == lang && user.v[PK_SET_FRAME_RATE] == i);
            CHECK(pk_settings_target_fps() == fps[i]);
            CHECK(pk_settings_menu_open(&menu, NULL, NULL, &text, NULL, &user, 0) == 0);
            CHECK(!strcmp(label, labels[i]));
            if (!lang) printf("FrameLimit=%d -> %s (target=%d)\n", i, label, pk_settings_target_fps());
        }
        pk_settings_menu_input(&menu, 0, 1, 0, 1, 0, 0, 0, 0);
        CHECK(!strcmp(label, labels[1]));
        pk_settings_menu_close(&menu);
    }
    CHECK(fps_lookups == 0);
    printf("cultures=%d roundtrips=%d FPS-key lookups=%d\n", PK_LANG_COUNT, 3 * PK_LANG_COUNT, fps_lookups);
    return 0;
}
