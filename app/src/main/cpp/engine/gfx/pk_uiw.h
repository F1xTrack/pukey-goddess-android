#ifndef PK_UIW_H
#define PK_UIW_H

/* Android ARM64 port of upstream include/pk_uiw.h
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later). */

/* Executa a lista de desenho do pk_widget com o pk_ui (Vita): texturas dos brushes (cache), texto pelas familias
 * de fonte, video no brush de filme. */

#include "pk_iostore.h"
#if defined(__has_include)
# if __has_include("pk_ui.h") && __has_include("pk_glyph.h") && __has_include("pk_font.h")
#  include "pk_ui.h"
# else
/* Standalone compile-check fallback until pk_ui/pk_glyph headers are ported. */
typedef struct PkUiFamily PkUiFamily;
# endif
# if __has_include("pk_widget.h") && __has_include("pk_text.h") && __has_include("pk_uprops.h") && __has_include("pk_zen.h")
#  include "pk_widget.h"
# else
typedef struct PkWidgetSys PkWidgetSys;
typedef struct {
    void *user;
    void (*measure)(void *user, const char *font_pkg, float size_pt, const char *utf8,
                    float *w, float *line_h, float *baseline);
} PkWHost;
# endif
#else
#include "pk_ui.h"
#include "pk_widget.h"
#endif

int     pk_uiw_init(PkIoStore *ios, const PkUiFamily *fam_main, const PkUiFamily *fam_heading);
/* promptfont (BCS_ButtonGuideGlyph) */
void    pk_uiw_set_glyph_family(const PkUiFamily *fam);
void    pk_uiw_shutdown(void);
PkWHost pk_uiw_host(void);
/* video_tex: textura do video atual (0 = nenhum) para brushes de material/MediaTexture de filme */
void    pk_uiw_draw(const PkWidgetSys *ws, unsigned int video_tex, float video_u1, float video_v1);
/* desenha o widget deslocado em (ox, oy) no espaco 1920x1080 e escalado por extra_sc (ex.: WB_MainGame_Board 512x512) */
void    pk_uiw_draw_at(const PkWidgetSys *ws, float ox, float oy, float extra_sc);
/* widget num plano da cena: (x, y) -> (X, Y, W) no espaco 1920x1080, colunas em h (ver pk_ui_set_persp); text_sc = escala em que
 * as letras sao geradas no atlas */
void    pk_uiw_draw_persp(const PkWidgetSys *ws, const float h[9], float text_sc);

/* BackgroundBlur (SBackgroundBlur): nos menus do jogo BlurStrength = 3 -> nucleo de 9 pontos com desvio 3 px em 1920x1080 (variancia
 * 5,0 = 1,1 px na tela do Vita). Com um widget desfocado na tela, o que fica atras dele (cena e UI) e desenhado direto numa
 * textura de 480x272 e ampliado com filtro: variancia ~0,9 px2 contra 1,24, sem passe a mais e com 1/4 dos pixels.
 * begin: depois do glClear do quadro; end: antes da troca. Quem tem desfoque vem do quadro anterior (atraso de 1 quadro). */
void    pk_uiw_frame_begin(void);
void    pk_uiw_frame_end(void);

/* linhas da tela (de cima, 0 a 544) que esta camada cobre por inteiro com algo opaco: fundo preto cheio ou textura sem
 * transparencia. O layout da UE acaba na linha 540: sobram 4 linhas do mundo embaixo, inclusive nos quadrinhos. Para o laco
 * principal poder pular a cena 3D (hoje ninguem chama). */
int     pk_uiw_covered_rows(const PkWidgetSys *ws);

/* 1x por quadro: idade das texturas do cache */
void    pk_uiw_tick(void);
/* solta quadrinhos (/EventScript/) e quadros da Fam sem uso ha mais de 'idle' quadros; devolve quantas texturas */
int     pk_uiw_trim(uint32_t idle);
/* carrega ja texturas que serao desenhadas depois ('/Game/...'), para nao ler o disco no meio da partida */
void    pk_uiw_preload(const char *const *res, int n);

#endif /* PK_UIW_H */
