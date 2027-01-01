package com.nativeruntimetest;

import java.io.File;
import java.io.RandomAccessFile;
import java.util.ArrayList;
import java.util.List;

public final class SafImportSafetyTest {
    private static int failures = 0;

    private static void check(String name, boolean condition) {
        if (condition) {
            System.out.println("PASS: " + name);
        } else {
            System.out.println("FAIL: " + name);
            failures++;
        }
    }

    private static final long[] EXACT_PAK_SIZES = {
            592471391L, 390163568L, 849459L, 3485872L, 842L
    };

    private static File workDir;
    private static File dataDir;

    public static void main(String[] args) {
        workDir = new File(args.length > 0 ? args[0]
                : "build/host-saf-safety/data");
        deleteRecursively(workDir);
        if (!workDir.mkdirs() && !workDir.isDirectory()) {
            System.err.println("cannot create work dir");
            System.exit(2);
        }
        dataDir = new File(workDir, "pukey_data");

        scenarioGetDataDir();
        scenarioEmptyNotImported();
        scenarioValidImported();
        scenarioShortRead();
        scenarioIncompleteTree();
        scenarioTreeChangedAfterImport();
        scenarioCancelAndRetry();
        scenarioPreservesSaves();
        scenarioPureHelpers();
        scenarioCopyResult();

        System.out.println("SUMMARY failures=" + failures);
        if (failures != 0) {
            System.exit(1);
        }
        System.out.println("ALL TESTS PASSED");
    }

    private static void scenarioGetDataDir() {
        File base = new File(workDir, "basedir");
        check("getDataDir name", SafDataImporter.getDataDir(base).getName()
                .equals("pukey_data"));
        check("getDataDir parent", SafDataImporter.getDataDir(base).getParentFile()
                .equals(base));
    }

    private static void scenarioEmptyNotImported() {
        check("empty data dir is not imported",
                !SafDataImporter.hasImportedData(workDir));
    }

    private static void scenarioValidImported() {
        createAllRequired(dataDir);
        touch(new File(dataDir, "Paks/extra_user_file.bin"), 123L);
        touch(new File(dataDir, "conv/Font/font.bin"), 456L);
        check("valid imported data is detected",
                SafDataImporter.hasImportedData(workDir));
    }

    private static void scenarioShortRead() {
        File shortParent = new File(workDir, "short_parent");
        File shortData = new File(shortParent, "pukey_data");
        createAllRequired(shortData);
        shorten(new File(shortData, "Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.pak"), 1);
        check("short read is not reported as imported",
                !SafDataImporter.hasImportedData(shortParent));
    }

    private static void scenarioIncompleteTree() {
        File incParent = new File(workDir, "inc_parent");
        File incData = new File(incParent, "pukey_data");
        createAllRequired(incData);
        new File(incData, "Paks/global.utoc").delete();
        check("incomplete tree is not reported as imported",
                !SafDataImporter.hasImportedData(incParent));
    }

    private static void scenarioTreeChangedAfterImport() {
        File sized = new File(dataDir, "Paks/global.utoc");
        touch(sized, 843L); // expected 842
        check("changed sized file is not reported as imported",
                !SafDataImporter.hasImportedData(workDir));
        touch(sized, 842L);
        touch(new File(dataDir, "conv/schema.bin"), 1L);
        check("restored data is imported again",
                SafDataImporter.hasImportedData(workDir));
    }

    private static void scenarioCancelAndRetry() {
        File retryParent = new File(workDir, "retry_parent");
        File retryData = new File(retryParent, "pukey_data");
        createAllRequired(retryData);
        touch(new File(retryData, "Paks/global.ucas"), 100L);
        touch(new File(retryData, "Paks/global.utoc"), 0L);
        touch(new File(retryData, "Paks/global.utoc.part"), 10L);
        check("partial import is not reported as imported",
                !SafDataImporter.hasImportedData(retryParent));
        touch(new File(retryData, "Paks/global.ucas"), 3485872L);
        touch(new File(retryData, "Paks/global.utoc"), 842L);
        new File(retryData, "Paks/global.utoc.part").delete();
        check("retry after repair is reported as imported",
                SafDataImporter.hasImportedData(retryParent));
    }

    private static void scenarioPreservesSaves() {
        File savesParent = new File(workDir, "saves_parent");
        File savesData = new File(savesParent, "pukey_data");
        File savesDir = new File(savesParent, "saves");
        if (!savesDir.mkdirs()) {
            System.err.println("saves dir create failed");
        }
        File saveFile = new File(savesDir, "user_save.sav");
        touch(saveFile, 777L);
        long before = saveFile.length();
        createAllRequired(savesData);
        check("saves file size unchanged after import",
                saveFile.length() == before);
        check("saves file still exists", saveFile.isFile());
        check("imported data valid", SafDataImporter.hasImportedData(savesParent));
    }

