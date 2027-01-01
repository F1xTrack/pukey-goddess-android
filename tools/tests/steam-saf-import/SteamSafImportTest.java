package com.nativeruntimetest;

import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;

import com.nativeruntimetest.SafImportValidation.SourceLayout;

public final class SteamSafImportTest {
    private static final String SCHEMA = "conv/schema.bin";
    private static final String LIGHT = "conv/light.bin";
    private static final String EXE = "PUKEY_GODDESS_SHOT_TRICK-Win64-Shipping.exe";
    private static final Map<String, Long> PAKS = new LinkedHashMap<>();

    static {
        PAKS.put("Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.pak", 592471391L);
        PAKS.put("Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.ucas", 390163568L);
        PAKS.put("Paks/PUKEY_GODDESS_SHOT_TRICK-Windows.utoc", 849459L);
        PAKS.put("Paks/global.ucas", 3485872L);
        PAKS.put("Paks/global.utoc", 842L);
    }

    public static void main(String[] args) throws IOException {
        Path root = Files.createTempDirectory(Path.of(args[0]), "fixtures-");
        try {
            testLayouts();
            System.out.println("STEAM_LAYOUT: PASS (converted priority, root, inner, invalid)");
            testImport(root, Case.SUCCESS);
            testImport(root, Case.SKIP);
            testImport(root, Case.SKIP_AT_PUBLICATION);
            testImport(root, Case.WRONG_SIZE);
            testImport(root, Case.WRONG_COPIED_SIZE);
            testImport(root, Case.MISSING_EXE);
            testImport(root, Case.EMPTY_EXE);
            testImport(root, Case.EXE_COPY_ERROR);
            testImport(root, Case.SCHEMA_ERROR);
            testImport(root, Case.EMPTY_SCHEMA);
            testImport(root, Case.BAKE_ERROR);
            testImport(root, Case.DESTROY);
            testImport(root, Case.RECOVER_PREVIOUS);
            System.out.println("STEAM_SAF_IMPORT_TEST_OK");
        } finally {
            try (var paths = Files.walk(root)) {
                for (Path path : paths.sorted(java.util.Comparator.reverseOrder()).toList()) {
                    Files.delete(path);
                }
            }
        }
    }

    private static void testLayouts() {
        String prefix = "PUKEY_GODDESS_SHOT_TRICK/";
        String paks = "Content/Paks";
        String exe = "Binaries/Win64/" + EXE;
        check(DataLayout.STEAM_SUBDIR.equals(prefix.substring(0, prefix.length() - 1)), "Steam subdir");
        check(DataLayout.STEAM_PAKS_REL.equals(paks), "Steam Paks");
        check(DataLayout.STEAM_EXE_NAME.equals(EXE) && DataLayout.STEAM_EXE_REL.equals(exe), "Steam exe");
        Map<String, Long> expected = new LinkedHashMap<>(PAKS);
        expected.put(SCHEMA, 1L);
        check(List.of(DataLayout.requiredPaths()).equals(new ArrayList<>(expected.keySet())), "installed manifest");
        expected.forEach((path, size) -> check(DataLayout.checkSize(path, size) == null, "size contract"));
        expectLayout(SourceLayout.CONVERTED, Set.of("Paks", "conv", prefix + paks),
                Set.of(SCHEMA, prefix + exe));
        expectLayout(SourceLayout.RAW_STEAM_ROOT, Set.of(prefix + paks, paks),
                Set.of(prefix + exe, exe));
        expectLayout(SourceLayout.RAW_STEAM_INNER, Set.of(paks), Set.of(exe));
        expectLayout(SourceLayout.INVALID, Set.of("Paks", "conv"), Set.of());
        expectLayout(SourceLayout.INVALID, Set.of(paks), Set.of(prefix + exe));
        expectLayout(SourceLayout.INVALID, Set.of(prefix + paks, prefix + exe), Set.of());
    }

    private static void expectLayout(SourceLayout expected, Set<String> dirs, Set<String> files) {
        SourceLayout found = SafImportValidation.detectSourceLayout(dirs::contains, files::contains);
        check(found == expected, "expected layout " + expected + ", got " + found);
    }

