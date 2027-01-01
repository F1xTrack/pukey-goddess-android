package com.nativeruntimetest;

/**
 * Pure, Android-independent checks shared by {@link SafDataImporter}.
 *
 * <p>Only helpers that are actually used by the production import path live here.
 * SAF I/O itself (listing trees, copying streams, deleting documents) stays in
 * {@link SafDataImporter} and requires a real Android {@code ContentResolver}.
 */
public final class SafImportValidation {
    /**
     * Legacy depth limit in path segments (counting the Paks/conv root
     * segment). Directories at depth 4 and files deeper than 4 were skipped
     * before; this rule stays unchanged for Paks, conv/Font, conv/Lang and
     * flat conv/Movie entries.
     */
    public static final int LEGACY_MAX_DEPTH = 4;

    /**
     * Absolute maximum number of path segments for nested movie media
     * packages under conv/Movie (for example
     * conv/Movie/Fam/STANDBY_A_TYPEA_20261014/CLIP/CLIP.mp4, depth 6).
     * Directories never exceed MAX_DEPTH - 1 so a regular file can live
     * inside them.
     */
    public static final int MAX_DEPTH = 6;

    /** Upper bound on directories visited for one selected tree root. */
    public static final int MAX_VISITED_DIRECTORIES = 1024;

    public enum SourceLayout {
        CONVERTED, RAW_STEAM_ROOT, RAW_STEAM_INNER, INVALID
    }

    @FunctionalInterface
    public interface PathProbe<E extends Exception> {
        boolean exists(String path) throws E;
    }

    private SafImportValidation() {
    }

    /**
     * Recognizes directory and regular-file paths relative to the selected root.
     * This is a structural check; mandatory asset sizes are checked before copying.
     */
    public static <E extends Exception> SourceLayout detectSourceLayout(
            PathProbe<E> directory, PathProbe<E> regularFile) throws E {
        if (directory.exists(DataLayout.PAK_DIRECTORY)
                && directory.exists(DataLayout.CONV_DIRECTORY)
                && regularFile.exists("conv/schema.bin")) {
            return SourceLayout.CONVERTED;
        }
        String prefix = DataLayout.STEAM_SUBDIR + "/";
        if (directory.exists(prefix + DataLayout.STEAM_PAKS_REL)
                && regularFile.exists(prefix + DataLayout.STEAM_EXE_REL)) {
            return SourceLayout.RAW_STEAM_ROOT;
        }
        if (directory.exists(DataLayout.STEAM_PAKS_REL)
                && regularFile.exists(DataLayout.STEAM_EXE_REL)) {
            return SourceLayout.RAW_STEAM_INNER;
        }
        return SourceLayout.INVALID;
    }

    public static boolean isValidDocumentName(String name) {
        if (name == null || name.isEmpty()) {
            return false;
        }
        if (name.equals(".") || name.equals("..") || name.contains("..")) {
            return false;
        }
        if (name.indexOf('/') >= 0 || name.indexOf('\\') >= 0
                || name.indexOf('\0') >= 0) {
            return false;
        }
        return true;
    }

    public static boolean isAllowedSubdirectory(String parentRel, String name) {
        if ("conv".equals(parentRel)) {
            return "Font".equals(name) || "Movie".equals(name)
                    || "Lang".equals(name);
        }
        return true;
    }

    public static int segmentCount(String rel) {
        int count = 1;
        for (int i = 0; i < rel.length(); i++) {
            if (rel.charAt(i) == '/') {
                count++;
            }
        }
        return count;
    }

    /**
     * Whether a directory at the given path relative to the selected tree
     * root may be descended into.
     *
     * <p>Depth up to 3 keeps the original rules: only Font, Movie and Lang
     * are allowed as direct children of conv; Paks accepts arbitrary valid
     * subdirectory names. Directories at depth 4 and 5 are allowed only
     * below conv/Movie (nested movie packages). Never deeper than
     * {@link #MAX_DEPTH} - 1 segments. Names are validated for every segment.
     */
    public static boolean isAllowedDirectory(String rel) {
        String[] parts = splitValidRelativePath(rel);
        if (parts == null) {
            return false;
        }
        int depth = parts.length;
        if (depth < 2 || depth >= MAX_DEPTH) {
            return false;
        }
        if (!isAllowedRootAndBranch(parts, true)) {
            return false;
        }
        if (depth < LEGACY_MAX_DEPTH) {
            return true;
        }
        return isUnderConvMovie(parts);
    }

