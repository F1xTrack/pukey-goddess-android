import com.nativeruntimetest.AnalogLayout;
import com.nativeruntimetest.StickInputState;
import com.nativeruntimetest.TouchLookState;
import com.nativeruntimetest.TouchRouterLayout;
import com.nativeruntimetest.UiContext;

/**
 * Host test for the new-generation Java UI controls (no Android runtime):
 * - UiContext labels synchronization with all 10 game languages (en/ru/ja/pt/fr/de/es/it/pl/tr);
 * - button text palette (opaque bright cream text, contrast) and context-change stick policy;
 * - UiContext contextual visibility per context bit mask;
 * - TouchLookState smart tap vs drag, sensitivity scaling, multitouch, TABLE disabling.
 */
public final class MobileControlsJavaTest {
    private static int failures = 0;
    // 506522b: TouchLookState.java:23 (Java), UiContext.java:45 (overlay default),
    // pk_main.c:4838–4841 (settings at 5 and native gain). The unclipped slope was
    // 2.88 degrees for 200 logical pixels; old large-gesture clipping is not the baseline.
    private static final float V13_DEFAULT_DEG_PER_PX = 0.12f * 1.0f * 0.12f;
    private static final float TARGET_DEG_PER_PX = 5f * V13_DEFAULT_DEG_PER_PX;

    private static void check(boolean condition, String message) {
        if (condition) {
            System.out.println("PASS: " + message);
        } else {
            System.out.println("FAIL: " + message);
            failures++;
        }
    }

    private static void approx(float actual, float expected, float eps, String message) {
        check(Math.abs(actual - expected) <= eps,
                message + " (actual=" + actual + ", expected=" + expected + ")");
    }

