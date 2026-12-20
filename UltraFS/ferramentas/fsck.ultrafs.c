/* fsck.ultrafs - verifica e repara um volume UltraFS.
 *
 * Uso: fsck.ultrafs [-n] [--corrigir] [--reproduzir-journal] [-v] alvo
 *
 * Códigos de saída (como o fsck clássico):
 *   0  sem problemas
 *   1  problemas corrigidos
 *   4  problemas encontrados e não corrigidos
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "comum.h"

int main(int argc, char **argv)
{
    ufs_host_arquivo arquivo;
    ultrafs_host host;
    ultrafs_volume volume;
    ultrafs_opcoes_fsck opcoes;
    ultrafs_relatorio_fsck relatorio;
    const char *alvo = NULL;
    uint64_t deslocamento = 0;
    int i;
    int resultado;

    memset(&opcoes, 0, sizeof opcoes);

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--corrigir") == 0 || strcmp(argv[i], "-y") == 0) {
            opcoes.corrigir = 1;
        } else if (strcmp(argv[i], "-n") == 0) {
            opcoes.corrigir = 0;
        } else if (strcmp(argv[i], "--reproduzir-journal") == 0) {
            opcoes.reproduzir = 1;
        } else if (strcmp(argv[i], "--deslocamento") == 0 && i + 1 < argc) {
            deslocamento = strtoull(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "-v") == 0) {
            opcoes.verboso = 1;
        } else if (alvo == NULL) {
            alvo = argv[i];
        } else {
            fprintf(stderr, "Uso: %s [-n] [--corrigir] [--reproduzir-journal] [-v] alvo\n",
                    argv[0]);
            return 2;
        }
    }

    if (alvo == NULL) {
        fprintf(stderr, "Uso: %s [-n] [--corrigir] [--reproduzir-journal] [-v] alvo\n",
                argv[0]);
        return 2;
    }

    resultado = ufs_host_arquivo_abrir(&arquivo, &host, alvo, opcoes.corrigir, 0);
    if (resultado != UFS_OK) {
        ufs_falha(argv[0], "não foi possível abrir o alvo", resultado);
        return 4;
    }

    arquivo.deslocamento = deslocamento;

    memset(&volume, 0, sizeof volume);
    volume.host = host;

    resultado = ufs_volume_abrir(&volume, &host, 0);
    if (resultado != UFS_OK) {
        ufs_falha(argv[0], "não foi possível abrir o volume", resultado);
        ufs_host_arquivo_fechar(&arquivo);
        return 4;
    }

    resultado = ufs_fsck(&volume, &opcoes, &relatorio);
    if (resultado != UFS_OK) {
        ufs_falha(argv[0], "falha durante a verificação", resultado);
        ufs_volume_fechar(&volume);
        ufs_host_arquivo_fechar(&arquivo);
        return 4;
    }

    printf("UltraFS fsck: %s\n", alvo);
    printf("  inodes usados:     %llu\n", (unsigned long long)relatorio.inodes_usados);
    printf("  inodes órfãos:     %llu\n", (unsigned long long)relatorio.inodes_orfaos);
    printf("  blocos usados:     %llu\n", (unsigned long long)relatorio.blocos_usados);
    printf("  blocos vazados:    %llu\n", (unsigned long long)relatorio.blocos_vazados);
    printf("  blocos perdidos:   %llu\n", (unsigned long long)relatorio.blocos_perdidos);
    printf("  problemas:         %llu\n", (unsigned long long)relatorio.problemas);
    printf("  corrigidos:        %llu\n", (unsigned long long)relatorio.corrigidos);

    ufs_volume_fechar(&volume);
    ufs_host_arquivo_fechar(&arquivo);

    if (relatorio.problemas == 0)
        return 0;
    return opcoes.corrigir ? 1 : 4;
}
