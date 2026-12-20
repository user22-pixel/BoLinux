/* BoIniciar - leitura da configuração do menu (/inicio/boiniciar.conf). */
#ifndef BOINICIAR_CONFIGURACAO_H
#define BOINICIAR_CONFIGURACAO_H

#include "menu.h"

/* Preenche a configuração padrão (usada quando o arquivo não existe). */
void configuracao_padrao(configuracao_menu *config);

/* Analisa o texto do arquivo de configuração. Retorna 0 em sucesso. */
int configuracao_analisar(configuracao_menu *config, const char *texto);

/* Troca o root= da linha de comando pelo PARTUUID da partição onde o
 * UltraFS foi encontrado (root=PARTUUID=...). Um root=PARTUUID= já
 * configurado é respeitado. Sem partição identificada, nada muda. */
void configuracao_aplicar_raiz(entrada_menu *entrada, const char *raiz);

#endif
