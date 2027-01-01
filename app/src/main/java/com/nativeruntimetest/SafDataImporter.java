package com.nativeruntimetest;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Copies the required game data from a user-selected SAF tree into app-private
 * storage. All methods are blocking and must be called from a background thread;
 * no UI calls, URI logging or personal path logging are performed.
 */
public final class SafDataImporter {
    public interface ProgressListener {
        void onProgress(int copiedFiles, int totalFiles, String relPath);

        default void onBakeProgress(int percent) {
        }

        default void onBakeFinished() {
        }
    }

    @FunctionalInterface
    interface ConversionProgress {
        void onProgress(String stage, int done, int total);
    }

    interface SteamConverter {
        String generateSchema(File exe, File schema) throws IOException;
        String bake(File data, ConversionProgress progress) throws IOException;
    }

    interface SteamSource {
        /** Null means missing; -1 is an unknown size, verified after copying. */
        Long size(String path);
        void copy(String path, File dest) throws IOException;
    }

    /** One per import. Skip can only reach JNI once the bake reports its first progress. */
    static final class BakeControl {
        private final Runnable cancelNative;
        private boolean ready;
        private boolean skipped;

        BakeControl(Runnable cancelNative) {
            this.cancelNative = cancelNative;
        }

        synchronized boolean requestSkip() {
            if (ready && !skipped) {
                skipped = true;
                cancelNative.run();
                return true;
            }
            return false;
        }

        synchronized void onNativeProgress() {
            ready = true;
        }

        synchronized boolean isSkipped() {
            return skipped;
        }

        synchronized void close() {
            ready = false;
        }
    }

    public static final class ImportResult {
        public final boolean ok;
        public final String targetDir;
        public final int filesReady;
        public final String message;

        public ImportResult(boolean ok, String targetDir, int filesReady, String message) {
            this.ok = ok;
            this.targetDir = targetDir;
            this.filesReady = filesReady;
            this.message = message;
        }
    }

    private static final String DATA_DIR_NAME = "pukey_data";
    private static final String SCHEMA_PATH = "conv/schema.bin";
    private static final String LIGHT_PATH = "conv/light.bin";
    private static final String IMPORT_CANCELLED = "Импорт отменён";
    private static final int MAX_DEPTH = SafImportValidation.MAX_DEPTH;
    private static final int COPY_BUFFER_SIZE = 128 * 1024;

    private static final class Doc {
        final String id;
        final String name;
        final String mime;
        final long size;
        final int flags;

        Doc(String id, String name, String mime, long size, int flags) {
            this.id = id;
            this.name = name;
            this.mime = mime;
            this.size = size;
            this.flags = flags;
        }
    }

    private static final class Entry {
        final String relPath;
        final String docId;
        final long size;

        Entry(String relPath, String docId, long size) {
            this.relPath = relPath;
            this.docId = docId;
            this.size = size;
        }
    }

    /** Bounded path lookups for the Steam branch; never descends into unrelated directories. */
    private static final class TreeLookup {
        private final ContentResolver resolver;
        private final Uri treeUri;
        private final String rootId;
        private final Map<String, List<Doc>> children = new HashMap<>();

        TreeLookup(ContentResolver resolver, Uri treeUri, String rootId, List<Doc> rootChildren) {
            this.resolver = resolver;
            this.treeUri = treeUri;
            this.rootId = rootId;
            children.put(rootId, rootChildren);
        }

        Doc resolve(String path) throws IOException {
            String id = rootId;
            Doc match = null;
            for (String part : path.split("/")) {
                if (match != null && !isDirectory(match)) {
                    return null;
                }
                List<Doc> docs = children.get(id);
                if (docs == null) {
                    docs = listChildren(resolver, treeUri, id);
                    children.put(id, docs);
                }
                match = findUnique(docs, part);
                if (match == null) {
                    return null;
                }
                id = match.id;
            }
            return match;
        }

        boolean hasDirectory(String path) throws IOException {
            Doc doc = resolve(path);
            return doc != null && isDirectory(doc);
        }

