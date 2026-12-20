/* mkfs.ultrafs - formata um volume UltraFS em arquivo ou dispositivo.
 *
 * Uso: mkfs.ultrafs [-L rotulo] [-J blocos] [-s blocos] alvo
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "comum.h"

static void uso(const char *nome)
{
    fprintf(stderr,
            "Uso: %s [-L rotulo] [-J blocos_journal] [-s blocos] alvo\n"
            "  -L  rotulo do volume\n"
            "  -J  tamanho do journal em blocos (padrão automático)\n"
            "  -s  tamanho do volume em blocos (4096 bytes cada)\n"
            "  -q  modo silencioso\n", nome);
}

int main(int argc, char **argv)
{
    ufs_host_arquivo arquivo;
    ultrafs_host host;
    ultrafs_volume volume;
    ultrafs_opcoes_mkfs opcoes;
    const char *alvo = NULL;
    int silencioso = 0;
    int i;
    int resultado;

    memset(&opcoes, 0, sizeof opcoes);

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-L") == 0 && i + 1 < argc) {
            snprintf(opcoes.rotulo, sizeof opcoes.rotulo, "%s", argv[++i]);
        } else if (strcmp(argv[i], "-J") == 0 && i + 1 < argc) {
            opcoes.blocos_journal = strtoull(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            opcoes.blocos = strtoull(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "-q") == 0) {
            silencioso = 1;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            uso(argv[0]);
            return 0;
        } else if (alvo == NULL) {
            alvo = argv[i];
        } else {
            uso(argv[0]);
            return 2;
        }
    }

    if (alvo == NULL) {
        uso(argv[0]);
        return 2;
    }

    resultado = ufs_host_arquivo_abrir(&arquivo, &host, alvo, 1, 1);
    if (resultado != UFS_OK) {
        ufs_falha(argv[0], "não foi possível abrir o alvo", resultado);
        return 1;
    }

    if (opcoes.blocos != 0) {
        resultado = ufs_host_arquivo_ajustar_tamanho(&arquivo,
                                                     opcoes.blocos * ULTRAFS_BLOCO);
        if (resultado != UFS_OK) {
            ufs_falha(argv[0], "não foi possível ajustar o tamanho", resultado);
            ufs_host_arquivo_fechar(&arquivo);
            return 1;
        }
    }

    if (arquivo.tamanho < ULTRAFS_BLOCO * 64) {
        ufs_falha(argv[0], "alvo pequeno demais (mínimo 64 blocos)", UFS_OK);
        ufs_host_arquivo_fechar(&arquivo);
        return 1;
    }

    opcoes.blocos = arquivo.tamanho / ULTRAFS_BLOCO;
    opcoes.verboso = !silencioso;

    memset(&volume, 0, sizeof volume);
    volume.host = host;

    resultado = ufs_mkfs(&volume, &opcoes);
    if (resultado != UFS_OK) {
        ufs_falha(argv[0], "falha ao formatar", resultado);
        ufs_host_arquivo_fechar(&arquivo);
        return 1;
    }

    if (!silencioso) {
        printf("UltraFS: volume formatado em %s\n", alvo);
        printf("  blocos: %llu (%llu KiB)\n",
               (unsigned long long)opcoes.blocos,
               (unsigned long long)(opcoes.blocos * ULTRAFS_BLOCO / 1024));
        printf("  journal: %llu blocos\n",
               (unsigned long long)ufs_le64(volume.sb.blocos_journal));
        printf("  inodes: %llu\n", (unsigned long long)ufs_le64(volume.sb.total_inodes));
        printf("  dados a partir do bloco: %llu\n",
               (unsigned long long)ufs_le64(volume.sb.bloco_dados));
    }

    ufs_volume_fechar(&volume);
    ufs_host_arquivo_fechar(&arquivo);
    return 0;
}
