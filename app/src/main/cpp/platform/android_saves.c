#include "android_saves.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static char *g_save_dir = NULL;
static pthread_mutex_t g_save_dir_lock = PTHREAD_MUTEX_INITIALIZER;

static int close_fd(int fd) {
    while (close(fd) != 0) {
        if (errno != EINTR) {
            return -1;
        }
    }
    return 0;
}

static int fsync_fd(int fd) {
    while (fsync(fd) != 0) {
        if (errno != EINTR) {
            return -1;
        }
    }
    return 0;
}

static int valid_name(const char *name) {
    const char *p;

    if (name == NULL || name[0] == '\0') {
        return 0;
    }
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return 0;
    }
    if (strstr(name, "..") != NULL) {
        return 0;
    }
    for (p = name; *p != '\0'; ++p) {
        if (*p == '/') {
            return 0;
        }
    }
    return 1;
}

static int resolve_name(const char *path, char *name, size_t name_size) {
    static const char prefix[] = "ux0:data/pukey/";
    const char *candidate = path;

    if (path == NULL || name == NULL || name_size == 0) {
        return -1;
    }
    if (strncmp(path, prefix, sizeof(prefix) - 1) == 0) {
        candidate = path + (sizeof(prefix) - 1);
        if (candidate[0] == '\0') {
            return -1;
        }
    }
    if (strchr(candidate, '/') != NULL) {
        return -1;
    }
    if (!valid_name(candidate)) {
        return -1;
    }
    if (strlen(candidate) + 1 > name_size) {
        return -1;
    }
    strcpy(name, candidate);
    return 0;
}

static char *dup_save_dir(void);

/* Read-side resolver: simple name, "ux0:data/pukey/<name>" or an absolute
 * "<save_dir>/<name>" path. Only a strict direct child of save_dir is allowed;
 * write path keeps resolve_name() unchanged. */
static int resolve_read_name(const char *path, char *name, size_t name_size) {
    char *dir;
    size_t dir_len;
    const char *candidate;

    if (path == NULL || name == NULL || name_size == 0 || path[0] == '\0') {
        return -1;
    }
    if (path[0] != '/') {
        return resolve_name(path, name, name_size);
    }
    dir = dup_save_dir();
    if (dir == NULL) {
        return -1;
    }
    dir_len = strlen(dir);
    if (dir_len == 0 || strncmp(path, dir, dir_len) != 0) {
        free(dir);
        return -1;
    }
    if (dir[dir_len - 1] == '/') {
        candidate = path + dir_len;
    } else if (path[dir_len] == '/') {
        candidate = path + dir_len + 1;
    } else {
        free(dir);
        return -1;
    }
    if (candidate[0] == '\0' || strchr(candidate, '/') != NULL ||
        !valid_name(candidate) || strlen(candidate) + 1 > name_size) {
        free(dir);
        return -1;
    }
    strcpy(name, candidate);
    free(dir);
    return 0;
}

static char *dup_save_dir(void) {
    char *copy;

    if (pthread_mutex_lock(&g_save_dir_lock) != 0) {
        return NULL;
    }
    copy = g_save_dir != NULL ? strdup(g_save_dir) : NULL;
    pthread_mutex_unlock(&g_save_dir_lock);
    return copy;
}

int android_saves_set_dir(const char *dir_path) {
    struct stat st;
    char *copy;

    if (dir_path == NULL || dir_path[0] == '\0' || dir_path[0] != '/') {
        return -1;
    }
    if (stat(dir_path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        return -1;
    }
    copy = strdup(dir_path);
    if (copy == NULL) {
        return -1;
    }
    if (pthread_mutex_lock(&g_save_dir_lock) != 0) {
        free(copy);
        return -1;
    }
    free(g_save_dir);
    g_save_dir = copy;
    pthread_mutex_unlock(&g_save_dir_lock);
    return 0;
}

int android_saves_clear_dir(void) {
    if (pthread_mutex_lock(&g_save_dir_lock) != 0) {
        return -1;
    }
    free(g_save_dir);
    g_save_dir = NULL;
    pthread_mutex_unlock(&g_save_dir_lock);
    return 0;
}

int pk_save_read(const char *rel_name, void **out_buf, size_t *out_size,
                 size_t max_bytes) {
    char *dir;
    char name[PATH_MAX];
    char path[PATH_MAX * 2];
    int fd;
    struct stat st;
    void *buf;
    size_t size;
    size_t done = 0;

    if (rel_name == NULL || out_buf == NULL || out_size == NULL) {
        return -1;
    }
    *out_buf = NULL;
    *out_size = 0;
    if (resolve_read_name(rel_name, name, sizeof(name)) != 0) {
        return -1;
    }

    dir = dup_save_dir();
    if (dir == NULL) {
        return -1;
    }
    if (snprintf(path, sizeof(path), "%s/%s", dir, name) < 0 ||
        (size_t)snprintf(path, sizeof(path), "%s/%s", dir, name) >=
            sizeof(path)) {
        free(dir);
        return -1;
    }
    free(dir);

    fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return -1;
    }
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0) {
        close_fd(fd);
        return -1;
    }
    if ((unsigned long long)st.st_size > (unsigned long long)max_bytes) {
        close_fd(fd);
        return -1;
    }
    size = (size_t)st.st_size;
    if (size == (size_t)-1) {
        close_fd(fd);
        return -1;
    }

    buf = malloc(size + 1);
    if (buf == NULL) {
        close_fd(fd);
        return -1;
    }
    ((unsigned char *)buf)[size] = '\0';

    while (done < size) {
        ssize_t result = read(fd, (char *)buf + done, size - done);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            free(buf);
            close_fd(fd);
            return -1;
        }
        if (result == 0) {
            free(buf);
            close_fd(fd);
            return -1;
        }
        done += (size_t)result;
    }
    if (close_fd(fd) != 0) {
        free(buf);
        return -1;
    }

    *out_buf = buf;
    *out_size = size;
    return 0;
}

