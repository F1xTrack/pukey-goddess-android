#include <jni.h>

#include "android_files.h"
#include "android_saves.h"

#define ANDROID_FILES_JNI_MAX 128

JNIEXPORT jboolean JNICALL
Java_com_nativeruntimetest_NativeFiles_mount(JNIEnv *env, jclass cls,
                                            jobjectArray paths, jintArray fds) {
    (void)cls;

    jsize path_count;
    jsize fd_count;
    jint *fd_elements = NULL;
    jstring jstrings[ANDROID_FILES_JNI_MAX];
    const char *utf_strings[ANDROID_FILES_JNI_MAX];
    int c_fds[ANDROID_FILES_JNI_MAX];
    const char *path_ptrs[ANDROID_FILES_JNI_MAX];
    size_t i;
    int mount_result;

    if (env == NULL || paths == NULL || fds == NULL) {
        return JNI_FALSE;
    }

    for (i = 0; i < ANDROID_FILES_JNI_MAX; ++i) {
        jstrings[i] = NULL;
        utf_strings[i] = NULL;
        c_fds[i] = -1;
        path_ptrs[i] = NULL;
    }

    path_count = (*env)->GetArrayLength(env, paths);
    fd_count = (*env)->GetArrayLength(env, fds);
    if (path_count != fd_count || path_count < 1 ||
        path_count > ANDROID_FILES_JNI_MAX) {
        return JNI_FALSE;
    }

    fd_elements = (*env)->GetIntArrayElements(env, fds, NULL);
    if (fd_elements == NULL) {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        return JNI_FALSE;
    }
    for (i = 0; i < (size_t)path_count; ++i) {
        c_fds[i] = (int)fd_elements[i];
    }
    (*env)->ReleaseIntArrayElements(env, fds, fd_elements, JNI_ABORT);

    for (i = 0; i < (size_t)path_count; ++i) {
        jstring js;

        js = (jstring)(*env)->GetObjectArrayElement(env, paths, (jsize)i);
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
            for (size_t k = 0; k < i; ++k) {
                if (utf_strings[k] != NULL) {
                    (*env)->ReleaseStringUTFChars(env, jstrings[k],
                                                  utf_strings[k]);
                }
            }
            return JNI_FALSE;
        }
        if (js == NULL) {
            for (size_t k = 0; k < i; ++k) {
                if (utf_strings[k] != NULL) {
                    (*env)->ReleaseStringUTFChars(env, jstrings[k],
                                                  utf_strings[k]);
                }
            }
            return JNI_FALSE;
        }

        jstrings[i] = js;
        utf_strings[i] = (*env)->GetStringUTFChars(env, js, NULL);
        if (utf_strings[i] == NULL) {
            if ((*env)->ExceptionCheck(env)) {
                (*env)->ExceptionClear(env);
            }
            for (size_t k = 0; k < i; ++k) {
                if (utf_strings[k] != NULL) {
                    (*env)->ReleaseStringUTFChars(env, jstrings[k],
                                                  utf_strings[k]);
                }
            }
            return JNI_FALSE;
        }
        path_ptrs[i] = utf_strings[i];
    }

    mount_result = android_files_mount((const char *const *)path_ptrs, c_fds,
                                       (size_t)path_count);

    for (i = 0; i < (size_t)path_count; ++i) {
        if (utf_strings[i] != NULL) {
            (*env)->ReleaseStringUTFChars(env, jstrings[i], utf_strings[i]);
        }
    }

    return (mount_result == 0) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeFiles_unmount(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    android_files_unmount();
}

JNIEXPORT jboolean JNICALL
Java_com_nativeruntimetest_NativeFiles_setSaveDir(JNIEnv *env, jclass cls,
                                                 jstring dirPath) {
    const char *path;
    int result;

    (void)cls;

    if (dirPath == NULL) {
        return JNI_FALSE;
    }

    path = (*env)->GetStringUTFChars(env, dirPath, NULL);
    if (path == NULL) {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        return JNI_FALSE;
    }

    result = android_saves_set_dir(path);
    (*env)->ReleaseStringUTFChars(env, dirPath, path);

    return (result == 0) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeFiles_clearSaveDir(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    android_saves_clear_dir();
}

JNIEXPORT jboolean JNICALL
Java_com_nativeruntimetest_NativeFiles_setDataRootDir(JNIEnv *env, jclass cls,
                                                      jstring dirPath) {
    const char *path;
    int result;

    (void)cls;

    if (env == NULL || dirPath == NULL) {
        return JNI_FALSE;
    }

    path = (*env)->GetStringUTFChars(env, dirPath, NULL);
    if (path == NULL) {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        return JNI_FALSE;
    }

    result = android_files_set_root_dir(path);
    (*env)->ReleaseStringUTFChars(env, dirPath, path);

    return (result == 0) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_nativeruntimetest_NativeFiles_clearDataRootDir(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    android_files_clear_root_dir();
}