    private enum Case {
        SUCCESS, SKIP, SKIP_AT_PUBLICATION, WRONG_SIZE, WRONG_COPIED_SIZE,
        MISSING_EXE, EMPTY_EXE, EXE_COPY_ERROR,
        SCHEMA_ERROR, EMPTY_SCHEMA, BAKE_ERROR, DESTROY, RECOVER_PREVIOUS
    }

    private static void testImport(Path root, Case mode) throws IOException {
        File files = Files.createDirectories(root.resolve(mode.name()).resolve("files")).toFile();
        File cache = Files.createDirectories(root.resolve(mode.name()).resolve("cache")).toFile();
        Path installed = SafDataImporter.getDataDir(files).toPath();
        Path marker = installed.resolve("prior-import");
        Path previous = files.toPath().resolve("pukey_data.previous");
        Path initialDir = mode == Case.RECOVER_PREVIOUS ? previous : installed;
        Files.writeString(Files.createDirectories(initialDir).resolve(marker.getFileName()), "preserve on failure");
        Path staging = files.toPath().resolve("pukey_data.tmp");
        boolean invalidMetadata = mode == Case.WRONG_SIZE || mode == Case.MISSING_EXE;
        if (!invalidMetadata) {
            Files.writeString(Files.createDirectories(staging).resolve("stale"), "not reusable");
        }
        File tempExe = new File(cache, "import_shipping.exe");
        Map<String, Long> sizes = new LinkedHashMap<>(PAKS);
        if (mode == Case.WRONG_SIZE) sizes.put("Paks/global.utoc", 841L);
        if (mode == Case.WRONG_COPIED_SIZE) sizes.put("Paks/global.utoc", -1L);
        if (mode != Case.MISSING_EXE) sizes.put(EXE, mode == Case.EMPTY_EXE ? -1L : 17L);
        List<String> copied = new ArrayList<>();
        List<String> progress = new ArrayList<>();
        AtomicBoolean cancelled = new AtomicBoolean();
        AtomicInteger nativeCancels = new AtomicInteger();
        AtomicInteger finishedEvents = new AtomicInteger();
        SafDataImporter.BakeControl control = new SafDataImporter.BakeControl(nativeCancels::incrementAndGet);
        SafDataImporter.SteamSource source = new SafDataImporter.SteamSource() {
            @Override public Long size(String path) { return sizes.get(path); }
            @Override public void copy(String path, File dest) throws IOException {
                copied.add(path);
                check(path.equals(EXE) ? dest.equals(tempExe)
                        : dest.toPath().equals(staging.resolve(path)), "copy destination");
                Files.createDirectories(dest.toPath().getParent());
                long size = sizes.get(path);
                createSizedFile(dest, size < 0 ? (path.equals(EXE) ? 0L : 841L) : size);
                if (mode == Case.EXE_COPY_ERROR && path.equals(EXE)) {
                    throw new IOException("incomplete exe copy");
                }
            }
        };
        SafDataImporter.SteamConverter converter = new SafDataImporter.SteamConverter() {
            @Override public String generateSchema(File exe, File schema) throws IOException {
                check(exe.equals(tempExe) && exe.length() == 17, "schema input lifetime");
                Files.writeString(schema.toPath(), mode == Case.EMPTY_SCHEMA ? "" : "synthetic schema");
                return mode == Case.SCHEMA_ERROR || mode == Case.RECOVER_PREVIOUS
                        ? "synthetic error with private path" : null;
            }
            @Override public String bake(File data, SafDataImporter.ConversionProgress callback)
                    throws IOException {
                check(!tempExe.exists(), "exe is removed before baking");
                check(data.toPath().equals(staging) && Files.size(staging.resolve(SCHEMA)) > 0,
                        "bake uses staged schema");
                Files.writeString(staging.resolve(LIGHT + ".tmp"), "partial");
                Files.writeString(staging.resolve(LIGHT + ".tmp.fake"), "partial");
                if (mode == Case.DESTROY) cancelled.set(true);
                callback.onProgress("lighting", 1, 4);
                callback.onProgress("lighting", 1, 4);
                if (nativeCancels.get() > 0 && mode != Case.SKIP_AT_PUBLICATION) return "CANCELLED";
                if (mode == Case.BAKE_ERROR) return "synthetic lighting error";
                callback.onProgress("lighting", 4, 4);
                callback.onProgress("simplify", 1, 10);
                callback.onProgress("visibility", 35, 100);
                callback.onProgress("output", 1, 1);
                Files.move(staging.resolve(LIGHT + ".tmp"), staging.resolve(LIGHT));
                return null;
            }
        };
        int[] lastBakePercent = {-1};
        SafDataImporter.ProgressListener listener = new SafDataImporter.ProgressListener() {
            @Override public void onProgress(int done, int total, String path) {
                check(done == progress.size() + 1 && total == 6, "copy progress");
                progress.add(path);
            }
            @Override public void onBakeProgress(int percent) {
                check(percent >= 0 && percent <= 100, "percent bounds");
                check(percent > lastBakePercent[0], "bake percent must be strictly monotonic: " + percent + " after " + lastBakePercent[0]);
                if (lastBakePercent[0] < 0) {
                    check(percent == 24, "lighting 1/4 weighted percent");
                }
                lastBakePercent[0] = percent;
                if (mode == Case.SKIP || mode == Case.SKIP_AT_PUBLICATION) {
                    control.requestSkip();
                    control.requestSkip();
                }
            }
            @Override public void onBakeFinished() {
                finishedEvents.incrementAndGet();
            }
        };
        var result = SafDataImporter.importSteam(files, cache, source, converter, cancelled, listener, control);
        check(!tempExe.exists() && !Files.exists(staging) && !Files.exists(previous),
                "temporary files must be removed");
        boolean skip = mode == Case.SKIP || mode == Case.SKIP_AT_PUBLICATION;
        boolean success = mode == Case.SUCCESS || skip;
        check(result.ok == success, "unexpected result: " + result.message);
        check(!result.message.contains("private path"), "native private diagnostics must not be surfaced");
        int expectedCancels = skip || mode == Case.DESTROY ? 1 : 0;
        control.requestSkip();
        check(nativeCancels.get() == expectedCancels, "exactly one cancellation while JNI is active");
        check(finishedEvents.get() == (success || mode == Case.BAKE_ERROR || mode == Case.DESTROY ? 1 : 0),
                "lighting end notification");
        if (success) {
            check(!Files.exists(marker) && !Files.exists(installed.resolve("stale")), "publish fresh data");
            check(SafDataImporter.hasImportedData(files), "required paths verified");
            check(Files.readString(installed.resolve(SCHEMA)).equals("synthetic schema"), "schema preserved");
            check(!Files.exists(installed.resolve(LIGHT + ".tmp")), "no partial light output");
            check(!Files.exists(installed.resolve(LIGHT + ".tmp.fake")), "no uniquely named light part");
            check(Files.exists(installed.resolve(LIGHT)) == (mode == Case.SUCCESS), "optional light output");
            check(copied.equals(progress) && copied.equals(expectedCopies()), "copy only five Paks and exe");
        } else {
            check(Files.isRegularFile(marker), "previous import retained on failure");
            check(!SafDataImporter.hasImportedData(files), "failed data must not be published");
            if (invalidMetadata) {
                check(copied.isEmpty(), "invalid metadata rejected before copying");
                check(result.message.contains(mode == Case.WRONG_SIZE ? "Paks/global.utoc" : EXE), "diagnostic");
            }
            if (mode == Case.WRONG_COPIED_SIZE) {
                check(!copied.contains(EXE) && result.message.contains("Paks/global.utoc"),
                        "wrong copied size rejected before exe");
            }
        }
        System.out.println("STEAM_STAGE_" + mode + ": PASS");
    }

    private static List<String> expectedCopies() {
        List<String> paths = new ArrayList<>(PAKS.keySet());
        paths.add(EXE);
        return paths;
    }

    private static void createSizedFile(File file, long size) throws IOException {
        try (var out = Files.newByteChannel(file.toPath(), StandardOpenOption.CREATE_NEW,
                StandardOpenOption.WRITE, StandardOpenOption.SPARSE)) {
            if (size > 0) {
                out.position(size - 1);
                out.write(ByteBuffer.wrap(new byte[1]));
            }
        }
    }

    private static void check(boolean condition, String reason) {
        if (!condition) throw new AssertionError(reason);
    }
}
