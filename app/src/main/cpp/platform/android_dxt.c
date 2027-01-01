#include "android_dxt.h"

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void rgb565_to_rgb8(uint16_t c, uint8_t *r, uint8_t *g, uint8_t *b) {
    uint8_t r5 = (uint8_t)((c >> 11) & 0x1F);
    uint8_t g6 = (uint8_t)((c >> 5) & 0x3F);
    uint8_t b5 = (uint8_t)(c & 0x1F);
    *r = (uint8_t)((r5 << 3) | (r5 >> 2));
    *g = (uint8_t)((g6 << 2) | (g6 >> 4));
    *b = (uint8_t)((b5 << 3) | (b5 >> 2));
}

static int valid_size(int width, int height, size_t *blocks_x, size_t *blocks_y,
                     size_t *block_count, size_t *dst_required) {
    if (width <= 0 || height <= 0) {
        return -1;
    }
    *blocks_x = ((size_t)width + 3u) / 4u;
    *blocks_y = ((size_t)height + 3u) / 4u;
    if (*blocks_x == 0 || *blocks_y == 0 ||
        *blocks_x > (size_t)-1 / *blocks_y) {
        return -1;
    }
    *block_count = *blocks_x * *blocks_y;
    {
        size_t pixels = (size_t)width * (size_t)height;
        if (pixels > ((size_t)-1) / 4u) {
            return -1;
        }
        *dst_required = pixels * 4u;
    }
    return 0;
}

static void decode_bc1_color(const uint8_t *block, uint8_t color[4][4],
                            int force_four_color) {
    uint16_t c0 = read_u16_le(block);
    uint16_t c1 = read_u16_le(block + 2);
    rgb565_to_rgb8(c0, &color[0][0], &color[0][1], &color[0][2]);
    rgb565_to_rgb8(c1, &color[1][0], &color[1][1], &color[1][2]);
    color[0][3] = 255;
    color[1][3] = 255;

    if (force_four_color || c0 > c1) {
        for (int ch = 0; ch < 3; ch++) {
            color[2][ch] = (uint8_t)((2u * color[0][ch] + color[1][ch]) / 3u);
            color[3][ch] = (uint8_t)((color[0][ch] + 2u * color[1][ch]) / 3u);
        }
        color[2][3] = 255;
        color[3][3] = 255;
    } else {
        for (int ch = 0; ch < 3; ch++) {
            color[2][ch] = (uint8_t)((color[0][ch] + color[1][ch]) / 2u);
        }
        color[2][3] = 255;
        color[3][0] = 0;
        color[3][1] = 0;
        color[3][2] = 0;
        color[3][3] = 0;
    }
}

int android_dxt1_decode_rgba8(const uint8_t *src, size_t src_bytes,
                              int width, int height,
                              uint8_t *dst_rgba, size_t dst_bytes) {
    size_t bx, by, blocks, required;
    uint32_t indices;

    if (!src || !dst_rgba) {
        return -1;
    }
    if (valid_size(width, height, &bx, &by, &blocks, &required) != 0) {
        return -1;
    }
    if (src_bytes < blocks * 8u || dst_bytes < required) {
        return -1;
    }

    for (size_t block_y = 0; block_y < by; block_y++) {
        for (size_t block_x = 0; block_x < bx; block_x++) {
            const uint8_t *block = src + (block_y * bx + block_x) * 8u;
            uint8_t color[4][4];
            decode_bc1_color(block, color, 0);
            indices = read_u32_le(block + 4);

            for (int py = 0; py < 4; py++) {
                for (int px = 0; px < 4; px++) {
                    int x = (int)(block_x * 4u + (size_t)px);
                    int y = (int)(block_y * 4u + (size_t)py);
                    if (x >= width || y >= height) {
                        continue;
                    }
                    int idx = (indices >> (2 * (py * 4 + px))) & 0x03;
                    size_t off = ((size_t)y * (size_t)width + (size_t)x) * 4u;
                    dst_rgba[off + 0] = color[idx][0];
                    dst_rgba[off + 1] = color[idx][1];
                    dst_rgba[off + 2] = color[idx][2];
                    dst_rgba[off + 3] = color[idx][3];
                }
            }
        }
    }
    return 0;
}

int android_dxt5_decode_rgba8(const uint8_t *src, size_t src_bytes,
                              int width, int height,
                              uint8_t *dst_rgba, size_t dst_bytes) {
    size_t bx, by, blocks, required;

    if (!src || !dst_rgba) {
        return -1;
    }
    if (valid_size(width, height, &bx, &by, &blocks, &required) != 0) {
        return -1;
    }
    if (src_bytes < blocks * 16u || dst_bytes < required) {
        return -1;
    }

    for (size_t block_y = 0; block_y < by; block_y++) {
        for (size_t block_x = 0; block_x < bx; block_x++) {
            const uint8_t *block = src + (block_y * bx + block_x) * 16u;
            uint8_t alpha_table[8];
            uint8_t a0 = block[0];
            uint8_t a1 = block[1];
            uint64_t alpha_bits = 0;

            for (int i = 0; i < 6; i++) {
                alpha_bits |= ((uint64_t)block[2 + i]) << (8 * i);
            }

            if (a0 > a1) {
                alpha_table[0] = a0;
                alpha_table[1] = a1;
                alpha_table[2] = (uint8_t)((6u * a0 + 1u * a1) / 7u);
                alpha_table[3] = (uint8_t)((5u * a0 + 2u * a1) / 7u);
                alpha_table[4] = (uint8_t)((4u * a0 + 3u * a1) / 7u);
                alpha_table[5] = (uint8_t)((3u * a0 + 4u * a1) / 7u);
                alpha_table[6] = (uint8_t)((2u * a0 + 5u * a1) / 7u);
                alpha_table[7] = (uint8_t)((1u * a0 + 6u * a1) / 7u);
            } else {
                alpha_table[0] = a0;
                alpha_table[1] = a1;
                alpha_table[2] = (uint8_t)((4u * a0 + 1u * a1) / 5u);
                alpha_table[3] = (uint8_t)((3u * a0 + 2u * a1) / 5u);
                alpha_table[4] = (uint8_t)((2u * a0 + 3u * a1) / 5u);
                alpha_table[5] = (uint8_t)((1u * a0 + 4u * a1) / 5u);
                alpha_table[6] = 0;
                alpha_table[7] = 255;
            }

            uint8_t color[4][4];
            decode_bc1_color(block + 8, color, 1);
            uint32_t color_indices = read_u32_le(block + 12);

            for (int py = 0; py < 4; py++) {
                for (int px = 0; px < 4; px++) {
                    int x = (int)(block_x * 4u + (size_t)px);
                    int y = (int)(block_y * 4u + (size_t)py);
                    if (x >= width || y >= height) {
                        continue;
                    }
                    int pixel = py * 4 + px;
                    int color_idx = (color_indices >> (2 * pixel)) & 0x03;
                    int alpha_idx = (int)((alpha_bits >> (3 * pixel)) & 0x07);
                    size_t off = ((size_t)y * (size_t)width + (size_t)x) * 4u;
                    dst_rgba[off + 0] = color[color_idx][0];
                    dst_rgba[off + 1] = color[color_idx][1];
                    dst_rgba[off + 2] = color[color_idx][2];
                    dst_rgba[off + 3] = alpha_table[alpha_idx];
                }
            }
        }
    }
    return 0;
}