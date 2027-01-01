package com.nativeruntimetest;

import java.util.Locale;

/**
 * Pure-Java UI context contract shared with the native engine (JNI {@code nativeGetUiContext})
 * and the on-screen controls.
 *
 * The game publishes a bit mask describing the current screen and which actions are really
 * needed; the Android overlay shows only the controls that are not already reachable by a
 * direct tap. Language labels follow the game language ({@code nativeGetLanguageCode}).
 */
public final class UiContext {
    // Context bits (must match the native header numerically).
    public static final int WALK = 0x0001;
    public static final int MENU = 0x0002;
    public static final int BACK = 0x0004;
    public static final int CONFIRM = 0x0008;
    public static final int SKIP = 0x0010;
    public static final int LR = 0x0020;
    public static final int STATUS = 0x0040;
    public static final int DIALOG = 0x0080;
    public static final int TABLE = 0x0100;
    public static final int TITLE = 0x0200;
    public static final int HOLD_SCROLL = 0x0400;

    // Overlay-local action bits used to decide which controls are visible (host-testable).
    public static final int ACT_LEFT_STICK = 1 << 0;
    public static final int ACT_RIGHT_STICK = 1 << 1;
    public static final int ACT_DPAD = 1 << 2;
    public static final int ACT_MENU = 1 << 3;
    public static final int ACT_LOOK_SENS = 1 << 4;
    public static final int ACT_USE = 1 << 5;
    public static final int ACT_STATUS = 1 << 6;
    public static final int ACT_BACK = 1 << 7;
    public static final int ACT_LR = 1 << 8;
    public static final int ACT_SKIP = 1 << 9;
    public static final int ACT_NEXT = 1 << 10;
    public static final int ACT_SCROLL = 1 << 11;
    public static final int ACT_HIDE = 1 << 12;
    public static final int ACT_MODE = 1 << 13;

    /** Stepwise camera sensitivity (tap the Look/Camera button to cycle). */
    public static final float[] SENSITIVITIES = {0.5f, 0.8f, 1.0f, 1.4f, 2.0f};
    public static final float DEFAULT_SENSITIVITY = 1.0f;

    // On-screen button palette (ARGB). Every alpha byte must stay non-zero: a 6-digit
    // literal like 0xF7EDE2 becomes alpha 0x00 (invisible text that shows only its
    // black shadow layer). Bright cream text on dark coal plates + dark shadow.
    public static final int BUTTON_FILL_COLOR = 0xCC18121B;
    public static final int BUTTON_PRESSED_COLOR = 0xEB3B132C;
    public static final int BUTTON_STROKE_COLOR = 0xD8F2E2D8;
    public static final int BUTTON_STROKE_ACTIVE_COLOR = 0xFFFF4B91;
    public static final int BUTTON_TEXT_COLOR = 0xFFF8F0E8;
    public static final int BUTTON_TEXT_SHADOW_COLOR = 0xCC000000;

    /** {@link #contextChangeReset(int, int)} results. */
    public static final int RESET_NONE = 0;
    /** A visible stick disappeared: neutralize sticks and release all pointers. */
    public static final int RESET_ALL = 1;
    /** Only button visibility changed: keep a held stick/axes, release gone buttons. */
    public static final int RESET_BUTTONS_ONLY = 2;

    /** Localized short button labels. */
    public static final class Labels {
        public final String use;
        public final String next;
        public final String back;
        public final String menu;
        public final String skip;
        public final String status;
        public final String hide;
        public final String show;
        public final String sens;
        public final String fullPad;
        public final String smartPad;
        public final String prev;
        public final String nextOpt;

        public Labels(String use, String next, String back, String menu, String skip,
                      String status, String hide, String show, String sens,
                      String fullPad, String smartPad, String prev, String nextOpt) {
            this.use = use;
            this.next = next;
            this.back = back;
            this.menu = menu;
            this.skip = skip;
            this.status = status;
            this.hide = hide;
            this.show = show;
            this.sens = sens;
            this.fullPad = fullPad;
            this.smartPad = smartPad;
            this.prev = prev;
            this.nextOpt = nextOpt;
        }
    }

