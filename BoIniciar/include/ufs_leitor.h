/* BoIniciar - leitor do UltraFS sobre o protocolo de bloco da UEFI. */
#ifndef BOINICIAR_UFS_LEITOR_H
#define BOINICIAR_UFS_LEITOR_H

#include <stddef.h>
#include <stdint.h>

#include "efi/efi.h"
#include "ultrafs_nucleo.h"

typedef struct {
    EFI_BLOCK_IO_PROTOCOL *bloqueio;
    uint64_t              deslocamento; /* início do UltraFS no dispositivo */
    ultrafs_volume        volume;
    int                   montado;
    uint8_t              *cache;        /* cache de leitura à frente */
    uint64_t              cache_inicio; /* primeiro bloco no cache */
    uint64_t              cache_blocos; /* quantidade de blocos no cache */
} ufs_leitor;

/* Monta o volume somente para leitura. Retorna 0 em sucesso. */
int  ufs_montar(ufs_leitor *leitor, EFI_BLOCK_IO_PROTOCOL *bloqueio,
                uint64_t deslocamento);
void ufs_desmontar(ufs_leitor *leitor);

/* Lê um arquivo inteiro para a memória (alocada com efi_alocar). */
int  ufs_ler_arquivo(ufs_leitor *leitor, const char *caminho,
                    void **dados, size_t *tamanho);

/* 1 se o caminho existe, 0 se não. */
int  ufs_existe(ufs_leitor *leitor, const char *caminho);

#endif