        boolean hasRegularFile(String path) throws IOException {
            Doc doc = resolve(path);
            return doc != null && !isNonRegularFile(doc);
        }
    }

    private SafDataImporter() {
    }

    public static File getDataDir(File appFilesDir) {
        return new File(appFilesDir, DATA_DIR_NAME);
    }

    public static boolean hasImportedData(File appFilesDir) {
        return appFilesDir != null && missingRequiredPath(getDataDir(appFilesDir)) == null;
    }

    private static String missingRequiredPath(File dataDir) {
        for (String rel : DataLayout.requiredPaths()) {
            File file = new File(dataDir, rel);
            if (!file.isFile() || DataLayout.checkSize(rel, file.length()) != null) {
                return rel;
            }
        }
        return null;
    }

    /**
     * Returns true only when the selected root document reports
     * FLAG_SUPPORTS_DELETE. Safe on null arguments and provider errors; never
     * logs the URI.
     */
    public static boolean canDeleteSourceTree(Context ctx, Uri treeUri) {
        if (ctx == null || treeUri == null) {
            return false;
        }
        ContentResolver resolver = ctx.getContentResolver();
        if (resolver == null) {
            return false;
        }
        try {
            String rootId = DocumentsContract.getTreeDocumentId(treeUri);
            if (rootId == null || rootId.isEmpty()) {
                return false;
            }
            Uri rootDocUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, rootId);
            String[] projection = { DocumentsContract.Document.COLUMN_FLAGS };
            try (Cursor cursor = resolver.query(rootDocUri, projection,
                    null, null, null)) {
                if (cursor == null || !cursor.moveToFirst()) {
                    return false;
                }
                int flagsIndex = cursor.getColumnIndex(
                        DocumentsContract.Document.COLUMN_FLAGS);
                if (flagsIndex < 0 || cursor.isNull(flagsIndex)) {
                    return false;
                }
                int flags = cursor.getInt(flagsIndex);
                return (flags & DocumentsContract.Document.FLAG_SUPPORTS_DELETE) != 0;
            }
        } catch (SecurityException e) {
            return false;
        } catch (Exception e) {
            return false;
        }
    }

    /**
     * Deletes only the user-selected SAF tree root after app-private data has
     * been fully verified. Must be called only after explicit confirmation in
     * the UI. Never logs the URI.
     */
    public static boolean deleteSourceTreeAfterVerifiedImport(Context ctx,
                                                              Uri treeUri,
                                                              File appFilesDir) {
        if (appFilesDir == null || !hasImportedData(appFilesDir)) {
            return false;
        }
        if (ctx == null || treeUri == null) {
            return false;
        }
        ContentResolver resolver = ctx.getContentResolver();
        if (resolver == null) {
            return false;
        }
        try {
            String rootId = DocumentsContract.getTreeDocumentId(treeUri);
            if (rootId == null || rootId.isEmpty()) {
                return false;
            }
            Uri rootDocUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, rootId);
            return DocumentsContract.deleteDocument(resolver, rootDocUri);
        } catch (SecurityException e) {
            return false;
        } catch (FileNotFoundException e) {
            return false;
        } catch (Exception e) {
            return false;
        }
    }

    /**
     * Imports a converted folder using the legacy copy rules, or stages and
     * converts a Steam folder. The fixed staging and cache paths have one writer.
     */
    public static ImportResult importFromTree(Context ctx, Uri treeUri,
                                              File appFilesDir,
                                              AtomicBoolean cancelled,
                                              ProgressListener listener) {
        return importFromTree(ctx, treeUri, appFilesDir, cancelled, listener, null, null);
    }

    static synchronized ImportResult importFromTree(Context ctx, Uri treeUri,
                                                    File appFilesDir, AtomicBoolean cancelled,
                                                    ProgressListener listener, SteamConverter converter,
                                                    BakeControl bakeControl) {
        if (ctx == null || treeUri == null || appFilesDir == null) {
            return new ImportResult(false, "", 0, "Не заданы параметры импорта");
        }
        File dataDir = getDataDir(appFilesDir);
        String targetDir = dataDir.getAbsolutePath();
        ContentResolver resolver = ctx.getContentResolver();
        if (resolver == null) {
            return new ImportResult(false, targetDir, 0,
                    "Недоступен доступ к выбранным файлам");
        }
        if (isCancelled(cancelled)) {
            return new ImportResult(false, targetDir, 0, IMPORT_CANCELLED);
        }

        try {
            String rootId = DocumentsContract.getTreeDocumentId(treeUri);
            if (rootId == null || rootId.isEmpty()) {
                return new ImportResult(false, targetDir, 0,
                        "Не удалось открыть выбранную папку");
            }

            List<Doc> rootChildren = listChildren(resolver, treeUri, rootId);
            Doc paks = findUnique(rootChildren, DataLayout.PAK_DIRECTORY);
            Doc conv = findUnique(rootChildren, DataLayout.CONV_DIRECTORY);
            // Preserve the legacy branch and its diagnostics even if schema.bin is missing.
            if (paks == null || !isDirectory(paks) || conv == null || !isDirectory(conv)) {
                return importSteamTree(ctx, resolver, treeUri, rootId, rootChildren,
                        appFilesDir, cancelled, listener, converter, bakeControl);
            }

            String[] required = DataLayout.requiredPaths();
            List<Doc> requiredDocs = new ArrayList<>();
            for (String rel : required) {
                Doc doc = resolveRequired(resolver, treeUri, rootId, rel);
                if (doc == null || isDirectory(doc) || isNonRegularFile(doc)) {
                    return new ImportResult(false, targetDir, 0,
                            "Не найден обязательный файл: " + rel);
                }
                String diagnostic = DataLayout.checkSize(rel, doc.size);
                if (diagnostic != null) {
                    return new ImportResult(false, targetDir, 0,
                            "Проверка данных не пройдена: " + diagnostic);
                }
                requiredDocs.add(doc);
            }
            if (requiredDocs.size() != required.length) {
                return new ImportResult(false, targetDir, 0,
                        "Неполный набор обязательных файлов");
            }

            List<Entry> entries = new ArrayList<>();
            Set<String> seen = new HashSet<>();
            collectFiles(resolver, treeUri, paks.id, "Paks", 1, entries, seen,
                    new HashSet<String>(), cancelled);
            collectFiles(resolver, treeUri, conv.id, "conv", 1, entries, seen,
                    new HashSet<String>(), cancelled);
            if (isCancelled(cancelled)) {
                return new ImportResult(false, targetDir, 0, "Импорт отменён");
            }
            int totalFiles = entries.size();
            if (!dataDir.isDirectory() && !dataDir.mkdirs() && !dataDir.isDirectory()) {
                return new ImportResult(false, targetDir, 0,
                        "Не удалось создать каталог данных приложения");
            }

            int filesReady = 0;
            byte[] buffer = new byte[COPY_BUFFER_SIZE];
            for (Entry entry : entries) {
                if (isCancelled(cancelled)) {
                    return new ImportResult(false, targetDir, filesReady, "Импорт отменён");
                }
                File dest = new File(dataDir, entry.relPath);
                if (!SafImportValidation.shouldSkipExistingFile(
                        dest.isFile(), dest.length(), entry.size)) {
                    ImportResult copyFailure = copyEntry(resolver, treeUri, entry,
                            dest, dataDir, buffer, cancelled, targetDir, filesReady);
                    if (copyFailure != null) {
                        return copyFailure;
                    }
                }
                filesReady++;
                if (listener != null) {
                    listener.onProgress(filesReady, totalFiles, entry.relPath);
                }
            }

            if (!hasImportedData(appFilesDir)) {
                return new ImportResult(false, targetDir, filesReady,
                        "Импортированные данные не прошли проверку");
            }
            return new ImportResult(true, targetDir, filesReady,
                    "Импорт данных завершён");
        } catch (SecurityException e) {
            return new ImportResult(false, targetDir, 0,
                    "Нет доступа к выбранной папке");
        } catch (IOException e) {
            return new ImportResult(false, targetDir, 0,
                    "Не удалось прочитать выбранную папку");
        } catch (RuntimeException e) {
            return new ImportResult(false, targetDir, 0,
                    "Ошибка чтения выбранной папки");
        }
    }

    private static ImportResult importSteamTree(Context ctx, ContentResolver resolver, Uri treeUri,
                                                String rootId, List<Doc> rootChildren, File appFilesDir,
                                                AtomicBoolean cancelled, ProgressListener listener,
                                                SteamConverter converter, BakeControl bakeControl)
            throws IOException {
        String targetDir = getDataDir(appFilesDir).getAbsolutePath();
        TreeLookup lookup = new TreeLookup(resolver, treeUri, rootId, rootChildren);
        SafImportValidation.SourceLayout layout = SafImportValidation.detectSourceLayout(
                lookup::hasDirectory, lookup::hasRegularFile);
        String prefix;
        switch (layout) {
            case RAW_STEAM_ROOT:
                prefix = DataLayout.STEAM_SUBDIR + "/";
                break;
            case RAW_STEAM_INNER:
                prefix = "";
                break;
            default:
                if (lookup.hasDirectory(DataLayout.STEAM_SUBDIR)
                        || lookup.hasDirectory("Content") || lookup.hasDirectory("Binaries")) {
                    return new ImportResult(false, targetDir, 0,
                            "Для импорта из Steam нужны папка " + DataLayout.STEAM_PAKS_REL
                                    + " и файл " + DataLayout.STEAM_EXE_REL + ".");
                }
                return new ImportResult(false, targetDir, 0,
                        "Выберите папку игры из Steam (PUKEY GODDESS SHOT TRICK) "
                                + "или готовую папку Paks + conv.");
        }

        Map<String, Doc> assets = new HashMap<>();
        for (String rel : requiredPakPaths()) {
            assets.put(rel, lookup.resolve(prefix + DataLayout.STEAM_PAKS_REL + "/"
                    + rel.substring(DataLayout.PAK_DIRECTORY.length() + 1)));
        }
        assets.put(DataLayout.STEAM_EXE_NAME, lookup.resolve(prefix + DataLayout.STEAM_EXE_REL));
        SteamSource source = new SteamSource() {
            private final byte[] buffer = new byte[COPY_BUFFER_SIZE];

            @Override
            public Long size(String path) {
                Doc doc = assets.get(path);
                return doc == null || isNonRegularFile(doc) ? null : doc.size;
            }

            @Override
            public void copy(String path, File dest) throws IOException {
                Doc doc = assets.get(path);
                ImportResult failure = copyEntry(resolver, treeUri,
                        new Entry(path, doc.id, doc.size), dest, appFilesDir,
                        buffer, cancelled, targetDir, 0);
                if (failure != null) {
                    throw new IOException(failure.message);
                }
            }
        };
        return importSteam(appFilesDir, ctx.getCacheDir(), source, converter,
                cancelled, listener, bakeControl);
    }

    private static List<String> requiredPakPaths() {
        List<String> paths = new ArrayList<>();
        for (String path : DataLayout.requiredPaths()) {
            if (path.startsWith(DataLayout.PAK_DIRECTORY + "/")) {
                paths.add(path);
            }
        }
        return paths;
    }

    private static String validateSteamSource(SteamSource source, List<String> pakPaths) {
        for (String path : pakPaths) {
            Long size = source.size(path);
            if (size == null) {
                return "Не найден обязательный файл: " + path;
            }
            String diagnostic = DataLayout.checkSize(path, size);
            if (diagnostic != null) {
                return diagnostic;
            }
        }
        Long exeSize = source.size(DataLayout.STEAM_EXE_NAME);
        if (exeSize == null) {
            return "Не найден обязательный файл: " + DataLayout.STEAM_EXE_NAME;
        }
        return exeSize == 0L || exeSize < -1L
                ? "Пустой файл или неверный размер: " + DataLayout.STEAM_EXE_NAME : null;
    }

    /** Raw import transaction; the caller owns the fixed staging/cache paths. */
    static ImportResult importSteam(File appFilesDir, File cacheDir, SteamSource source,
                                    SteamConverter converter, AtomicBoolean cancelled,
                                    ProgressListener listener, BakeControl bakeControl) {
        File dest = getDataDir(appFilesDir);
        String targetDir = dest.getAbsolutePath();
        List<String> pakPaths = requiredPakPaths();
        String diagnostic = validateSteamSource(source, pakPaths);
        if (diagnostic != null) {
            return new ImportResult(false, targetDir, 0, diagnostic);
        }
        if (cacheDir == null || converter == null || bakeControl == null) {
            return new ImportResult(false, targetDir, 0, "Конвертация Steam на устройстве недоступна.");
        }
        File staging = new File(appFilesDir, DATA_DIR_NAME + ".tmp");
        File backup = new File(appFilesDir, DATA_DIR_NAME + ".previous");
        int ready = 0;
        String failure = "Не удалось подготовить временную папку импорта.";
        try {
            try {
                if (isCancelled(cancelled)) {
                    return new ImportResult(false, targetDir, 0, IMPORT_CANCELLED);
                }
                recoverPreviousImport(dest, backup);
                deleteLocalTree(staging);
                Files.createDirectories(new File(staging, DataLayout.PAK_DIRECTORY).toPath());
                Files.createDirectory(new File(staging, DataLayout.CONV_DIRECTORY).toPath());
                for (String path : pakPaths) {
                    failure = "Не удалось скопировать обязательный файл: " + path;
                    if (isCancelled(cancelled)) {
                        return new ImportResult(false, targetDir, ready, IMPORT_CANCELLED);
                    }
                    File file = new File(staging, path);
                    source.copy(path, file);
                    if (!file.isFile() || DataLayout.checkSize(path, file.length()) != null) {
                        return new ImportResult(false, targetDir, ready,
                                "Неверный размер скопированного файла: " + path);
                    }
                    reportCopy(listener, ++ready, pakPaths.size() + 1, path);
                }
                failure = "Не удалось подготовить " + DataLayout.STEAM_EXE_NAME
                        + " или создать conv/schema.bin.";
                diagnostic = generateSteamSchema(cacheDir, staging, source, converter,
                        cancelled, listener, ready + 1);
                if (diagnostic != null) {
                    return new ImportResult(false, targetDir, ready, diagnostic);
                }
                failure = "Не удалось запечь свет (conv/light.bin).";
                diagnostic = bakeSteamLighting(staging, converter, cancelled, listener, bakeControl);
                if (diagnostic != null) {
                    return new ImportResult(false, targetDir, ready + 1, diagnostic);
                }
                String invalid = missingRequiredPath(staging);
                if (invalid != null) {
                    return new ImportResult(false, targetDir, ready + 1,
                            "Итоговая проверка данных не прошла: " + invalid);
                }
                if (isCancelled(cancelled)) {
                    return new ImportResult(false, targetDir, ready + 1, IMPORT_CANCELLED);
                }
                failure = "Не удалось сохранить подготовленные данные.";
                publishSteamData(staging, dest, backup);
                return new ImportResult(true, targetDir, ready + 1, "Импорт данных завершён");
            } finally {
                deleteLocalTree(staging);
            }
        } catch (UnsatisfiedLinkError e) {
            return new ImportResult(false, targetDir, ready, "Нативная конвертация Steam недоступна.");
        } catch (IOException | RuntimeException e) {
            return new ImportResult(false, targetDir, ready,
                    isCancelled(cancelled) ? IMPORT_CANCELLED : failure);
        }
    }

    private static void reportCopy(ProgressListener listener, int done, int total, String path) {
        if (listener != null) {
            listener.onProgress(done, total, path);
        }
    }

    private static String generateSteamSchema(File cacheDir, File staging, SteamSource source,
                                              SteamConverter converter, AtomicBoolean cancelled,
                                              ProgressListener listener, int total) throws IOException {
        File exe = new File(cacheDir, "import_shipping.exe");
        File part = new File(cacheDir, "import_shipping.exe.part");
        try {
            Files.deleteIfExists(exe.toPath());
            Files.deleteIfExists(part.toPath());
            if (isCancelled(cancelled)) {
                return IMPORT_CANCELLED;
            }
            source.copy(DataLayout.STEAM_EXE_NAME, exe);
            Long expected = source.size(DataLayout.STEAM_EXE_NAME);
            if (!exe.isFile() || exe.length() <= 0
                    || !SafImportValidation.copiedSizeMatches(expected, exe.length())) {
                return "Пустой файл или неверный размер: " + DataLayout.STEAM_EXE_NAME;
            }
            reportCopy(listener, total, total, DataLayout.STEAM_EXE_NAME);
            if (isCancelled(cancelled)) {
                return IMPORT_CANCELLED;
            }
            File schema = new File(staging, SCHEMA_PATH);
            if (converter.generateSchema(exe, schema) != null
                    || !schema.isFile() || DataLayout.checkSize(SCHEMA_PATH, schema.length()) != null) {
                return "Не удалось создать conv/schema.bin. Проверьте EXE игры Steam версии 1.0.2.";
            }
            return null;
        } finally {
            try {
                Files.deleteIfExists(exe.toPath());
            } finally {
                Files.deleteIfExists(part.toPath());
            }
        }
    }

    static int computeMonotonicBakePercent(String stage, long done, long total, int previous) {
        int start;
        int span;
        if ("input".equals(stage)) {
            start = 0; span = 2;
        } else if ("geometry".equals(stage)) {
            start = 2; span = 6;
        } else if ("lighting".equals(stage)) {
            start = 8; span = 64;
        } else if ("simplify".equals(stage)) {
            start = 72; span = 12;
        } else if ("serialize".equals(stage)) {
            start = 84; span = 3;
        } else if ("visibility".equals(stage)) {
            start = 87; span = 10;
        } else if ("visibility_check".equals(stage)) {
            start = 97; span = 2;
        } else if ("output".equals(stage)) {
            start = 99; span = 1;
        } else {
            start = 0; span = 100;
        }
        long clamped = total <= 0 ? 0L : Math.max(0L, Math.min(total, done));
        int mapped = start + (total <= 0 ? 0 : (int) (span * clamped / total));
        int bounded = Math.max(0, Math.min(100, mapped));
        return previous < 0 ? bounded : Math.max(previous, bounded);
    }

    private static String bakeSteamLighting(File staging, SteamConverter converter,
                                            AtomicBoolean cancelled, ProgressListener listener,
                                            BakeControl control) throws IOException {
        if (isCancelled(cancelled)) {
            return IMPORT_CANCELLED;
        }
        int[] lastPercent = {-1};
        String error;
        try {
            error = converter.bake(staging, (stage, done, total) -> {
                control.onNativeProgress();
                if (isCancelled(cancelled)) {
                    control.requestSkip();
                } else if (listener != null && !control.isSkipped()) {
                    int percent = computeMonotonicBakePercent(stage, done, total, lastPercent[0]);
                    if (lastPercent[0] != percent) {
                        lastPercent[0] = percent;
                        listener.onBakeProgress(percent);
                    }
                }
            });
        } finally {
            control.close();
            if (listener != null) {
                listener.onBakeFinished();
            }
        }
        if (isCancelled(cancelled)) {
            return IMPORT_CANCELLED;
        }
        File light = new File(staging, LIGHT_PATH);
        try (DirectoryStream<Path> parts = Files.newDirectoryStream(
                light.getParentFile().toPath(), "light.bin.tmp*")) {
            for (Path part : parts) {
                Files.deleteIfExists(part);
            }
        }
        if ("CANCELLED".equals(error) || (error == null && control.isSkipped())) {
            Files.deleteIfExists(light.toPath());
        } else if (error != null || !light.isFile() || light.length() <= 0) {
            return "Не удалось запечь свет (conv/light.bin). Повторите импорт или пропустите запекание.";
        }
        return null;
    }

    private static void recoverPreviousImport(File dest, File backup) throws IOException {
        if (!Files.exists(backup.toPath(), LinkOption.NOFOLLOW_LINKS)) {
            return;
        }
        if (Files.exists(dest.toPath(), LinkOption.NOFOLLOW_LINKS)) {
            deleteLocalTree(backup);
        } else {
            Files.move(backup.toPath(), dest.toPath(), StandardCopyOption.ATOMIC_MOVE);
        }
    }

    private static void publishSteamData(File staging, File dest, File backup) throws IOException {
        boolean backedUp = Files.exists(dest.toPath(), LinkOption.NOFOLLOW_LINKS);
        if (backedUp) {
            Files.move(dest.toPath(), backup.toPath(), StandardCopyOption.ATOMIC_MOVE);
        }
        try {
            Files.move(staging.toPath(), dest.toPath(), StandardCopyOption.ATOMIC_MOVE);
        } catch (IOException e) {
            if (backedUp) {
                recoverPreviousImport(dest, backup);
            }
            throw e;
        }
        try {
            deleteLocalTree(backup);
        } catch (IOException ignored) {
            // Publication succeeded; retry removal before the next raw import.
        }
    }

    private static void deleteLocalTree(File file) throws IOException {
        if (Files.isDirectory(file.toPath(), LinkOption.NOFOLLOW_LINKS)) {
            File[] children = file.listFiles();
            if (children == null) {
                throw new IOException("Cannot list temporary data");
            }
            for (File child : children) {
                deleteLocalTree(child);
            }
        }
        Files.deleteIfExists(file.toPath());
    }

    private static ImportResult copyEntry(ContentResolver resolver, Uri treeUri,
                                          Entry entry, File dest, File dataDir,
                                          byte[] buffer, AtomicBoolean cancelled,
                                          String targetDir, int filesReady) {
        File parent = dest.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()
                && !parent.isDirectory()) {
            return new ImportResult(false, targetDir, filesReady,
                    "Не удалось создать каталог для файла: " + entry.relPath);
        }
        File part = new File(parent, dest.getName() + ".part");
        boolean cancelledDuringCopy = false;
