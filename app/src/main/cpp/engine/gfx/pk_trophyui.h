#ifndef PK_TROPHYUI_H
#define PK_TROPHYUI_H

/* Android ARM64 port of upstream include/pk_trophyui.h
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later). */

/* Lista de conquistas e aviso do port (o original usa a Steam: nao ha tela dele para copiar). Textos e icones de trophy.bin
 * (tools/make_trophies.py; formato la). Desenha direto com o pk_ui, em pixels da tela (960x544). */

#if defined(__has_include)
# if __has_include("pk_ui.h") && __has_include("pk_glyph.h") && __has_include("pk_font.h")
#  include "pk_ui.h"
# else
/* Standalone compile-check fallback until pk_ui/pk_glyph headers are ported. */
typedef struct PkUiFamily PkUiFamily;
# endif
#else
#include "pk_ui.h"
#endif

typedef struct {
    int   up, down, left, right;   /* apertado agora (left/right = pagina) */
    int   held;                    /* -1 cima, 1 baixo segurado (direcional ou analogico) */
    int   close;                   /* O, SELECT */
    int   touch;                   /* dedo na tela */
    float tx, ty;                  /* em pixels da tela */
} PkTrophyIn;

int  pk_trophyui_init(const char *bin);      /* 0 ok; sem o arquivo nao ha lista nem aviso (log) */
void pk_trophyui_set_lang(int lang);         /* indice do pk_settings */
int  pk_trophyui_ready(void);
int  pk_trophyui_open(void);                 /* carrega os icones */
int  pk_trophyui_is_open(void);
void pk_trophyui_input(const PkTrophyIn *in, float dt);
void pk_trophyui_close(void);
/* Final shutdown on the owning GL context: list atlas and notification icon. */
void pk_trophyui_shutdown(void);
/* a cada quadro, por cima de tudo: a lista, se aberta, e o aviso da vez */
void pk_trophyui_draw(const PkUiFamily *main, const PkUiFamily *head, float dt);
/* "SELECT  Conquistas 3/35" terminando em x, com a linha de base em y */
void pk_trophyui_hint(const PkUiFamily *main, float x, float y);

#endif
