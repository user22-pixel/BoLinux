/* BoIniciar - localização do volume UltraFS de inicialização. */
#ifndef BOINICIAR_DISPOSITIVO_H
#define BOINICIAR_DISPOSITIVO_H

#include "ufs_leitor.h"

typedef struct {
    EFI_HANDLE            handle;
    EFI_BLOCK_IO_PROTOCOL *bloqueio;
    uint64_t              deslocamento;
    /* PARTUUID da partição que contém o UltraFS (vazio quando o volume está
     * no disco inteiro, sem tabela de partições). Usado em root=PARTUUID= */
    char                  raiz[64];
    ufs_leitor            leitor;
} dispositivo_boot;

/* Procura, entre os dispositivos de bloco da UEFI, um volume UltraFS com a
 * estrutura de inicialização do BoLinux. Retorna 0 em sucesso. */
int dispositivo_procurar(dispositivo_boot *saida);

#endif