    private static void scenarioPureHelpers() {
        check("isValidDocumentName accepts normal name",
                SafImportValidation.isValidDocumentName("schema.bin"));
        check("isValidDocumentName rejects traversal",
                !SafImportValidation.isValidDocumentName("../x"));
        check("isValidDocumentName rejects slash",
                !SafImportValidation.isValidDocumentName("a/b"));
        check("isValidDocumentName rejects empty",
                !SafImportValidation.isValidDocumentName(""));

        check("isAllowedSubdirectory allows Font under conv",
                SafImportValidation.isAllowedSubdirectory("conv", "Font"));
        check("isAllowedSubdirectory rejects unknown conv subdir",
                !SafImportValidation.isAllowedSubdirectory("conv", "Other"));
        check("isAllowedSubdirectory allows any under Paks",
                SafImportValidation.isAllowedSubdirectory("Paks", "Anything"));

        check("segmentCount root file", SafImportValidation.segmentCount("Paks/a.bin") == 2);
        check("segmentCount nested", SafImportValidation.segmentCount("Paks/a/b/c.bin") == 4);

        check("shouldSkipExistingFile true on matching size",
                SafImportValidation.shouldSkipExistingFile(true, 10L, 10L));
        check("shouldSkipExistingFile false on size mismatch",
                !SafImportValidation.shouldSkipExistingFile(true, 9L, 10L));
        check("shouldSkipExistingFile false on unknown size",
                !SafImportValidation.shouldSkipExistingFile(true, 10L, -1L));
        check("shouldSkipExistingFile false when dest missing",
                !SafImportValidation.shouldSkipExistingFile(false, 0L, 10L));

        check("copiedSizeMatches true on unknown size",
                SafImportValidation.copiedSizeMatches(-1L, 5L));
        check("copiedSizeMatches true on exact size",
                SafImportValidation.copiedSizeMatches(5L, 5L));
        check("copiedSizeMatches false on mismatch",
                !SafImportValidation.copiedSizeMatches(5L, 4L));
    }

    private static void scenarioCopyResult() {
        check("copyEntrySucceeded full success",
                SafImportValidation.copyEntrySucceeded(true, false, 10L, 10L, true, 10L));
        check("copyEntrySucceeded fails on short read",
                !SafImportValidation.copyEntrySucceeded(true, false, 9L, 10L, true, 9L));
        check("copyEntrySucceeded fails on stream error",
                !SafImportValidation.copyEntrySucceeded(false, false, 0L, 10L, true, 0L));
        check("copyEntrySucceeded fails on cancellation",
                !SafImportValidation.copyEntrySucceeded(true, true, 5L, 10L, true, 5L));
        check("copyEntrySucceeded fails on rename failure",
                !SafImportValidation.copyEntrySucceeded(true, false, 10L, 10L, false, 0L));
        check("copyEntrySucceeded fails on final size mismatch",
                !SafImportValidation.copyEntrySucceeded(true, false, 10L, 10L, true, 9L));
        check("copyEntrySucceeded allows unknown size",
                SafImportValidation.copyEntrySucceeded(true, false, 10L, -1L, true, 10L));
    }

    private static boolean containsPrefix(List<String> paths, String prefix) {
        for (String p : paths) {
            if (p.startsWith(prefix)) {
                return true;
            }
        }
        return false;
    }

    private static void createAllRequired(File dataDir) {
        if (!dataDir.isDirectory() && !dataDir.mkdirs()) {
            throw new RuntimeException("cannot create " + dataDir);
        }
        String[] required = DataLayout.requiredPaths();
        for (int i = 0; i < required.length; i++) {
            File f = new File(dataDir, required[i]);
            File parent = f.getParentFile();
            if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                throw new RuntimeException("cannot create " + parent);
            }
            long size;
            if (i < EXACT_PAK_SIZES.length) {
                size = EXACT_PAK_SIZES[i];
            } else {
                size = 1L;
            }
            touch(f, size);
        }
    }

    private static void touch(File f, long size) {
        File parent = f.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
            throw new RuntimeException("cannot create " + parent);
        }
        try {
            if (!f.exists()) {
                new RandomAccessFile(f, "rw").close();
            }
            markSparseIfWindows(f);
            try (RandomAccessFile raf = new RandomAccessFile(f, "rw")) {
                raf.setLength(size);
            }
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }

    // The importer checks only file lengths (565 MB pak, 372 MB ucas, ...),
    // not content. Extending a sparse file on NTFS allocates no clusters
    // (reads return zeros), so the fixture keeps exact logical sizes while
    // using ~0 bytes on disk instead of 4.7 GB per test run.
    private static void markSparseIfWindows(File f) {
        String os = System.getProperty("os.name", "");
        if (!os.toLowerCase(java.util.Locale.ROOT).contains("win")) {
            return;
        }
        try {
            Process p = new ProcessBuilder("fsutil", "sparse", "setflag",
                    f.getAbsolutePath()).redirectErrorStream(true).start();
            p.getInputStream().readAllBytes();
            p.waitFor();
        } catch (Exception e) {
            // fsutil unavailable: fall back to a regular (non-sparse) file.
        }
    }

    private static void shorten(File f, long delta) {
        try (RandomAccessFile raf = new RandomAccessFile(f, "rw")) {
            long len = raf.length();
            raf.setLength(Math.max(0L, len - delta));
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }

    private static void deleteRecursively(File f) {
        if (f == null || !f.exists()) {
            return;
        }
        if (f.isDirectory()) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File c : children) {
                    deleteRecursively(c);
                }
            }
        }
        f.delete();
    }
}
