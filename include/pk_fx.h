#ifndef PK_FX_H
#define PK_FX_H
/* Particulas simples (sem GL): SpawnEffect/StopEffect/StopEffectImmediate dos scripts. O unico sistema usado e o
 * NS_Firefly_Fam. User.*: Color (10,10,55), alfa 0,3; Count 10 por segundo, vida 2..5 s, Size 2..5 cm; rastro TrailCount 7 por
 * segundo e por vaga-lume, vida 1..3 s, Size 1..3.
 * Movimento (compute shader 999 do asset): nascem numa esfera de raio 10 cm (cbrt x 10) subindo a 30 cm/s; VortexForce em torno
 * do eixo Z = 100 x curva, direcao (-y, x, 0)/|p|, curva 0,6 -> 1 na 1a metade da vida; Drag 0 ate 0,5 da vida, 1 em 0,7. Por isso
 * se espalham por mais de 1 m. Tamanho cheio ate 0,3 da vida e depois 1 - smoothstep; alfa 1 ate 0,5 e desce linear ate 0; brilho
 * sorteado 0,8..1 a cada quadro. Rastro (shader 550): nasce no vaga-lume, sem velocidade; tamanho pela curva k_trail.
 * Qual curva e de quem: ResolvedDataInterfaces do sistema. Material aditivo sem luz (DefaultSpriteMaterial).
 * APROXIMACAO: o rastro fica parado (sem o CurlNoiseForce, forca de 0 a 3 no campo TilingCurl32). */

typedef struct { float pos[3], size, color[4]; } PkFxPoint;   /* cor de tela x alfa, aditivo; size = diametro em cm */

#define PK_FX_EMIT 2
#define PK_FX_PART 448   /* em regime: ~35 vaga-lumes + ~490 rastros; os scripts param antes disso */

typedef struct {
    struct { char name[24]; float pos[3], acc; int on; } e[PK_FX_EMIT];
    struct { float p[3], v[3], t, life, size, acc; short kind, e; } p[PK_FX_PART];   /* kind 0 livre, 1 vaga-lume, 2 rastro; p relativo ao emissor */
    unsigned rng;
} PkFx;

int  pk_fx_spawn(PkFx *f, const char *path, const char *name, const float pos[3]);   /* 0 = sistema desconhecido */
void pk_fx_stop(PkFx *f, const char *name, int now);
void pk_fx_tick(PkFx *f, float dt);
int  pk_fx_points(PkFx *f, PkFxPoint *out, int max);
#endif