long copiedBytes = 0L;
        try {
            Uri docUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, entry.docId);
            try (InputStream in = resolver.openInputStream(docUri);
                 FileOutputStream out = new FileOutputStream(part)) {
                if (in == null) {
                    throw new IOException("stream is null");
                }
                int read;
                while ((read = in.read(buffer)) != -1) {
                    if (isCancelled(cancelled)) {
                        cancelledDuringCopy = true;
                        break;
                    }
                    if (read > 0) {
                        out.write(buffer, 0, read);
copiedBytes += read;
                    }
                }
            }
        } catch (IOException e) {
            part.delete();
            return new ImportResult(false, targetDir, filesReady,
                    "Не удалось скопировать файл: " + entry.relPath);
        } catch (SecurityException e) {
            part.delete();
            return new ImportResult(false, targetDir, filesReady,
                    "Нет доступа к файлу: " + entry.relPath);
        }
        if (cancelledDuringCopy || isCancelled(cancelled)) {
            part.delete();
            return new ImportResult(false, targetDir, filesReady, "Импорт отменён");
        }
        if (entry.size > 0L && copiedBytes != entry.size) {
            part.delete();
            return new ImportResult(false, targetDir, filesReady,
                    "Не удалось скопировать файл: " + entry.relPath);
        }
        try {
            Files.move(part.toPath(), dest.toPath(),
                    StandardCopyOption.REPLACE_EXISTING);
        } catch (IOException e) {
            part.delete();
            return new ImportResult(false, targetDir, filesReady,
                    "Не удалось сохранить файл: " + entry.relPath);
        }
        if (!SafImportValidation.copiedSizeMatches(entry.size, dest.length())) {
            return new ImportResult(false, targetDir, filesReady,
                    "Не удалось скопировать файл: " + entry.relPath);
        }
        return null;
    }

    private static void collectFiles(ContentResolver resolver, Uri treeUri,
                                     String dirId, String relDir, int depth,
                                     List<Entry> entries, Set<String> seen,
                                     Set<String> visitedDirIds,
                                     AtomicBoolean cancelled) throws IOException {
        if (depth > MAX_DEPTH || isCancelled(cancelled)) {
            return;
        }
        // Guard against provider trees with repeated/cyclic document ids.
        if (!visitedDirIds.add(dirId)) {
            return;
        }
        if (visitedDirIds.size() > SafImportValidation.MAX_VISITED_DIRECTORIES) {
            throw new IOException("too many directories");
        }
        List<Doc> children = listChildren(resolver, treeUri, dirId);
        for (Doc doc : children) {
            String rel = relDir + "/" + doc.name;
            if (isDirectory(doc)) {
                if (!SafImportValidation.isAllowedDirectory(rel)) {
                    continue;
                }
                collectFiles(resolver, treeUri, doc.id, rel,
                        SafImportValidation.segmentCount(rel),
                        entries, seen, visitedDirIds, cancelled);
            } else {
                if (isNonRegularFile(doc)
                        || !SafImportValidation.isAllowedFile(rel)) {
                    continue;
                }
                if (!seen.add(rel)) {
                    throw new IOException("duplicate relative path");
                }
                entries.add(new Entry(rel, doc.id, doc.size));
            }
        }
    }

    private static Doc resolveRequired(ContentResolver resolver, Uri treeUri,
                                       String rootId, String rel) throws IOException {
        String[] parts = rel.split("/", -1);
        if (parts.length < 2) {
            return null;
        }
        for (String part : parts) {
            if (!SafImportValidation.isValidDocumentName(part)) {
                return null;
            }
        }
        List<Doc> rootChildren = listChildren(resolver, treeUri, rootId);
        Doc current = findUnique(rootChildren, parts[0]);
        if (current == null || !isDirectory(current)) {
            return null;
        }
        for (int i = 1; i < parts.length; i++) {
            List<Doc> children = listChildren(resolver, treeUri, current.id);
            Doc match = findUnique(children, parts[i]);
            if (match == null) {
                return null;
            }
            if (i < parts.length - 1 && !isDirectory(match)) {
                return null;
            }
            current = match;
        }
        return current;
    }

    private static List<Doc> listChildren(ContentResolver resolver, Uri treeUri,
                                          String parentId) throws IOException {
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, parentId);
        String[] projection = {
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE,
                DocumentsContract.Document.COLUMN_SIZE,
                DocumentsContract.Document.COLUMN_FLAGS
        };
        List<Doc> result = new ArrayList<>();
        try (Cursor cursor = resolver.query(childrenUri, projection, null, null, null)) {
            if (cursor == null) {
                throw new IOException("directory query returned null");
            }
            int idIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_DOCUMENT_ID);
            int nameIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_DISPLAY_NAME);
            int mimeIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_MIME_TYPE);
            int sizeIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_SIZE);
            int flagsIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_FLAGS);
            while (cursor.moveToNext()) {
                String id = idIndex >= 0 ? cursor.getString(idIndex) : null;
                String name = nameIndex >= 0 ? cursor.getString(nameIndex) : null;
                if (id == null || name == null) {
                    throw new IOException("document has no id or name");
                }
                if (!SafImportValidation.isValidDocumentName(name)) {
                    throw new IOException("invalid document name");
                }
                String mime = mimeIndex >= 0 ? cursor.getString(mimeIndex) : null;
                long size = sizeIndex >= 0 && !cursor.isNull(sizeIndex)
                        ? cursor.getLong(sizeIndex) : -1L;
                int flags = flagsIndex >= 0 && !cursor.isNull(flagsIndex)
                        ? cursor.getInt(flagsIndex) : 0;
                result.add(new Doc(id, name, mime, size, flags));
            }
        }
        return result;
    }

    private static Doc findUnique(List<Doc> docs, String name) {
        Doc found = null;
        for (Doc doc : docs) {
            if (name.equals(doc.name)) {
                if (found != null) {
                    return null;
                }
                found = doc;
            }
        }
        return found;
    }

    private static boolean isDirectory(Doc doc) {
        return DocumentsContract.Document.MIME_TYPE_DIR.equals(doc.mime);
    }

    private static boolean isNonRegularFile(Doc doc) {
        if (isDirectory(doc)) {
            return true;
        }
        return (doc.flags & DocumentsContract.Document.FLAG_VIRTUAL_DOCUMENT) != 0;
    }

    private static boolean isCancelled(AtomicBoolean cancelled) {
        return cancelled != null && cancelled.get();
    }
}
