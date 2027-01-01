package com.nativeruntimetest;

import java.util.HashMap;
import java.util.Map;

/**
 * Метаданные обязательного набора данных выбранной пользователем папки.
 *
 * Класс не зависит от Android/SAF и содержит только имена/размеры файлов из
 * runtime-io.md. Он не читает содержимое контейнеров и не проверяет защиту.
 */
public final class DataLayout {
    public static final String PAK_DIRECTORY = "Paks";
    public static final String CONV_DIRECTORY = "conv";
    public static final String STEAM_SUBDIR = "PUKEY_GODDESS_SHOT_TRICK";
    public static final String STEAM_PAKS_REL = "Content/Paks";
    public static final String STEAM_EXE_NAME = "PUKEY_GODDESS_SHOT_TRICK-Win64-Shipping.exe";
    public static final String STEAM_EXE_REL = "Binaries/Win64/" + STEAM_EXE_NAME;

    private static final String[] REQUIRED_PATHS = {
            "Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.pak",
            "Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.ucas",
            "Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.utoc",
            "Paks/global.ucas",
            "Paks/global.utoc",
            "conv/schema.bin"
    };

    // Точные размеры пяти Steam 1.0.2 pak-файлов. Для conv/schema.bin точного
    // размера нет; требуется только непустой файл.
    private static final Map<String, Long> EXACT_SIZES = new HashMap<>();

    static {
        EXACT_SIZES.put("Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.pak", 592471391L);
        EXACT_SIZES.put("Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.ucas", 390163568L);
        EXACT_SIZES.put("Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.utoc", 849459L);
        EXACT_SIZES.put("Paks/global.ucas", 3485872L);
        EXACT_SIZES.put("Paks/global.utoc", 842L);
    }

    private DataLayout() {
    }

    public static String[] requiredPaths() {
        return REQUIRED_PATHS.clone();
    }

    /**
     * Возвращает null, если размер совпадает с эталоном или размер неизвестен
     * (-1). Ненулевая строка — диагностика на русском. Неизвестный размер не
     * подтверждает версию; вызывающий код должен помечать его как непроверенный.
     */
    public static String checkSize(String relativePath, long actualBytes) {
        if (actualBytes == -1L) {
            return null;
        }
        if (relativePath == null) {
            return "Неизвестный относительный путь данных";
        }

        Long expected = EXACT_SIZES.get(relativePath);
        if (expected != null) {
            if (actualBytes == expected.longValue()) {
                return null;
            }
            if (actualBytes == 0L) {
                return "Пустой файл: " + relativePath
                        + " (ожидается " + expected + " байт, найдено 0)";
            }
            return "Неверный размер " + relativePath + ": ожидается "
                    + expected + " байт, найдено " + actualBytes
                    + " (другая версия данных)";
        }

        if ("conv/schema.bin".equals(relativePath)) {
            if (actualBytes <= 0L) {
                return "Пустой файл: " + relativePath;
            }
            return null;
        }

        if (actualBytes < 0L) {
            return "Неверный размер " + relativePath + ": " + actualBytes;
        }
        return "Неизвестный путь данных: " + relativePath;
    }
}
