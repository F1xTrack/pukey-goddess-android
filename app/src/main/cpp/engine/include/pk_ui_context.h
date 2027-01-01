#ifndef PK_UI_CONTEXT_H
#define PK_UI_CONTEXT_H

/* Shared UI context bitmask for the Android touch overlay (NativeEngine.nativeGetUiContext).
 * Published atomically by pk_main.c once per frame on the GL thread; read from the UI thread.
 * Bit values are part of the native/Java contract and must not be renumbered. */

#define PK_UICTX_WALK        0x0001u  /* free bar walk: control != 0, not at table, no menu/dialog */
#define PK_UICTX_MENU        0x0002u  /* Menu/Pause can be opened with START */
#define PK_UICTX_BACK        0x0004u  /* "Back" button (CIRCLE) needed where no tap Back exists */
#define PK_UICTX_CONFIRM     0x0008u  /* "Use/OK" button (CROSS) needed (interact or confirm without tap) */
#define PK_UICTX_SKIP        0x0010u  /* splash / comic / prologue / movie can be skipped */
#define PK_UICTX_LR          0x0020u  /* left/right arrows for OptionRow in settings (tap only +1) */
#define PK_UICTX_STATUS      0x0040u  /* status/hand view at the table (TRIANGLE) */
#define PK_UICTX_DIALOG      0x0080u  /* dialogue line waiting for confirmation */
#define PK_UICTX_TABLE       0x0100u  /* main game table (main_game != 0) */
#define PK_UICTX_TITLE       0x0200u  /* title screen */
#define PK_UICTX_HOLD_SCROLL 0x0400u  /* credits / trophies with held scrolling */

/* Normalize a game culture string ("en", "pt-BR", "zh-Hans", ...) to a short language code.
 * Falls back to "en" for NULL/empty/unknown cultures. */
static inline const char *pk_ui_context_lang_code(const char *culture)
{
    static const char *const k_langs[] = {
        "en", "ja", "zh", "ko", "ru", "fr", "de", "es", "it", "pt", "pl", "tr", "th"
    };
    if (culture == NULL || culture[0] == '\0') return "en";
    for (unsigned i = 0; i < sizeof(k_langs) / sizeof(k_langs[0]); ++i) {
        if ((culture[0] == k_langs[i][0]) && (culture[1] == k_langs[i][1])) return k_langs[i];
    }
    return "en";
}

#endif /* PK_UI_CONTEXT_H */
