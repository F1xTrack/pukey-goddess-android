#ifndef PK_UI_WALK_H
#define PK_UI_WALK_H

/* Pure decision for PK_UICTX_WALK ("free walk in the bar world, not at the table").
 * Used by pk_main.c:ui_free_walk_now() and exercised directly by the host test
 * tools/tests/mobile-controls-native (mobile_controls_native_test.c).
 * Kept free of engine types so the test compiles the exact production predicate. */

typedef struct {
    /* world / player (pk_main.c g_sw) */
    int active;          /* search world active */
    int search_phase;    /* search phase: player walks in the bar */
    int main_game;       /* at the table (PK_UICTX_TABLE) -> never WALK */
    int control;         /* PlayerControl enabled (pl.control) */
    int menu_open;       /* pause menu on screen */
    int it_script;       /* interaction point script running */
    int soul_state;      /* soul choice open */
    int mg_pending;      /* StartMainGame queued until the current script ends */
    int lose_script;     /* CS_Search_StartFromLose queued/running */
    int full_movie;      /* fullscreen movie (g_sw.full[0]) */
    int movie;           /* frame movie (g_sw.movie[0]) */
    int skill_movie;     /* skill movie (g_sw.skill_movie[0]) */
    /* script state (PkChobi) */
    int comic;           /* comic panels on screen (c->comic) */
    int modal;           /* modal dialog (pk_chobi_modal_open: c->cfm / tutorial) */
    int choice;          /* WB_Choise hands (c->choice) */
    int list;            /* WB_ChoiseSimple list (c->list) */
    int tips;            /* tips list (c->tips) */
    int waiting_next;    /* blocking line waiting for "next" (c->waiting_next) */
    /* informational, NOT blockers: the prologue walk (CS_EVENT_000_00) runs inside a
     * script with a non-blocking subtitle ("This way.") and ShowInputGuide "Mover". */
    int script_running;  /* c->running */
    int subtitle_shown;  /* c->is_show */
} PkUiWalkState;

/* 1 = the player really has free movement control in the world right now.
 * A running script is not a blocker by itself (prologue walk lives inside one); what
 * blocks WALK is a modal/blocking UI, a comic, a fullscreen movie, the table, the pause
 * menu, the interaction/soul script or a pending StartMainGame. Title/settings are
 * returned earlier by ui_context_now() (PK_UICTX_TITLE / PK_UICTX_BACK) without WALK. */
static inline int pk_ui_walk_allowed(const PkUiWalkState *s)
{
    if (!s->active || !s->search_phase || s->main_game || !s->control) return 0;
    if (s->menu_open || s->it_script || s->soul_state || s->mg_pending || s->lose_script) return 0;
    if (s->full_movie || s->movie || s->skill_movie) return 0;
    if (s->comic || s->modal || s->choice || s->list || s->tips || s->waiting_next) return 0;
    return 1;
}

#endif /* PK_UI_WALK_H */
