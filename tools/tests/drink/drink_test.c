#include "pk_glass.h"
#include "pk_iostore.h"
#include "pk_uprops.h"
#include "pk_maingame.h"
#include "pk_trick.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static PkIoStore ios;
static PkIoStore gios;
static PkSchema schema;
static PkGlassSys gs;

static int init_ok = 0;
static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", (msg)); ++failures; } else { printf("PASS: %s\n", (msg)); } } while (0)

static void init_all(const char *utoc, const char *gutoc, const char *schemaPath) {
    float handler[3] = { 0.0f, -140.0f, 141.0f };
    float offset[3] = { 26.0f, 0.0f, 0.0f };

    memset(&ios, 0, sizeof(ios));
    memset(&gios, 0, sizeof(gios));
    memset(&schema, 0, sizeof(schema));
    memset(&gs, 0, sizeof(gs));

    if (pk_ios_open(&ios, utoc) != 0) { printf("FAIL: pk_ios_open game utoc\n"); return; }
    if (pk_ios_open(&gios, gutoc) != 0) { printf("FAIL: pk_ios_open global utoc\n"); return; }
    printf("IOS files=%u\n", ios.file_count);
    int drinkfiles = 0;
    for (uint32_t i = 0; i < ios.file_count; i++) {
        if (strstr(ios.files[i].path, "DA_Drink_")) { drinkfiles++; if (drinkfiles <= 2) printf("DRINKFILE: %s\n", ios.files[i].path); }
    }
    printf("IOS DA_Drink_ files=%d\n", drinkfiles);
    printf("DRINK_DIR prefix match check: %d\n", strncmp("PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/MainGame/Drink/DA_Drink_", "PUKEY_GODDESS_SHOT_TRICK/Content/Bacchus/Gameplay/MainGame/Drink/DA_Drink_", 80));
    if (pk_schema_load(&schema, schemaPath, &gios) != 0) { printf("FAIL: pk_schema_load\n"); pk_ios_close(&ios); pk_ios_close(&gios); return; }
    printf("SCHEMA types=%u find BCS_DrinkDataAsset=%d find CurveFloat=%d\n", schema.ntypes, pk_schema_find(&schema, "BCS_DrinkDataAsset", 0), pk_schema_find(&schema, "CurveFloat", 0));
    if (pk_glass_init(&gs, &ios, &schema, handler, offset) != 0) { printf("FAIL: pk_glass_init (rc)\n"); return; }
    if (!gs.ok) { printf("FAIL: gs.ok=0\n"); return; }
    init_ok = 1;
    printf("INIT_OK ndrinks=%d nglass=%d board_ok=%d\n", gs.ndrinks, gs.n, gs.board_ok);
    CHECK(gs.ok == 1 && gs.ndrinks == 12, "pk_glass_init ndrinks=12");
    CHECK(gs.drinks[0].id == 10, "drink0 id=10");
    if (gs.ndrinks > 0) {
        printf("DRINK0 id=%d alcohol=%d special=%d path=%s\n", gs.drinks[0].id, gs.drinks[0].alcohol, gs.drinks[0].special, gs.drinks[0].path);
    }
}

static void scenario_add_select(void) {
    if (!init_ok) return;
    int did = gs.drinks[0].id;
    int idx = pk_glass_add(&gs, did, 1);
    printf("ADD glass idx=%d value=%d alcohol=%d opened=%d alive=%d\n", idx, (idx>=0?pk_glass_value(&gs.g[idx]):-999), (idx>=0?gs.g[idx].alcohol:0), (idx>=0?gs.g[idx].opened:0), (idx>=0?gs.g[idx].alive:0));
    if (idx >= 0) {
        pk_glass_open(&gs, idx);
        printf("OPENED opened=%d\n", gs.g[idx].opened);
    }
    pk_glass_wait_select(&gs);
    printf("WAIT_SELECT waiting=%d picked=%d n=%d\n", gs.waiting, gs.picked, gs.n);
    /* focus move + confirm */
    pk_glass_input(&gs, 1, 0);
    printf("INPUT +1 waiting=%d picked=%d\n", gs.waiting, gs.picked);
    pk_glass_input(&gs, 0, 1);
    printf("CONFIRM picked=%d waiting=%d fb=%d fb_done=%d\n", gs.picked, gs.waiting, (gs.picked>=0?gs.g[gs.picked].fb:-1), (gs.picked>=0?gs.g[gs.picked].fb_done:-1));
    CHECK(gs.picked == 0 && gs.waiting == 0, "confirm selects glass 0");
    if (gs.picked >= 0) {
        float dur = pk_glass_pick_duration(&gs);
        printf("PICK_DUR=%.6f\n", (double)dur);
        CHECK(fabsf(dur - 0.375f) < 1e-6f, "pick duration 0.375");
    }
}

