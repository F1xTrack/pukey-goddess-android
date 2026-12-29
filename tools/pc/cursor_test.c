/* Cursor do controle. Uso: cursor_test <pak> <pasta_saida>
 * Le as 3 imagens do .pak (grava .rgba para comparar com outro leitor) e confere a posicao nos copos e garrafas com as medidas no
 * video do PC. */
#include "pk_cursor.h"
#include "pk_pak.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* camera do BP_PL0000: raiz (0,-20,170), olhando para -Y; pos = raiz + (0,50,10) + rig + deslocamento do script */
static void cam_at(float m[16], float x, float y, float z)
{
    static const float b[12] = { 0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0 };
    memcpy(m, b, sizeof(b));
    m[12] = x; m[13] = y; m[14] = z; m[15] = 1;
}

static int near2(const char *n, const PkCursor *c, float x, float y)
{
    int ok = c->on && fabsf(c->x - x) < 2.0f && fabsf(c->y - y) < 2.0f;
    printf("%s: (%.1f, %.1f), no video (%.1f, %.1f): %s\n", n, (double)c->x, (double)c->y, (double)x, (double)y, ok ? "ok" : "FALHOU");
    return !ok;
}

int main(int argc, char **argv)
{
    if (argc < 3) return 1;
    int bad = 0;
    PkPak pak;
    if (pk_pak_open(&pak, argv[1]) != 0) { printf("FALHOU: pak\n"); return 1; }
    for (int i = 0; i < PK_CUR_COUNT; i++) {
        char p[260];
        uint8_t *f = NULL, *px;
        size_t n = 0;
        int w = 0, h = 0;
        snprintf(p, sizeof(p), "PUKEY_GODDESS_SHOT_TRICK/Content/Slate/Cursors/%s.png", k_pk_cursor_file[i]);
        int id = pk_pak_find(&pak, p);
        if (id < 0 || pk_pak_read_all(&pak, (uint32_t)id, &f, &n) != 0 || !(px = pk_cursor_png(f, n, &w, &h))) { printf("%s FALHOU\n", p); bad++; free(f); continue; }
        printf("%s %dx%d\n", k_pk_cursor_file[i], w, h);
        if (pk_cursor_png(f, n / 2, &w, &h)) { printf("arquivo cortado aceito: FALHOU\n"); bad++; }
        snprintf(p, sizeof(p), "%s/%s.rgba", argv[2], k_pk_cursor_file[i]);
        FILE *o = fopen(p, "wb");
        if (o) { fwrite(px, 4, (size_t)w * (size_t)h, o); fclose(o); }
        free(px);
        free(f);
    }
    pk_pak_close(&pak);

    PkGlassSys *gs = calloc(1, sizeof(*gs));
    PkCursor c;
    float m[16];
    pk_cursor_reset(&c);
    gs->n = 3;
    for (int i = 0; i < 3; i++) {
        gs->g[i].alive = 1;
        gs->g[i].pos[0] = i == 0 ? 0.0f : i == 1 ? 26.0f : -26.0f;
        gs->g[i].pos[1] = -140.0f;
        gs->g[i].pos[2] = 141.0f;
    }
    cam_at(m, 20 * 0, 2 - 20, 165 - 20);          /* Near + SetCameraOffset (20,0,-20) do CS_Battle_Glass_Wait_Select */
    gs->g[1].focused = 1;
    pk_cursor_tick(&c, NULL, gs, m, 70.0f);
    bad += near2("copo da direita (41,5 s)", &c, 1277.9f, 557.9f);
    bad += c.shape != PK_CUR_CHOICE;
    cam_at(m, 0, 40, 170);
    if (pk_cursor_tick(&c, NULL, gs, m, 70.0f)) { printf("andou com a camera: FALHOU\n"); bad++; }
    gs->g[1].selected = 1;
    pk_cursor_tick(&c, NULL, gs, m, 70.0f);
    if (c.shape != PK_CUR_CHOICE) { printf("imagem do copo escolhido: FALHOU\n"); bad++; }
    gs->g[1].hidden = 1;
    pk_cursor_tick(&c, NULL, gs, m, 70.0f);
    if (c.shape != PK_CUR_ARROW || !c.on) { printf("imagem sem copo: FALHOU\n"); bad++; }
    gs->g[0].focused = 1;
    pk_cursor_tick(&c, NULL, gs, m, 70.0f);
    bad += near2("copo do meio na carta (69 s)", &c, 977.7f, 742.4f);
    PkWNode *a = calloc(1, sizeof(*a));           /* tela por cima e volta */
    a->ax = 100; a->ay = 200; a->aw = 50; a->ah = 20;
    pk_cursor_tick(&c, a, gs, m, 70.0f);
    a->ay = 100;   /* a animacao mexe no widget: o cursor fica */
    pk_cursor_tick(&c, a, gs, m, 70.0f);
    bad += near2("botao", &c, 125.0f, 210.0f);
    if (c.shape != PK_CUR_ARROW) bad++;
    pk_cursor_tick(&c, NULL, gs, m, 70.0f);
    bad += near2("de volta ao copo", &c, 977.7f, 742.4f);
    printf(bad ? "%d FALHOU\n" : "cursor: 0 falhas\n", bad);
    return bad ? 1 : 0;
}
