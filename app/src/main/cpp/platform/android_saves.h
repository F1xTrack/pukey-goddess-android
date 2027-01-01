#ifndef ANDROID_SAVES_H
#define ANDROID_SAVES_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int android_saves_set_dir(const char *dir_path);
int android_saves_clear_dir(void);
/* Reads a regular file inside the configured save dir. Accepts a simple name,
 * "ux0:data/pukey/<name>" or an absolute "<save_dir>/<name>" path; rejects
 * other paths, traversal, symlinks and non-regular files. */
int pk_save_read(const char *rel_name, void **out_buf, size_t *out_size,
                 size_t max_bytes);
/* Same strict resolution/opening, but reads at most cap bytes into dst like
 * fread(dst, 1, cap, f): 0 = opened and read (short file allowed, *out_nr
 * reports bytes actually read), -1 = invalid path/missing/non-regular/read
 * error. Useful for fixed-layout save records without allocating whole file. */
int pk_save_read_prefix(const char *path, void *dst, size_t cap, size_t *out_nr);
/* Best-effort unlink of a simple/virtual save name and its .tmp/.bak siblings
 * in the configured save dir. Never falls back or removes directories. */
void android_saves_delete_slot(const char *path);
#ifndef pk_file_replace
/* pk_file.h (Android) defines a 4-argument macro pk_file_replace that maps to
 * pk_android_file_replace; skip this 3-argument prototype when that macro is active. */
int pk_file_replace(const char *path, const void *data, size_t len);
#endif

#ifdef __cplusplus
}
#endif

#endif /* ANDROID_SAVES_H */
