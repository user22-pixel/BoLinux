/* ultrafs-expandir - cresce (ou recorta) um volume UltraFS.
 *
 * Uso: ultrafs-expandir [--exato] [--blocos N] [--deslocamento BYTES] [-v] alvo
 *
 * Sem --blocos, o volume cresce até o tamanho do arquivo/dispositivo.
 * --exato encolhe até o último bloco usado (usado na criação de imagens).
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
    ultrafs_opcoes_expandir opcoes;
    const char *alvo = NULL;
    uint64_t finais = 0;
    uint64_t deslocamento = 0;
    int i;
    int resultado;

    memset(&opcoes, 0, sizeof opcoes);

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--exato") == 0) {
            opcoes.ajustar_exato = 1;
        } else if (strcmp(argv[i], "--blocos") == 0 && i + 1 < argc) {
            opcoes.blocos = strtoull(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "--deslocamento") == 0 && i + 1 < argc) {
            deslocamento = strtoull(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "-v") == 0) {
            opcoes.verboso = 1;
        } else if (alvo == NULL) {
            alvo = argv[i];
        } else {
            fprintf(stderr, "Uso: %s [--exato] [--blocos N] [--deslocamento BYTES] [-v] alvo\n", argv[0]);
            return 2;
        }
    }

    if (alvo == NULL) {
        fprintf(stderr, "Uso: %s [--exato] [--blocos N] [--deslocamento BYTES] [-v] alvo\n", argv[0]);
        return 2;
    }

    resultado = ufs_host_arquivo_abrir(&arquivo, &host, alvo, 1, 0);
    arquivo.deslocamento = deslocamento;
    if (resultado != UFS_OK) {
        ufs_falha(argv[0], "não foi possível abrir o alvo", resultado);
        return 1;
    }

    if (opcoes.blocos != 0 && opcoes.blocos * ULTRAFS_BLOCO > arquivo.tamanho) {
        resultado = ufs_host_arquivo_ajustar_tamanho(&arquivo,
                                                     opcoes.blocos * ULTRAFS_BLOCO);
        if (resultado != UFS_OK) {
            ufs_falha(argv[0], "não foi possível ajustar o tamanho", resultado);
            ufs_host_arquivo_fechar(&arquivo);
            return 1;
        }
    }

    memset(&volume, 0, sizeof volume);
    volume.host = host;

    resultado = ufs_volume_abrir(&volume, &host, 0);
    if (resultado != UFS_OK) {
        ufs_falha(argv[0], "não foi possível abrir o volume", resultado);
        ufs_host_arquivo_fechar(&arquivo);
        return 1;
    }

    {
        uint64_t antes = ufs_le64(volume.sb.blocos_total);

        resultado = ufs_expandir(&volume, &opcoes, &finais);
        if (resultado != UFS_OK) {
            ufs_falha(argv[0], "falha na expansão", resultado);
            ufs_volume_fechar(&volume);
            ufs_host_arquivo_fechar(&arquivo);
            return 1;
        }

        if (opcoes.verboso || 1) {
            printf("UltraFS: volume %s: %llu -> %llu blocos\n",
                   opcoes.ajustar_exato ? "ajustado" : "expandido",
                   (unsigned long long)antes, (unsigned long long)finais);
        }
    }

    ufs_volume_fechar(&volume);
    ufs_host_arquivo_fechar(&arquivo);

    if (opcoes.ajustar_exato) {
        /* Corta o arquivo no tamanho final do volume (imagem exata). */
        resultado = ufs_host_arquivo_abrir(&arquivo, &host, alvo, 1, 0);
        if (resultado == UFS_OK) {
            ufs_host_arquivo_ajustar_tamanho(&arquivo, finais * ULTRAFS_BLOCO);
            ufs_host_arquivo_fechar(&arquivo);
        }
    }

    return 0;
}
