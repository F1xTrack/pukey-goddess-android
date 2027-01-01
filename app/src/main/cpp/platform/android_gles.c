#include "android_gles.h"

#include <string.h>

static void write_info_log(GLuint object, int is_program, char *buf, size_t len) {
    if (buf == NULL || len == 0) {
        return;
    }
    buf[0] = '\0';
    if (is_program) {
        GLint written = 0;
        glGetProgramInfoLog(object, (GLsizei)len, &written, buf);
        if (written < 0 || (size_t)written >= len) {
            buf[len - 1] = '\0';
        }
    } else {
        GLint written = 0;
        glGetShaderInfoLog(object, (GLsizei)len, &written, buf);
        if (written < 0 || (size_t)written >= len) {
            buf[len - 1] = '\0';
        }
    }
}

GLuint android_gl_compile_shader(GLenum type, const char *src, char *err_buf, size_t err_buf_len) {
    GLuint shader;
    GLint status = GL_FALSE;

    if (src == NULL) {
        if (err_buf != NULL && err_buf_len > 0) {
            strncpy(err_buf, "null shader source", err_buf_len - 1);
            err_buf[err_buf_len - 1] = '\0';
        }
        return 0;
    }

    shader = glCreateShader(type);
    if (shader == 0) {
        if (err_buf != NULL && err_buf_len > 0) {
            strncpy(err_buf, "glCreateShader failed", err_buf_len - 1);
            err_buf[err_buf_len - 1] = '\0';
        }
        return 0;
    }

    glShaderSource(shader, 1, &src, NULL);
    glCompileShader(shader);
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status != GL_TRUE) {
        write_info_log(shader, 0, err_buf, err_buf_len);
        glDeleteShader(shader);
        return 0;
    }

    if (err_buf != NULL && err_buf_len > 0) {
        err_buf[0] = '\0';
    }
    return shader;
}

GLuint android_gl_link_program(const char *vs_src, const char *fs_src, char *err_buf, size_t err_buf_len) {
    GLuint vs = 0;
    GLuint fs = 0;
    GLuint program = 0;
    GLint status = GL_FALSE;

    if (vs_src == NULL || fs_src == NULL) {
        if (err_buf != NULL && err_buf_len > 0) {
            strncpy(err_buf, "null shader source", err_buf_len - 1);
            err_buf[err_buf_len - 1] = '\0';
        }
        return 0;
    }

    vs = android_gl_compile_shader(GL_VERTEX_SHADER, vs_src, err_buf, err_buf_len);
    if (vs == 0) {
        return 0;
    }
    fs = android_gl_compile_shader(GL_FRAGMENT_SHADER, fs_src, err_buf, err_buf_len);
    if (fs == 0) {
        glDeleteShader(vs);
        return 0;
    }

    program = glCreateProgram();
    if (program == 0) {
        glDeleteShader(vs);
        glDeleteShader(fs);
        if (err_buf != NULL && err_buf_len > 0) {
            strncpy(err_buf, "glCreateProgram failed", err_buf_len - 1);
            err_buf[err_buf_len - 1] = '\0';
        }
        return 0;
    }

    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glGetProgramiv(program, GL_LINK_STATUS, &status);

    glDeleteShader(vs);
    glDeleteShader(fs);

    if (status != GL_TRUE) {
        write_info_log(program, 1, err_buf, err_buf_len);
        glDeleteProgram(program);
        return 0;
    }

    if (err_buf != NULL && err_buf_len > 0) {
        err_buf[0] = '\0';
    }
    return program;
}

GLuint android_gl_create_texture_2d(int width, int height, int is_r8, const void *pixels, int linear_filter, int clamp_to_edge) {
    GLuint texture = 0;
    GLenum internal_format;
    GLenum format;
    GLenum filter;
    GLenum wrap;
    GLint prev_unpack = 1;
    GLenum error;

    if (width <= 0 || height <= 0) {
        return 0;
    }

    internal_format = is_r8 ? GL_R8 : GL_RGBA8;
    format = is_r8 ? GL_RED : GL_RGBA;
    filter = linear_filter ? GL_LINEAR : GL_NEAREST;
    wrap = clamp_to_edge ? GL_CLAMP_TO_EDGE : GL_REPEAT;

    glGenTextures(1, &texture);
    if (texture == 0) {
        return 0;
    }

    glBindTexture(GL_TEXTURE_2D, texture);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)internal_format, width, height, 0, format, GL_UNSIGNED_BYTE, pixels);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);

    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
    error = glGetError();
    if (error != GL_NO_ERROR) {
        glDeleteTextures(1, &texture);
        return 0;
    }

    return texture;
}

int android_gl_update_buffer_orphan(GLenum target, GLuint vbo, const void *data, size_t bytes, GLenum usage) {
    GLenum error;

    if (vbo == 0 || data == NULL || bytes == 0) {
        return -1;
    }

    glBindBuffer(target, vbo);
    glBufferData(target, (GLsizeiptr)bytes, NULL, usage);
    glBufferSubData(target, 0, (GLsizeiptr)bytes, data);
    error = glGetError();
    if (error != GL_NO_ERROR) {
        return -1;
    }
    return 0;
}
