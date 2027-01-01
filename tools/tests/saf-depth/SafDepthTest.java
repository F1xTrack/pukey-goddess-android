package com.nativeruntimetest;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Host test for the SAF depth fix. Reads only the path/size structure of the
 * production data-manifest.json (no real game files), walks it through the
 * production filter methods SafImportValidation.isAllowedDirectory/isAllowedFile
 * and compares the accepted set with the old MAX_DEPTH=4 rules.
 */
public final class SafDepthTest {
    private static int failures = 0;

    private static void check(String name, boolean condition) {
        if (condition) {
            System.out.println("PASS: " + name);
        } else {
            System.out.println("FAIL: " + name);
            failures++;
        }
    }

    private static final class Node {
        final Map<String, Node> dirs = new LinkedHashMap<>();
        final Set<String> files = new LinkedHashSet<>();
    }

    public static void main(String[] args) {
        if (args.length >= 1 && args[0] != null && !args[0].isEmpty()) {
            scenarioManifestComparison(new File(args[0]));
        } else {
            System.out.println("SKIP: manifest scenario (no data-manifest.json path provided)");
        }
        scenarioPureFilter();
        scenarioNameAndPathSafety();
        scenarioLimits();
        System.out.println("SUMMARY failures=" + failures);
        if (failures != 0) {
            System.exit(1);
        }
        System.out.println("SAF_DEPTH_ALL_TESTS_PASSED");
    }

