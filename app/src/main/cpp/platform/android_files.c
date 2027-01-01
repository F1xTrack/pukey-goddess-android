#include "android_files.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    char *path;
    int fd;
    int64_t size;
} MountEntry;

struct PkFile {
    int fd;
    int64_t size;
};

static MountEntry *g_entries = NULL;
static size_t g_count = 0;
static char *g_root_dir = NULL;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static int path_is_bad(const char *path) {
    char *copy;
    char *token;
    char *save = NULL;
    int bad = 0;

    if (path == NULL || path[0] == '\0') {
        return 1;
    }
    if (path[0] == '/') {
        return 1;
    }

    copy = strdup(path);
    if (copy == NULL) {
        return 1;
    }

    for (token = strtok_r(copy, "/", &save); token != NULL;
         token = strtok_r(NULL, "/", &save)) {
        if (token[0] == '\0' || strcmp(token, ".") == 0 ||
            strcmp(token, "..") == 0) {
            bad = 1;
            break;
        }
    }

    free(copy);
    return bad;
}

static MountEntry *find_entry_locked(const char *path) {
    size_t i;

    for (i = 0; i < g_count; ++i) {
        if (strcmp(g_entries[i].path, path) == 0) {
            return &g_entries[i];
        }
    }
    return NULL;
}

static void free_table(MountEntry *entries, size_t count) {
    size_t i;

    if (entries == NULL) {
        return;
    }
    for (i = 0; i < count; ++i) {
        free(entries[i].path);
        if (entries[i].fd >= 0) {
            close(entries[i].fd);
        }
    }
    free(entries);
}

int android_files_mount(const char *const *paths, const int *fds, size_t count) {
    MountEntry *new_entries;
    size_t i;
    size_t j;
    int lock_result;

    if (count == 0 || paths == NULL || fds == NULL) {
        return -1;
    }

    for (i = 0; i < count; ++i) {
        if (paths[i] == NULL || path_is_bad(paths[i])) {
            return -1;
        }
    }
    for (i = 0; i < count; ++i) {
        for (j = i + 1; j < count; ++j) {
            if (strcmp(paths[i], paths[j]) == 0) {
                return -1;
            }
        }
    }

    new_entries = calloc(count, sizeof(*new_entries));
    if (new_entries == NULL) {
        return -1;
    }

    for (i = 0; i < count; ++i) {
        struct stat st;

        new_entries[i].path = strdup(paths[i]);
        if (new_entries[i].path == NULL) {
            free_table(new_entries, count);
            return -1;
        }

        new_entries[i].fd = dup(fds[i]);
        if (new_entries[i].fd < 0) {
            free_table(new_entries, count);
            return -1;
        }

        (void)fcntl(new_entries[i].fd, F_SETFD, FD_CLOEXEC);

        if (fstat(new_entries[i].fd, &st) != 0 || !S_ISREG(st.st_mode)) {
            free_table(new_entries, count);
            return -1;
        }
        new_entries[i].size = (int64_t)st.st_size;
    }

    lock_result = pthread_mutex_lock(&g_lock);
    if (lock_result != 0) {
        free_table(new_entries, count);
        return -1;
    }

    {
        MountEntry *old_entries = g_entries;
        size_t old_count = g_count;

        g_entries = new_entries;
        g_count = count;
        pthread_mutex_unlock(&g_lock);

        free_table(old_entries, old_count);
    }

    return 0;
}

void android_files_unmount(void) {
    MountEntry *old_entries;
    size_t old_count;

    if (pthread_mutex_lock(&g_lock) != 0) {
        return;
    }

    old_entries = g_entries;
    old_count = g_count;
    g_entries = NULL;
    g_count = 0;
    pthread_mutex_unlock(&g_lock);

    free_table(old_entries, old_count);
}

