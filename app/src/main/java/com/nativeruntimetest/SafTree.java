package com.nativeruntimetest;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;

import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Minimal, read-only Storage Access Framework helper.
 *
 * <p>Resolves a relative path inside a user-selected document tree by exact
 * segment names and opens the final document for reading. All work is expected
 * to happen on a dedicated background thread. No file system paths are derived
 * from content URIs and nothing is written or scanned recursively.
 */
public final class SafTree {

    private final ContentResolver resolver;
    private final Uri treeUri;
    private final String rootDocumentId;

    // Cache of directory listings for directories actually visited during a pass.
    private final Map<String, DirectoryListing> directoryCache = new HashMap<>();

    private static final class DirectoryListing {
        final Map<String, String> childIdsByName;
        final Set<String> duplicateNames;

        DirectoryListing(Map<String, String> childIdsByName, Set<String> duplicateNames) {
            this.childIdsByName = childIdsByName;
            this.duplicateNames = duplicateNames;
        }
    }

    public SafTree(ContentResolver resolver, Uri treeUri) {
        if (resolver == null) {
            throw new IllegalArgumentException("resolver is null");
        }
        if (treeUri == null) {
            throw new IllegalArgumentException("treeUri is null");
        }
        this.resolver = resolver;
        this.treeUri = treeUri;
        this.rootDocumentId = DocumentsContract.getTreeDocumentId(treeUri);
        if (this.rootDocumentId == null || this.rootDocumentId.isEmpty()) {
            throw new IllegalArgumentException("treeUri has no root document id");
        }
    }

    public ParcelFileDescriptor openRead(String relativePath) throws IOException {
        List<String> segments = splitAndValidate(relativePath);

        String currentDocumentId = rootDocumentId;
        for (int i = 0; i < segments.size(); i++) {
            String segment = segments.get(i);
            DirectoryListing listing = listChildren(currentDocumentId);
            if (listing.duplicateNames.contains(segment)) {
                throw new IOException("duplicate document name in directory");
            }
            String childId = listing.childIdsByName.get(segment);
            if (childId == null) {
                throw new FileNotFoundException("document not found");
            }
            currentDocumentId = childId;
        }

        Uri documentUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, currentDocumentId);
        try {
            ParcelFileDescriptor result = resolver.openFileDescriptor(documentUri, "r");
            if (result == null) {
                throw new FileNotFoundException("unable to open document");
            }
            return result;
        } catch (SecurityException e) {
            throw new IOException("read access revoked", e);
        } catch (FileNotFoundException e) {
            throw e;
        }
    }

    private List<String> splitAndValidate(String relativePath) throws IOException {
        if (relativePath == null) {
            throw new IOException("relative path is null");
        }
        if (relativePath.isEmpty()) {
            throw new IOException("relative path is empty");
        }
        // Reject absolute paths.
        if (relativePath.startsWith("/") || relativePath.startsWith("\\")) {
            throw new IOException("absolute path is not allowed");
        }

        String[] raw = relativePath.split("/", -1);
        List<String> segments = new ArrayList<>();
        for (String part : raw) {
            if (part.isEmpty()) {
                throw new IOException("empty path segment");
            }
            if (part.equals(".") || part.equals("..")) {
                throw new IOException("path traversal is not allowed");
            }
            // A backslash is not a separator on Android, but reject it as a
            // traversal attempt when it forms a parent reference.
            if (part.contains("\\") && part.trim().equals("..")) {
                throw new IOException("path traversal is not allowed");
            }
            segments.add(part);
        }
        if (segments.isEmpty()) {
            throw new IOException("relative path is empty");
        }
        return segments;
    }

    private DirectoryListing listChildren(String parentDocumentId) throws IOException {
        DirectoryListing cached = directoryCache.get(parentDocumentId);
        if (cached != null) {
            return cached;
        }

        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, parentDocumentId);
        Map<String, String> byName = new HashMap<>();
        Set<String> duplicates = new HashSet<>();

        try (Cursor cursor = resolver.query(
                childrenUri,
                new String[] {
                        DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                        DocumentsContract.Document.COLUMN_DISPLAY_NAME
                },
                null, null, null)) {
            if (cursor != null) {
                int idIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_DOCUMENT_ID);
                int nameIndex = cursor.getColumnIndex(DocumentsContract.Document.COLUMN_DISPLAY_NAME);
                while (cursor.moveToNext()) {
                    String id = (idIndex >= 0) ? cursor.getString(idIndex) : null;
                    String name = (nameIndex >= 0) ? cursor.getString(nameIndex) : null;
                    if (id == null || name == null) {
                        continue;
                    }
                    if (duplicates.contains(name)) {
                        continue;
                    }
                    String previous = byName.put(name, id);
                    if (previous != null) {
                        byName.remove(name);
                        duplicates.add(name);
                    }
                }
            }
        } catch (SecurityException e) {
            throw new IOException("read access revoked", e);
        } catch (RuntimeException e) {
            throw new IOException("directory query failed", e);
        }

        DirectoryListing listing = new DirectoryListing(byName, duplicates);
        directoryCache.put(parentDocumentId, listing);
        return listing;
    }
}