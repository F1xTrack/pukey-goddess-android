package com.nativeruntimetest;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;

/** Host test for local STANDBY repair (pure Java, no Android runtime). */
public final class StandbyRepairTest {
    private static int failures = 0;
    private static File workDir;

    private static void check(String name, boolean condition) {
        if (condition) {
            System.out.println("PASS: " + name);
        } else {
            System.out.println("FAIL: " + name);
            failures++;
        }
    }

    public static void main(String[] args) {
        workDir = new File(args.length > 0 ? args[0]
                : new File(System.getProperty("java.io.tmpdir"), "standby-repair-test").getAbsolutePath());
        deleteRecursively(workDir);
        if (!workDir.mkdirs() && !workDir.isDirectory()) {
            System.err.println("cannot create work dir " + workDir);
            System.exit(2);
        }

        scenarioAllowlist();
        scenarioAllPresent();
        scenarioPartMissing();
        scenarioAllMissing();
        scenarioBadSource();
        scenarioTruncatedSource();
        scenarioConflictExistingUntouched();
        scenarioInterrupted();
        scenarioCancelledMidStream();
        scenarioSavesOutsideDataDirUntouched();

        System.out.println("SUMMARY failures=" + failures);
        if (failures != 0) {
            System.exit(1);
        }
        System.out.println("ALL TESTS PASSED");
    }

