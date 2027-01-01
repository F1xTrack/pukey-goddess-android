#ifndef PK_VOICEFX_H
#define PK_VOICEFX_H

/* Imported/adapted from Jenova776/pukey-goddess-vita at
 * 363415f6fb0090e865e8eb30593229742457296f (GPL-3.0-or-later).
 *
 * Efeito de voz (BCS_VoiceEffectSubsystem, comandos SetVoiceEffect 0x144d655b0 / ClearVoiceEffect 0x144d64420). Sem GL.
 * Perfil unico do jogo = "Abyss" (DefaultGame.ini, BCS_DeveloperSettings_VoiceEffect): DryGainDb -0,15 e dois envios de -2 dB:
 *  - SMX_VoiceAbyss_Reflections: BCS_SubmixEffectVoiceReflections (0x144d52f60): taps 83 ms / -15 dB (250..3200 Hz) e 149 ms / -19 dB
 *    (250..2600 Hz); cada tap = atraso -> passa-altas -> passa-baixas (biquads RBJ, Q 0,7071; coeficientes em 0x144d53170) x ganho;
 *  - SMX_VoiceAbyss_Reverb: passa-banda 180..3800 Hz e depois o reverb da engine (FPlateReverb = placa de Dattorro, 0x141fbdaf0),
 *    molhado 0,224, so reflexoes tardias.
 * Mistura: seco = 1 + (10^(dB/20) - 1) b, envios = 10^(dB/20) b; b sobe/desce em linha reta em Fade s (-1 = DefaultFadeSeconds
 * 0,15, ctor 0x144cef850). Entrada mono (as falas do jogo sao mono). */

typedef struct PkVoiceFx PkVoiceFx;

PkVoiceFx *pk_voicefx_new(void);
void pk_voicefx_free(PkVoiceFx *f);
/* on = perfil ligado; fade < 0 = padrao; 0 = na hora */
void pk_voicefx_set(PkVoiceFx *f, int on, float fade);
/* 1 = ha o que calcular (ligado, transicao ou cauda do reverb) */
int  pk_voicefx_busy(const PkVoiceFx *f);
/* bus: n amostras estereo intercaladas so com as vozes; sai o seco + efeito no lugar */
void pk_voicefx_run(PkVoiceFx *f, float *bus, int n);

/* Limitador da saida (escolha do port): n amostras estereo. So age quando a soma dos sons passa do maximo: baixa o volume do bloco em vez de
 * cortar a onda (o corte seco e um estalo) e volta aos poucos (0,25 s). *gain comeca em 1. Abaixo do maximo nao muda nada. */
void pk_limiter_run(float *gain, float *mix, int n);

#endif