static void scenario_value_threshold(void) {
    if (!init_ok) return;
    /* add glass with mult effect via pk_glass? mult default 1; set manually for threshold check is not game logic? skip */
    printf("VALUE_THRESHOLD_TEST using real pk_glass_value\n");
    int did = gs.drinks[0].id;
    int idx = pk_glass_add(&gs, did, 2);
    if (idx >= 0) {
        gs.g[idx].mult = 2.0f;
        printf("value with mult 2 = %d (alcohol=%d)\n", pk_glass_value(&gs.g[idx]), gs.g[idx].alcohol);
    }
}

static void scenario_board(void) {
    if (!init_ok) return;
    int ids[3];
    for (int i = 0; i < 3 && i < gs.ndrinks; i++) ids[i] = gs.drinks[i].id;
    pk_glass_board_init(&gs, (float[]){0,0,0});
    pk_glass_board_show(&gs, ids, 3);
    printf("BOARD_SHOW dir=%d a=%.6f hidden=%d count=%d\n", gs.board_dir, (double)gs.board_a, gs.board_hidden, pk_glass_board_count(&gs));
    /* update until shown */
    float t = 0.0f;
    for (int i = 0; i < 100; i++) {
        pk_glass_update(&gs, 0.025f);
        t += 0.025f;
        if (pk_glass_board_count(&gs) > 0) break;
    }
    printf("BOARD_AFTER_UPDATE t=%.3f a=%.6f count=%d focused=%d offset=%.3f\n", (double)t, (double)gs.board_a, pk_glass_board_count(&gs), pk_glass_board_focused(&gs), (double)pk_glass_board_offset(&gs));
    pk_glass_board_focus(&gs, 1);
    printf("BOARD_FOCUS 1 -> focused=%d\n", pk_glass_board_focused(&gs));
    pk_glass_board_hide(&gs);
    printf("BOARD_HIDE dir=%d\n", gs.board_dir);
}

static void scenario_shuffle_permute(void) {
    if (!init_ok) return;
    /* add 3 glasses */
    pk_glass_remove_all(&gs);
    for (int i = 0; i < 3 && i < gs.ndrinks; i++) pk_glass_add(&gs, gs.drinks[i].id, 1);
    printf("BEFORE_SHUFFLE n=%d\n", gs.n);
    for (int i = 0; i < gs.n; i++) printf("  glass %d drink_id=%d\n", i, gs.g[i].drink_id);
    int rc = pk_glass_shuffle_play(&gs);
    printf("SHUFFLE_PLAY rc=%d sh_active=%d sh_done=%d sh_len=%.3f\n", rc, gs.sh_active, gs.sh_done, (double)gs.sh_len);
    /* update */
    float t = 0.0f;
    for (int i = 0; i < 200 && !gs.sh_done; i++) {
        pk_glass_update(&gs, 0.01f);
        t += 0.01f;
    }
    printf("SHUFFLE_DONE t=%.3f sh_done=%d sh_ev=%d\n", (double)t, gs.sh_done, gs.sh_ev);
    /* permute identity */
    int perm[3] = {0,1,2};
    pk_glass_permute(&gs, perm);
    printf("PERMUTE_IDENTITY done n=%d\n", gs.n);
    for (int i = 0; i < gs.n; i++) printf("  glass %d drink_id=%d\n", i, gs.g[i].drink_id);
}

static void scenario_take_reset(void) {
    if (!init_ok) return;
    pk_glass_remove_all(&gs);
    for (int i = 0; i < 2 && i < gs.ndrinks; i++) pk_glass_add(&gs, gs.drinks[i].id, (i==0?1:2));
    if (gs.n >= 1) pk_glass_select(&gs, 0, 1);
    if (gs.n >= 2) pk_glass_select(&gs, 1, 2);
    printf("BEFORE take n=%d\n", gs.n);
    int did=0, alc=0;
    int r1 = pk_glass_take_selected(&gs, 1, &did, &alc);
    printf("TAKE by1 rc=%d drink_id=%d alcohol=%d n=%d\n", r1, did, alc, gs.n);
    int r2 = pk_glass_take_selected(&gs, 2, &did, &alc);
    printf("TAKE by2 rc=%d drink_id=%d alcohol=%d n=%d\n", r2, did, alc, gs.n);
    int r3 = pk_glass_take_selected(&gs, 1, &did, &alc);
    printf("TAKE by1 again rc=%d\n", r3);
    pk_glass_reset(&gs);
    printf("RESET n=%d\n", gs.n);
}

