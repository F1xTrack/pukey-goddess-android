package com.nativeruntimetest;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.FileAlreadyExistsException;
import java.nio.file.Files;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Local repair of the 17 nested STANDBY clips missing from an already imported
 * game installation (SAF import depth limitation). Pure Java core, no Android
 * imports so it is host-testable.
 *
 * <p>Writes only absent allowlisted files under {@code files/pukey_data}.
 * Existing files (including same-size clips and saves) are never overwritten.
 * Each file is copied into {@code <name>.part}, size-checked, synced and then
 * published with an atomic same-directory rename that refuses to replace an
 * existing destination.
 */
public final class StandbyRepair {
    public static final int COUNT = 17;

    /** Allowlisted paths relative to the imported game data directory. */
    public static final String[] PATHS = {
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_01/T_FAM_STANDBY_A_TYPEA_01.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_02/T_FAM_STANDBY_A_TYPEA_02.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_03/T_FAM_STANDBY_A_TYPEA_03.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_04/T_FAM_STANDBY_A_TYPEA_04.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_05/T_FAM_STANDBY_A_TYPEA_05.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_06/T_FAM_STANDBY_A_TYPEA_06.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_07/T_FAM_STANDBY_A_TYPEA_07.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_08/T_FAM_STANDBY_A_TYPEA_08.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_09/T_FAM_STANDBY_A_TYPEA_09.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_10/T_FAM_STANDBY_A_TYPEA_10.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_11/T_FAM_STANDBY_A_TYPEA_11.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_12/T_FAM_STANDBY_A_TYPEA_12.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_13/T_FAM_STANDBY_A_TYPEA_13.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_14/T_FAM_STANDBY_A_TYPEA_14.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_15/T_FAM_STANDBY_A_TYPEA_15.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_CLOSED/T_FAM_STANDBY_A_TYPEA_CLOSE.mp4",
            "conv/Movie/Fam/STANDBY_A_TYPEA_20261014/T_FAM_STANDBY_A_TYPEA_MABATAKI/T_FAM_STANDBY_A_TYPEA_MABATAKI.mp4",
    };

    /** Sizes in bytes from the same manifest. */
    public static final long[] SIZES = {
            144193L,
            144838L,
            143917L,
            143777L,
            143654L,
            143834L,
            145864L,
            142888L,
            144014L,
            143274L,
            143906L,
            145208L,
            144584L,
            143461L,
            143189L,
            27105L,
            148179L,
    };

    public enum Status {
        /** All 17 files were already present; nothing copied. */
        COMPLETE,
        /** Missing files were copied and all 17 are now present. */
        REPAIRED,
        /** Some files were copied, others remain missing (conflict/cancel-free stop). */
        PARTIAL,
        /** Source/IO/conflict error; nothing was overwritten. */
        ERROR,
        /** Cancelled by caller or thread interruption; unfinished temp removed. */
        CANCELLED
    }

    public static final class Result {
        public final Status status;
        public final int missingBefore;
        public final int copied;
        public final int missingAfter;
        public final String message;

        public Result(Status status, int missingBefore, int copied, int missingAfter,
                      String message) {
            this.status = status;
            this.missingBefore = missingBefore;
            this.copied = copied;
            this.missingAfter = missingAfter;
            this.message = message == null ? "" : message;
        }

        public boolean allPresent() {
            return missingAfter == 0;
        }
    }

    /** Read-only source of allowlisted relative paths (SAF tree on Android). */
    public interface Source {
        InputStream open(String relativePath) throws IOException;
    }

    private StandbyRepair() {
    }

    public static boolean isPresent(File dataDir, int index) {
        if (dataDir == null || index < 0 || index >= COUNT) {
            return false;
        }
        File f = new File(dataDir, PATHS[index]);
        return f.isFile() && f.length() == SIZES[index];
    }

    public static int countMissing(File dataDir) {
        int missing = 0;
        for (int i = 0; i < COUNT; i++) {
            if (!isPresent(dataDir, i)) {
                missing++;
            }
        }
        return missing;
    }

    public static boolean isComplete(File dataDir) {
        return dataDir != null && dataDir.isDirectory() && countMissing(dataDir) == 0;
    }