int pk_save_read_prefix(const char *path, void *dst, size_t cap, size_t *out_nr) {
    char *dir;
    char name[PATH_MAX];
    char full[PATH_MAX * 2];
    int fd;
    struct stat st;
    size_t done = 0;

    if (path == NULL || out_nr == NULL || (cap != 0 && dst == NULL)) {
        return -1;
    }
    *out_nr = 0;
    if (resolve_read_name(path, name, sizeof(name)) != 0) {
        return -1;
    }
    dir = dup_save_dir();
    if (dir == NULL) {
        return -1;
    }
    if (snprintf(full, sizeof(full), "%s/%s", dir, name) < 0 ||
        (size_t)snprintf(full, sizeof(full), "%s/%s", dir, name) >=
            sizeof(full)) {
        free(dir);
        return -1;
    }
    free(dir);

    fd = open(full, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return -1;
    }
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close_fd(fd);
        return -1;
    }
    while (done < cap) {
        ssize_t result = read(fd, (char *)dst + done, cap - done);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            close_fd(fd);
            return -1;
        }
        if (result == 0) {
            break;
        }
        done += (size_t)result;
    }
    if (close_fd(fd) != 0) {
        return -1;
    }
    *out_nr = done;
    return 0;
}

void android_saves_delete_slot(const char *path) {
    static const char *const suffixes[] = { "", ".tmp", ".bak" };
    char name[PATH_MAX];
    if (resolve_name(path, name, sizeof(name)) != 0) {
        return;
    }
    size_t len = strlen(name);
    if (len > sizeof(name) - sizeof(".tmp")) {
        return;
    }

    char *dir = dup_save_dir();
    if (dir == NULL) {
        return;
    }
    /* Pin one save directory for all siblings; never follow a replaced root leaf. */
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    free(dir);
    if (fd < 0) {
        return;
    }

    for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); ++i) {
        strcpy(name + len, suffixes[i]);
        while (unlinkat(fd, name, 0) != 0 && errno == EINTR) {
            /* A missing or failed entry must not prevent processing siblings. */
        }
    }
    close_fd(fd);
}

int pk_file_replace(const char *path, const void *data, size_t len) {
    char name[PATH_MAX];
    char *dir;
    char target[PATH_MAX * 2];
    char tmp[PATH_MAX * 2];
    int fd;
    int target_fd;
    struct stat st;
    size_t done = 0;

    if (path == NULL) {
        return -1;
    }
    if (len != 0 && data == NULL) {
        return -1;
    }
    if (resolve_name(path, name, sizeof(name)) != 0) {
        return -1;
    }

    dir = dup_save_dir();
    if (dir == NULL) {
        return -1;
    }
    if (snprintf(target, sizeof(target), "%s/%s", dir, name) < 0 ||
        (size_t)snprintf(target, sizeof(target), "%s/%s", dir, name) >=
            sizeof(target)) {
        free(dir);
        return -1;
    }
    if (snprintf(tmp, sizeof(tmp), "%s/%s.tmp", dir, name) < 0 ||
        (size_t)snprintf(tmp, sizeof(tmp), "%s/%s.tmp", dir, name) >=
            sizeof(tmp)) {
        free(dir);
        return -1;
    }

    target_fd = open(target, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (target_fd >= 0) {
        if (fstat(target_fd, &st) != 0 || !S_ISREG(st.st_mode)) {
            close_fd(target_fd);
            free(dir);
            return -1;
        }
        close_fd(target_fd);
    } else if (errno != ENOENT) {
        free(dir);
        return -1;
    }

    fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
              0600);
    if (fd < 0) {
        free(dir);
        return -1;
    }

    while (done < len) {
        ssize_t result = write(fd, (const char *)data + done, len - done);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            close_fd(fd);
            unlink(tmp);
            free(dir);
            return -1;
        }
        if (result == 0) {
            close_fd(fd);
            unlink(tmp);
            free(dir);
            return -1;
        }
        done += (size_t)result;
    }

    if (fsync_fd(fd) != 0) {
        close_fd(fd);
        unlink(tmp);
        free(dir);
        return -1;
    }
    if (close_fd(fd) != 0) {
        unlink(tmp);
        free(dir);
        return -1;
    }

    if (rename(tmp, target) != 0) {
        unlink(tmp);
        free(dir);
        return -1;
    }

    {
        int dir_fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dir_fd < 0) {
            free(dir);
            return -1;
        }
        if (fsync_fd(dir_fd) != 0) {
            close_fd(dir_fd);
            free(dir);
            return -1;
        }
        close_fd(dir_fd);
    }

    free(dir);
    return 0;
}