static void scenario_determinism(void) {
    if (!init_ok) return;
    /* Compare pk_glass_update integrated over 1.0s at different tick rates. Use a fresh-ish state: add one glass and wait? */
    pk_glass_remove_all(&gs);
    if (gs.ndrinks > 0) pk_glass_add(&gs, gs.drinks[0].id, 1);
    /* capture baseline state copy */
    PkGlassSys base;
    memcpy(&base, &gs, sizeof(base));
    /* We'll run from copies */
    const float rates[] = {30.f,60.f,90.f,120.f,240.f};
    float ring_vals[5], wob_vals[5];
    for (int r = 0; r < 5; r++) {
        PkGlassSys copy;
        memcpy(&copy, &base, sizeof(copy));
        float dt = 1.0f / rates[r];
        int steps = (int)rates[r];
        for (int i = 0; i < steps; i++) pk_glass_update(&copy, dt);
        ring_vals[r] = copy.ring_rot;
        wob_vals[r] = (copy.n>0? copy.g[0].wob_t : 0.0f);
        printf("RATE %.0f ring_rot=%.9f wob0=%.9f n=%d\n", (double)rates[r], (double)ring_vals[r], (double)wob_vals[r], copy.n);
    }
    /* irregular dt */
    {
        PkGlassSys copy;
        memcpy(&copy, &base, sizeof(copy));
        float dts[] = {0.001f,0.05f,0.0166667f,0.1f,0.0333333f,0.007f,0.02f,0.05f};
        int n = sizeof(dts)/sizeof(dts[0]);
        /* repeat to ~1s */
        float t = 0.0f;
        int guard = 0;
        while (t < 1.0f && guard < 10000) {
            for (int i = 0; i < n && t < 1.0f; i++) {
                float step = dts[i];
                if (t + step > 1.0f) step = 1.0f - t;
                if (step <= 0) break;
                pk_glass_update(&copy, step);
                t += step;
                guard++;
            }
        }
        printf("IRREG ring_rot=%.9f wob0=%.9f (t=%.6f)\n", (double)copy.ring_rot, (double)(copy.n>0?copy.g[0].wob_t:0.0f), (double)t);
    }
    /* max diff */
    float maxdiff = 0.0f;
    for (int i = 1; i < 5; i++) {
        float d = fabsf(ring_vals[i]-ring_vals[0]);
        if (d > maxdiff) maxdiff = d;
    }
    printf("MAX_RING_DIFF=%.9f\n", (double)maxdiff);
}

static void scenario_tap_hide_value(void) {
    if (!init_ok) return;
    pk_glass_remove_all(&gs);
    for (int i = 0; i < 2 && i < gs.ndrinks; i++) pk_glass_add(&gs, gs.drinks[i].id, 1);
    pk_glass_wait_select(&gs);
    printf("TAP before: waiting=%d picked=%d focus? \n", gs.waiting, gs.picked);
    pk_glass_tap(&gs, 1);
    printf("TAP after: waiting=%d picked=%d\n", gs.waiting, gs.picked);
    /* hide after pick */
    if (gs.picked >= 0) {
        static const float off[3] = { 0.0f, 10.0f, 0.0f };
        pk_glass_hide_after_pick(&gs, gs.picked, off);
        printf("HIDE_PICK set: hide_pick=%d hidden=%d\n", gs.g[gs.picked].hide_pick, gs.g[gs.picked].hidden);
        /* update to finish pick flipbook (dur 0.375) */
        float dur = pk_glass_pick_duration(&gs);
        for (int i = 0; i < (int)(dur / 0.01f) + 2; i++) pk_glass_update(&gs, 0.01f);
        printf("AFTER_PICK_UPDATE hidden=%d pos=(%.1f,%.1f,%.1f)\n", gs.g[gs.picked >= gs.n ? 0 : gs.picked].hidden, gs.g[0].pos[0], gs.g[0].pos[1], gs.g[0].pos[2]);
    }
    /* value clamp */
    pk_glass_remove_all(&gs);
    int idx = pk_glass_add(&gs, gs.drinks[0].id, 1);
    if (idx >= 0) {
        gs.g[idx].alcohol = 1000;
        gs.g[idx].mult = 1.0f;
        printf("VALUE_CLAMP high=%d (expect 99)\n", pk_glass_value(&gs.g[idx]));
        gs.g[idx].alcohol = -1000;
        printf("VALUE_CLAMP low=%d (expect -99)\n", pk_glass_value(&gs.g[idx]));
    }
    /* fx */
    pk_glass_fx(&gs, idx, PKG_FX_FIRE);
    printf("FX id=%d t=%.3f\n", gs.fx[0].id, (double)gs.fx[0].t);
}

