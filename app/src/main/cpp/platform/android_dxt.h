#ifndef ANDROID_DXT_H
#define ANDROID_DXT_H

#include <stddef.h>
#include <stdint.h>

int android_dxt1_decode_rgba8(const uint8_t *src, size_t src_bytes,
                              int width, int height,
                              uint8_t *dst_rgba, size_t dst_bytes);

int android_dxt5_decode_rgba8(const uint8_t *src, size_t src_bytes,
                              int width, int height,
                              uint8_t *dst_rgba, size_t dst_bytes);

#endif