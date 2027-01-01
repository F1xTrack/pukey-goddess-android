/* Imported from Jenova776/pukey-goddess-vita at 363415f6fb0090e865e8eb30593229742457296f
 * (GPL-3.0-or-later). */
#ifndef PK_SAVER_H
#define PK_SAVER_H

#include "pk_save.h"

/* Gravacao do save em thread propria: gravar com conferencia e copia anterior sao ~8 operacoes no cartao (cada abrir/fechar custa ~20 ms no
 * Vita real), que parariam o jogo. O pedido copia o save; um pedido novo para o mesmo arquivo substitui o que ainda nao foi gravado. */
void pk_saver_write(const PkSave *sv, const char *path);
/* espera tudo ir para o cartao sem encerrar a sessao: antes de ler ou apagar */
void pk_saver_wait(void);
/* The session owner drains and joins after the final write request. 1: queue saved and stopped
 * (or no requests); 0: write/rejection, timeout or join error. A timeout does
 * not discard work; retry finish, not write, while the worker is stopping. */
int pk_saver_finish_session(void);
/* erro da ultima gravacao desde a consulta anterior (0 = nenhum; valores do pk_file_replace) */
int  pk_saver_error(void);
/* quantas gravacoes deram certo ate agora */
int  pk_saver_done(void);

#endif