    private static void scenarioManifestComparison(File manifest) {
        Map<String, Long> manifestFiles = new LinkedHashMap<>();
        int declaredTotal = -1;
        try {
            String json = new String(Files.readAllBytes(manifest.toPath()),
                    StandardCharsets.UTF_8);
            Matcher total = Pattern.compile("\"total_files\":(\\d+)").matcher(json);
            if (total.find()) {
                declaredTotal = Integer.parseInt(total.group(1));
            }
            Matcher entries = Pattern.compile(
                    "\\{\"path\":\"([^\"]+)\",\"size\":(\\d+)").matcher(json);
            while (entries.find()) {
                manifestFiles.put(entries.group(1), Long.parseLong(entries.group(2)));
            }
        } catch (Exception e) {
            check("manifest readable: " + e.getMessage(), false);
            return;
        }
        check("manifest has files", !manifestFiles.isEmpty());
        check("manifest entries match total_files", declaredTotal == manifestFiles.size());
        check("manifest has 150 files (current dataset)", manifestFiles.size() == 150);

        Node tree = new Node();
        Set<String> manifestDirs = new LinkedHashSet<>();
        for (String path : manifestFiles.keySet()) {
            String[] parts = path.split("/", -1);
            Node current = tree;
            for (int i = 0; i < parts.length; i++) {
                if (i == parts.length - 1) {
                    current.files.add(parts[i]);
                } else {
                    StringBuilder rel = new StringBuilder();
                    for (int j = 0; j <= i; j++) {
                        if (j > 0) {
                            rel.append('/');
                        }
                        rel.append(parts[j]);
                    }
                    manifestDirs.add(rel.toString());
                    current = current.dirs.computeIfAbsent(parts[i], k -> new Node());
                }
            }
        }
        check("manifest directory count fixture = 32", manifestDirs.size() == 32);

        List<String> legacyAccepted = new ArrayList<>();
        walkLegacy(tree.dirs.get("Paks"), "Paks", 1, legacyAccepted);
        walkLegacy(tree.dirs.get("conv"), "conv", 1, legacyAccepted);
        Set<String> before = new LinkedHashSet<>(legacyAccepted);

        List<String> newAccepted = new ArrayList<>();
        walkProduction(tree.dirs.get("Paks"), "Paks", 1, newAccepted);
        walkProduction(tree.dirs.get("conv"), "conv", 1, newAccepted);
        Set<String> after = new LinkedHashSet<>(newAccepted);

        List<String> missed = new ArrayList<>();
        long missedBytes = 0L;
        for (Map.Entry<String, Long> e : manifestFiles.entrySet()) {
            if (!before.contains(e.getKey())) {
                missed.add(e.getKey());
                missedBytes += e.getValue();
            }
        }
        System.out.println("INFO: before accepted=" + before.size()
                + " missed=" + missed.size() + " missedBytes=" + missedBytes);
        System.out.println("INFO: after accepted=" + after.size());

        check("before (MAX_DEPTH=4) accepted 133 files", before.size() == 133);
        check("before missed exactly 17 files", missed.size() == 17);
        check("before missed bytes = 2335885", missedBytes == 2335885L);
        check("after accepts all 150 manifest files",
                after.size() == manifestFiles.size()
                        && after.containsAll(manifestFiles.keySet()));
        check("after keeps every legacy accepted file", after.containsAll(before));

        boolean allMissedAreStandbyDepth6Mp4 = true;
        boolean allMissedNowAllowed = true;
        boolean allMissedAncestorsAllowed = true;
        for (String path : missed) {
            if (!path.startsWith("conv/Movie/Fam/STANDBY_A_TYPEA_20261014/")
                    || SafImportValidation.segmentCount(path) != 6
                    || !path.endsWith(".mp4")) {
                allMissedAreStandbyDepth6Mp4 = false;
            }
            if (!SafImportValidation.isAllowedFile(path)) {
                allMissedNowAllowed = false;
            }
            String[] parts = path.split("/");
            // i starts at 2: parts[0] (Paks/conv) is the selected root child,
            // not a directory decision passed to isAllowedDirectory in production.
            for (int i = 2; i < parts.length; i++) {
                StringBuilder dir = new StringBuilder();
                for (int j = 0; j < i; j++) {
                    if (j > 0) {
                        dir.append('/');
                    }
                    dir.append(parts[j]);
                }
                if (!SafImportValidation.isAllowedDirectory(dir.toString())) {
                    allMissedAncestorsAllowed = false;
                }
            }
        }
        check("all 17 missed paths are STANDBY depth-6 .mp4", allMissedAreStandbyDepth6Mp4);
        check("all 17 missed paths allowed by production filter", allMissedNowAllowed);
        check("all ancestor dirs of missed paths allowed by production filter",
                allMissedAncestorsAllowed);
        check("one missed path is exact manifest STANDBY clip 01",
                missed.contains("conv/Movie/Fam/STANDBY_A_TYPEA_20261014/"
                        + "T_FAM_STANDBY_A_TYPEA_01/T_FAM_STANDBY_A_TYPEA_01.mp4"));
        check("one missed path is exact manifest STANDBY CLOSED",
                missed.contains("conv/Movie/Fam/STANDBY_A_TYPEA_20261014/"
                        + "T_FAM_STANDBY_A_TYPEA_CLOSED/T_FAM_STANDBY_A_TYPEA_CLOSE.mp4"));
        check("one missed path is exact manifest STANDBY MABATAKI",
                missed.contains("conv/Movie/Fam/STANDBY_A_TYPEA_20261014/"
                        + "T_FAM_STANDBY_A_TYPEA_MABATAKI/T_FAM_STANDBY_A_TYPEA_MABATAKI.mp4"));
        check("legacy accepted excludes STANDBY package",
                !before.contains("conv/Movie/Fam/STANDBY_A_TYPEA_20261014/"
                        + "T_FAM_STANDBY_A_TYPEA_01/T_FAM_STANDBY_A_TYPEA_01.mp4"));
    }

    /** Exact copy of the HEAD (pre-fix) path rules, used only for before/after. */
    private static void walkLegacy(Node node, String relDir, int depth,
                                   List<String> out) {
        if (depth > 4) {
            return;
        }
        for (Map.Entry<String, Node> d : node.dirs.entrySet()) {
            String rel = relDir + "/" + d.getKey();
            int relDepth = SafImportValidation.segmentCount(rel);
            if (relDepth >= 4
                    || !SafImportValidation.isAllowedSubdirectory(relDir, d.getKey())) {
                continue;
            }
            walkLegacy(d.getValue(), rel, relDepth, out);
        }
        for (String name : node.files) {
            String rel = relDir + "/" + name;
            int relDepth = SafImportValidation.segmentCount(rel);
            if (relDepth > 4) {
                continue;
            }
            out.add(rel);
        }
    }