    private static final Labels RU = new Labels(
            "Исп.", "Далее", "Назад", "Меню", "Пропуск", "Статус",
            "Скрыть", "Кнопки", "Камера", "Все", "Авто", "◀", "▶");
    private static final Labels EN = new Labels(
            "Use", "Next", "Back", "Menu", "Skip", "Status",
            "Hide", "Controls", "Look", "Full", "Auto", "◀", "▶");
    private static final Labels JA = new Labels(
            "使う", "次へ", "戻る", "メニュー", "スキップ", "状態",
            "隠す", "操作", "感度", "全表示", "自動", "◀", "▶");
    private static final Labels PT = new Labels(
            "Usar", "Avançar", "Voltar", "Menu", "Pular", "Status",
            "Ocultar", "Botões", "Câmera", "Tudo", "Auto", "◀", "▶");
    private static final Labels FR = new Labels(
            "Util.", "Suivant", "Retour", "Menu", "Passer", "État",
            "Masquer", "Boutons", "Caméra", "Tout", "Auto", "◀", "▶");
    private static final Labels DE = new Labels(
            "Benutzen", "Weiter", "Zurück", "Menü", "Überspringen", "Status",
            "Verbergen", "Tasten", "Kamera", "Alles", "Auto", "◀", "▶");
    private static final Labels ES = new Labels(
            "Usar", "Siguiente", "Volver", "Menú", "Saltar", "Estado",
            "Ocultar", "Botones", "Cámara", "Todo", "Auto", "◀", "▶");
    private static final Labels IT = new Labels(
            "Usa", "Avanti", "Indietro", "Menu", "Salta", "Stato",
            "Nascondi", "Pulsanti", "Camera", "Tutto", "Auto", "◀", "▶");
    private static final Labels PL = new Labels(
            "Użyj", "Dalej", "Wróć", "Menu", "Pomiń", "Stan",
            "Ukryj", "Przyciski", "Kamera", "Wszystko", "Auto", "◀", "▶");
    private static final Labels TR = new Labels(
            "Kullan", "İleri", "Geri", "Menü", "Geç", "Durum",
            "Gizle", "Tuşlar", "Kamera", "Tümü", "Oto", "◀", "▶");

    private UiContext() {
    }

    /** Normalizes the game language code to a supported short tag (fallback "en"). */
    public static String normalizeLanguage(String langCode) {
        if (langCode == null) {
            return "en";
        }
        String s = langCode.trim().toLowerCase(Locale.ROOT);
        if (s.isEmpty()) {
            return "en";
        }
        int cut = s.length();
        int dash = s.indexOf('-');
        int under = s.indexOf('_');
        if (dash >= 0 && dash < cut) {
            cut = dash;
        }
        if (under >= 0 && under < cut) {
            cut = under;
        }
        String prefix = s.substring(0, cut);
        switch (prefix) {
            case "ru":
                return "ru";
            case "ja":
                return "ja";
            case "pt":
                return "pt";
            case "fr":
                return "fr";
            case "de":
                return "de";
            case "es":
                return "es";
            case "it":
                return "it";
            case "pl":
                return "pl";
            case "tr":
                return "tr";
            default:
                return "en";
        }
    }

    /** Labels strictly matching the language of the game (10 in-game languages). */
    public static Labels labels(String langCode) {
        String lang = normalizeLanguage(langCode);
        switch (lang) {
            case "ru":
                return RU;
            case "ja":
                return JA;
            case "pt":
                return PT;
            case "fr":
                return FR;
            case "de":
                return DE;
            case "es":
                return ES;
            case "it":
                return IT;
            case "pl":
                return PL;
            case "tr":
                return TR;
            default:
                return EN;
        }
    }

    /**
     * Decides how a context-driven visible-action change must affect held input.
     *
     * A held stick must survive button-only changes (e.g. WALK -> WALK|CONFIRM adds Use
     * and WALK|CONFIRM -> WALK removes it): otherwise every prompt popup would drop
     * walking. Only when a visible stick actually disappears (WALK -> TABLE/pause) is
     * held input reset.
     */
    public static int contextChangeReset(int oldActions, int newActions) {
        int sticks = ACT_LEFT_STICK | ACT_RIGHT_STICK;
        if (((oldActions & sticks) & ~newActions) != 0) {
            return RESET_ALL;
        }
        if (oldActions != newActions) {
            return RESET_BUTTONS_ONLY;
        }
        return RESET_NONE;
    }