    private static void scenarioAllowlist() {
        check("COUNT is 17", StandbyRepair.COUNT == 17);
        check("PATHS length 17", StandbyRepair.PATHS.length == 17);
        check("SIZES length 17", StandbyRepair.SIZES.length == 17);
        Set<String> unique = new HashSet<>();
        long total = 0;
        boolean ok = true;
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            String p = StandbyRepair.PATHS[i];
            unique.add(p);
            total += StandbyRepair.SIZES[i];
            if (!p.startsWith("conv/Movie/Fam/STANDBY_A_TYPEA_20261014/")
                    || !p.endsWith(".mp4") || p.contains("..") || p.startsWith("/")
                    || StandbyRepair.SIZES[i] <= 0) {
                ok = false;
            }
        }
        check("allowlist paths valid and unique", ok && unique.size() == 17);
        check("allowlist total size 2335885", total == 2335885L);
    }

    private static void scenarioAllPresent() {
        File parent = new File(workDir, "all_present");
        File data = new File(parent, "pukey_data");
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            writeBytes(fileFor(data, i), sentinel(StandbyRepair.SIZES[i], (byte) 0xA5));
        }
        List<String> before = hashes(data);
        final AtomicInteger calls = new AtomicInteger();
        StandbyRepair.Source source = rel -> {
            calls.incrementAndGet();
            throw new IOException("source must not be touched");
        };
        StandbyRepair.Result r = StandbyRepair.repair(source, data, new AtomicBoolean(false));
        check("0 missing: status COMPLETE", r.status == StandbyRepair.Status.COMPLETE);
        check("0 missing: missingBefore/After 0", r.missingBefore == 0 && r.missingAfter == 0);
        check("0 missing: copied 0, source not called", r.copied == 0 && calls.get() == 0);
        check("0 missing: existing bytes unchanged", before.equals(hashes(data)));
        check("0 missing: isComplete true", StandbyRepair.isComplete(data));
    }

    private static void scenarioPartMissing() {
        File parent = new File(workDir, "part_missing");
        File data = new File(parent, "pukey_data");
        int[] missing = {1, 3, 6, 9, 12};
        Set<Integer> missingSet = new HashSet<>();
        for (int m : missing) {
            missingSet.add(m);
        }
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            if (!missingSet.contains(i)) {
                writeBytes(fileFor(data, i), sentinel(StandbyRepair.SIZES[i], (byte) 0x5C));
            }
        }
        List<String> existingBefore = new ArrayList<>();
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            if (!missingSet.contains(i)) {
                existingBefore.add(i + ":" + sha256(fileFor(data, i)));
            }
        }
        final AtomicInteger calls = new AtomicInteger();
        StandbyRepair.Source source = rel -> {
            calls.incrementAndGet();
            int idx = indexOf(rel);
            if (idx < 0) {
                throw new IOException("not allowlisted: " + rel);
            }
            return new ByteArrayInputStream(generated(StandbyRepair.SIZES[idx], idx));
        };
        StandbyRepair.Result r = StandbyRepair.repair(source, data, new AtomicBoolean(false));
        check("part missing: status REPAIRED", r.status == StandbyRepair.Status.REPAIRED);
        check("part missing: before 5 copied 5 after 0",
                r.missingBefore == 5 && r.copied == 5 && r.missingAfter == 0);
        check("part missing: source opened only missing 5", calls.get() == 5);
        List<String> existingAfter = new ArrayList<>();
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            if (!missingSet.contains(i)) {
                existingAfter.add(i + ":" + sha256(fileFor(data, i)));
            }
        }
        check("part missing: existing untouched", existingBefore.equals(existingAfter));
        boolean contentOk = true;
        for (int m : missing) {
            byte[] expected = generated(StandbyRepair.SIZES[m], m);
            byte[] actual = readAll(fileFor(data, m));
            if (!java.util.Arrays.equals(expected, actual)) {
                contentOk = false;
            }
        }
        check("part missing: copied content/size exact", contentOk);
        check("part missing: no .part leftovers", countPartFiles(data) == 0);
    }

    private static void scenarioAllMissing() {
        File parent = new File(workDir, "all_missing");
        File data = new File(parent, "pukey_data");
        if (!data.mkdirs()) {
            throw new RuntimeException("mkdirs failed");
        }
        final AtomicInteger calls = new AtomicInteger();
        StandbyRepair.Source source = rel -> {
            calls.incrementAndGet();
            int idx = indexOf(rel);
            if (idx < 0) {
                throw new IOException("not allowlisted");
            }
            return new ByteArrayInputStream(generated(StandbyRepair.SIZES[idx], idx));
        };
        StandbyRepair.Result r = StandbyRepair.repair(source, data, new AtomicBoolean(false));
        check("17 missing: status REPAIRED", r.status == StandbyRepair.Status.REPAIRED);
        check("17 missing: before 17 copied 17 after 0",
                r.missingBefore == 17 && r.copied == 17 && r.missingAfter == 0);
        check("17 missing: source calls 17", calls.get() == 17);
        check("17 missing: isComplete true", StandbyRepair.isComplete(data));
        boolean sizes = true;
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            File f = fileFor(data, i);
            if (!f.isFile() || f.length() != StandbyRepair.SIZES[i]) {
                sizes = false;
            }
        }
        check("17 missing: all target paths/sizes correct", sizes);
        check("17 missing: no .part leftovers", countPartFiles(data) == 0);
    }

    private static void scenarioBadSource() {
        File parent = new File(workDir, "bad_source");
        File data = new File(parent, "pukey_data");
        int[] missing = {0, 5, 16};
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            if (i != missing[0] && i != missing[1] && i != missing[2]) {
                writeBytes(fileFor(data, i), sentinel(StandbyRepair.SIZES[i], (byte) 0x11));
            }
        }
        List<String> before = hashesExcept(data, missing);
        final AtomicInteger calls = new AtomicInteger();
        StandbyRepair.Source source = rel -> {
            int n = calls.incrementAndGet();
            if (n >= 2) {
                throw new IOException("boom");
            }
            int idx = indexOf(rel);
            return new ByteArrayInputStream(generated(StandbyRepair.SIZES[idx], idx));
        };
        StandbyRepair.Result r = StandbyRepair.repair(source, data, new AtomicBoolean(false));
        check("bad source: status ERROR", r.status == StandbyRepair.Status.ERROR);
        check("bad source: copied 1, missingAfter 2",
                r.copied == 1 && r.missingAfter == 2 && r.missingBefore == 3);
        check("bad source: existing untouched", before.equals(hashesExcept(data, missing)));
        check("bad source: no .part leftovers", countPartFiles(data) == 0);
        check("bad source: first file published valid",
                fileFor(data, 0).isFile()
                        && fileFor(data, 0).length() == StandbyRepair.SIZES[0]
                        && java.util.Arrays.equals(
                                readAll(fileFor(data, 0)),
                                generated(StandbyRepair.SIZES[0], 0)));
    }

    private static void scenarioTruncatedSource() {
        File parent = new File(workDir, "truncated_source");
        File data = new File(parent, "pukey_data");
        if (!data.mkdirs()) {
            throw new RuntimeException("mkdirs failed");
        }
        StandbyRepair.Source source = rel -> {
            int idx = indexOf(rel);
            byte[] full = generated(StandbyRepair.SIZES[idx], idx);
            return new ByteArrayInputStream(java.util.Arrays.copyOf(full, full.length - 10));
        };
        StandbyRepair.Result r = StandbyRepair.repair(source, data, new AtomicBoolean(false));
        check("truncated source: status ERROR", r.status == StandbyRepair.Status.ERROR);
        check("truncated source: nothing published", r.copied == 0 && r.missingAfter == 17);
        check("truncated source: no target files", countTargetFiles(data) == 0);
        check("truncated source: no .part leftovers", countPartFiles(data) == 0);
    }

    private static void scenarioConflictExistingUntouched() {
        File parent = new File(workDir, "conflict");
        File data = new File(parent, "pukey_data");
        File bad = fileFor(data, 0);
        writeBytes(bad, sentinel(10L, (byte) 0x77));
        long badMtime = bad.lastModified();
        StandbyRepair.Source source = rel -> {
            int idx = indexOf(rel);
            return new ByteArrayInputStream(generated(StandbyRepair.SIZES[idx], idx));
        };
        StandbyRepair.Result r = StandbyRepair.repair(source, data, new AtomicBoolean(false));
        check("conflict: status ERROR", r.status == StandbyRepair.Status.ERROR);
        check("conflict: wrong-size existing counted missing",
                r.missingBefore == 17 && r.missingAfter == 1 && r.copied == 16);
        check("conflict: existing wrong-size file byte-identical",
                bad.isFile() && bad.length() == 10L
                        && sha256(bad).equals(sha256Bytes(sentinel(10L, (byte) 0x77))));
        check("conflict: no overwrite timestamp changed", bad.lastModified() == badMtime);
        check("conflict: no .part leftovers", countPartFiles(data) == 0);
    }

    private static void scenarioInterrupted() {
        File parent = new File(workDir, "interrupted");
        File data = new File(parent, "pukey_data");
        if (!data.mkdirs()) {
            throw new RuntimeException("mkdirs failed");
        }
        final AtomicInteger calls = new AtomicInteger();
        StandbyRepair.Source source = rel -> {
            calls.incrementAndGet();
            return new ByteArrayInputStream(generated(1, 0));
        };
        AtomicBoolean cancelled = new AtomicBoolean(true);
        StandbyRepair.Result r = StandbyRepair.repair(source, data, cancelled);
        check("pre-cancelled: status CANCELLED", r.status == StandbyRepair.Status.CANCELLED);
        check("pre-cancelled: copied 0, missingAfter 17",
                r.copied == 0 && r.missingAfter == 17);
        check("pre-cancelled: source not opened", calls.get() == 0);
        check("pre-cancelled: no files", countTargetFiles(data) == 0 && countPartFiles(data) == 0);
    }

    private static void scenarioCancelledMidStream() {
        File parent = new File(workDir, "cancel_mid");
        File data = new File(parent, "pukey_data");
        if (!data.mkdirs()) {
            throw new RuntimeException("mkdirs failed");
        }
        final AtomicBoolean cancelled = new AtomicBoolean(false);
        final int idx = 3;
        StandbyRepair.Source source = rel -> {
            final byte[] full = generated(StandbyRepair.SIZES[idx], idx);
            return new InputStream() {
                private int pos = 0;
                @Override
                public int read() {
                    return pos < full.length ? (full[pos++] & 0xFF) : -1;
                }
                @Override
                public int read(byte[] b, int off, int len) {
                    int n = Math.min(len, Math.min(4096, full.length - pos));
                    if (n <= 0) {
                        return -1;
                    }
                    System.arraycopy(full, pos, b, off, n);
                    pos += n;
                    cancelled.set(true);
                    return n;
                }
            };
        };
        // Only the first target would be opened; cancellation is set during first read.
        StandbyRepair.Result r = StandbyRepair.repair(source, data, cancelled);
        check("mid-cancel: status CANCELLED", r.status == StandbyRepair.Status.CANCELLED);
        check("mid-cancel: nothing published", r.copied == 0 && r.missingAfter == 17);
        check("mid-cancel: no target files", countTargetFiles(data) == 0);
        check("mid-cancel: .part removed", countPartFiles(data) == 0);
    }

    private static void scenarioSavesOutsideDataDirUntouched() {
        File parent = new File(workDir, "saves");
        File data = new File(parent, "pukey_data");
        if (!data.mkdirs() && !parent.isDirectory()) {
            throw new RuntimeException("mkdirs failed");
        }
        writeBytes(new File(parent, "save.dat"), sentinel(4096L, (byte) 0x3C));
        writeBytes(new File(parent, "save_challenge.dat"), sentinel(1024L, (byte) 0x4D));
        writeBytes(new File(parent, "trophies.dat"), sentinel(256L, (byte) 0xEE));
        String s1 = sha256(new File(parent, "save.dat"));
        String s2 = sha256(new File(parent, "save_challenge.dat"));
        String s3 = sha256(new File(parent, "trophies.dat"));
        writeBytes(fileFor(data, 5), sentinel(StandbyRepair.SIZES[5], (byte) 0x22));
        String existingData = sha256(fileFor(data, 5));
        StandbyRepair.Source source = rel -> {
            int idx = indexOf(rel);
            return new ByteArrayInputStream(generated(StandbyRepair.SIZES[idx], idx));
        };
        StandbyRepair.Result r = StandbyRepair.repair(source, data, new AtomicBoolean(false));
        check("saves: repair completed", r.status == StandbyRepair.Status.REPAIRED
                && r.copied == 16 && r.missingAfter == 0);
        check("saves: save.dat unchanged",
                sha256(new File(parent, "save.dat")).equals(s1));
        check("saves: save_challenge.dat unchanged",
                sha256(new File(parent, "save_challenge.dat")).equals(s2));
        check("saves: trophies.dat unchanged",
                sha256(new File(parent, "trophies.dat")).equals(s3));
        check("saves: existing data file unchanged",
                sha256(fileFor(data, 5)).equals(existingData));
        check("saves: no extra files in parent", parent.listFiles() != null
                && parent.listFiles().length == 4);
    }

    // ------------------------------------------------------------------ helpers

    private static File fileFor(File dataDir, int index) {
        return new File(dataDir, StandbyRepair.PATHS[index]);
    }

    private static int indexOf(String rel) {
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            if (StandbyRepair.PATHS[i].equals(rel)) {
                return i;
            }
        }
        return -1;
    }

    private static byte[] generated(long size, int seed) {
        byte[] b = new byte[(int) size];
        for (int i = 0; i < b.length; i++) {
            b[i] = (byte) ((i * 31 + seed * 17 + 7) & 0xFF);
        }
        return b;
    }

    private static byte[] sentinel(long size, byte value) {
        byte[] b = new byte[(int) size];
        java.util.Arrays.fill(b, value);
        return b;
    }

    private static void writeBytes(File f, byte[] data) {
        File parent = f.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs() && !parent.isDirectory()) {
            throw new RuntimeException("cannot create " + parent);
        }
        try (FileOutputStream out = new FileOutputStream(f, false)) {
            out.write(data);
        } catch (IOException e) {
            throw new RuntimeException(e);
        }
    }

    private static byte[] readAll(File f) {
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] b = new byte[(int) f.length()];
            int off = 0;
            while (off < b.length) {
                int n = in.read(b, off, b.length - off);
                if (n < 0) {
                    break;
                }
                off += n;
            }
            return b;
        } catch (IOException e) {
            throw new RuntimeException(e);
        }
    }

    private static String sha256(File f) {
        return sha256Bytes(readAll(f));
    }

    private static String sha256Bytes(byte[] data) {
        try {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            byte[] d = md.digest(data);
            StringBuilder sb = new StringBuilder();
            for (byte x : d) {
                sb.append(String.format("%02x", x & 0xFF));
            }
            return sb.toString();
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }

    private static List<String> hashes(File dataDir) {
        List<String> out = new ArrayList<>();
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            out.add(i + ":" + sha256(fileFor(dataDir, i)));
        }
        return out;
    }

    private static List<String> hashesExcept(File dataDir, int[] excluded) {
        Set<Integer> skip = new HashSet<>();
        for (int i : excluded) {
            skip.add(i);
        }
        List<String> out = new ArrayList<>();
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            if (!skip.contains(i)) {
                out.add(i + ":" + sha256(fileFor(dataDir, i)));
            }
        }
        return out;
    }

    private static int countPartFiles(File dir) {
        return countFiles(dir, ".part");
    }

    private static int countTargetFiles(File dir) {
        int n = 0;
        for (int i = 0; i < StandbyRepair.COUNT; i++) {
            if (fileFor(dir, i).isFile()) {
                n++;
            }
        }
        return n;
    }

    private static int countFiles(File dir, String suffix) {
        if (dir == null || !dir.isDirectory()) {
            return 0;
        }
        int n = 0;
        File[] children = dir.listFiles();
        if (children == null) {
            return 0;
        }
        for (File c : children) {
            if (c.isDirectory()) {
                n += countFiles(c, suffix);
            } else if (c.getName().endsWith(suffix)) {
                n++;
            }
        }
        return n;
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