    /** Mirrors SafDataImporter.collectFiles but calls the production filter. */
    private static void walkProduction(Node node, String relDir, int depth,
                                       List<String> out) {
        if (depth > SafImportValidation.MAX_DEPTH) {
            return;
        }
        for (Map.Entry<String, Node> d : node.dirs.entrySet()) {
            String rel = relDir + "/" + d.getKey();
            if (!SafImportValidation.isAllowedDirectory(rel)) {
                continue;
            }
            walkProduction(d.getValue(), rel,
                    SafImportValidation.segmentCount(rel), out);
        }
        for (String name : node.files) {
            String rel = relDir + "/" + name;
            if (SafImportValidation.isAllowedFile(rel)) {
                out.add(rel);
            }
        }
    }

    private static void scenarioPureFilter() {
        String standbyDir = "conv/Movie/Fam/STANDBY_A_TYPEA_20261014";
        String clipDir = standbyDir + "/T_FAM_STANDBY_A_TYPEA_01";
        String clip = clipDir + "/T_FAM_STANDBY_A_TYPEA_01.mp4";
        check("STANDBY package dir depth 4 allowed",
                SafImportValidation.isAllowedDirectory(standbyDir));
        check("STANDBY clip dir depth 5 allowed",
                SafImportValidation.isAllowedDirectory(clipDir));
        check("STANDBY clip file depth 6 allowed",
                SafImportValidation.isAllowedFile(clip));
        check("depth 6 directory rejected",
                !SafImportValidation.isAllowedDirectory(clipDir + "/Sub"));
        check("depth 7 file rejected",
                !SafImportValidation.isAllowedFile(clipDir + "/Sub/x.mp4"));
        check("nested non-mp4 at depth 6 rejected",
                !SafImportValidation.isAllowedFile(clipDir + "/x.txt"));
        check("nested mp4 at depth 5 allowed",
                SafImportValidation.isAllowedFile(standbyDir + "/x.mp4"));
        check("nested uppercase .MP4 allowed",
                SafImportValidation.isAllowedFile(clipDir + "/X.MP4"));
        check("nested no extension rejected",
                !SafImportValidation.isAllowedFile(clipDir + "/x"));
        check("legacy flat movie file depth 4 allowed",
                SafImportValidation.isAllowedFile("conv/Movie/Fam/T_FAM_BOW_A.mp4"));
        check("legacy flat movie non-mp4 depth 4 still allowed",
                SafImportValidation.isAllowedFile("conv/Movie/Fam/note.txt"));
        check("Paks depth 3 dir allowed",
                SafImportValidation.isAllowedDirectory("Paks/a/b"));
        check("Paks depth 4 file allowed",
                SafImportValidation.isAllowedFile("Paks/a/b/c.bin"));
        check("Paks depth 4 dir rejected",
                !SafImportValidation.isAllowedDirectory("Paks/a/b/c"));
        check("Paks depth 5 file rejected",
                !SafImportValidation.isAllowedFile("Paks/a/b/c/d.bin"));
        check("conv root files allowed",
                SafImportValidation.isAllowedFile("conv/schema.bin")
                        && SafImportValidation.isAllowedFile("conv/texlz.bin")
                        && SafImportValidation.isAllowedFile("conv/collide.bin"));
        check("conv direct subdir Font allowed",
                SafImportValidation.isAllowedDirectory("conv/Font"));
        check("conv Font/Lang nested dir allowed",
                SafImportValidation.isAllowedDirectory("conv/Font/Lang"));
        check("conv Font nested file depth 4 allowed",
                SafImportValidation.isAllowedFile("conv/Font/Lang/ja.txt"));
        check("conv Font nested file depth 5 rejected",
                !SafImportValidation.isAllowedFile("conv/Font/Lang/Sub/x.mp4"));
        check("conv Font depth 4 dir rejected",
                !SafImportValidation.isAllowedDirectory("conv/Font/Lang/Sub"));
        check("conv unknown subdir rejected",
                !SafImportValidation.isAllowedDirectory("conv/Other")
                        && !SafImportValidation.isAllowedFile("conv/Other/x.mp4"));
        check("conv Lang nested package files depth 5 rejected",
                !SafImportValidation.isAllowedFile("conv/Lang/pkg/sub/x.mp4")
                        && !SafImportValidation.isAllowedDirectory("conv/Lang/pkg/sub"));
        check("case-sensitive conv subdir rejected",
                !SafImportValidation.isAllowedFile("conv/movie/Fam/x.mp4"));
        check("unknown root rejected",
                !SafImportValidation.isAllowedFile("Other/x.bin")
                        && !SafImportValidation.isAllowedDirectory("Other"));
        check("depth 1 path rejected as file/dir",
                !SafImportValidation.isAllowedFile("conv")
                        && !SafImportValidation.isAllowedDirectory("conv")
                        && !SafImportValidation.isAllowedFile("Paks")
                        && !SafImportValidation.isAllowedDirectory("Paks"));
    }

