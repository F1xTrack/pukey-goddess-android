package com.nativeruntimetest;

public final class DataLayoutTest {
    private static int failures = 0;

    private static void check(boolean condition, String message) {
        if (condition) {
            System.out.println("PASS: " + message);
        } else {
            System.out.println("FAIL: " + message);
            failures++;
        }
    }

    public static void main(String[] args) {
        String[] paths = DataLayout.requiredPaths();
        check(paths.length == 6, "requiredPaths length is 6");
        check(paths[0].equals("Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.pak"), "first path");
        check(paths[5].equals("conv/schema.bin"), "schema path");

        String[] copy = paths.clone();
        paths[0] = "tampered";
        String[] again = DataLayout.requiredPaths();
        check(!again[0].equals("tampered"), "requiredPaths returns a fresh array");
        check(again.length == copy.length, "fresh array length stable");

        long[] expected = {592471391L, 390163568L, 849459L, 3485872L, 842L};
        for (int i = 0; i < 5; i++) {
            check(DataLayout.checkSize(again[i], expected[i]) == null,
                    "exact size accepted: " + again[i]);
            check(DataLayout.checkSize(again[i], expected[i] + 1) != null,
                    "wrong size rejected: " + again[i]);
            check(DataLayout.checkSize(again[i], 0L) != null,
                    "empty pak rejected: " + again[i]);
            check(DataLayout.checkSize(again[i], -1L) == null,
                    "unknown pak size is not an error result: " + again[i]);
        }

        check(DataLayout.checkSize("conv/schema.bin", 1L) == null,
                "nonempty schema accepted");
        check(DataLayout.checkSize("conv/schema.bin", 0L) != null,
                "empty schema rejected");
        check(DataLayout.checkSize("conv/schema.bin", -1L) == null,
                "unknown schema size returns null");

        if (failures == 0) {
            System.out.println("ALL TESTS PASSED");
        } else {
            System.out.println("FAILURES: " + failures);
            System.exit(1);
        }
    }
}
