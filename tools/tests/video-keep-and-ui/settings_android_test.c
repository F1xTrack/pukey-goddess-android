/* Host test for engine/core/pk_settings.c compiled with -D__ANDROID__ (same trick as
 * tools/tests/save-android-readback):
 *  - the Vita resolutions (960x544 / 720x408) must not come back on Android
 *    (pk_settings_defaults() gives Resolution = 0, pk_settings_load() ignores old values);
 *  - Frame Rate has 3 options on Android (0 = 30, 1 = 60 default, 2 = 120), saved as
 *    FrameLimit and exposed via pk_settings_target_fps();
 *  - Cursor row (PK_SET_CURSOR) is hidden on Android and forced to its default (0).
 * The menu hiding of Row_Resolution/Row_KeyboardLayout is checked separately by
 * build-test.ps1 (source invariants + NDK compile). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pk_settings.h"

static int g_fail;
#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); g_fail++; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

static const char *g_file;
static char g_saved[1024];
static size_t g_saved_len;

/* stubs for the save layer (android_saves.c is not linked here) */
int pk_save_read(const char *rel_name, void **out_buf, size_t *out_size, size_t max_bytes) {
    size_t n;
    char *b;
    (void)rel_name;
    if (!g_file) return -1;
    n = strlen(g_file);
    if (n > max_bytes) n = max_bytes;
    b = (char *)malloc(n + 1);
    if (!b) return -1;
    memcpy(b, g_file, n);
    b[n] = 0;
    *out_buf = b;
    *out_size = n;
    return 0;
}

int pk_android_file_replace(const char *path, const void *data, size_t len, const char *keep_ext) {
    (void)path; (void)keep_ext;
    if (len >= sizeof(g_saved)) return -3;
    memcpy(g_saved, data, len);
    g_saved[len] = 0;
    g_saved_len = len;
    return 0;
}

int main(void) {
    PkUserSettings u, d;

    pk_settings_defaults(&u);
    CHECK(pk_settings_target_fps() == 60, "defaults: pk_settings_target_fps() == 60");
    CHECK(u.v[PK_SET_RESOLUTION] == 0, "android defaults: Resolution = 0 (cena nativa 1080p)");
    CHECK(u.v[PK_SET_FRAME_RATE] == 1 && u.v[PK_SET_VOL_MASTER] == 100 &&
          u.v[PK_SET_FOV] == 80 && u.v[PK_SET_MOVE_SPEED] == 100, "android defaults: FrameRate = 1 (60 FPS), demais iguais ao Vita");
    CHECK(u.v[PK_SET_CURSOR] == 0, "android defaults: Cursor = 0");

    g_file = "[PukeyVita]\nResolution=1\nFrameLimit=0\nVolumeMaster=50\nLookSensitivity=7\nCursor=1\n";
    CHECK(pk_settings_load(&u, "settings.ini") == 0, "android load: le o arquivo");
    CHECK(u.v[PK_SET_RESOLUTION] == 0, "android load: Resolution=1 antigo (720x408/960x544) ignorado");
    CHECK(u.v[PK_SET_FRAME_RATE] == 0, "android load: FrameLimit=0 aplicado (30 FPS)");
    CHECK(pk_settings_target_fps() == 30, "android load: FrameLimit=0 -> target_fps 30");
    CHECK(u.v[PK_SET_VOL_MASTER] == 50, "android load: VolumeMaster continua aplicado");
    CHECK(u.v[PK_SET_LOOK_SENS] == 7, "android load: LookSensitivity continua aplicado");
    CHECK(u.v[PK_SET_CURSOR] == 0, "android load: Cursor=1 escondido no Android -> volta a 0");

    g_file = "[PukeyVita]\nFrameLimit=1\n";
    CHECK(pk_settings_load(&u, "settings.ini") == 0, "android load: FrameLimit=1");
    CHECK(u.v[PK_SET_FRAME_RATE] == 1 && pk_settings_target_fps() == 60, "android load: FrameLimit=1 -> target_fps 60");

    g_file = "[PukeyVita]\nFrameLimit=2\n";
    CHECK(pk_settings_load(&u, "settings.ini") == 0, "android load: FrameLimit=2");
    CHECK(u.v[PK_SET_FRAME_RATE] == 2 && pk_settings_target_fps() == 120, "android load: FrameLimit=2 -> target_fps 120");

    g_file = "[PukeyVita]\nFrameLimit=9\n";
    CHECK(pk_settings_load(&u, "settings.ini") == 0 && u.v[PK_SET_FRAME_RATE] == 2,
          "android load: FrameLimit=9 clampa para 2 (120)");
    CHECK(pk_settings_target_fps() == 120, "android clamp: target_fps 120");

    g_file = "[PukeyVita]\nFrameLimit=-3\n";
    CHECK(pk_settings_load(&u, "settings.ini") == 0 && u.v[PK_SET_FRAME_RATE] == 0,
          "android load: FrameLimit=-3 clampa para 0 (30)");
    CHECK(pk_settings_target_fps() == 30, "android clamp: target_fps 30");

    /* save persists all three values and updates the target */
    g_file = "[PukeyVita]\nFrameLimit=2\n";
    CHECK(pk_settings_load(&u, "settings.ini") == 0, "android save prep: load FrameLimit=2");
    g_saved_len = 0;
    CHECK(pk_settings_save(&u, "settings.ini") == 0 && g_saved_len > 0, "android save: gravou settings.ini");
    CHECK(strstr(g_saved, "FrameLimit=2\n") != NULL, "android save: FrameLimit=2 gravado");
    CHECK(pk_settings_target_fps() == 120, "android save: target_fps 120");
    u.v[PK_SET_FRAME_RATE] = 0;
    CHECK(pk_settings_save(&u, "settings.ini") == 0 && strstr(g_saved, "FrameLimit=0\n") != NULL,
          "android save: FrameLimit=0 gravado");
    CHECK(pk_settings_target_fps() == 30, "android save: target_fps 30 apos salvar FrameLimit=0");

    g_file = "[PukeyVita]\nResolution=5\n";
    CHECK(pk_settings_load(&u, "settings.ini") == 0, "android load: valor fora da faixa");
    CHECK(u.v[PK_SET_RESOLUTION] == 0, "android load: Resolution fora da faixa tambem fica 0");

    g_file = NULL;
    pk_settings_defaults(&d);
    CHECK(pk_settings_load(&u, "settings.ini") == -1 && u.v[PK_SET_RESOLUTION] == 0,
          "android load: arquivo ausente -> defaults, Resolution 0");
    CHECK(u.v[PK_SET_FRAME_RATE] == d.v[PK_SET_FRAME_RATE] && pk_settings_target_fps() == 60,
          "android load: arquivo ausente -> FrameRate padrao = 60 FPS");

    printf("FAILURES=%d\n", g_fail);
    return g_fail != 0 ? 1 : 0;
}
