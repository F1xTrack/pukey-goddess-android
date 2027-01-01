package com.nativeruntimetest;

import android.os.ParcelFileDescriptor;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;

public final class NativeFilesSmoke {
    private static final byte[] PAYLOAD =
            "native-files-smoke".getBytes(StandardCharsets.US_ASCII);

    private static int passed = 0;
    private static int failed = 0;

    public static void main(String[] args) {
        if (args.length < 1) {
            System.err.println("usage: NativeFilesSmoke <workDir>");
            System.exit(2);
        }

        File workDir = new File(args[0]);
        if (!workDir.exists() && !workDir.mkdirs()) {
            System.err.println("cannot create work directory");
            System.exit(2);
        }

        File synthetic = new File(workDir, "native-files-smoke.bin");
        try {
            writeFile(synthetic, PAYLOAD);
        } catch (IOException e) {
            System.err.println("setup failed: " + e.getClass().getSimpleName());
            System.exit(2);
        }

        runAll(workDir, synthetic);

        System.out.println("SUMMARY passed=" + passed + " failed=" + failed);
        System.exit(failed == 0 ? 0 : 1);
    }

    private static void runAll(File workDir, File synthetic) {
        ParcelFileDescriptor first = null;
        ParcelFileDescriptor second = null;
        try {
            first = ParcelFileDescriptor.open(synthetic,
                    ParcelFileDescriptor.MODE_READ_ONLY);
            second = ParcelFileDescriptor.open(synthetic,
                    ParcelFileDescriptor.MODE_READ_ONLY);

            final int firstFd = first.getFd();
            final int secondFd = second.getFd();

            boolean mountOk = safeMount(
                    new String[] { "smoke/file.bin" },
                    new int[] { firstFd });
            check("mount-success", true, mountOk);

            // NativeFiles.mount duplicates the descriptor; closing the caller's
            // original descriptor must not invalidate the mounted entry.
            try {
                first.close();
            } catch (IOException ignored) {
            }
            check("original-descriptor-closed", true, mountOk);

            NativeFiles.unmount();
            NativeFiles.unmount();

            ParcelFileDescriptor remountDescriptor = ParcelFileDescriptor.open(
                    synthetic, ParcelFileDescriptor.MODE_READ_ONLY);
            boolean remountOk = false;
            try {
                remountOk = safeMount(
                        new String[] { "smoke/file.bin" },
                        new int[] { remountDescriptor.getFd() });
            } finally {
                try {
                    remountDescriptor.close();
                } catch (IOException ignored) {
                }
                NativeFiles.unmount();
            }
            check("remount-after-unmount", true, remountOk);

            check("null-paths", false, safeMount(null, new int[] { secondFd }));
            check("null-fds", false, safeMount(new String[] { "x" }, null));
            check("empty-arrays", false, safeMount(new String[0], new int[0]));
            check("mismatched-lengths", false, safeMount(
                    new String[] { "a" }, new int[] { secondFd, secondFd }));
            check("duplicate-paths", false, safeMount(
                    new String[] { "dup", "dup" },
                    new int[] { secondFd, secondFd }));
            check("absolute-path", false, safeMount(
                    new String[] { "/abs" }, new int[] { secondFd }));
            check("traversal-path", false, safeMount(
                    new String[] { "a/../b" }, new int[] { secondFd }));
            check("empty-path", false, safeMount(
                    new String[] { "" }, new int[] { secondFd }));
            check("negative-fd", false, safeMount(
                    new String[] { "neg" }, new int[] { -1 }));

            int closedFd = -1;
            ParcelFileDescriptor closed = ParcelFileDescriptor.open(
                    synthetic, ParcelFileDescriptor.MODE_READ_ONLY);
            closedFd = closed.getFd();
            closed.close();
            check("closed-descriptor", false, safeMount(
                    new String[] { "closed" }, new int[] { closedFd }));

        } catch (Throwable t) {
            System.out.println("FAIL harness exception="
                    + t.getClass().getSimpleName());
            failed++;
        } finally {
            if (first != null) {
                try {
                    first.close();
                } catch (IOException ignored) {
                }
            }
            if (second != null) {
                try {
                    second.close();
                } catch (IOException ignored) {
                }
            }
            NativeFiles.unmount();
            NativeFiles.unmount();
        }
    }

    private static boolean safeMount(String[] paths, int[] fds) {
        try {
            return NativeFiles.mount(paths, fds);
        } catch (Throwable t) {
            System.out.println("  exception=" + t.getClass().getSimpleName());
            return false;
        }
    }

    private static void check(String name, boolean expected, boolean actual) {
        if (actual == expected) {
            passed++;
            System.out.println("PASS " + name);
        } else {
            failed++;
            System.out.println("FAIL " + name + " expected=" + expected
                    + " actual=" + actual);
        }
    }

    private static void writeFile(File file, byte[] data) throws IOException {
        try (FileOutputStream out = new FileOutputStream(file)) {
            out.write(data);
            out.flush();
        }
    }
}