    private static boolean hasCyrillic(String s) {
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if ((c >= '\u0400' && c <= '\u04FF')) {
                return true;
            }
        }
        return false;
    }

    private static boolean hasLatin(String s) {
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
                return true;
            }
        }
        return false;
    }

    private static boolean hasJapanese(String s) {
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if ((c >= '\u3040' && c <= '\u30FF') || (c >= '\u4E00' && c <= '\u9FFF')) {
                return true;
            }
        }
        return false;
    }

    private static boolean noCyrillic(UiContext.Labels l) {
        return !hasCyrillic(l.use) && !hasCyrillic(l.next) && !hasCyrillic(l.back)
                && !hasCyrillic(l.menu) && !hasCyrillic(l.skip) && !hasCyrillic(l.status)
                && !hasCyrillic(l.hide) && !hasCyrillic(l.show) && !hasCyrillic(l.sens)
                && !hasCyrillic(l.fullPad) && !hasCyrillic(l.smartPad);
    }

    private static boolean labelsHaveJapanese(UiContext.Labels l) {
        String[] all = {l.use, l.next, l.back, l.menu, l.skip, l.status,
                l.hide, l.show, l.sens, l.fullPad, l.smartPad};
        for (String s : all) {
            if (hasJapanese(s)) {
                return true;
            }
        }
        return false;
    }

    private static boolean noLatin(UiContext.Labels l) {
        return !hasLatin(l.use) && !hasLatin(l.next) && !hasLatin(l.back)
                && !hasLatin(l.menu) && !hasLatin(l.skip) && !hasLatin(l.status)
                && !hasLatin(l.hide) && !hasLatin(l.show) && !hasLatin(l.sens)
                && !hasLatin(l.fullPad) && !hasLatin(l.smartPad);
    }

    private static void testLabels() {
        UiContext.Labels en = UiContext.labels("en");
        check("Use".equals(en.use) && "Next".equals(en.next) && "Back".equals(en.back)
                        && "Menu".equals(en.menu) && "Skip".equals(en.skip)
                        && "Status".equals(en.status) && "Hide".equals(en.hide)
                        && "Controls".equals(en.show) && "Look".equals(en.sens)
                        && "Full".equals(en.fullPad) && "Auto".equals(en.smartPad)
                        && "◀".equals(en.prev) && "▶".equals(en.nextOpt),
                "en labels match contract");
        check(noCyrillic(en) && !labelsHaveJapanese(en), "en has no Russian/Japanese strings");
        check(!en.use.toLowerCase().contains("использ"), "en does not contain Russian 'use'");

        UiContext.Labels ru = UiContext.labels("ru");
        check("Исп.".equals(ru.use) && "Далее".equals(ru.next) && "Назад".equals(ru.back)
                        && "Меню".equals(ru.menu) && "Пропуск".equals(ru.skip)
                        && "Статус".equals(ru.status) && "Скрыть".equals(ru.hide)
                        && "Кнопки".equals(ru.show) && "Камера".equals(ru.sens)
                        && "Все".equals(ru.fullPad) && "Авто".equals(ru.smartPad)
                        && "◀".equals(ru.prev) && "▶".equals(ru.nextOpt),
                "ru labels match contract");
        check(noLatin(ru) && !labelsHaveJapanese(ru), "ru has no English/Japanese strings");
        check(!"use".equalsIgnoreCase(ru.use), "ru does not contain English 'use'");

        UiContext.Labels ja = UiContext.labels("ja");
        check("使う".equals(ja.use) && "次へ".equals(ja.next) && "戻る".equals(ja.back)
                        && "メニュー".equals(ja.menu) && "スキップ".equals(ja.skip)
                        && "状態".equals(ja.status) && "隠す".equals(ja.hide)
                        && "操作".equals(ja.show) && "感度".equals(ja.sens)
                        && "全表示".equals(ja.fullPad) && "自動".equals(ja.smartPad),
                "ja labels match contract");
        check(labelsHaveJapanese(ja) && noCyrillic(ja) && noLatin(ja), "ja labels are Japanese only");

        UiContext.Labels pt = UiContext.labels("pt");
        check("Usar".equals(pt.use) && "Avançar".equals(pt.next) && "Voltar".equals(pt.back)
                        && "Menu".equals(pt.menu) && "Pular".equals(pt.skip)
                        && "Status".equals(pt.status) && "Ocultar".equals(pt.hide)
                        && "Botões".equals(pt.show) && "Câmera".equals(pt.sens)
                        && "Tudo".equals(pt.fullPad) && "Auto".equals(pt.smartPad),
                "pt labels match contract");
        check(noCyrillic(pt) && !labelsHaveJapanese(pt), "pt has no Russian/Japanese strings");

        UiContext.Labels fr = UiContext.labels("fr");
        check("Util.".equals(fr.use) && "Suivant".equals(fr.next) && "Retour".equals(fr.back)
                        && "Menu".equals(fr.menu) && "Passer".equals(fr.skip)
                        && "État".equals(fr.status) && "Masquer".equals(fr.hide)
                        && "Boutons".equals(fr.show) && "Caméra".equals(fr.sens)
                        && "Tout".equals(fr.fullPad) && "Auto".equals(fr.smartPad),
                "fr labels match contract");
        check(noCyrillic(fr) && !labelsHaveJapanese(fr), "fr has no Russian/Japanese strings");

        UiContext.Labels de = UiContext.labels("de");
        check("Benutzen".equals(de.use) && "Weiter".equals(de.next) && "Zurück".equals(de.back)
                        && "Menü".equals(de.menu) && "Überspringen".equals(de.skip)
                        && "Status".equals(de.status) && "Verbergen".equals(de.hide)
                        && "Tasten".equals(de.show) && "Kamera".equals(de.sens)
                        && "Alles".equals(de.fullPad) && "Auto".equals(de.smartPad),
                "de labels match contract");
        check(noCyrillic(de) && !labelsHaveJapanese(de), "de has no Russian/Japanese strings");

        UiContext.Labels es = UiContext.labels("es");
        check("Usar".equals(es.use) && "Siguiente".equals(es.next) && "Volver".equals(es.back)
                        && "Menú".equals(es.menu) && "Saltar".equals(es.skip)
                        && "Estado".equals(es.status) && "Ocultar".equals(es.hide)
                        && "Botones".equals(es.show) && "Cámara".equals(es.sens)
                        && "Todo".equals(es.fullPad) && "Auto".equals(es.smartPad),
                "es labels match contract");
        check(noCyrillic(es) && !labelsHaveJapanese(es), "es has no Russian/Japanese strings");

        UiContext.Labels it = UiContext.labels("it");
        check("Usa".equals(it.use) && "Avanti".equals(it.next) && "Indietro".equals(it.back)
                        && "Menu".equals(it.menu) && "Salta".equals(it.skip)
                        && "Stato".equals(it.status) && "Nascondi".equals(it.hide)
                        && "Pulsanti".equals(it.show) && "Camera".equals(it.sens)
                        && "Tutto".equals(it.fullPad) && "Auto".equals(it.smartPad),
                "it labels match contract");
        check(noCyrillic(it) && !labelsHaveJapanese(it), "it has no Russian/Japanese strings");

        UiContext.Labels pl = UiContext.labels("pl");
        check("Użyj".equals(pl.use) && "Dalej".equals(pl.next) && "Wróć".equals(pl.back)
                        && "Menu".equals(pl.menu) && "Pomiń".equals(pl.skip)
                        && "Stan".equals(pl.status) && "Ukryj".equals(pl.hide)
                        && "Przyciski".equals(pl.show) && "Kamera".equals(pl.sens)
                        && "Wszystko".equals(pl.fullPad) && "Auto".equals(pl.smartPad),
                "pl labels match contract");
        check(noCyrillic(pl) && !labelsHaveJapanese(pl), "pl has no Russian/Japanese strings");

        UiContext.Labels tr = UiContext.labels("tr");
        check("Kullan".equals(tr.use) && "İleri".equals(tr.next) && "Geri".equals(tr.back)
                        && "Menü".equals(tr.menu) && "Geç".equals(tr.skip)
                        && "Durum".equals(tr.status) && "Gizle".equals(tr.hide)
                        && "Tuşlar".equals(tr.show) && "Kamera".equals(tr.sens)
                        && "Tümü".equals(tr.fullPad) && "Oto".equals(tr.smartPad),
                "tr labels match contract");
        check(noCyrillic(tr) && !labelsHaveJapanese(tr), "tr has no Russian/Japanese strings");

        // All 10 game languages: every label non-empty, arrows present, distinct language objects.
        String[] codes = {"en", "ru", "ja", "pt", "fr", "de", "es", "it", "pl", "tr"};
        boolean allNonEmpty = true;
        boolean distinct = true;
        for (int i = 0; i < codes.length; i++) {
            UiContext.Labels l = UiContext.labels(codes[i]);
            String[] all = {l.use, l.next, l.back, l.menu, l.skip, l.status,
                    l.hide, l.show, l.sens, l.fullPad, l.smartPad};
            for (String s : all) {
                if (s == null || s.isEmpty()) {
                    allNonEmpty = false;
                }
            }
            if (!"◀".equals(l.prev) || !"▶".equals(l.nextOpt)) {
                allNonEmpty = false;
            }
            for (int j = 0; j < i; j++) {
                if (l == UiContext.labels(codes[j])) {
                    distinct = false;
                }
            }
        }
        check(allNonEmpty, "all 10 languages have non-empty labels and ◀/▶ arrows");
        check(distinct, "all 10 languages map to distinct label tables");

        check("ru".equals(UiContext.normalizeLanguage("ru_RU")), "ru_RU normalizes to ru");
        check("ru".equals(UiContext.normalizeLanguage(" RU-ru ")), "trim/lower ru normalizes to ru");
        check("pt".equals(UiContext.normalizeLanguage("pt_BR")), "pt_BR normalizes to pt");
        check("ja".equals(UiContext.normalizeLanguage("ja-JP")), "ja-JP normalizes to ja");
        check("fr".equals(UiContext.normalizeLanguage("fr_FR")), "fr_FR normalizes to fr");
        check("de".equals(UiContext.normalizeLanguage("de_DE")), "de_DE normalizes to de");
        check("es".equals(UiContext.normalizeLanguage("es-ES")), "es-ES normalizes to es");
        check("it".equals(UiContext.normalizeLanguage("it_IT")), "it_IT normalizes to it");
        check("pl".equals(UiContext.normalizeLanguage("pl_PL")), "pl_PL normalizes to pl");
        check("tr".equals(UiContext.normalizeLanguage("tr_TR")), "tr_TR normalizes to tr");
        check("en".equals(UiContext.normalizeLanguage(null)), "null normalizes to en");
        check("en".equals(UiContext.normalizeLanguage("")), "empty normalizes to en");
        check("en".equals(UiContext.normalizeLanguage("xx")), "unsupported normalizes to en");
        check(UiContext.labels("ru_RU") == ru, "ru_RU labels equal ru labels");
        check(UiContext.labels(null) == en, "null labels equal en labels");

        check("1.0×".equals(UiContext.formatSensitivity(1.0f)), "sensitivity format 1.0×");
        check("Камера 1.0×".equals(UiContext.sensitivityLabel(ru, 1.0f)), "ru sensitivity label");
        check("Look 1.0×".equals(UiContext.sensitivityLabel(en, 1.0f)), "en sensitivity label");
        approx(UiContext.stepSensitivity(0.5f), 0.8f, 0.001f, "sensitivity step 0.5 -> 0.8");
        approx(UiContext.stepSensitivity(1.0f), 1.4f, 0.001f, "sensitivity step 1.0 -> 1.4");
        approx(UiContext.stepSensitivity(2.0f), 0.5f, 0.001f, "sensitivity step wraps 2.0 -> 0.5");
        approx(UiContext.snapSensitivity(1.1f), 1.0f, 0.001f, "snap 1.1 -> 1.0");
        approx(UiContext.snapSensitivity(0f), 1.0f, 0.001f, "snap invalid -> 1.0");
    }

    private static void testTouchLook() {
        check(TouchLookState.TAP_TIMEOUT_MS < 180L,
                "tap timeout is below 180 ms (platform stale is 200 ms)");

        // 1. Short stationary tap in walk mode: tap on UP, no look delta.
        TouchLookState s = new TouchLookState();
        s.setTouchSlopPx(10f);
        s.onDown(1, 100f, 100f, 1000L);
        s.onMove(1, 105f, 105f, 1050L);
        check(!s.isDragging(), "move 7px (<10dp) stays tap candidate");
        s.onUp(1, 106f, 106f, 1100L);
        check(s.takeTap(), "short tap emits tap on UP");
        check(s.getTapX() == 106f && s.getTapY() == 106f, "tap coordinates from UP");
        check(s.takeLookDx() == 0f && s.takeLookDy() == 0f, "tap emits no look delta");
        check(!s.takeTap(), "tap is consumed once");

        // 2. Drag >= 10dp: look deltas use the fixed Android gain, no tap.
        s.onDown(1, 100f, 100f, 2000L);
        s.onMove(1, 130f, 100f, 2050L);
        check(s.isDragging(), "move 30px (>=10dp) enters DRAG");
        float dx1 = s.takeLookDx();
        float dy1 = s.takeLookDy();
        approx(dx1, 30f * TARGET_DEG_PER_PX, 0.001f, "drag dx is 5x v1.3 default");
        approx(dy1, 0f, 0.0001f, "drag dy zero for horizontal move");
        s.onUp(1, 130f, 100f, 2100L);
        check(!s.takeTap(), "drag emits no tap on UP");
        check(s.takeLookDx() == 0f, "no leftover look after drag");

        // 3. Exact threshold: 9px stays candidate, 10px starts DRAG.
        s.onDown(2, 0f, 0f, 3000L);
        s.onMove(2, 9f, 0f, 3010L);
        check(!s.isDragging(), "9px stays below 10dp slop");
        s.onMove(2, 10f, 0f, 3020L);
        check(s.isDragging(), "10px crosses the 10dp slop");
        s.onUp(2, 10f, 0f, 3030L);
        check(!s.takeTap(), "crossed-slop release is not a tap");
        s.takeLookDx();
        s.takeLookDy();

        // 4. Multitouch: extra pointer ids are ignored, active look pointer keeps working.
        s.onDown(3, 50f, 50f, 4000L);
        s.onDown(4, 500f, 500f, 4010L);
        check(s.getLookPointerId() == 3, "first pointer owns the look gesture");
        s.onMove(4, 600f, 600f, 4020L);
        check(s.takeLookDx() == 0f && s.takeLookDy() == 0f, "other pointer produces no look delta");
        s.onUp(4, 600f, 600f, 4030L);
        check(s.getLookPointerId() == 3, "other pointer UP does not cancel look pointer");
        s.onMove(3, 80f, 50f, 4040L);
        approx(s.takeLookDx(), 30f * TARGET_DEG_PER_PX, 0.001f,
                "look pointer still drags with second finger down");
        s.onUp(3, 80f, 50f, 4050L);
        check(!s.takeTap(), "drag after multitouch emits no tap");
        s.takeLookDx();
        s.takeLookDy();

        // 5. Non-walk (TABLE / TITLE / menus): tap is immediate on DOWN, no look/swipe.
        s.setWalkMode(false);
        s.onDown(5, 10f, 20f, 5000L);
        check(s.takeTap(), "non-walk emits tap immediately on DOWN");
        check(s.getTapX() == 10f && s.getTapY() == 20f, "non-walk tap uses DOWN coordinates");
        s.onMove(5, 400f, 400f, 5010L);
        check(s.takeLookDx() == 0f && s.takeLookDy() == 0f, "non-walk (TABLE) produces no look delta");
        s.onUp(5, 400f, 400f, 5020L);
        check(!s.takeTap(), "non-walk UP does not emit a second tap");

        // 6. Cancel drops the gesture without tap or look.
        s.setWalkMode(true);
        s.onDown(6, 0f, 0f, 6000L);
        s.onUp(6, 0f, 0f, 6100L);
        check(s.takeTap(), "tap before cancel sanity");
        s.onDown(7, 0f, 0f, 6200L);
        s.onMove(7, 40f, 40f, 6250L);
        s.cancel();
        s.onUp(7, 40f, 40f, 6300L);
        check(!s.takeTap(), "cancel suppresses tap");
        check(s.getLookPointerId() == -1 && !s.isDragging(), "cancel clears gesture state");
        check(s.takeLookDx() == 0f && s.takeLookDy() == 0f, "cancel drops pending look deltas");

        // 7. Long press (> tap timeout) without movement is not a tap.
        s.onDown(8, 0f, 0f, 7000L);
        s.onUp(8, 0f, 0f, 7300L);
        check(!s.takeTap(), "press > tap timeout without drag is not a tap");

    }

    private static void testSwipeGainAndBounds() {
        for (int steps : new int[]{1, 4, 20}) {
            TouchLookState s = new TouchLookState();
            s.onDown(9, 0f, 0f, 0L);
            float dx = 0f;
            for (int i = 1; i <= steps; i++) {
                s.onMove(9, 200f * i / steps, 0f, 10L * i);
                dx += s.takeLookDx();
            }
            approx(dx, 200f * TARGET_DEG_PER_PX, 0.001f,
                    "200 px sampled in " + steps + " MOVE(s) is 5x v1.3 default");

            s.reset();
            s.onDown(9, 0f, 1080f, 0L);
            for (int i = 1; i <= steps; i++) {
                s.onMove(9, 1920f * i / steps, 1080f * (steps - i) / steps, 10L * i);
            }
            approx(s.takeLookDx(), 1920f * TARGET_DEG_PER_PX, 0.002f,
                    "full-width diagonal X in " + steps + " MOVE(s)");
            approx(s.takeLookDy(), -1080f * TARGET_DEG_PER_PX, 0.002f,
                    "full-height diagonal Y in " + steps + " MOVE(s)");
        }

        TouchLookState s = new TouchLookState();
        s.onDown(9, Float.NaN, 10f, 0L);
        check(s.getLookPointerId() == -1, "invalid DOWN does not capture the camera");
        s.onDown(9, 100f, 100f, 10L);
        s.onMove(9, 5000f, 100f, 20L);
        s.onMove(9, 110f, Float.POSITIVE_INFINITY, 21L);
        s.onMove(9, Float.NaN, 100f, 22L);
        check(s.takeLookDx() == 0f && s.takeLookDy() == 0f && !s.isDragging(),
                "out-of-viewport and non-finite MOVE do not move or poison camera");
        s.onMove(9, 150f, 100f, 30L);
        s.onUp(9, 300f, 100f, 40L);
        approx(s.takeLookDx(), 200f * TARGET_DEG_PER_PX, 0.001f,
                "initial MOVE and last UP sample preserve full travel");
        check(!s.takeTap() && s.getLookPointerId() == -1, "drag UP releases pointer without tap");

        s.onDown(9, 100f, 100f, 50L);
        s.onUp(9, 300f, 100f, 60L);
        approx(s.takeLookDx(), 200f * TARGET_DEG_PER_PX, 0.001f,
                "fast DOWN -> distant UP is a drag even without MOVE");
        check(!s.takeTap(), "distant UP is not a tap");
        s.onDown(9, 100f, 100f, 70L);
        s.onUp(9, Float.NEGATIVE_INFINITY, 100f, 80L);
        check(!s.takeTap() && s.getLookPointerId() == -1, "invalid UP releases pointer without tap");
    }

    /** Slide-off-a-button fix in StickInputState: leaving a button releases it. */
    private static void testStickButtonSlideOff() {
        StickInputState st = new StickInputState();
        st.setGeometry(0f, 0f, 1f, -10000f, -10000f, 1f);
        int cross = 1 << 4;
        check(st.onPointerDown(30, 0f, 0f, cross), "button DOWN captured");
        check(st.getMask() == cross, "button DOWN sets mask");
        st.onPointerMove(30, 500f, 500f, 0);
        check(st.getMask() == 0 && st.isButtonPointer(30),
                "sliding off the button releases it (mask 0) but keeps pointer tracked");
        st.onPointerMove(30, 0f, 0f, cross);
        check(st.getMask() == cross, "sliding back onto the button presses it again");
        st.onPointerUp(30);
        check(st.getMask() == 0 && !st.isButtonPointer(30), "button UP clears pointer and mask");
    }

    // ------------------------------------------------------------------ multitouch router

    private static final class FakeSink implements TouchRouterLayout.Sink {
        final StickInputState sticks = new StickInputState();
        final TouchLookState look = new TouchLookState();
        boolean collapsedMode;
        float cl, ct, cr, cb;
        int collapsedPointer = -1;
        int showFires;
        int cancels;
        int worldDowns;
        int taps;

        FakeSink() {
            sticks.setGeometry(200f, 800f, 100f, -5000f, -5000f, 1f);
            look.setTouchSlopPx(10f);
            look.setWalkMode(true);
        }

        private boolean inCollapsed(float x, float y) {
            return x >= cl && x <= cr && y >= ct && y <= cb;
        }

        @Override
        public boolean overlayDown(int pointerId, float x, float y, long timeMs) {
            if (collapsedMode) {
                if (inCollapsed(x, y)) {
                    collapsedPointer = pointerId;
                    return true;
                }
                return false;
            }
            return sticks.onPointerDown(pointerId, x, y, 0);
        }

        @Override
        public void overlayMove(int pointerId, float x, float y, long timeMs) {
            if (collapsedMode) {
                return;
            }
            sticks.onPointerMove(pointerId, x, y, 0);
        }

        @Override
        public void overlayUp(int pointerId, float x, float y, long timeMs) {
            if (collapsedMode) {
                if (pointerId == collapsedPointer && inCollapsed(x, y)) {
                    showFires++;
                }
                collapsedPointer = -1;
                return;
            }
            sticks.onPointerUp(pointerId);
        }

        @Override
        public void worldDown(int pointerId, float x, float y, long timeMs) {
            worldDowns++;
            look.onDown(pointerId, x, y, timeMs);
        }

        @Override
        public void worldMove(int pointerId, float x, float y, long timeMs) {
            look.onMove(pointerId, x, y, timeMs);
        }

        @Override
        public void worldUp(int pointerId, float x, float y, long timeMs) {
            look.onUp(pointerId, x, y, timeMs);
            if (look.takeTap()) {
                taps++;
            }
        }

        @Override
        public void cancelAll() {
            cancels++;
            collapsedPointer = -1;
            sticks.onCancel();
            look.cancel();
        }

        float takeLookDx() {
            return look.takeLookDx();
        }

        float takeLookDy() {
            return look.takeLookDy();
        }
    }

    private static void testRouterMultitouch() {
        TouchRouterLayout.RouterCore core = new TouchRouterLayout.RouterCore();
        FakeSink sink = new FakeSink();

        // A. stick -> camera: pointer 0 on the stick, pointer 1 swipes the camera.
        core.down(sink, 0, 250f, 800f, 0L);
        check(core.laneOf(0) == TouchRouterLayout.LANE_OVERLAY && sink.sticks.isStickPointer(0),
                "stick pointer 0 captured in OVERLAY lane");
        approx(sink.sticks.getAxisLx(), 0.5f, 0.002f, "stick DOWN deflects 0.5 immediately");
        core.down(sink, 1, 600f, 300f, 10L);
        check(core.laneOf(1) == TouchRouterLayout.LANE_WORLD && sink.worldDowns == 1,
                "camera pointer 1 routed to WORLD lane even while stick is held");
        check(sink.look.getLookPointerId() == 1, "camera pointer owns the look gesture");
        // Simultaneous MOVE of both pointers in one event.
        core.move(sink, 0, 300f, 800f, 20L);
        core.move(sink, 1, 700f, 300f, 20L);
        approx(sink.sticks.getAxisLx(), 1.0f, 0.002f, "stick pointer keeps moving in OVERLAY lane");
        approx(sink.takeLookDx(), 100f * TARGET_DEG_PER_PX, 0.01f,
                "camera pointer produces 5x v1.3 delta in WORLD lane");
        // Lift the camera pointer only: the stick stays active.
        core.up(sink, 1, 700f, 300f, 30L);
        check(core.laneOf(1) == TouchRouterLayout.LANE_NONE, "lifted camera pointer lane cleared");
        check(sink.sticks.isStickPointer(0) && sink.sticks.hasActiveStick(),
                "lifting camera pointer does not release hold stick");
        core.move(sink, 0, 200f, 700f, 40L);
        approx(sink.sticks.getAxisLy(), -1.0f, 0.002f, "stick still works after camera lifted");
        check(sink.look.getLookPointerId() == -1, "look gesture cleared after camera up");
        core.up(sink, 0, 200f, 700f, 50L);
        check(!sink.sticks.hasActiveStick() && core.activeCount() == 0,
                "lifting stick releases only stick and leaves no lanes");

        // B. camera -> stick (reverse order) and lifting stick while camera keeps swiping.
        core.down(sink, 2, 600f, 300f, 100L);
        check(core.laneOf(2) == TouchRouterLayout.LANE_WORLD, "camera first goes to WORLD lane");
        core.move(sink, 2, 650f, 300f, 110L);
        approx(sink.takeLookDx(), 50f * TARGET_DEG_PER_PX, 0.01f, "camera drag in reverse order works");
        core.down(sink, 3, 250f, 800f, 120L);
        check(core.laneOf(3) == TouchRouterLayout.LANE_OVERLAY,
                "stick after camera still captured in OVERLAY lane");
        core.move(sink, 2, 700f, 300f, 130L);
        core.move(sink, 3, 200f, 700f, 130L);
        approx(sink.takeLookDx(), 50f * TARGET_DEG_PER_PX, 0.01f, "camera continues while stick held");
        approx(sink.sticks.getAxisLy(), -1.0f, 0.002f, "stick works while camera swipes");
        core.up(sink, 3, 200f, 700f, 140L);
        check(sink.look.getLookPointerId() == 2 && !sink.sticks.hasActiveStick(),
                "lifting stick keeps camera pointer alive");
        core.move(sink, 2, 750f, 300f, 150L);
        approx(sink.takeLookDx(), 50f * TARGET_DEG_PER_PX, 0.01f, "camera still swipes after stick lifted");
        core.up(sink, 2, 750f, 300f, 160L);
        check(core.activeCount() == 0 && sink.look.getLookPointerId() == -1,
                "all pointers lifted cleanly");

        // C. tap while holding the stick: tap delivered without disturbing the stick.
        core.down(sink, 4, 250f, 800f, 200L);
        core.down(sink, 5, 600f, 300f, 210L);
        core.up(sink, 5, 600f, 300f, 260L);
        check(sink.taps == 1, "short world tap while stick is held emits one tap");
        check(sink.sticks.isStickPointer(4) && sink.sticks.hasActiveStick(),
                "tap while holding stick keeps the stick active");
        core.up(sink, 4, 250f, 800f, 270L);

        // D. cancel resets both lanes.
        core.down(sink, 6, 250f, 800f, 300L);
        core.down(sink, 7, 600f, 300f, 310L);
        core.move(sink, 7, 680f, 300f, 320L);
        core.cancel(sink);
        check(sink.cancels == 1 && core.activeCount() == 0
                        && !sink.sticks.hasActiveStick() && sink.look.getLookPointerId() == -1,
                "ACTION_CANCEL clears both OVERLAY and WORLD lanes");
    }

    private static void testCollapsedButton() {
        float density = 2.625f;
        int width = 2400;
        int height = 1080;
        AnalogLayout.ButtonRect r = AnalogLayout.collapsedButton(width, density);
        check(r.width > 0f && r.width <= 50f * density && r.height <= 50f * density,
                "collapsed button is compact (<= 50 dp)");
        check(r.left >= 0f && r.top >= 0f && r.right() <= width && r.bottom() <= height,
                "collapsed button stays on screen");
        check(r.left > width * 0.8f && r.top < height * 0.2f,
                "collapsed button sits in the top-right corner");
        AnalogLayout.ButtonRect subtitles = new AnalogLayout.ButtonRect(
                width * 0.28f, 0f, width * 0.44f, height * 0.14f);
        check(!r.intersects(subtitles), "collapsed button clears the subtitle band");
        AnalogLayout.ButtonRect topLeft = AnalogLayout.topLeftSlot(0, density);
        check(!r.intersects(topLeft), "collapsed button does not overlap the top-left dock");

        // Collapsed tap expands the overlay; the rest of the screen stays WORLD.
        TouchRouterLayout.RouterCore core = new TouchRouterLayout.RouterCore();
        FakeSink sink = new FakeSink();
        sink.collapsedMode = true;
        sink.cl = r.left;
        sink.ct = r.top;
        sink.cr = r.right();
        sink.cb = r.bottom();
        float cx = r.centerX();
        float cy = r.centerY();
        core.down(sink, 10, cx, cy, 0L);
        check(core.laneOf(10) == TouchRouterLayout.LANE_OVERLAY,
                "tap on collapsed mini-button captured by overlay lane");
        core.up(sink, 10, cx, cy, 40L);
        check(sink.showFires == 1, "releasing collapsed mini-button expands the overlay");
        core.down(sink, 11, 500f, 500f, 50L);
        check(core.laneOf(11) == TouchRouterLayout.LANE_WORLD,
                "touches outside the collapsed mini-button go to the world lane");
        core.move(sink, 11, 560f, 500f, 60L);
        approx(sink.takeLookDx(), 60f * TARGET_DEG_PER_PX, 0.01f,
                "camera swipe still works while overlay is collapsed");
        core.up(sink, 11, 560f, 500f, 70L);
        check(sink.showFires == 1 && sink.taps == 0,
                "world swipe does not trigger the collapsed button");
    }

    private static void testVisibility() {
        int walkOnly = UiContext.visibleActions(UiContext.WALK, true);
        check((walkOnly & UiContext.ACT_LEFT_STICK) != 0, "WALK: left stick visible");
        check((walkOnly & UiContext.ACT_RIGHT_STICK) == 0, "WALK: right stick hidden");
        check((walkOnly & UiContext.ACT_DPAD) == 0, "WALK: D-pad hidden");
        check((walkOnly & UiContext.ACT_MENU) != 0, "WALK: Menu visible");
        check((walkOnly & UiContext.ACT_LOOK_SENS) == 0, "WALK: Look/Camera button removed");
        check((walkOnly & UiContext.ACT_USE) == 0, "WALK: Use hidden (direct tap handles it)");
        check((walkOnly & UiContext.ACT_STATUS) == 0, "WALK: Status hidden");
        check((walkOnly & UiContext.ACT_HIDE) != 0, "WALK: Hide visible");
        check((walkOnly & UiContext.ACT_MODE) != 0, "WALK: Auto/Full mode visible");

        int walkConfirm = UiContext.visibleActions(UiContext.WALK | UiContext.CONFIRM | UiContext.STATUS, true);
        check(walkConfirm == walkOnly,
                "WALK|CONFIRM|STATUS keeps exactly stick+Menu+top buttons (no Use/Status)");

        int table = UiContext.visibleActions(UiContext.TABLE, true);
        check((table & UiContext.ACT_LEFT_STICK) == 0 && (table & UiContext.ACT_RIGHT_STICK) == 0
                && (table & UiContext.ACT_DPAD) == 0, "TABLE: no sticks and no D-pad");
        check((table & UiContext.ACT_LOOK_SENS) == 0, "TABLE: camera sensitivity hidden");
        check((table & UiContext.ACT_MENU) == 0, "TABLE without MENU: no Menu");
        int tableMenu = UiContext.visibleActions(UiContext.TABLE | UiContext.MENU | UiContext.STATUS, true);
        check((tableMenu & UiContext.ACT_MENU) != 0, "TABLE|MENU: Menu visible");
        check((tableMenu & UiContext.ACT_STATUS) == 0, "TABLE|STATUS: Status button hidden");
        check((tableMenu & UiContext.ACT_LEFT_STICK) == 0 && (tableMenu & UiContext.ACT_RIGHT_STICK) == 0
                && (tableMenu & UiContext.ACT_DPAD) == 0, "TABLE|MENU: still no sticks/D-pad");

        int title = UiContext.visibleActions(UiContext.TITLE, true);
        check((title & UiContext.ACT_BACK) == 0 && (title & UiContext.ACT_MENU) == 0
                && (title & UiContext.ACT_LEFT_STICK) == 0 && (title & UiContext.ACT_DPAD) == 0
                && (title & UiContext.ACT_HIDE) != 0 && (title & UiContext.ACT_MODE) != 0,
                "TITLE: clean screen (only top Full/Hide)");
        int titleBack = UiContext.visibleActions(UiContext.TITLE | UiContext.BACK, true);
        check((titleBack & UiContext.ACT_BACK) != 0, "TITLE|BACK: rare Back flag shows Back");

        int lr = UiContext.visibleActions(UiContext.MENU | UiContext.LR | UiContext.BACK, true);
        check((lr & UiContext.ACT_LR) == 0, "LR: arrows removed (row tap handles options)");
        check((lr & UiContext.ACT_BACK) != 0, "BACK: Back visible when BACK flag set");
        check((lr & UiContext.ACT_LEFT_STICK) == 0, "MENU/LR/BACK: no walking stick");

        int back = UiContext.visibleActions(UiContext.BACK, true);
        check((back & UiContext.ACT_BACK) != 0, "BACK alone: Back visible");
        check((back & UiContext.ACT_LR) == 0, "BACK alone: LR hidden");

        int skip = UiContext.visibleActions(UiContext.SKIP, true);
        check((skip & UiContext.ACT_SKIP) == 0, "SKIP: Skip button removed (tap handles it)");

        int dialog = UiContext.visibleActions(UiContext.DIALOG | UiContext.CONFIRM, true);
        check((dialog & UiContext.ACT_NEXT) == 0, "DIALOG|CONFIRM: Next button removed");

        int scroll = UiContext.visibleActions(UiContext.HOLD_SCROLL, true);
        check((scroll & UiContext.ACT_SCROLL) != 0, "HOLD_SCROLL: scroll arrows visible");

        int full = UiContext.visibleActions(UiContext.WALK, false);
        check((full & UiContext.ACT_LEFT_STICK) != 0 && (full & UiContext.ACT_RIGHT_STICK) != 0
                && (full & UiContext.ACT_DPAD) != 0, "non-smart (Full) mode shows classic pad");

        check(UiContext.actionButtonBit(UiContext.ACT_USE) == 1 << 4,
                "Use maps to BTN_CROSS");
        check(UiContext.actionButtonBit(UiContext.ACT_BACK) == 1 << 5,
                "Back maps to BTN_CIRCLE");
        check(UiContext.actionButtonBit(UiContext.ACT_MENU) == 1 << 10,
                "Menu maps to BTN_START");
        check(UiContext.actionButtonBit(UiContext.ACT_STATUS) == 1 << 7,
                "Status maps to BTN_TRIANGLE");
        check(UiContext.actionButtonBit(UiContext.ACT_LOOK_SENS) == 0,
                "Look sensitivity constant stays a local action");
    }

    private static float brightness(int argb) {
        int r = (argb >> 16) & 0xFF;
        int g = (argb >> 8) & 0xFF;
        int b = argb & 0xFF;
        return 0.299f * r + 0.587f * g + 0.114f * b;
    }

    private static double channel(int c) {
        double s = c / 255.0;
        return s <= 0.03928 ? s / 12.92 : Math.pow((s + 0.055) / 1.055, 2.4);
    }

    private static double contrastRatio(int fg, int bg) {
        double lf = 0.2126 * channel((fg >> 16) & 0xFF)
                + 0.7152 * channel((fg >> 8) & 0xFF)
                + 0.0722 * channel(fg & 0xFF);
        double lb = 0.2126 * channel((bg >> 16) & 0xFF)
                + 0.7152 * channel((bg >> 8) & 0xFF)
                + 0.0722 * channel(bg & 0xFF);
        double hi = Math.max(lf, lb);
        double lo = Math.min(lf, lb);
        return (hi + 0.05) / (lo + 0.05);
    }

    private static void testButtonPalette() {
        int text = UiContext.BUTTON_TEXT_COLOR;
        int fill = UiContext.BUTTON_FILL_COLOR;
        int stroke = UiContext.BUTTON_STROKE_COLOR;
        int active = UiContext.BUTTON_STROKE_ACTIVE_COLOR;
        int shadow = UiContext.BUTTON_TEXT_SHADOW_COLOR;
        check((text >>> 24) == 0xFF, "button text color is fully opaque (alpha 255)");
        check(text == 0xFFF8F0E8, "button text color is bright cream 0xFFF8F0E8");
        check(brightness(text) > 200f,
                "button text brightness > 200 (actual=" + brightness(text) + ")");
        check((text & 0x00FFFFFF) != 0, "button text is not black");
        check(contrastRatio(text, fill) >= 7.0,
                "button text/plate contrast >= 7:1 (actual=" + contrastRatio(text, fill) + ")");
        int fillR = (fill >> 16) & 0xFF, fillG = (fill >> 8) & 0xFF, fillB = fill & 0xFF;
        check(fillR + fillG + fillB < 150, "button plate is dark (coal #18121B)");
        check((stroke >>> 24) >= 0xD0, "button stroke is clearly visible (alpha >= 0xD0)");
        check(stroke == 0xD8F2E2D8, "idle button stroke is 0xD8F2E2D8");
        check(active == 0xFFFF4B91 && (active >>> 24) == 0xFF,
                "pressed/active button stroke is opaque magenta 0xFFFF4B91");
        check((shadow >>> 24) > 0 && (shadow & 0x00FFFFFF) == 0,
                "button text shadow is semi-transparent black (contrast on light scenes)");
    }

    private static void testContextTransitions() {
        int walk = UiContext.WALK;
        int walkConfirm = UiContext.WALK | UiContext.CONFIRM;
        int walkStatus = UiContext.WALK | UiContext.STATUS;
        int walkBack = UiContext.WALK | UiContext.BACK;
        int table = UiContext.TABLE;

        int aWalk = UiContext.visibleActions(walk, true);
        int aConfirm = UiContext.visibleActions(walkConfirm, true);
        int aStatus = UiContext.visibleActions(walkStatus, true);
        int aBack = UiContext.visibleActions(walkBack, true);
        int aTable = UiContext.visibleActions(table, true);

        check(aWalk == aConfirm && aWalk == aStatus
                        && (aWalk & UiContext.ACT_LEFT_STICK) != 0,
                "WALK/WALK|CONFIRM/WALK|STATUS show the same smart controls (stick kept)");
        check((aBack & UiContext.ACT_BACK) != 0 && (aWalk & UiContext.ACT_BACK) == 0,
                "rare BACK flag adds the Back button");

        // Policy contract: button-only changes never request a full reset.
        check(UiContext.contextChangeReset(aWalk, aConfirm) == UiContext.RESET_NONE,
                "WALK -> WALK|CONFIRM is a no-op for visible controls");
        check(UiContext.contextChangeReset(aWalk, aBack) == UiContext.RESET_BUTTONS_ONLY,
                "rare Back button appearing resets buttons only, not the stick");
        check(UiContext.contextChangeReset(aBack, aWalk) == UiContext.RESET_BUTTONS_ONLY,
                "rare Back button disappearing resets buttons only, not the stick");
        check(UiContext.contextChangeReset(aWalk, aTable) == UiContext.RESET_ALL,
                "WALK -> TABLE (stick hidden) requests full reset");
        check(UiContext.contextChangeReset(aWalk, aWalk) == UiContext.RESET_NONE,
                "unchanged actions request no reset");
        check(UiContext.contextChangeReset(aConfirm, aStatus) == UiContext.RESET_NONE,
                "CONFIRM <-> STATUS swap changes nothing visible");

        // Simulate a held left stick driven by the same production decision function the
        // overlay uses in setUiContext(): WALK -> WALK|CONFIRM -> WALK keeps axes intact.
        float lx = 0.7f, ly = -0.4f, rx = 0f, ry = 0f;
        boolean stickHeld = true;
        int actions = aWalk;
        int[] steps = {aConfirm, aWalk, aStatus, aWalk};
        for (int i = 0; i < steps.length; i++) {
            int mode = UiContext.contextChangeReset(actions, steps[i]);
            if (mode == UiContext.RESET_ALL) {
                lx = 0f;
                ly = 0f;
                rx = 0f;
                ry = 0f;
                stickHeld = false;
            }
            actions = steps[i];
        }
        check(stickHeld && lx == 0.7f && ly == -0.4f && rx == 0f && ry == 0f,
                "held left stick keeps exact axes across Use/Status appear/disappear");

        // WALK -> TABLE: stick hidden -> reset to 0.
        int tableMode = UiContext.contextChangeReset(actions, aTable);
        if (tableMode == UiContext.RESET_ALL) {
            lx = 0f;
            ly = 0f;
            rx = 0f;
            ry = 0f;
            stickHeld = false;
        }
        check(tableMode == UiContext.RESET_ALL && !stickHeld && lx == 0f && ly == 0f
                        && rx == 0f && ry == 0f,
                "WALK -> TABLE resets the held stick to 0/neutral");
    }

    public static void main(String[] args) {
        testLabels();
        testButtonPalette();
        testContextTransitions();
        testTouchLook();
        testSwipeGainAndBounds();
        testStickButtonSlideOff();
        testRouterMultitouch();
        testCollapsedButton();
        testVisibility();
        if (failures == 0) {
            System.out.println("ALL MOBILE CONTROLS JAVA TESTS PASSED");
        } else {
            System.out.println("FAILURES: " + failures);
            System.exit(1);
        }
    }
}
