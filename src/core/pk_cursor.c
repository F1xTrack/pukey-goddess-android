/* Cursor do controle: regras e origem no pk_cursor.h */
#include "pk_cursor.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

const char *const k_pk_cursor_file[PK_CUR_COUNT] = { "MouseCursor_Arrow", "MouseCursor_Hand", "MouseCursor_Choice" };
const float k_pk_cursor_hot[PK_CUR_COUNT][2] = { { 0.07f, 0.06f }, { 0.15f, 0.06f }, { 0.04f, 0.22f } };

/* Centro dos limites do BP_Glass em relacao a raiz: uniao dos componentes, com os escondidos: LabelWidget (480x240 x 0,105 em z 12),
 * PaperFlipbook_Glass (x -5,3..5,3; z -20,8..3,3) e PaperFlipbook_OpenToPlayer (PF_TRICKEFFECT_FIRE_A: sprites x -924..1000, z -750..293,
 * escala 0,06 em z 16) -> x -55,4..60, z -29..33,6 */
static const float k_glass_c[3] = { 2.28f, 0.0f, 2.29f };
/* BP_Drink: centro do Box (filho do Plane, (0,-34,0) x 0,6, em pe). Pela mesma regra dos copos seria a uniao com os planos (z 30), mas o
 * video mostra o cursor a 20,8 cm da base: e a caixa. Por que a garrafa usa a caixa nao foi lido no exe */
static const float k_drink_c[3] = { 0.0f, 0.0f, 20.4f };

void pk_cursor_reset(PkCursor *c) { memset(c, 0, sizeof(*c)); }

/* ja teve layout. O NavButton da carta de truque tem largura 0 (o botao fica na esquerda da carta) e vale: no video o cursor esta la */
static int placed(const PkWNode *n) { return n->aw != 0.0f || n->ax != 0.0f || n->ay != 0.0f; }

static const PkWNode *find_hov(const PkWNode *n)
{
    if (!n || n->vis == 1 || n->vis == 2) return NULL;
    if (n->hovered && placed(n)) return n;
    for (int i = 0; i < n->nkids; i++) {
        const PkWNode *r = find_hov(n->kids[i]);
        if (r) return r;
    }
    return NULL;
}

static const PkWNode *find_nav(const PkWNode *n)
{
    if (!n || n->vis == 1 || n->vis == 2) return NULL;
    if (!strcmp(n->name, "NavButton") && placed(n)) return n;
    for (int i = 0; i < n->nkids; i++) {
        const PkWNode *r = find_nav(n->kids[i]);
        if (r) return r;
    }
    return NULL;
}

const PkWNode *pk_cursor_find(const PkWidgetSys *ws)
{
    const PkWNode *n = ws && ws->ndraws ? find_hov(ws->root) : NULL, *b = n ? find_nav(n) : NULL;
    return b ? b : n;
}

static int project(const float p[3], const float cam[16], float fov_deg, float *x, float *y)
{
    float d[3] = { p[0] - cam[12], p[1] - cam[13], p[2] - cam[14] };
    float z = d[0] * cam[0] + d[1] * cam[1] + d[2] * cam[2];
    if (z < 1.0f) return 0;
    float k = PK_W_LAYOUT_W * 0.5f / (z * tanf(fov_deg * 0.5f * 0.0174532925f));
    *x = PK_W_LAYOUT_W * 0.5f + (d[0] * cam[4] + d[1] * cam[5] + d[2] * cam[6]) * k;
    *y = PK_W_LAYOUT_H * 0.5f - (d[0] * cam[8] + d[1] * cam[9] + d[2] * cam[10]) * k;
    return *x >= 0.0f && *y >= 0.0f && *x < PK_W_LAYOUT_W && *y < PK_W_LAYOUT_H;   /* fora da tela: nao mexe (0x144e24610) */
}

static int find_actor(const PkGlassSys *gs, float p[3])
{
    if (!gs) return 0;
    int b = pk_glass_board_focused(gs);
    if (b >= 0) {
        for (int k = 0; k < 3; k++) p[k] = gs->board_root[k] + gs->b[b].rel[k] + k_drink_c[k];
        return 101 + b;
    }
    for (int i = 0; i < gs->n; i++) {
        const PkGlass *g = &gs->g[i];
        if (!g->alive || g->hidden || g->selected || !g->focused) continue;
        for (int k = 0; k < 3; k++) p[k] = g->pos[k] + k_glass_c[k];
        return 1 + i;
    }
    return 0;
}