static void scenario_drink_counters(void) {
    /* Реальные счётчики pk_trick без assets/UI: синтетический PkMainGame. */
    PkMainGame m;
    memset(&m, 0, sizeof(m));
    m.player_alcohol = 0;
    m.player_alcohol_max = 5;
    m.fam_alcohol = 0;
    m.fam_alcohol_max = 5;
    /* normal commit */
    {
        int alc[2] = {2, 2};
        int before = m.player_alcohol;
        int ret = pkt_drink_player(&m, alc, 2, 0);
        CHECK(m.player_alcohol == before, "dry-run does not change player_alcohol");
        printf("DRY_RUN return=%d player_alcohol=%d\n", ret, m.player_alcohol);
        /* reset for commit */
        m.player_alcohol = 0;
        m.player_busted = 0;
        ret = pkt_drink_player(&m, alc, 2, 1);
        printf("COMMIT player_alcohol=%d (expect 4) busted=%d return=%d\n", m.player_alcohol, m.player_busted, ret);
        CHECK(m.player_alcohol == 4 && m.player_busted == 0, "player commit sums to 4, no bust");
        CHECK(ret == 4, "player commit return=4");
    }
    /* threshold bust */
    {
        memset(&m, 0, sizeof(m));
        m.player_alcohol = 3;
        m.player_alcohol_max = 5;
        int alc[1] = {2};
        int would = pkt_would_bust_player(&m, alc, 1);
        printf("WOULD_BUST (3+2>=5) = %d (expect 1)\n", would);
        CHECK(would == 1, "would bust threshold");
        int ret = pkt_drink_player(&m, alc, 1, 1);
        printf("BUST player_alcohol=%d max=%d busted=%d return=%d\n", m.player_alcohol, m.player_alcohol_max, m.player_busted, ret);
        CHECK(m.player_busted == 1, "bust sets player_busted");
    }
    /* fam commit + invert/overkill not exercised (requires tr eff) */
    {
        memset(&m, 0, sizeof(m));
        m.fam_alcohol = 1;
        m.fam_alcohol_max = 5;
        int alc[2] = {2, 2};
        int ret = pkt_drink_fam(&m, alc, 2, 1);
        printf("FAM_COMMIT fam_alcohol=%d (expect 5) busted=%d return=%d\n", m.fam_alcohol, m.fam_busted, ret);
        CHECK(m.fam_alcohol == 5 && m.fam_busted == 1, "fam commit bust at max");
        CHECK(ret == 4, "fam commit return=4");
    }
    /* negative does not bust */
    {
        memset(&m, 0, sizeof(m));
        m.player_alcohol = 4;
        m.player_alcohol_max = 5;
        int alc[1] = {-3};
        int ret = pkt_drink_player(&m, alc, 1, 1);
        printf("NEG player_alcohol=%d (expect 1) busted=%d return=%d\n", m.player_alcohol, m.player_busted, ret);
        CHECK(m.player_alcohol == 1 && m.player_busted == 0, "negative drink lowers alcohol, no bust");
    }
}

int main(int argc, char **argv) {
    if (argc == 4) {
        init_all(argv[1], argv[2], argv[3]);
    } else {
        const char *dir = argc == 2 ? argv[1] : getenv("PUKEY_DATA_DIR");
        if (argc > 2 || !dir || !*dir) {
            fprintf(stderr, "External game data is required. Set PUKEY_DATA_DIR or use:\n"
                            "  drink_test <data-dir>\n"
                            "  drink_test <game.utoc> <global.utoc> <schema.bin>\n");
            return 2;
        }
        char utoc[4096], gutoc[4096], schemaPath[4096];
        int u = snprintf(utoc, sizeof(utoc), "%s/Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.utoc", dir);
        int g = snprintf(gutoc, sizeof(gutoc), "%s/Paks/global.utoc", dir);
        int s = snprintf(schemaPath, sizeof(schemaPath), "%s/conv/schema.bin", dir);
        if (u < 0 || u >= (int)sizeof(utoc) || g < 0 || g >= (int)sizeof(gutoc) ||
            s < 0 || s >= (int)sizeof(schemaPath)) {
            fprintf(stderr, "Data directory is too long; pass explicit file paths instead.\n");
            return 2;
        }
        init_all(utoc, gutoc, schemaPath);
    }
    if (!init_ok) { printf("INIT_FAILED\n"); return 1; }
    scenario_add_select();
    scenario_value_threshold();
    scenario_board();
    scenario_shuffle_permute();
    scenario_take_reset();
    scenario_determinism();
    scenario_tap_hide_value();
    scenario_drink_counters();
    pk_glass_free(&gs);
    pk_ios_close(&ios);
    pk_ios_close(&gios);
    printf("FAILURES=%d\n", failures);
    return failures ? 1 : 0;
}
