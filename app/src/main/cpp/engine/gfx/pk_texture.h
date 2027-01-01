/*
 * Android ARM64 port of upstream include/pk_texture.h
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f).
 * License: GNU GPL v3 or later (see upstream LICENSE). Authors: Jenova776/pukey-goddess-vita.
 * Changes: GLES 3.2 notes (no GXM chain; texture decode on CPU via platform/android_dxt).
 */
#ifndef PK_TEXTURE_H
#define PK_TEXTURE_H

#include <stdint.h>

#include "pk_iostore.h"
#include "pk_material.h"

typedef struct {
    unsigned int gl_id;
    int32_t      w, h;
    char         pixel_format[32];
    void        *chain;   /* nao usado no Android (sem cadeia GXM); sempre NULL */
    int          levels;  /* niveis de mip na GPU */
} PkTexture;

/* Carrega um UTexture2D do IoStore (caminho do .uasset sem mount point) e sobe para a GPU.
 * O caminho direto limita max_dim a 2048 e usa o primeiro mip que cabe; se nenhum couber, reduz o ultimo.
 * DXT1/DXT5/BGRA8/BC7/BC5/BC6H/FloatRGBA sobem como GL_RGBA8; G8/R16F como GL_R8 + swizzle.
 * Retorna 0 ou <0. */
int  pk_texture_load(PkIoStore *ios, const char *uasset_path, int max_dim, PkTexture *out);
/* mips != 0: sobe tambem os mips menores (ate 4x4) e usa filtro com mipmap */
int  pk_texture_load_ex(PkIoStore *ios, const char *uasset_path, int max_dim, int mips, PkTexture *out);
void pk_texture_free(PkTexture *t);
extern unsigned int g_pk_texture_gen;   /* sobe a cada textura liberada: o mesmo numero GL pode passar a ser outra imagem */
/* conv/worldtex.bin (pk_texpack.h): enquanto aberto, pk_texture_load_ex com mips e o mesmo max_dim le dele */
void pk_texture_pack_open(const char *path);
void pk_texture_pack_close(void);
/* conv/smalltex.bin: texturas ja reduzidas; fica aberto o jogo todo (pk_texture_load_ex e pk_texture_load_array leem dele) */
void pk_texture_small_open(const char *path);
/* conv/texlz.bin (pk_texlz.h): os mesmos bytes comprimidos; quando existe, vale antes dos outros */
void pk_texture_lz_open(const char *path);
int  pk_texture_lz_on(void);
/* material ja resolvido do mesmo arquivo; NULL = nao tem (usar pk_mat_resolve) */
const PkMaterial *pk_texture_pack_mat(const char *game_path);
/* BC5 (normal map) lido do jogo e aberto em RGBA8 (r, g, 255, 255), nivel 0, com repeticao: o .pktx dele e DXT1 (5-6
 * bits por canal), grosso demais para deslocar uv */
int  pk_texture_load_bc5(PkIoStore *ios, const char *uasset_path, PkTexture *out);
/* nivel 0 cru, como esta no pacote (malloc; o chamador libera) ou NULL */
#include "pk_lookdata.h"   /* pk_texture_read_raw */
/* leitura adiantada (pk_prefetch.h): os proximos pk_texture_load_ex/_array com os mesmos parametros nao esperam o cartao */
void pk_texture_prefetch(PkIoStore *ios, const char *uasset_path, int max_dim);
/* 1 = pode carregar: prefetch desativado ou dados/prefixo do IoStore ja na memoria */
int  pk_texture_ready(const char *uasset_path, int max_dim);
void pk_texture_prefetch_array(PkIoStore *ios, const char *uasset_path, int max_dim, int max_slices);
/* UTexture2DArray: cada fatia vira uma GL_TEXTURE_2D. Caminho direto a partir do mip inline/ubulk,
 * limitado a 960 px por lado e a max_slices fatias. Retorna o numero de fatias ou <0. */
int  pk_texture_load_array(PkIoStore *ios, const char *uasset_path, int max_dim, PkTexture *out, int max_slices);
/* diagnostico do swizzle: no Android nao ha swizzle GXM (DXT decodificado na CPU); sempre 0 */
int  pk_texture_swizzle_selftest(void);

#endif /* PK_TEXTURE_H */
