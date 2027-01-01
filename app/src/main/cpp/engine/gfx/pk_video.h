#ifndef PK_VIDEO_H
#define PK_VIDEO_H

/* Android ARM64 port of upstream include/pk_video.h
 * (Jenova776/pukey-goddess-vita @ 363415f6fb0090e865e8eb30593229742457296f, GPL-3.0-or-later).
 * Stage 2: pk_video.c drives AndroidVideoPlayer (MediaCodec -> SurfaceTexture ->
 * GL_TEXTURE_2D); the frame tex is a plain GL_TEXTURE_2D with v = 0 at the top. */

/* Player de video (sceAvPlayer) para os MP4 convertidos (conv/Movie/..., H.264 960x540 + AAC).
 * Um video por vez. O frame decodificado (YUV420 NV12) e ligado a uma textura GL sem copia;
 * o audio vai para uma porta BGM propria.
 * Clipes mudos (tudo fora de Movie/Logo) vao pelo decodificador proprio (pk_avc.h); o AvPlayer fica para a abertura, os
 * arquivos grandes e como reserva. */

typedef struct {
    unsigned int tex;     /* textura GL do frame atual (0 = ainda sem frame) */
    int          w, h;    /* tamanho do frame decodificado */
    float        u1, v1;  /* coordenada de textura da area util */
    int          frame;   /* numero do quadro no clipe; -1 = desconhecido (AvPlayer) */
    int          stale;   /* 1 = ainda e o ultimo quadro do clipe anterior (o novo nao entregou o 1o) */
} PkVideoFrame;

int  pk_video_init(void);                         /* carrega o modulo; 1x no boot */
int  pk_video_open(const char *path, int loop);   /* caminho completo (ux0:...) */
/* Busca frame novo. Retorna 1 tocando, 0 terminou/fechado. */
int  pk_video_update(PkVideoFrame *out);
void pk_video_close(void);
/* Terminal Quit, owning GL thread/context only. 0 blocks restart; retry here.
 * 1 = stopped (also on repeat). Invalidates all frames, including keep. */
int  pk_video_shutdown(void);
/* Guarda o quadro que esta na tela numa textura a parte (a Fam atras do video da carta: no original sao dois players).
 * A textura do ultimo quadro valido passa a ser do motor (AndroidVideoPlayer.detachTexture) e continua valida
 * depois de pk_video_close() e durante todo o clipe seguinte. 0 = guardado em *f; -1 = sem quadro valido.
 * f NULL = solta (apaga a textura guardada). A troca de clipes sem keep mantem o ultimo quadro como
 * quadro de espera (pk_video_update com stale=1) ate o 1o quadro real do clipe novo. */
int  pk_video_keep(PkVideoFrame *f);
float pk_video_length(void);                       /* segundos; 0 = desconhecida (so o decodificador proprio sabe) */
/* so o AvPlayer precisa: no decodificador proprio basta nao chamar pk_video_update */
void pk_video_pause(int on);
/* 1 = espera a GPU (glFinish) antes de trocar de quadro: evita tearing com os 2 buffers do AvPlayer */
void pk_video_set_sync(int on);
/* 1 = no fim de um video sem loop, pk_video_update continua devolvendo o ultimo quadro (retorna 0) ate o close */
void pk_video_set_hold_last(int on);

#endif /* PK_VIDEO_H */
