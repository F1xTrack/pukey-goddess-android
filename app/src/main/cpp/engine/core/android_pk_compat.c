/* Thin Android adapter for upstream GPL-3.0-or-later pk_file.h:
 *   pk_file_replace(path, data, len, keep_ext)
 * platform/android_saves.[ch] exposes pk_file_replace(path, data, len) inside
 * the configured private save dir. This file keeps the upstream 4-argument
 * contract without modifying platform/. */

#include "android_pk_compat.h"
#include "android_saves.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static int make_backup_name(const char *path, const char *keep_ext, char *out,
                            size_t cap) {
    size_t plen;
    size_t elen;

    if (path == NULL || path[0] == '\0' || keep_ext == NULL ||
        keep_ext[0] == '\0') {
        return -1;
    }
    if (strchr(keep_ext, '/') != NULL || strstr(keep_ext, "..") != NULL) {
        return -1;
    }
    plen = strlen(path);
    elen = strlen(keep_ext);
    if (plen + elen + 1 > cap) {
        return -1;
    }
    memcpy(out, path, plen);
    memcpy(out + plen, keep_ext, elen);
    out[plen + elen] = '\0';
    return 0;
}

static const char *strip_save_prefix(const char *path) {
    static const char prefix[] = "ux0:data/pukey/";

    if (path == NULL) {
        return NULL;
    }
    if (strncmp(path, prefix, sizeof(prefix) - 1) == 0) {
        path += sizeof(prefix) - 1;
    }
    if (strncmp(path, "./", 2) == 0) {
        path += 2;
    }
    return path;
}

int pk_android_file_replace(const char *path, const void *data, size_t len,
                            const char *keep_ext) {
    char backup[PATH_MAX];
    int rc;

    if (path == NULL || path[0] == '\0') {
        return -1;
    }
    if (len != 0 && data == NULL) {
        return -1;
    }

    if (keep_ext != NULL) {
        void *old = NULL;
        size_t old_len = 0;

        if (make_backup_name(path, keep_ext, backup, sizeof(backup)) != 0) {
            return -1;
        }
        if (pk_save_read(strip_save_prefix(path), &old, &old_len,
                         (size_t)-1) == 0) {
            rc = pk_file_replace(backup, old, old_len);
            free(old);
            if (rc != 0) {
                return -1;
            }
        }
    }

    rc = pk_file_replace(path, data, len);
    if (rc != 0) {
        return -1;
    }

    {
        void *check = NULL;
        size_t check_len = 0;

        if (pk_save_read(strip_save_prefix(path), &check, &check_len, len) != 0) {
            return -3;
        }
        if (check_len != len ||
            (len != 0 && memcmp(check, data, len) != 0)) {
            free(check);
            return -3;
        }
        free(check);
    }

    return 0;
}