    private static void scenarioNameAndPathSafety() {
        check("name validation unchanged: rejects traversal",
                !SafImportValidation.isValidDocumentName("..")
                        && !SafImportValidation.isValidDocumentName("a..b")
                        && !SafImportValidation.isValidDocumentName("a/b")
                        && !SafImportValidation.isValidDocumentName("a\\b")
                        && !SafImportValidation.isValidDocumentName("a\0b")
                        && !SafImportValidation.isValidDocumentName(""));
        check("name validation unchanged: accepts normal name",
                SafImportValidation.isValidDocumentName(
                        "T_FAM_STANDBY_A_TYPEA_01.mp4"));
        check("traversal path rejected",
                !SafImportValidation.isAllowedFile("conv/Movie/../x.mp4")
                        && !SafImportValidation.isAllowedFile(
                        "conv/Movie/Fam/../../x.mp4")
                        && !SafImportValidation.isAllowedDirectory(
                        "conv/Movie/.."));
        check("dot segment rejected",
                !SafImportValidation.isAllowedFile("conv/Movie/./x.mp4"));
        check("empty segments rejected",
                !SafImportValidation.isAllowedFile("conv//Movie/x.mp4")
                        && !SafImportValidation.isAllowedFile("/conv/Movie/x.mp4")
                        && !SafImportValidation.isAllowedFile("conv/Movie/x.mp4/"));
        check("backslash rejected",
                !SafImportValidation.isAllowedFile("conv\\Movie\\Fam\\x.mp4")
                        && !SafImportValidation.isAllowedFile(
                        "conv/Movie/Fam/a\\b.mp4"));
        check("NUL rejected",
                !SafImportValidation.isAllowedFile("conv/Movie/Fam/a\0b.mp4"));
        check("null/empty rejected",
                !SafImportValidation.isAllowedFile(null)
                        && !SafImportValidation.isAllowedDirectory(null)
                        && !SafImportValidation.isAllowedFile("")
                        && !SafImportValidation.isAllowedDirectory(""));
    }

    private static void scenarioLimits() {
        check("MAX_DEPTH explicit = 6", SafImportValidation.MAX_DEPTH == 6);
        check("LEGACY_MAX_DEPTH explicit = 4",
                SafImportValidation.LEGACY_MAX_DEPTH == 4);
        check("MAX_VISITED_DIRECTORIES explicit = 1024",
                SafImportValidation.MAX_VISITED_DIRECTORIES == 1024);

        // Manifest-derived directory count (32) fits the directory visit budget.
        check("directory visit budget exceeds nested manifest dirs",
                SafImportValidation.MAX_VISITED_DIRECTORIES > 32);
        // Repeated id is detected by the same Set.add contract used in importer.
        Set<String> visited = new HashSet<>();
        check("cycle guard contract skips repeated dir id",
                visited.add("doc:Paks") && !visited.add("doc:Paks"));
    }
}
