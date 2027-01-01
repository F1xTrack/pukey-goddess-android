/*
 * Host test for the native side of the mobile controls polish:
 *  - pk_player_run_scale / pk_player_update stick run ramp (0.70 -> 1.0x, 1.0 -> 1.65x)
 *  - android_platform.c look-delta accumulator (add/consume/clamp/reset/pause)
 *  - pk_ui_context.h bitmask constants and language-code normalization
 *  - pk_ui_walk.h free-walk predicate: the prologue walk (CS_EVENT_000_00) runs inside a
 *    script with a non-blocking subtitle ("This way.") + ShowInputGuide "Mover" and MUST
 *    still publish PK_UICTX_WALK; table/menu/comic/modal/fullscreen movie must not.
 *
 * Production sources: platform/android_platform.c, engine/core/pk_player.c,
 * engine/include/pk_ui_walk.h (used by engine/pk_main.c:ui_free_walk_now).
 */
#include "android_platform.h"
#include "pk_player.h"
#include "pk_ui_context.h"
#include "pk_ui_walk.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* Collision stubs required by pk_player.c (no world in this host test). */
int pk_collide_floor(const PkCollide *c, float x, float y, float zmin, float zmax,
                     float min_nz, float *z, float *nz) {
    (void)c; (void)x; (void)y; (void)zmin; (void)zmax; (void)min_nz;
    if (z) *z = 0.0f;
    if (nz) *nz = 1.0f;
    return 1;
}
int pk_collide_push_xy(const PkCollide *c, float p[3], float r, float skip_nz) {
    (void)c; (void)p; (void)r; (void)skip_nz;
    return 0;
}
void pk_ue_transform(const float loc[3], const float rot[3], const float scale[3], float m[16]) {
    (void)loc; (void)rot; (void)scale;
    if (m) memset(m, 0, sizeof(float) * 16);
}

static int g_fail = 0;
static void check(int cond, const char *msg) {
    if (cond) printf("PASS: %s\n", msg);
    else { printf("FAIL: %s\n", msg); g_fail++; }
}
static int near_f(float a, float b, float eps) { return fabsf(a - b) <= eps; }

static float step_distance(float mx, float my, float speed_pct) {
    PkPlayer p;
    pk_player_init(&p);
    p.control = 1;
    p.speed_pct = speed_pct;
    pk_player_update(&p, NULL, 1.0f / 60.0f, mx, my, 0.0f, 0.0f);
    return p.moved;
}

static void test_run_scale(void) {
    check(near_f(pk_player_run_scale(0.0f), 1.0f, 1e-6f), "run_scale(0.0) == 1.0");
    check(near_f(pk_player_run_scale(0.5f), 1.0f, 1e-6f), "run_scale(0.5) == 1.0 (exact normal speed)");
    check(near_f(pk_player_run_scale(PK_PLAYER_RUN_MIN), 1.0f, 1e-6f), "run_scale(0.70) == 1.0 (threshold)");
    check(near_f(pk_player_run_scale(1.0f), 1.65f, 1e-6f), "run_scale(1.0) == 1.65");
    check(near_f(pk_player_run_scale(2.0f), 1.65f, 1e-6f), "run_scale(>1) clamps to 1.65");
    check(pk_player_run_scale(0.85f) > 1.0f && pk_player_run_scale(0.85f) < 1.65f,
          "run_scale(0.85) is a smooth intermediate value");
    check(pk_player_run_scale(0.9f) > pk_player_run_scale(0.8f) &&
          pk_player_run_scale(0.8f) > pk_player_run_scale(0.75f),
          "run_scale increases monotonically above 0.70");

    const float dt = 1.0f / 60.0f;
    float d50 = step_distance(0.5f, 0.0f, 100.0f);
    check(near_f(d50, 105.0f * 0.5f * dt, 0.001f), "pk_player_update at mag 0.5 walks at 1.0x (52.5 cm/s)");
    float d100 = step_distance(1.0f, 0.0f, 100.0f);
    check(near_f(d100, 105.0f * 1.65f * dt, 0.001f), "pk_player_update at mag 1.0 walks at 1.65x (~173 cm/s)");
    float d70 = step_distance(0.70f, 0.0f, 100.0f);
    check(near_f(d70, 105.0f * 0.70f * dt, 0.001f), "pk_player_update at mag 0.70 keeps exact normal speed");

    /* control == 0 still freezes movement */
    PkPlayer p;
    pk_player_init(&p);
    p.control = 0;
    pk_player_update(&p, NULL, dt, 1.0f, 0.0f, 0.0f, 0.0f);
    check(p.moved == 0.0f, "pk_player_update with control=0 does not move");
}