    /**
     * Whether a regular file at the given path relative to the selected tree
     * root may be imported.
     *
     * <p>Files up to depth {@link #LEGACY_MAX_DEPTH} follow the original
     * rules unchanged. Deeper files (depth 5..{@link #MAX_DEPTH}) are
     * accepted only below conv/Movie and only with the {@code .mp4}
     * extension. Names are validated for every segment.
     */
    public static boolean isAllowedFile(String rel) {
        String[] parts = splitValidRelativePath(rel);
        if (parts == null) {
            return false;
        }
        int depth = parts.length;
        if (depth < 2 || depth > MAX_DEPTH) {
            return false;
        }
        if (!isAllowedRootAndBranch(parts, false)) {
            return false;
        }
        if (depth <= LEGACY_MAX_DEPTH) {
            return true;
        }
        if (!isUnderConvMovie(parts)) {
            return false;
        }
        return hasAllowedNestedMediaExtension(parts[parts.length - 1]);
    }

    private static String[] splitValidRelativePath(String rel) {
        if (rel == null || rel.isEmpty()) {
            return null;
        }
        if (rel.startsWith("/") || rel.endsWith("/")
                || rel.indexOf('\\') >= 0) {
            return null;
        }
        String[] parts = rel.split("/", -1);
        if (parts.length < 2) {
            return null;
        }
        for (String part : parts) {
            if (!isValidDocumentName(part)) {
                return null;
            }
        }
        return parts;
    }

    private static boolean isAllowedRootAndBranch(String[] parts,
                                                  boolean directory) {
        if ("Paks".equals(parts[0])) {
            return true;
        }
        if ("conv".equals(parts[0])) {
            if (!directory && parts.length == 2) {
                // Direct files in conv/ (schema.bin, texlz.bin, ...) are
                // allowed by the original importer without a subdir filter.
                return true;
            }
            return isAllowedSubdirectory("conv", parts[1]);
        }
        return false;
    }

    private static boolean isUnderConvMovie(String[] parts) {
        return parts.length >= 3 && "conv".equals(parts[0])
                && "Movie".equals(parts[1]);
    }

    private static boolean hasAllowedNestedMediaExtension(String name) {
        int dot = name.lastIndexOf('.');
        if (dot <= 0 || dot == name.length() - 1) {
            return false;
        }
        return "mp4".equalsIgnoreCase(name.substring(dot + 1));
    }

    /**
     * Whether an existing destination file may be skipped during import.
     * Mirrors the idempotency rule in {@link SafDataImporter#importFromTree}.
     */
    public static boolean shouldSkipExistingFile(boolean destIsFile,
                                                long destSize,
                                                long entrySize) {
        return destIsFile && entrySize > 0L && destSize == entrySize;
    }

    /**
     * Whether a copied file has the expected size. An unknown size (-1) is not
     * treated as an error by itself.
     */
    public static boolean copiedSizeMatches(long expectedSize, long actualSize) {
        return expectedSize <= 0L || actualSize == expectedSize;
    }

    /**
     * Pure result of one copy attempt. A short read, stream error, cancellation,
     * failed rename or size mismatch must all yield {@code false}.
     */
    public static boolean copyEntrySucceeded(boolean streamCompleted,
                                            boolean cancelled,
                                            long copiedBytes,
                                            long expectedSize,
                                            boolean renameOk,
                                            long finalDestSize) {
        if (cancelled || !streamCompleted || !renameOk) {
            return false;
        }
        if (expectedSize > 0L && copiedBytes != expectedSize) {
            return false;
        }
        if (expectedSize > 0L && finalDestSize != expectedSize) {
            return false;
        }
        return true;
    }
}