    /**
     * Which controls the smart overlay should show for a given context.
     *
     * The game accepts direct taps for Use/Next/Back/Status/Skip/LR and its own
     * Camera Sensitivity / Invert Camera settings drive the look, so smart mode
     * only shows what a tap cannot replace:
     * - WALK: left stick + Menu + top Full/Hide;
     * - TABLE: Menu (if MENU) + top Full/Hide;
     * - TITLE/SETTINGS/dialogs: clean screen (top Full/Hide only);
     * - Back / scroll arrows only for rare BACK / HOLD_SCROLL flags.
     * The Look/Camera sensitivity button is gone.
     *
     * Non-smart (full) mode restores the classic complete gamepad.
     */
    public static int visibleActions(int ctx, boolean smartMode) {
        if (!smartMode) {
            return ACT_LEFT_STICK | ACT_RIGHT_STICK | ACT_DPAD
                    | ACT_MENU | ACT_HIDE | ACT_MODE;
        }
        int actions = ACT_HIDE | ACT_MODE;
        if ((ctx & WALK) != 0) {
            actions |= ACT_LEFT_STICK | ACT_MENU;
        } else if ((ctx & TABLE) != 0) {
            if ((ctx & MENU) != 0) {
                actions |= ACT_MENU;
            }
        }
        if ((ctx & BACK) != 0) {
            actions |= ACT_BACK;
        }
        if ((ctx & HOLD_SCROLL) != 0) {
            actions |= ACT_SCROLL;
        }
        return actions;
    }

    /** Native button bit sent while an overlay action button is held (0 = local UI action). */
    public static int actionButtonBit(int action) {
        if (action == ACT_USE || action == ACT_NEXT) {
            return NativeInput.BTN_CROSS;
        }
        if (action == ACT_MENU) {
            return NativeInput.BTN_START;
        }
        if (action == ACT_SKIP) {
            return NativeInput.BTN_START;
        }
        if (action == ACT_BACK) {
            return NativeInput.BTN_CIRCLE;
        }
        if (action == ACT_STATUS) {
            return NativeInput.BTN_TRIANGLE;
        }
        if (action == ACT_LR) {
            return NativeInput.BTN_LEFT; // caller overrides with BTN_RIGHT for the right one
        }
        if (action == ACT_SCROLL) {
            return NativeInput.BTN_UP;
        }
        return 0;
    }

    /** Snaps an arbitrary stored sensitivity to the nearest supported step. */
    public static float snapSensitivity(float value) {
        if (Float.isNaN(value) || value <= 0f) {
            return DEFAULT_SENSITIVITY;
        }
        float best = SENSITIVITIES[0];
        float bestDiff = Math.abs(value - best);
        for (int i = 1; i < SENSITIVITIES.length; i++) {
            float diff = Math.abs(value - SENSITIVITIES[i]);
            if (diff < bestDiff) {
                best = SENSITIVITIES[i];
                bestDiff = diff;
            }
        }
        return best;
    }

    /** Next sensitivity step (wraps around). */
    public static float stepSensitivity(float current) {
        float snapped = snapSensitivity(current);
        for (int i = 0; i < SENSITIVITIES.length; i++) {
            if (SENSITIVITIES[i] == snapped) {
                return SENSITIVITIES[(i + 1) % SENSITIVITIES.length];
            }
        }
        return DEFAULT_SENSITIVITY;
    }

    /** "1.0×" style formatting (locale-independent decimal point). */
    public static String formatSensitivity(float value) {
        return String.format(Locale.ROOT, "%.1f×", value);
    }

    /** Label for the camera sensitivity button, e.g. "Камера 1.0×" / "Look 1.0×". */
    public static String sensitivityLabel(Labels labels, float value) {
        Labels l = labels != null ? labels : EN;
        return l.sens + " " + formatSensitivity(value);
    }
}
