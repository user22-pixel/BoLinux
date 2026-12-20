/* BoIniciar - localização do volume UltraFS de inicialização. */
#ifndef BOINICIAR_DISPOSITIVO_H
#define BOINICIAR_DISPOSITIVO_H

#include "ufs_leitor.h"

typedef struct {
    EFI_HANDLE            handle;
    EFI_BLOCK_IO_PROTOCOL *bloqueio;
    uint64_t              deslocamento;
    ufs_leitor            leitor;
} dispositivo_boot;

/* Procura, entre os dispositivos de bloco da UEFI, um volume UltraFS com a
 * estrutura de inicialização do BoLinux. Retorna 0 em sucesso. */
int dispositivo_procurar(dispositivo_boot *saida);

#endif
