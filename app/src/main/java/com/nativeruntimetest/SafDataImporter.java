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
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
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

    private SafDataImporter() {
    }

    public static File getDataDir(File appFilesDir) {
        return new File(appFilesDir, DATA_DIR_NAME);
    }

    public static boolean hasImportedData(File appFilesDir) {
        if (appFilesDir == null) {
            return false;
        }
        File dataDir = getDataDir(appFilesDir);
        String[] required = DataLayout.requiredPaths();
        for (String rel : required) {
            File file = new File(dataDir, rel);
            if (!file.isFile()) {
                return false;
            }
            if (DataLayout.checkSize(rel, file.length()) != null) {
                return false;
            }
        }
        return true;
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
     * Validates the six required files first, then copies every allowed regular
     * file from Paks/ and conv/ (with conv/Font, conv/Movie, conv/Lang) into
     * {@code <appFilesDir>/pukey_data}. Legacy entries are limited to 4 path
     * segments; nested movie packages under conv/Movie may reach 6 segments
     * (directory depth 5, regular .mp4 files only), see
     * {@link SafImportValidation#isAllowedDirectory(String)} and
     * {@link SafImportValidation#isAllowedFile(String)}.
     */
    public static ImportResult importFromTree(Context ctx, Uri treeUri,
                                              File appFilesDir,
                                              AtomicBoolean cancelled,
                                              ProgressListener listener) {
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
            return new ImportResult(false, targetDir, 0, "Импорт отменён");
        }

        try {
            String rootId = DocumentsContract.getTreeDocumentId(treeUri);
            if (rootId == null || rootId.isEmpty()) {
                return new ImportResult(false, targetDir, 0,
                        "Не удалось открыть выбранную папку");
            }

            List<Doc> rootChildren = listChildren(resolver, treeUri, rootId);
            Doc paks = findUnique(rootChildren, DataLayout.PAK_DIRECTORY);
            if (paks == null || !isDirectory(paks)) {
                return new ImportResult(false, targetDir, 0,
                        "В выбранной папке не найдена папка Paks. "
                                + "Выберите папку PukeyData, содержащую Paks и conv.");
            }
            Doc conv = findUnique(rootChildren, DataLayout.CONV_DIRECTORY);
            if (conv == null || !isDirectory(conv)) {
                return new ImportResult(false, targetDir, 0,
                        "В выбранной папке не найдена папка conv. "
                                + "Выберите папку PukeyData, содержащую Paks и conv.");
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
