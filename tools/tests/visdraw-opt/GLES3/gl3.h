/* Stub GLES3/gl3.h for the host test of pk_visdraw.c (only the entry points pk_visdraw.c uses). */
#ifndef HOST_GLES3_GL3_H
#define HOST_GLES3_GL3_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned int GLuint;
typedef int          GLint;
typedef unsigned int GLenum;
typedef int          GLsizei;
typedef ptrdiff_t    GLsizeiptr;
typedef ptrdiff_t    GLintptr;

#define GL_ARRAY_BUFFER         0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW          0x88E4
#define GL_DYNAMIC_DRAW         0x88E8

void glGenBuffers(GLsizei n, GLuint *buffers);
void glDeleteBuffers(GLsizei n, const GLuint *buffers);
void glBindBuffer(GLenum target, GLuint buffer);
void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage);
void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data);

#ifdef __cplusplus
}
#endif

#endif /* HOST_GLES3_GL3_H */
