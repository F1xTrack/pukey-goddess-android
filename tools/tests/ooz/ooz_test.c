#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pk_oodle.h"

static int failures = 0;

static void check(int cond, const char *msg) {
    if (!cond) {
        failures++;
        printf("FAIL: %s\n", msg);
    }
}

int main(void) {
    unsigned char dst[8 + 64];
    unsigned char src[10];

    /* Uncompressed Kraken quantum: header 0x4C 0x06, then 8 raw bytes. */
    src[0] = 0x4C;
    src[1] = 0x06;
    for (int i = 0; i < 8; i++) {
        src[i + 2] = (unsigned char)(0x10 + i);
    }
    memset(dst, 0, sizeof(dst));
    int rc = pk_oodle_decompress(src, sizeof(src), dst, 8);
    check(rc == 8, "uncompressed kraken returns 8");
    check(memcmp(dst, src + 2, 8) == 0, "uncompressed kraken copies payload");

    /* Invalid and short buffers must fail without crashing. */
    check(pk_oodle_decompress(NULL, 8, dst, 8) == -1, "null src");
    check(pk_oodle_decompress(src, 8, NULL, 8) == -1, "null dst");
    check(pk_oodle_decompress(src, 0, dst, 8) == -1, "zero src_len");
    check(pk_oodle_decompress(src, 8, dst, 0) == -1, "zero dst_len with src");
    check(pk_oodle_decompress(src, 1, dst, 8) == -1, "short src");
    check(pk_oodle_decompress(src, 8, dst, 1000) == -1, "truncated stream");

    /* Empty request is not an error. */
    check(pk_oodle_decompress(NULL, 0, NULL, 0) == 0, "empty request");

    if (failures == 0) {
        printf("ALL OOZ TESTS PASSED\n");
        return 0;
    }
    printf("OOZ TESTS FAILED: %d\n", failures);
    return 1;
}