static void test_look_delta(void) {
    float dx = 99.0f, dy = 99.0f;
    android_input_reset();
    android_input_consume_look_delta(&dx, &dy);
    check(dx == 0.0f && dy == 0.0f, "consume after reset returns (0,0)");

    android_input_add_look_delta(1.5f, -2.0f);
    android_input_consume_look_delta(&dx, &dy);
    check(near_f(dx, 1.5f, 1e-6f) && near_f(dy, -2.0f, 1e-6f), "add(1.5,-2) -> consume returns the delta");
    android_input_consume_look_delta(&dx, &dy);
    check(dx == 0.0f && dy == 0.0f, "second consume returns (0,0) (delta was consumed)");

    /* One diagonal sample across the entire 1920x1080 touch viewport. */
    const float full_x = 138.24f, full_y = -77.76f;
    android_input_add_look_delta(full_x, full_y);
    android_input_consume_look_delta(&dx, &dy);
    check(near_f(dx, full_x, 1e-5f) && near_f(dy, full_y, 1e-5f),
          "full diagonal survives one packet: (138.24,-77.76) deg");

    for (int i = 0; i < 4; ++i) android_input_add_look_delta(-full_x / 4.0f, -full_y / 4.0f);
    android_input_consume_look_delta(&dx, &dy);
    check(near_f(dx, -full_x, 1e-5f) && near_f(dy, -full_y, 1e-5f),
          "reverse full diagonal survives four packets before one consume: (-138.24,77.76) deg");

    android_input_add_look_delta(3.0f, -4.0f);
    android_input_add_look_delta(NAN, 1.0f);
    android_input_add_look_delta(1.0f, INFINITY);
    android_input_add_look_delta(-INFINITY, 1.0f);
    android_input_add_look_delta(10000.0f, 1.0f);
    android_input_add_look_delta(1.0f, -10000.0f);
    android_input_consume_look_delta(&dx, &dy);
    check(dx == 3.0f && dy == -4.0f, "invalid and impossible packets do not poison a valid pending sample");

    for (int i = 0; i < 100; ++i) android_input_add_look_delta(full_x, full_y);
    android_input_consume_look_delta(&dx, &dy);
    check(dx >= 2.0f * full_x && dx <= 360.0f && dy <= 2.0f * full_y && dy >= -360.0f,
          "stalled consume is bounded, with headroom for two full gestures");
    android_input_consume_look_delta(&dx, &dy);
    check(dx == 0.0f && dy == 0.0f, "bounded backlog is consumed once, not replayed");

    android_input_add_look_delta(5.0f, 6.0f);
    android_input_reset();
    android_input_consume_look_delta(&dx, &dy);
    check(dx == 0.0f && dy == 0.0f, "android_input_reset clears pending look delta");

    android_input_add_look_delta(5.0f, 6.0f);
    android_input_pause();
    android_input_consume_look_delta(&dx, &dy);
    check(dx == 0.0f && dy == 0.0f, "android_input_pause clears pending look delta");
    android_input_reset();
}

static void test_ui_context(void) {
    check(PK_UICTX_WALK == 0x0001u, "PK_UICTX_WALK == 0x0001");
    check(PK_UICTX_MENU == 0x0002u, "PK_UICTX_MENU == 0x0002");
    check(PK_UICTX_BACK == 0x0004u, "PK_UICTX_BACK == 0x0004");
    check(PK_UICTX_CONFIRM == 0x0008u, "PK_UICTX_CONFIRM == 0x0008");
    check(PK_UICTX_SKIP == 0x0010u, "PK_UICTX_SKIP == 0x0010");
    check(PK_UICTX_LR == 0x0020u, "PK_UICTX_LR == 0x0020");
    check(PK_UICTX_STATUS == 0x0040u, "PK_UICTX_STATUS == 0x0040");
    check(PK_UICTX_DIALOG == 0x0080u, "PK_UICTX_DIALOG == 0x0080");
    check(PK_UICTX_TABLE == 0x0100u, "PK_UICTX_TABLE == 0x0100");
    check(PK_UICTX_TITLE == 0x0200u, "PK_UICTX_TITLE == 0x0200");
    check(PK_UICTX_HOLD_SCROLL == 0x0400u, "PK_UICTX_HOLD_SCROLL == 0x0400");

    check(!strcmp(pk_ui_context_lang_code("en"), "en"), "lang_code(en) == en");
    check(!strcmp(pk_ui_context_lang_code("ru"), "ru"), "lang_code(ru) == ru");
    check(!strcmp(pk_ui_context_lang_code("ja"), "ja"), "lang_code(ja) == ja");
    check(!strcmp(pk_ui_context_lang_code("pt-BR"), "pt"), "lang_code(pt-BR) == pt");
    check(!strcmp(pk_ui_context_lang_code("es-419"), "es"), "lang_code(es-419) == es");
    check(!strcmp(pk_ui_context_lang_code("zh-Hans"), "zh"), "lang_code(zh-Hans) == zh");
    check(!strcmp(pk_ui_context_lang_code("de"), "de"), "lang_code(de) == de");
    check(!strcmp(pk_ui_context_lang_code("xx"), "en"), "lang_code(unknown) falls back to en");
    check(!strcmp(pk_ui_context_lang_code(""), "en"), "lang_code(empty) falls back to en");
    check(!strcmp(pk_ui_context_lang_code(NULL), "en"), "lang_code(NULL) falls back to en");
}

