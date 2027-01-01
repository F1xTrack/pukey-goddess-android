/* Minimal host-side <jni.h> stand-in for the pk_video.c state-machine test.
 * Only the types and entry points that pk_video.c actually calls are declared;
 * video_keep_test.c provides the fake JavaVM/JNIEnv implementation. */
#ifndef FAKE_JNI_H
#define FAKE_JNI_H

#include <stdarg.h>
#include <stdint.h>

typedef int32_t jint;
typedef int32_t jsize;
typedef uint8_t jboolean;
typedef void *jobject;
typedef jobject jclass;
typedef jobject jmethodID;
typedef jobject jstring;

#define JNI_TRUE  1
#define JNI_FALSE 0
#define JNI_OK    0
#define JNI_ERR   (-1)

#define JNI_VERSION_1_6 0x00010006

#define JNIEXPORT
#define JNICALL

struct JNINativeInterface;
struct JNIInvokeInterface;

typedef const struct JNINativeInterface *JNIEnv;
typedef const struct JNIInvokeInterface *JavaVM;

struct JNINativeInterface {
    jboolean (*ExceptionCheck)(JNIEnv *env);
    void (*ExceptionClear)(JNIEnv *env);
    jclass (*FindClass)(JNIEnv *env, const char *name);
    jobject (*NewGlobalRef)(JNIEnv *env, jobject obj);
    void (*DeleteLocalRef)(JNIEnv *env, jobject obj);
    void (*DeleteGlobalRef)(JNIEnv *env, jobject obj);
    jmethodID (*GetStaticMethodID)(JNIEnv *env, jclass cls, const char *name, const char *sig);
    jint (*CallStaticIntMethod)(JNIEnv *env, jclass cls, jmethodID mid, ...);
    jboolean (*CallStaticBooleanMethod)(JNIEnv *env, jclass cls, jmethodID mid, ...);
    void (*CallStaticVoidMethod)(JNIEnv *env, jclass cls, jmethodID mid, ...);
    jstring (*NewStringUTF)(JNIEnv *env, const char *utf);
};

struct JNIInvokeInterface {
    jint (*GetEnv)(JavaVM *vm, void **penv, jint version);
    jint (*AttachCurrentThread)(JavaVM *vm, JNIEnv **penv, void *args);
    jint (*DetachCurrentThread)(JavaVM *vm);
};

#endif /* FAKE_JNI_H */
