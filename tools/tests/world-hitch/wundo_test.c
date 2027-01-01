/* Host test for the pure [WMUNDO] helpers in pk_wundo.h (no engine/GL deps).
 * Build+run: see world-hitch-debug.md (MSVC cl.exe, x64 console). */
#include "pk_wundo.h"

#include <stdio.h>
#include <string.h>

static int g_fail;
static int g_checks;

#define CHECK(cond) do { g_checks++; if (!(cond)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

int main(void)
{
    PkWUndo u;
    PkWUndoLog st;
    char buf[PK_WUNDO_LOG_MAX];

    /* 1. reset/zero + early-return state: zeros never log */
    memset(&u, 0xA5, sizeof(u));
    pk_wundo_zero(&u);
    CHECK(u.mundo_us == 0 && u.ticks_us == 0 && u.world_us == 0 && u.gettex_n == 0);
    memset(&st, 0, sizeof(st));
    CHECK(pk_wundo_take(&u, &st, 1000000ull, buf, (int)sizeof(buf)) == 0);
    CHECK(st.lines == 0 && st.suppressed == 0);

    /* 2. threshold 80 ms exactly (>=) */
    u.mundo_us = PK_WUNDO_LONG_US - 1u;
    CHECK(pk_wundo_take(&u, &st, 1000000ull, buf, (int)sizeof(buf)) == 0);
    CHECK(st.lines == 0 && st.suppressed == 0);
    u.mundo_us = PK_WUNDO_LONG_US;
    CHECK(pk_wundo_take(&u, &st, 1000000ull, buf, (int)sizeof(buf)) == 1);
    CHECK(st.lines == 1 && st.last_log_us == 1000000ull);
    CHECK(strstr(buf, "[WMUNDO]") == buf);
    CHECK(strstr(buf, "mundo_us=80000") != NULL);
    CHECK(strstr(buf, "sup=0") != NULL);

    /* 3. rate limit 1 s: +999999 us suppressed, +1000000 us emitted with sup=1 */
    CHECK(pk_wundo_take(&u, &st, 1999999ull, buf, (int)sizeof(buf)) == 0);
    CHECK(st.suppressed == 1 && st.lines == 1);
    CHECK(pk_wundo_take(&u, &st, 2000000ull, buf, (int)sizeof(buf)) == 1);
    CHECK(st.lines == 2 && st.suppressed == 0);
    CHECK(strstr(buf, "sup=1") != NULL);
    /* short frame between long ones does not touch suppression */
    u.mundo_us = 1000u;
    CHECK(pk_wundo_take(&u, &st, 2500000ull, buf, (int)sizeof(buf)) == 0);
    CHECK(st.suppressed == 0);
    u.mundo_us = PK_WUNDO_LONG_US;

    /* 4. nesting/exclusive view: vis_sec and quads inside scene_raw; rest = world - sub */
    pk_wundo_zero(&u);
    u.mundo_us = 120000u;
    u.ticks_us = 30000u;
    u.world_us = 80000u;
    u.viewport_us = 2000u;
    u.init_us = 100u;
    u.vis_frame_us = 200u;
    u.vis_sec_us = 300u;
    u.scene_raw_us = 1000u;
    u.post_us = 500u;
    u.quads_us = 400u;
    {
        PkWUndoView v;
        pk_wundo_view(&u, &v);
        CHECK(v.mundo_us == 120000u && v.ticks_us == 30000u && v.world_us == 80000u && v.viewport_us == 2000u);
        CHECK(v.vis_us == 500u);          /* frame 200 + sec 300 */
        CHECK(v.scene_us == 300u);        /* 1000 - 300 - 400 */
        CHECK(v.quads_us == 400u);
        CHECK(v.post_us == 500u);
        CHECK(v.init_us == 100u);
        CHECK(v.rest_us == 80000u - (100u + 500u + 300u + 500u));   /* 78600 */
    }

    /* 5. clamping: nesting larger than parent / world smaller than parts never underflows */
    pk_wundo_zero(&u);
    u.mundo_us = 90000u;
    u.world_us = 100u;
    u.init_us = 50u;
    u.vis_frame_us = 60u;
    u.vis_sec_us = 500u;
    u.scene_raw_us = 200u;
    u.quads_us = 900u;
    u.post_us = 40u;
    {
        PkWUndoView v;
        pk_wundo_view(&u, &v);
        CHECK(v.vis_us == 60u + 200u);    /* sec clamped to scene_raw */
        CHECK(v.scene_us == 0u);
        CHECK(v.quads_us == 0u);          /* no room left after vis_sec */
        CHECK(v.rest_us == 0u);           /* sub > world */
    }

    /* 6. slow get_tex accounting: only >= 2 ms counted in slow_* */
    pk_wundo_zero(&u);
    pk_wundo_note_gettex(&u, 1999u);
    CHECK(u.gettex_n == 1 && u.gettex_slow_n == 0 && u.gettex_slow_us == 0 && u.gettex_slow_max_us == 0);
    pk_wundo_note_gettex(&u, 2000u);
    pk_wundo_note_gettex(&u, 15000u);
    pk_wundo_note_gettex(&u, 3000u);
    CHECK(u.gettex_n == 4 && u.gettex_slow_n == 3);
    CHECK(u.gettex_slow_us == 20000u && u.gettex_slow_max_us == 15000u);
    u.mundo_us = 95000u;
    pk_wundo_format(buf, (int)sizeof(buf), &u, &st);
    CHECK(strstr(buf, "gettex_n=4") && strstr(buf, "gettex_slow_n=3") && strstr(buf, "slow_us=20000") && strstr(buf, "slow_max_us=15000"));
    CHECK(buf[0] && strchr(buf, '/') == NULL);   /* no paths in the line */

    /* 7. cap: at most PK_WUNDO_MAX_LINES per session; later long frames silent */
    memset(&st, 0, sizeof(st));
    pk_wundo_zero(&u);
    u.mundo_us = PK_WUNDO_LONG_US;
    for (uint32_t i = 0; i < PK_WUNDO_MAX_LINES; i++) {
        uint64_t t = (uint64_t)(i + 1) * PK_WUNDO_MIN_GAP_US;
        CHECK(pk_wundo_take(&u, &st, t, buf, (int)sizeof(buf)) == 1);
    }
    CHECK(st.lines == PK_WUNDO_MAX_LINES);
    CHECK(pk_wundo_take(&u, &st, 100ull * PK_WUNDO_MIN_GAP_US, buf, (int)sizeof(buf)) == 0);
    CHECK(st.lines == PK_WUNDO_MAX_LINES && st.suppressed == 0);

    /* 8. formatting with max values fits PK_WUNDO_LOG_MAX and does not truncate */
    pk_wundo_zero(&u);
    u.mundo_us = u.ticks_us = u.world_us = u.viewport_us = 0xFFFFFFFFu;
    u.init_us = u.vis_frame_us = u.vis_sec_us = u.scene_raw_us = u.post_us = u.quads_us = 0xFFFFFFFFu;
    u.gettex_n = u.gettex_slow_n = u.gettex_slow_us = u.gettex_slow_max_us = 0xFFFFFFFFu;
    {
        int n = pk_wundo_format(buf, (int)sizeof(buf), &u, &st);
        CHECK(n > 0 && n < (int)sizeof(buf));
        CHECK((size_t)n == strlen(buf));
    }

    printf("wundo_test: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
