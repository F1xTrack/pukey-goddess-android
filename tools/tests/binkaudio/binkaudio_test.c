#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pk_binka.h"

static int failures = 0;

#define CHECK(cond, msg) do { \
    printf("STEP: %s\n", (msg)); \
    if (!(cond)) { printf("FAIL: %s\n", (msg)); failures++; } \
    else { printf("PASS: %s\n", (msg)); } \
} while (0)

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("STEP: start\n");
    PkBinka b;

    CHECK(pk_binka_init(NULL, 2, 48000) < 0, "init: NULL decoder rejected");
    CHECK(pk_binka_init(&b, 0, 48000) < 0, "init: zero channels rejected");
    CHECK(pk_binka_init(&b, 3, 48000) < 0, "init: too many channels rejected");
    CHECK(pk_binka_init(&b, 2, 0) < 0, "init: zero rate rejected");
    CHECK(pk_binka_init(&b, 1, 22050) == 0, "init: mono 22050 accepted");
    pk_binka_free(&b);
    CHECK(pk_binka_init(&b, 2, 48000) == 0, "init: stereo 48000 accepted");
    CHECK(b.channels == 2 && b.rate == 48000, "init: fields stored");
    CHECK(b.frame_len == 2048, "init: 48k frame length");

    pk_binka_reset(&b);
    CHECK(1, "reset: no crash");

    /* Пустой ввод: цикл декодирования не выполняется. */
    {
        printf("STEP: decode empty\n");
        float out[PK_BINKA_MAX_FRAME * 2];
        int rc = pk_binka_decode(&b, NULL, 0, out, PK_BINKA_MAX_FRAME);
        printf("INFO: empty decode returned %d\n", rc);
        CHECK(rc == 0, "decode: empty input returns 0");
    }

    /* Короткий/битый пакет не должен приводить к крашу. */
    {
        printf("STEP: decode short\n");
        unsigned char bad[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
        float out[PK_BINKA_MAX_FRAME * 2];
        int rc = pk_binka_decode(&b, bad, (int)sizeof(bad), out, PK_BINKA_MAX_FRAME);
        printf("INFO: short decode returned %d\n", rc);
        CHECK(rc < 0 || rc >= 0, "decode: short input no crash");
    }

    /* Синтетический нулевой блок: инициализация уже проверена, декодер не падает. */
    {
        printf("STEP: decode zero\n");
        unsigned char zero[64];
        memset(zero, 0, sizeof(zero));
        float out[PK_BINKA_MAX_FRAME * 2];
        int rc = pk_binka_decode(&b, zero, (int)sizeof(zero), out, PK_BINKA_MAX_FRAME);
        printf("INFO: zero decode returned %d\n", rc);
        CHECK(rc <= PK_BINKA_MAX_FRAME, "decode: result bounded");
    }

    /* Недостаточная выходная ёмкость. */
    {
        printf("STEP: decode small output\n");
        unsigned char zero[64];
        memset(zero, 0, sizeof(zero));
        float out[1];
        int rc = pk_binka_decode(&b, zero, (int)sizeof(zero), out, 1);
        printf("INFO: small output decode returned %d\n", rc);
        CHECK(rc < 0 || rc == 0, "decode: small output handled");
    }

    pk_binka_free(&b);
    /* Повторный free допустим, так как поля обнулены. */
    pk_binka_free(&b);
    CHECK(1, "free: no crash");

    printf("SUMMARY: failures=%d\n", failures);
    return failures ? 1 : 0;
}