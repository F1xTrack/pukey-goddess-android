#ifndef ANDROID_FILES_H
#define ANDROID_FILES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PkFile PkFile;

PkFile *pk_file_open(const char *path);
int64_t pk_file_size(PkFile *f);
int pk_file_read_at(PkFile *f, int64_t off, void *buf, size_t len);
void pk_file_close(PkFile *f);

/* Borrowed descriptors are duplicated; the old table survives open handles. */
int android_files_mount(const char *const *paths, const int *fds, size_t count);
void android_files_unmount(void);

/* App-private fallback root for pk_file_open: strict absolute existing directory.
   0 on success, -1 on error; previous root_dir is preserved on error. */
int android_files_set_root_dir(const char *dir_path);
void android_files_clear_root_dir(void);

#ifdef __cplusplus
}
#endif

#endif /* ANDROID_FILES_H */
