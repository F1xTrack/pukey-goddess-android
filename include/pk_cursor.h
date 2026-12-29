#ifndef PK_CURSOR_H
#define PK_CURSOR_H

/* Cursor do controle, sem GL. No original e o cursor do proprio mouse: DefaultEngine.ini liga CommonInput.EnableGamepadPlatformCursor
 * e CommonUI.AlwaysShowCursor, e [/Script/Engine.UserInterfaceSettings] HardwareCursors da as imagens do .pak e os pontos:
 *   Default    Content/Slate/Cursors/MouseCursor_Arrow  (0,07; 0,06)
 *   Hand       Content/Slate/Cursors/MouseCursor_Hand   (0,15; 0,06)
 *   Crosshairs Content/Slate/Cursors/MouseCursor_Choice (0,04; 0,22)
 * Posicao, sempre na hora, sem animacao, e so quando o foco muda:
 *   - widget com foco: centro do retangulo dele naquele quadro (medido no video: a mao do WB_Choise sobe 60 e o cursor nao vai junto);
 *   - copo ou garrafa: BCS_ActorSelectionSubsystem::SetSelectedActor 0x144e26250 -> 0x144e24610, so quando o foco muda: centro de
 *     GetActorBounds(bOnlyCollidingComponents = 0) projetado na tela. A camera pode andar depois e o cursor fica onde estava.
 * Conferido contra um video do jogo no PC (copos: calculado (1278,0; 559) e (977,5; 743), medido (1277,9; 557,9) e (977,7; 742,4)).
 * Imagem: Hand nos botoes dos menus (UINavButtonBase), Arrow no resto (maos do WB_Choise, "?", cartas, garrafas) e Choice nos copos;
 * sem nada embaixo, Arrow. Isto foi visto no video, nao lido do exe.
 * Opcional: Configuracoes -> Cursor (PK_SET_CURSOR), desligado por padrao.
 * ESCOLHAS do port: tamanho (PK_CURSOR_SCALE; no PC sao os pixels da imagem, 28x34, seja qual for o monitor) e fica escondido
 * andando pelo bar (o video nao mostra essa parte). */

#include <stddef.h>
#include <stdint.h>

#include "pk_glass.h"
#include "pk_widget.h"

enum { PK_CUR_ARROW = 0, PK_CUR_HAND, PK_CUR_CHOICE, PK_CUR_COUNT };
#define PK_CURSOR_SCALE 1.5f   /* pixel da imagem -> layout de 1920 (na tela do Vita: 21 x 25) */

typedef struct {
    int            on, shape;
    float          x, y;       /* ponta, no layout 1920x1080 */
    const PkWNode *node;       /* widget com foco no quadro anterior */
    int            actor;      /* 0 nada; 1 + copo; 101 + garrafa */
} PkCursor;

extern const char *const k_pk_cursor_file[PK_CUR_COUNT];
extern const float k_pk_cursor_hot[PK_CUR_COUNT][2];

void pk_cursor_reset(PkCursor *c);
/* no com 'hovered' (o foco das telas) visivel, ou NULL; se for um WB_*, o NavButton dele */
const PkWNode *pk_cursor_find(const PkWidgetSys *ws);
/* chamar todo quadro: node = widget com foco (NULL = nenhum); gs = copos e garrafas ou NULL; cam/fov = camera da cena. 1 = mudou de lugar */
int  pk_cursor_tick(PkCursor *c, const PkWNode *node, const PkGlassSys *gs, const float cam[16], float fov_deg);
/* PNG RGBA de 8 bits sem entrelacado -> pixels RGBA (free) ou NULL */
uint8_t *pk_cursor_png(const uint8_t *png, size_t size, int *w, int *h);

#endif /* PK_CURSOR_H */