/* Free-walk predicate (pk_main.c:ui_free_walk_now -> pk_ui_walk_allowed). */
static PkUiWalkState prologue_walk(void) {
    /* v1.3 04_walk_start: search phase, player on foot, script CS_EVENT_000_00 still
     * running the "This way." line (non-blocking subtitle) + ShowInputGuide Mover. */
    PkUiWalkState s;
    memset(&s, 0, sizeof(s));
    s.active = 1;
    s.search_phase = 1;
    s.control = 1;
    s.script_running = 1;
    s.subtitle_shown = 1;
    return s;
}

static void test_walk_prologue(void) {
    PkUiWalkState s = prologue_walk();
    check(pk_ui_walk_allowed(&s) == 1, "prologue walk: running script + non-blocking subtitle still allows WALK");
    s.waiting_next = 1;   /* blocking line waiting for confirm */
    check(pk_ui_walk_allowed(&s) == 0, "walk: blocking dialogue (waiting_next) hides WALK");
    s = prologue_walk(); s.comic = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: comic panels hide WALK");
    s = prologue_walk(); s.modal = 1;    /* pk_chobi_modal_open: WaitConfirm / tutorial */
    check(pk_ui_walk_allowed(&s) == 0, "walk: modal dialog (WaitConfirm/tutorial) hides WALK");
    s = prologue_walk(); s.choice = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: WB_Choise hands hide WALK");
    s = prologue_walk(); s.list = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: WB_ChoiseSimple list hides WALK");
    s = prologue_walk(); s.tips = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: tips list hides WALK");
    s = prologue_walk(); s.main_game = 1;   /* at the table */
    check(pk_ui_walk_allowed(&s) == 0, "walk: main_game (table) hides WALK");
    s = prologue_walk(); s.menu_open = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: pause menu hides WALK");
    s = prologue_walk(); s.full_movie = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: fullscreen movie hides WALK");
    s = prologue_walk(); s.movie = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: comic movie hides WALK");
    s = prologue_walk(); s.skill_movie = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: skill movie hides WALK");
    s = prologue_walk(); s.control = 0;
    check(pk_ui_walk_allowed(&s) == 0, "walk: PlayerControl off hides WALK");
    s = prologue_walk(); s.search_phase = 0;
    check(pk_ui_walk_allowed(&s) == 0, "walk: outside the search phase hides WALK");
    s = prologue_walk(); s.active = 0;
    check(pk_ui_walk_allowed(&s) == 0, "walk: inactive world hides WALK");
    s = prologue_walk(); s.mg_pending = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: StartMainGame pending hides WALK");
    s = prologue_walk(); s.lose_script = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: CS_Search_StartFromLose pending hides WALK");
    s = prologue_walk(); s.it_script = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: interaction point script hides WALK");
    s = prologue_walk(); s.soul_state = 1;
    check(pk_ui_walk_allowed(&s) == 0, "walk: soul choice state hides WALK");

    /* Continue / normal search walk: no script, plain free walk */
    s = prologue_walk(); s.script_running = 0; s.subtitle_shown = 0;
    check(pk_ui_walk_allowed(&s) == 1, "normal search walk (no script) allows WALK");
}

int main(void) {
    test_run_scale();
    test_look_delta();
    test_ui_context();
    test_walk_prologue();
    if (g_fail == 0) {
        printf("MOBILE CONTROLS NATIVE TEST: PASS\n");
        return 0;
    }
    printf("MOBILE CONTROLS NATIVE TEST: FAILURES %d\n", g_fail);
    return 1;
}