    /**
     * Copies only absent allowlisted files from {@code source} into
     * {@code files/pukey_data}. Never overwrites, deletes or moves existing
     * files; leftover {@code .part} files are removed on failure/cancel.
     */
    public static Result repair(Source source, File dataDir, AtomicBoolean cancelled) {
        int before = countMissing(dataDir);
        if (dataDir == null || !dataDir.isDirectory()) {
            return new Result(Status.ERROR, before, 0, before, "Каталог данных игры недоступен");
        }
        if (source == null) {
            return new Result(Status.ERROR, before, 0, before, "Источник не задан");
        }
        if (before == 0) {
            return new Result(Status.COMPLETE, 0, 0, 0, "Все ролики STANDBY уже на месте");
        }
        if (isCancelled(cancelled)) {
            return new Result(Status.CANCELLED, before, 0, before, "Восстановление отменено");
        }

        final String baseCanon;
        try {
            baseCanon = dataDir.getCanonicalPath();
        } catch (IOException e) {
            return new Result(Status.ERROR, before, 0, before, "Каталог данных недоступен");
        }

        int copied = 0;
        String error = null;
        boolean cancelledDuring = false;

        for (int i = 0; i < COUNT; i++) {
            if (isPresent(dataDir, i)) {
                continue;
            }
            File dest = new File(dataDir, PATHS[i]);
            if (dest.exists()) {
                // Existing file of unexpected size: never overwrite.
                if (error == null) {
                    error = "Существующий файл не совпадает по размеру: " + PATHS[i];
                }
                continue;
            }
            if (isCancelled(cancelled)) {
                cancelledDuring = true;
                break;
            }

            File parent = dest.getParentFile();
            File tmp = null;
            boolean published = false;
            try {
                if (parent == null) {
                    throw new IOException("Нет каталога для " + PATHS[i]);
                }
                String destCanon = dest.getCanonicalPath();
                if (!destCanon.startsWith(baseCanon + File.separator)) {
                    throw new IOException("Путь вне каталога данных: " + PATHS[i]);
                }
                if (!parent.isDirectory() && !parent.mkdirs() && !parent.isDirectory()) {
                    throw new IOException("Не удалось создать каталог: " + PATHS[i]);
                }
                tmp = new File(parent, dest.getName() + ".part");

                long written = copyToPart(source, PATHS[i], SIZES[i], tmp, cancelled);
                if (written < 0L) {
                    cancelledDuring = true;
                    break;
                }
                if (written != SIZES[i]) {
                    throw new IOException("Размер не совпал: " + PATHS[i]);
                }
                if (dest.exists()) {
                    if (!(dest.isFile() && dest.length() == SIZES[i]) && error == null) {
                        error = "Файл уже существует с другим размером: " + PATHS[i];
                    }
                    continue;
                }
                // Same-directory rename without REPLACE_EXISTING: atomic publish,
                // fails if the destination appeared concurrently.
                Files.move(tmp.toPath(), dest.toPath());
                published = true;
                copied++;
            } catch (FileAlreadyExistsException e) {
                if (!(dest.isFile() && dest.length() == SIZES[i]) && error == null) {
                    error = "Файл уже существует с другим размером: " + PATHS[i];
                }
            } catch (IOException e) {
                if (error == null) {
                    String msg = e.getMessage();
                    error = (msg == null || msg.isEmpty()) ? ("Ошибка чтения " + PATHS[i]) : msg;
                }
                break;
            } catch (RuntimeException e) {
                if (error == null) {
                    error = "Ошибка восстановления " + PATHS[i];
                }
                break;
            } finally {
                if (!published && tmp != null && tmp.exists()) {
                    //noinspection ResultOfMethodCallIgnored
                    tmp.delete();
                }
            }
        }

        int after = countMissing(dataDir);
        if (cancelledDuring) {
            return new Result(Status.CANCELLED, before, copied, after,
                    "Восстановление отменено; скопировано " + copied);
        }
        if (after == 0) {
            return new Result(Status.REPAIRED, before, copied, 0,
                    "Восстановлено роликов: " + copied);
        }
        if (error != null) {
            return new Result(Status.ERROR, before, copied, after, error);
        }
        return new Result(Status.PARTIAL, before, copied, after,
                "Восстановлено " + copied + "; осталось " + after);
    }

    private static boolean isCancelled(AtomicBoolean cancelled) {
        return Thread.currentThread().isInterrupted()
                || (cancelled != null && cancelled.get());
    }

    /** @return copied bytes, or -1 if cancelled/interrupted. */
    private static long copyToPart(Source source, String rel, long expectedSize,
                                   File tmp, AtomicBoolean cancelled) throws IOException {
        InputStream in = source.open(rel);
        if (in == null) {
            throw new IOException("Источник не открыл " + rel);
        }
        long total = 0L;
        byte[] buf = new byte[64 * 1024];
        try (InputStream input = in; FileOutputStream out = new FileOutputStream(tmp, false)) {
            while (true) {
                if (isCancelled(cancelled)) {
                    return -1L;
                }
                int n = input.read(buf);
                if (n < 0) {
                    break;
                }
                if (n == 0) {
                    continue;
                }
                total += n;
                if (total > expectedSize) {
                    throw new IOException("Лишние данные в источнике: " + rel);
                }
                out.write(buf, 0, n);
            }
            out.flush();
            out.getFD().sync();
        }
        return total;
    }
}
