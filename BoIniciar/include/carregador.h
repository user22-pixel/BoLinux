/* BoIniciar - carga e transferência de controle ao kernel Linux. */
#ifndef BOINICIAR_CARREGADOR_H
#define BOINICIAR_CARREGADOR_H

#include "efi/efi.h"
#include "menu.h"
#include "ufs_leitor.h"

/* Carrega o kernel indicado pela entrada a partir do UltraFS, prepara os
 * parâmetros de inicialização e transfere o controle a ele.
 * Só retorna em caso de falha. */
EFI_STATUS carregador_iniciar(const entrada_menu *entrada, ufs_leitor *leitor);

#endif