int android_files_set_root_dir(const char *dir_path) {
    struct stat st;
    char *copy;
    char *old;
    int lock_result;

    lock_result = pthread_mutex_lock(&g_lock);
    if (lock_result != 0) {
        return -1;
    }
    if (dir_path == NULL || dir_path[0] == '\0' || dir_path[0] != '/' ||
        strchr(dir_path, '\\') != NULL) {
        pthread_mutex_unlock(&g_lock);
        return -1;
    }
    if (stat(dir_path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        pthread_mutex_unlock(&g_lock);
        return -1;
    }
    copy = strdup(dir_path);
    if (copy == NULL) {
        pthread_mutex_unlock(&g_lock);
        return -1;
    }
    old = g_root_dir;
    g_root_dir = copy;
    pthread_mutex_unlock(&g_lock);
    free(old);
    return 0;
}

void android_files_clear_root_dir(void) {
    char *old;

    if (pthread_mutex_lock(&g_lock) != 0) {
        return;
    }
    old = g_root_dir;
    g_root_dir = NULL;
    pthread_mutex_unlock(&g_lock);
    free(old);
}

static int root_relative_path_is_bad(const char *path) {
    const char *p;

    if (path == NULL || path[0] == '\0' || path[0] == '/') {
        return 1;
    }
    for (p = path; *p != '\0'; ++p) {
        if (*p == '\\') {
            return 1;
        }
    }
    return path_is_bad(path);
}

static PkFile *open_from_root_dir(char *root, const char *rel) {
    struct stat st;
    PkFile *file;
    size_t root_len;
    size_t rel_len;
    size_t total;
    int need_slash;
    int fd;
    char *full;

    if (root == NULL || root[0] == '\0' || root[0] != '/') {
        free(root);
        return NULL;
    }
    if (root_relative_path_is_bad(rel)) {
        free(root);
        return NULL;
    }

    root_len = strlen(root);
    rel_len = strlen(rel);
    total = root_len + rel_len + 2;
    if (total < root_len || total < rel_len) {
        free(root);
        return NULL;
    }
    need_slash = (root[root_len - 1] != '/');
    full = malloc(total);
    if (full == NULL) {
        free(root);
        return NULL;
    }
    memcpy(full, root, root_len);
    if (need_slash) {
        full[root_len++] = '/';
    }
    memcpy(full + root_len, rel, rel_len + 1);
    free(root);

    fd = open(full, O_RDONLY | O_CLOEXEC);
    free(full);
    if (fd < 0) {
        return NULL;
    }
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return NULL;
    }

    file = calloc(1, sizeof(*file));
    if (file == NULL) {
        close(fd);
        return NULL;
    }
    file->fd = fd;
    file->size = (int64_t)st.st_size;
    return file;
}

PkFile *pk_file_open(const char *path) {
    const char *prefix = "ux0:data/pukey/";
    const char *key = path;
    MountEntry *entry;
    char *root = NULL;
    int owned_fd;
    PkFile *file;

    if (path == NULL || path[0] == '\0') {
        return NULL;
    }

    if (strncmp(path, prefix, strlen(prefix)) == 0) {
        key = path + strlen(prefix);
        if (key[0] == '\0') {
            return NULL;
        }
    }
    while (strncmp(key, "./", 2) == 0) {
        key += 2;
        if (key[0] == '\0') {
            return NULL;
        }
    }

    if (pthread_mutex_lock(&g_lock) != 0) {
        return NULL;
    }

    entry = find_entry_locked(key);
    if (entry == NULL) {
        root = (g_root_dir != NULL) ? strdup(g_root_dir) : NULL;

        pthread_mutex_unlock(&g_lock);
        if (root == NULL) {
            return NULL;
        }
        return open_from_root_dir(root, key);
    }

    owned_fd = dup(entry->fd);
    if (owned_fd < 0) {
        pthread_mutex_unlock(&g_lock);
        return NULL;
    }

    (void)fcntl(owned_fd, F_SETFD, FD_CLOEXEC);

    pthread_mutex_unlock(&g_lock);

    file = calloc(1, sizeof(*file));
    if (file == NULL) {
        close(owned_fd);
        return NULL;
    }

    file->fd = owned_fd;
    file->size = entry->size;
    return file;
}

int64_t pk_file_size(PkFile *f) {
    if (f == NULL) {
        return -1;
    }
    return f->size;
}

int pk_file_read_at(PkFile *f, int64_t off, void *buf, size_t len) {
    size_t done = 0;

    if (f == NULL || f->fd < 0) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }
    if (buf == NULL || off < 0) {
        return -1;
    }
    if ((uint64_t)off + (uint64_t)len < (uint64_t)off) {
        return -1;
    }
    if ((uint64_t)off + (uint64_t)len > (uint64_t)f->size) {
        return -1;
    }

    while (done < len) {
        ssize_t result = pread(f->fd, (char *)buf + done, len - done,
                               (off_t)(off + (int64_t)done));
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (result == 0) {
            return -1;
        }
        done += (size_t)result;
    }

    return 0;
}

void pk_file_close(PkFile *f) {
    if (f == NULL) {
        return;
    }
    if (f->fd >= 0) {
        close(f->fd);
        f->fd = -1;
    }
    free(f);
}