int pk_cursor_tick(PkCursor *c, const PkWNode *node, const PkGlassSys *gs, const float cam[16], float fov_deg)
{
    int moved = 0;
    float p[3], x, y;
    if (node) {
        if (node != c->node) {   /* so quando o foco muda: as maos sobem depois e o cursor nao vai junto */
            moved = c->on = 1;
            c->x = node->ax + node->aw * 0.5f - node->rt_t[0];   /* sem o que o foco move: a carta sobe 25 (843) e no video e 867,6 */
            c->y = node->ay + node->ah * 0.5f - node->rt_t[1];
            c->shape = node->cls && strstr(node->cls, "UINavButtonBase") ? PK_CUR_HAND : PK_CUR_ARROW;
        }
        c->node = node;
        c->actor = 0;   /* fechou a tela por cima: volta para o copo com foco */
        return moved;
    }
    int a = find_actor(gs, p);
    if (a && a != c->actor && project(p, cam, fov_deg, &x, &y)) {
        c->on = moved = 1;
        c->x = x;
        c->y = y;
        c->shape = a > 100 ? PK_CUR_ARROW : PK_CUR_CHOICE;
        c->actor = a;
    } else if (c->node) {
        c->shape = PK_CUR_ARROW;
    }
    c->node = NULL;
    if (c->shape == PK_CUR_CHOICE && !a) {   /* copo escolhido: a imagem dura enquanto ele esta la */
        int i = c->actor - 1;
        if (!gs || i < 0 || i >= gs->n || !gs->g[i].alive || gs->g[i].hidden) c->shape = PK_CUR_ARROW;
    }
    if (!a && c->shape != PK_CUR_CHOICE) c->actor = 0;
    return moved;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

uint8_t *pk_cursor_png(const uint8_t *png, size_t size, int *w, int *h)
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    if (size < 33 || memcmp(png, sig, 8) || memcmp(png + 12, "IHDR", 4)) return NULL;
    uint32_t W = be32(png + 16), H = be32(png + 20);
    if (!W || !H || W > 256 || H > 256 || png[24] != 8 || png[25] != 6 || png[28]) return NULL;
    uint8_t *z = malloc(size), *raw = malloc((size_t)(W * 4 + 1) * H), *out = malloc((size_t)W * H * 4);
    size_t nz = 0;
    int ok = 0;
    for (size_t o = 8; z && raw && out && o + 12 <= size;) {
        uint32_t l = be32(png + o);
        if (l > size - o - 12) break;
        if (!memcmp(png + o + 4, "IDAT", 4)) { memcpy(z + nz, png + o + 8, l); nz += l; }
        if (!memcmp(png + o + 4, "IEND", 4)) { ok = 1; break; }
        o += l + 12;
    }
    uLongf nr = (uLongf)(W * 4 + 1) * H;
    if (ok) ok = uncompress(raw, &nr, z, (uLong)nz) == Z_OK && nr == (uLongf)(W * 4 + 1) * H;
    for (uint32_t y = 0; ok && y < H; y++) {
        const uint8_t *s = raw + (size_t)y * (W * 4 + 1);
        uint8_t *d = out + (size_t)y * W * 4, f = *s++;
        if (f > 4) { ok = 0; break; }
        for (uint32_t i = 0; i < W * 4; i++) {
            int a = i >= 4 ? d[i - 4] : 0, b = y ? d[(int)i - (int)(W * 4)] : 0, c = i >= 4 && y ? d[(int)i - (int)(W * 4) - 4] : 0, v = 0;
            if (f == 1) v = a;
            else if (f == 2) v = b;
            else if (f == 3) v = (a + b) / 2;
            else if (f == 4) {
                int q = a + b - c, pa = abs(q - a), pb = abs(q - b), pc = abs(q - c);
                v = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            }
            d[i] = (uint8_t)(s[i] + v);
        }
    }
    free(z);
    free(raw);
    if (!ok) { free(out); return NULL; }
    *w = (int)W;
    *h = (int)H;
    return out;
}
