/* UltraFS - teste de recuperação do journal.
 *
 * Simula uma queda de energia no meio do checkpoint: o hospedeiro deixa de
 * aceitar escritas logo depois que a transação foi confirmada no journal.
 * Ao reabrir o volume, a recuperação precisa aplicar a transação pendente.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "comum.h"

static int falhas;

#define VERIFICAR(condicao, texto) \
    do { \
        if (!(condicao)) { \
            fprintf(stderr, "FALHOU: %s (linha %d)\n", texto, __LINE__); \
            falhas++; \
        } \
    } while (0)

/* Hospedeiro que "cai" depois de N escritas. */
typedef struct {
    ufs_host_arquivo *arquivo;
    ultrafs_host      original;
    long              escritas_restantes; /* <0 = ilimitado */
} ufs_host_contado;

static int contado_ler_bloco(void *contexto, uint64_t bloco, void *destino)
{
    ufs_host_contado *h = contexto;
    return ufs_host_ler(&h->original, bloco, destino);
}

static int contado_escrever_bloco(void *contexto, uint64_t bloco,
                                   const void *origem)
{
    ufs_host_contado *h = contexto;

    if (h->escritas_restantes == 0)
        return UFS_ERRO_IO;
    if (h->escritas_restantes > 0)
        h->escritas_restantes--;

    return ufs_host_escrever(&h->original, bloco, origem);
}

static int contado_sincronizar(void *contexto)
{
    ufs_host_contado *h = contexto;
    return ufs_host_sincronizar(&h->original);
}

static void *contado_alocar(void *contexto, size_t tamanho)
{
    ufs_host_contado *h = contexto;
    return ufs_host_alocar(&h->original, tamanho);
}

static void contado_liberar(void *contexto, void *ponteiro)
{
    ufs_host_contado *h = contexto;
    ufs_host_liberar(&h->original, ponteiro);
}

static void contado_relatar(void *contexto, const char *mensagem)
{
    ufs_host_contado *h = contexto;
    ufs_host_relatar(&h->original, mensagem);
}

static uint64_t contado_tamanho(void *contexto)
{
    ufs_host_contado *h = contexto;
    return h->arquivo->tamanho;
}

int main(void)
{
    const char *caminho = "/initrd/mnt/tmpfs/tmp/ultrafs-journal.img";
    ufs_host_arquivo arquivo;
    ultrafs_host host;
    ultrafs_volume volume;
    ultrafs_opcoes_mkfs opcoes;
    uint64_t ino;
    int resultado;

    unlink(caminho);
    {
        FILE *f = fopen(caminho, "wb");
        if (f == NULL)
            return 1;
        fseek(f, 8 * 1024 * 1024 - 1, SEEK_SET);
        fputc(0, f);
        fclose(f);
    }

    resultado = ufs_host_arquivo_abrir(&arquivo, &host, caminho, 1, 0);
    if (resultado != UFS_OK)
        return 1;

    memset(&opcoes, 0, sizeof opcoes);
    opcoes.blocos = arquivo.tamanho / ULTRAFS_BLOCO;

    memset(&volume, 0, sizeof volume);
    volume.host = host;
    VERIFICAR(ufs_mkfs(&volume, &opcoes) == UFS_OK, "formatar");
    VERIFICAR(ufs_criar(&volume, "/alvo", 0644, &ino) == UFS_OK, "criar /alvo");

    /* Primeira parte: transação confirmada no journal, checkpoint falhando. */
    {
        ufs_host_contado contado;
        ultrafs_host host_contado;
        ultrafs_transacao t;
        ultrafs_inode inode;
        uint64_t blocos_tx;

        memset(&contado, 0, sizeof contado);
        contado.arquivo = &arquivo;
        contado.original = volume.host;
        contado.escritas_restantes = -1;
        host_contado.contexto = &contado;
        host_contado.ler_bloco = contado_ler_bloco;
        host_contado.escrever_bloco = contado_escrever_bloco;
        host_contado.sincronizar = contado_sincronizar;
        host_contado.alocar = contado_alocar;
        host_contado.liberar = contado_liberar;
        host_contado.relatar = contado_relatar;
        host_contado.tamanho = contado_tamanho;

        volume.host = host_contado;

        VERIFICAR(ufs_inode_ler(&volume, ino, &inode) == UFS_OK, "ler inode");
        VERIFICAR(ufs_transacao_iniciar(&volume, &t) == UFS_OK, "iniciar transação");
        inode.modo = ufs_le32((ufs_le32(inode.modo) & UFS_S_IFMT) | 0600);
        VERIFICAR(ufs_inode_gravar(&volume, &inode) == UFS_OK, "gravar inode na transação");
        blocos_tx = t.n_blocos;
        VERIFICAR(blocos_tx > 0, "transação com blocos");

        /* Cabeçalho + cópias + confirmação passam; o checkpoint falha. */
        contado.escritas_restantes = (long)(blocos_tx + 2);
        resultado = ufs_transacao_confirmar(&t);
        VERIFICAR(resultado != UFS_OK, "checkpoint falhou (queda simulada)");

        volume.host = host;
    }

    /* Antes da recuperação, o modo em disco ainda é o antigo. */
    {
        ultrafs_inode inode;
        VERIFICAR(ufs_inode_ler(&volume, ino, &inode) == UFS_OK, "reler inode");
        VERIFICAR((ufs_le32(inode.modo) & 07777) == 0644, "modo antigo em disco");
    }

    ufs_volume_fechar(&volume);
    ufs_host_arquivo_fechar(&arquivo);

    /* Reabre com recuperação do journal. */
    resultado = ufs_host_arquivo_abrir(&arquivo, &host, caminho, 1, 0);
    VERIFICAR(resultado == UFS_OK, "reabrir a imagem");

    memset(&volume, 0, sizeof volume);
    volume.host = host;
    VERIFICAR(ufs_volume_abrir(&volume, &host, 1) == UFS_OK, "abrir com recuperação");

    {
        ultrafs_inode inode;
        VERIFICAR(ufs_inode_ler(&volume, ino, &inode) == UFS_OK, "ler inode recuperado");
        VERIFICAR((ufs_le32(inode.modo) & 07777) == 0600, "modo novo aplicado");
    }

    {
        ultrafs_opcoes_fsck fo;
        ultrafs_relatorio_fsck rel;
        memset(&fo, 0, sizeof fo);
        VERIFICAR(ufs_fsck(&volume, &fo, &rel) == UFS_OK && rel.problemas == 0,
                  "fsck limpo depois da recuperação");
    }

    ufs_volume_fechar(&volume);
    ufs_host_arquivo_fechar(&arquivo);
    unlink(caminho);

    if (falhas == 0)
        printf("teste-journal: OK\n");
    return falhas ? 1 : 0;
}
