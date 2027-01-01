#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "android_dxt.h"

static int failures = 0;

static void check(int cond, const char *msg) {
    if (!cond) {
        failures++;
        printf("FAIL: %s\n", msg);
    }
}

static void put_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void put_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static void make_bc1_block(uint8_t *b, uint16_t c0, uint16_t c1, uint32_t indices) {
    put_u16_le(b, c0);
    put_u16_le(b + 2, c1);
    put_u32_le(b + 4, indices);
}

static void make_bc3_block(uint8_t *b, uint8_t a0, uint8_t a1,
                          uint64_t alpha_indices, uint16_t c0, uint16_t c1,
                          uint32_t color_indices) {
    b[0] = a0;
    b[1] = a1;
    for (int i = 0; i < 6; i++) {
        b[2 + i] = (uint8_t)((alpha_indices >> (8 * i)) & 0xFF);
    }
    put_u16_le(b + 8, c0);
    put_u16_le(b + 10, c1);
    put_u32_le(b + 12, color_indices);
}

int main(void) {
    uint8_t dst[4 * 4 * 4];
    uint8_t block[8];
    uint8_t block5[16];

    /* DXT1, 4-colour mode, white/black. */
    make_bc1_block(block, 0xFFFF, 0x0000, 0x00000000u);
    check(android_dxt1_decode_rgba8(block, 8, 4, 4, dst, sizeof(dst)) == 0,
          "dxt1 white block status");
    for (int i = 0; i < 16; i++) {
        check(dst[i * 4 + 0] == 255 && dst[i * 4 + 1] == 255 &&
              dst[i * 4 + 2] == 255 && dst[i * 4 + 3] == 255,
              "dxt1 index 0 white");
    }

    make_bc1_block(block, 0xFFFF, 0x0000, 0x55555555u);
    check(android_dxt1_decode_rgba8(block, 8, 4, 4, dst, sizeof(dst)) == 0,
          "dxt1 black block status");
    for (int i = 0; i < 16; i++) {
        check(dst[i * 4 + 0] == 0 && dst[i * 4 + 1] == 0 &&
              dst[i * 4 + 2] == 0 && dst[i * 4 + 3] == 255,
              "dxt1 index 1 black");
    }

    make_bc1_block(block, 0xFFFF, 0x0000, 0xAAAAAAAAu);
    check(android_dxt1_decode_rgba8(block, 8, 4, 4, dst, sizeof(dst)) == 0,
          "dxt1 two-thirds block status");
    for (int i = 0; i < 16; i++) {
        check(dst[i * 4 + 0] == 170 && dst[i * 4 + 1] == 170 &&
              dst[i * 4 + 2] == 170 && dst[i * 4 + 3] == 255,
              "dxt1 index 2 interpolation");
    }

    make_bc1_block(block, 0xFFFF, 0x0000, 0xFFFFFFFFu);
    check(android_dxt1_decode_rgba8(block, 8, 4, 4, dst, sizeof(dst)) == 0,
          "dxt1 one-third block status");
    for (int i = 0; i < 16; i++) {
        check(dst[i * 4 + 0] == 85 && dst[i * 4 + 1] == 85 &&
              dst[i * 4 + 2] == 85 && dst[i * 4 + 3] == 255,
              "dxt1 index 3 interpolation");
    }

    /* DXT1, 3-colour + transparent mode. */
    make_bc1_block(block, 0x0000, 0xFFFF, 0xAAAAAAAAu);
    check(android_dxt1_decode_rgba8(block, 8, 4, 4, dst, sizeof(dst)) == 0,
          "dxt1 transparent middle status");
    for (int i = 0; i < 16; i++) {
        check(dst[i * 4 + 0] == 127 && dst[i * 4 + 1] == 127 &&
              dst[i * 4 + 2] == 127 && dst[i * 4 + 3] == 255,
              "dxt1 index 2 middle");
    }

    make_bc1_block(block, 0x0000, 0xFFFF, 0xFFFFFFFFu);
    check(android_dxt1_decode_rgba8(block, 8, 4, 4, dst, sizeof(dst)) == 0,
          "dxt1 transparent index 3 status");
    for (int i = 0; i < 16; i++) {
        check(dst[i * 4 + 0] == 0 && dst[i * 4 + 1] == 0 &&
              dst[i * 4 + 2] == 0 && dst[i * 4 + 3] == 0,
              "dxt1 index 3 transparent");
    }

    /* DXT5, 8-alpha mode. */
    memset(block5, 0, sizeof(block5));
    make_bc3_block(block5, 255, 0, 0, 0xFFFF, 0x0000, 0x00000000u);
    check(android_dxt5_decode_rgba8(block5, 16, 4, 4, dst, sizeof(dst)) == 0,
          "dxt5 8-alpha max status");
    check(dst[3] == 255 && dst[0] == 255 && dst[1] == 255 && dst[2] == 255,
          "dxt5 8-alpha index 0");

    memset(block5, 0, sizeof(block5));
    /* alpha indices all 7: 0x003FFFFF in 48 bits. */
    make_bc3_block(block5, 255, 0, 0x003FFFFFu, 0xFFFF, 0x0000, 0x00000000u);
    check(android_dxt5_decode_rgba8(block5, 16, 4, 4, dst, sizeof(dst)) == 0,
          "dxt5 8-alpha min status");
    check(dst[3] == 36, "dxt5 8-alpha index 7");

    /* DXT5, 6-alpha mode. */
    memset(block5, 0, sizeof(block5));
    make_bc3_block(block5, 10, 20, 0, 0xFFFF, 0x0000, 0x00000000u);
    /* alpha indices all 6. */
    {
        uint64_t bits = 0;
        for (int i = 0; i < 16; i++) {
            bits |= ((uint64_t)6) << (3 * i);
        }
        make_bc3_block(block5, 10, 20, bits, 0xFFFF, 0x0000, 0x00000000u);
    }
    check(android_dxt5_decode_rgba8(block5, 16, 4, 4, dst, sizeof(dst)) == 0,
          "dxt5 6-alpha zero status");
    check(dst[3] == 0, "dxt5 6-alpha index 6");

    memset(block5, 0, sizeof(block5));
    {
        uint64_t bits = 0;
        for (int i = 0; i < 16; i++) {
            bits |= ((uint64_t)7) << (3 * i);
        }
        make_bc3_block(block5, 10, 20, bits, 0xFFFF, 0x0000, 0x00000000u);
    }
    check(android_dxt5_decode_rgba8(block5, 16, 4, 4, dst, sizeof(dst)) == 0,
          "dxt5 6-alpha max status");
    check(dst[3] == 255, "dxt5 6-alpha index 7");

    /* DXT5 colour stays 4-colour even when c0 <= c1. */
    memset(block5, 0, sizeof(block5));
    make_bc3_block(block5, 100, 100, 0, 0x0000, 0xFFFF, 0xAAAAAAAAu);
    check(android_dxt5_decode_rgba8(block5, 16, 4, 4, dst, sizeof(dst)) == 0,
          "dxt5 colour forced status");
    check(dst[0] == 85 && dst[1] == 85 && dst[2] == 85 && dst[3] == 100,
          "dxt5 colour forced interpolation");

    /* Non-multiple dimensions: 5x3, two 4x4 blocks. */
    {
        uint8_t small_src[16];
        memset(small_src, 0, sizeof(small_src));
        make_bc1_block(small_src, 0xFFFF, 0x0000, 0x00000000u);
        make_bc1_block(small_src + 8, 0xFFFF, 0x0000, 0x00000000u);
        uint8_t small_dst[5 * 3 * 4 + 1];
        small_dst[5 * 3 * 4] = 0xAB;
        check(android_dxt1_decode_rgba8(small_src, 16, 5, 3, small_dst,
                                       5 * 3 * 4) == 0,
              "dxt1 5x3 status");
        for (int i = 0; i < 5 * 3; i++) {
            check(small_dst[i * 4 + 0] == 255 && small_dst[i * 4 + 1] == 255 &&
                  small_dst[i * 4 + 2] == 255 && small_dst[i * 4 + 3] == 255,
                  "dxt1 5x3 pixels");
        }
        check(small_dst[5 * 3 * 4] == 0xAB, "dxt1 5x3 canary");
    }

    /* Invalid arguments. */
    check(android_dxt1_decode_rgba8(NULL, 8, 4, 4, dst, sizeof(dst)) == -1,
          "dxt1 null src");
    check(android_dxt1_decode_rgba8(block, 8, 4, 4, NULL, sizeof(dst)) == -1,
          "dxt1 null dst");
    check(android_dxt1_decode_rgba8(block, 8, 0, 4, dst, sizeof(dst)) == -1,
          "dxt1 zero width");
    check(android_dxt1_decode_rgba8(block, 8, 4, 0, dst, sizeof(dst)) == -1,
          "dxt1 zero height");
    check(android_dxt1_decode_rgba8(block, 7, 4, 4, dst, sizeof(dst)) == -1,
          "dxt1 short src");
    check(android_dxt1_decode_rgba8(block, 8, 4, 4, dst, 63) == -1,
          "dxt1 short dst");
    check(android_dxt5_decode_rgba8(block5, 15, 4, 4, dst, sizeof(dst)) == -1,
          "dxt5 short src");
    check(android_dxt5_decode_rgba8(block5, 16, 4, 4, dst, 63) == -1,
          "dxt5 short dst");

    if (failures == 0) {
        printf("ALL DXT TESTS PASSED\n");
        return 0;
    }
    printf("DXT TESTS FAILED: %d\n", failures);
    return 1;
}
