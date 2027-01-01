#ifndef ANDROID_GLES_H
#define ANDROID_GLES_H

#include <GLES3/gl3.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

GLuint android_gl_compile_shader(GLenum type, const char *src, char *err_buf, size_t err_buf_len);
GLuint android_gl_link_program(const char *vs_src, const char *fs_src, char *err_buf, size_t err_buf_len);
GLuint android_gl_create_texture_2d(int width, int height, int is_r8, const void *pixels, int linear_filter, int clamp_to_edge);
int android_gl_update_buffer_orphan(GLenum target, GLuint vbo, const void *data, size_t bytes, GLenum usage);

#ifdef __cplusplus
}
#endif

#endif /* ANDROID_GLES_H */
