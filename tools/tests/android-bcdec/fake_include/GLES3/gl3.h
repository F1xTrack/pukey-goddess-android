#ifndef TEST_GL3_H
#define TEST_GL3_H

typedef unsigned int GLuint, GLenum;
typedef int GLint, GLsizei;

#define GL_TEXTURE_2D 0x0DE1
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_UNSIGNED_BYTE 0x1401
#define GL_RED 0x1903
#define GL_RGBA 0x1908
#define GL_ONE 1
#define GL_R8 0x8229
#define GL_RGBA8 0x8058
#define GL_TEXTURE_SWIZZLE_R 0x8E42
#define GL_TEXTURE_SWIZZLE_G 0x8E43
#define GL_TEXTURE_SWIZZLE_B 0x8E44
#define GL_TEXTURE_SWIZZLE_A 0x8E45
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_TEXTURE_MAX_LEVEL 0x813D
#define GL_LINEAR 0x2601
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_REPEAT 0x2901

void glGenTextures(GLsizei n, GLuint *ids);
void glBindTexture(GLenum target, GLuint id);
void glTexParameteri(GLenum target, GLenum name, GLint value);
void glPixelStorei(GLenum name, GLint value);
void glTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h,
                  GLint border, GLenum format, GLenum type, const void *pixels);
void glDeleteTextures(GLsizei n, const GLuint *ids);
#endif
