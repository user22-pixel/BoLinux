/* UltraFS - teste de integração do núcleo em espaço de usuário.
 *
 * Formata um arquivo temporário, cria diretórios e arquivos, grava dados
 * grandes (forçando blocos de índice), lê de volta, remove, expande e roda
 * o fsck em todas as etapas.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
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

static const char *caminho_teste(void)
{
    static char caminho[] = "/initrd/mnt/tmpfs/tmp/ultrafs-teste-XXXXXX";
    static int criado;

    if (!criado) {
        int fd = mkstemp(caminho);
        if (fd >= 0) {
            close(fd);
            criado = 1;
        }
    }
    return caminho;
}

int main(void)
{
    ufs_host_arquivo arquivo;
    ultrafs_host host;
    ultrafs_volume volume;
    ultrafs_opcoes_mkfs opcoes;
    const char *caminho = caminho_teste();
    uint64_t ino_a, ino_b;
    int resultado;

    unlink(caminho);
    {
        FILE *f = fopen(caminho, "wb");
        if (f == NULL) {
            perror("criar imagem");
            return 1;
        }
        fseek(f, 16 * 1024 * 1024 - 1, SEEK_SET);
        fputc(0, f);
        fclose(f);
    }

    resultado = ufs_host_arquivo_abrir(&arquivo, &host, caminho, 1, 0);
    VERIFICAR(resultado == UFS_OK, "abrir a imagem");
    if (resultado != UFS_OK)
        return 1;

    memset(&opcoes, 0, sizeof opcoes);
    opcoes.blocos = arquivo.tamanho / ULTRAFS_BLOCO;
    strcpy(opcoes.rotulo, "TESTE");

    memset(&volume, 0, sizeof volume);
    volume.host = host;
    resultado = ufs_mkfs(&volume, &opcoes);
    VERIFICAR(resultado == UFS_OK, "formatar");
    VERIFICAR(ufs_le64(volume.sb.blocos_total) == opcoes.blocos,
              "total de blocos do superbloco");
    VERIFICAR(memcmp(volume.sb.assinatura, "ULTRAFS", 7) == 0,
              "assinatura ULTRAFS");

    /* Árvore de diretórios. */
    VERIFICAR(ufs_mkdir(&volume, "/dir1", 0755) == UFS_OK, "mkdir /dir1");
    VERIFICAR(ufs_mkdir(&volume, "/dir1/dir2", 0700) == UFS_OK, "mkdir /dir1/dir2");
    VERIFICAR(ufs_mkdir(&volume, "/dir1/dir2", 0700) == UFS_ERRO_EXISTE,
              "mkdir duplicado falha");

    /* Arquivo pequeno. */
    {
        uint64_t ino;
        const char *texto = "conteudo pequeno\n";
        size_t escritos, lidos;
        char saida[64];

        VERIFICAR(ufs_criar(&volume, "/dir1/arquivo.txt", 0644, &ino) == UFS_OK,
                  "criar arquivo");
        VERIFICAR(ufs_arquivo_escrever(&volume, ino, 0, texto, strlen(texto),
                                      &escritos) == UFS_OK &&
                  escritos == strlen(texto), "escrever arquivo");
        VERIFICAR(ufs_arquivo_ler(&volume, ino, 0, saida, sizeof saida,
                                 &lidos) == UFS_OK &&
                  lidos == strlen(texto) &&
                  memcmp(saida, texto, lidos) == 0, "ler arquivo");
    }

    /* Dois arquivos grandes e intercalados: força várias extensões e o
     * caminho dos blocos de índice. */
    {
        static unsigned char padrao_a[64 * 1024];
        static unsigned char padrao_b[64 * 1024];
        static unsigned char leitura[64 * 1024];
        size_t i;
        uint32_t bloco;
        const uint32_t total = 40;

        for (i = 0; i < sizeof padrao_a; i++) {
            padrao_a[i] = (unsigned char)(i * 7 + 3);
            padrao_b[i] = (unsigned char)(i * 13 + 5);
        }

        VERIFICAR(ufs_criar(&volume, "/dir1/a.bin", 0644, &ino_a) == UFS_OK,
                  "criar a.bin");
        VERIFICAR(ufs_criar(&volume, "/dir1/b.bin", 0644, &ino_b) == UFS_OK,
                  "criar b.bin");

        for (bloco = 0; bloco < total; bloco++) {
            size_t escritos;
            VERIFICAR(ufs_arquivo_escrever(&volume, ino_a,
                                           (uint64_t)bloco * ULTRAFS_BLOCO,
                                           padrao_a, ULTRAFS_BLOCO,
                                           &escritos) == UFS_OK &&
                      escritos == ULTRAFS_BLOCO, "escrever bloco em a.bin");
            VERIFICAR(ufs_arquivo_escrever(&volume, ino_b,
                                           (uint64_t)bloco * ULTRAFS_BLOCO,
                                           padrao_b, ULTRAFS_BLOCO,
                                           &escritos) == UFS_OK &&
                      escritos == ULTRAFS_BLOCO, "escrever bloco em b.bin");
        }

        for (bloco = 0; bloco < total; bloco++) {
            size_t lidos;
            VERIFICAR(ufs_arquivo_ler(&volume, ino_a,
                                      (uint64_t)bloco * ULTRAFS_BLOCO,
                                      leitura, ULTRAFS_BLOCO,
                                      &lidos) == UFS_OK &&
                      lidos == ULTRAFS_BLOCO &&
                      memcmp(leitura, padrao_a, ULTRAFS_BLOCO) == 0,
                      "reler bloco de a.bin");
            VERIFICAR(ufs_arquivo_ler(&volume, ino_b,
                                      (uint64_t)bloco * ULTRAFS_BLOCO,
                                      leitura, ULTRAFS_BLOCO,
                                      &lidos) == UFS_OK &&
                      lidos == ULTRAFS_BLOCO &&
                      memcmp(leitura, padrao_b, ULTRAFS_BLOCO) == 0,
                      "reler bloco de b.bin");
        }

        {
            ultrafs_inode inode;
            VERIFICAR(ufs_inode_ler(&volume, ino_a, &inode) == UFS_OK,
                      "ler inode de a.bin");
            VERIFICAR(ufs_le64(inode.tamanho) == (uint64_t)total * ULTRAFS_BLOCO,
                      "tamanho de a.bin");
            VERIFICAR(ufs_le64(inode.bloco_indice) != 0,
                      "a.bin usa bloco de índice");
        }
    }

    /* Truncar. */
    {
        static unsigned char leitura[64 * 1024];
        size_t lidos;
        VERIFICAR(ufs_arquivo_truncar(&volume, ino_a, 8192) == UFS_OK,
                  "truncar a.bin");
        VERIFICAR(ufs_arquivo_ler(&volume, ino_a, 8192, leitura, sizeof leitura,
                                 &lidos) == UFS_OK && lidos == 0,
                  "ler depois do fim");
    }

    /* Permissões. */
    {
        ultrafs_inode inode;
        VERIFICAR(ufs_chmod(&volume, "/dir1/arquivo.txt", 0600) == UFS_OK,
                  "chmod");
        VERIFICAR(ufs_caminho_resolver(&volume, "/dir1/arquivo.txt", &ino_a) == UFS_OK &&
                  ufs_inode_ler(&volume, ino_a, &inode) == UFS_OK &&
                  (ufs_le32(inode.modo) & 07777) == 0600, "modo gravado");
    }

    /* Symlink. */
    {
        char alvo[64];
        size_t lidos;
        uint64_t ino_link;
        VERIFICAR(ufs_symlink(&volume, "/dir1/atalho", "arquivo.txt",
                              &ino_link) == UFS_OK, "symlink");
        VERIFICAR(ufs_arquivo_ler(&volume, ino_link, 0, alvo, sizeof alvo,
                                 &lidos) == UFS_OK &&
                  lidos == strlen("arquivo.txt") &&
                  memcmp(alvo, "arquivo.txt", lidos) == 0, "ler symlink");
    }

    /* fsck limpo. */
    {
        ultrafs_opcoes_fsck fo;
        ultrafs_relatorio_fsck rel;
        memset(&fo, 0, sizeof fo);
        VERIFICAR(ufs_fsck(&volume, &fo, &rel) == UFS_OK && rel.problemas == 0,
                  "fsck sem problemas");
    }

    /* Remoção recursiva. */
    VERIFICAR(ufs_remover(&volume, "/dir1/a.bin") == UFS_OK, "remover a.bin");
    VERIFICAR(ufs_remover_dir(&volume, "/dir1") == UFS_ERRO_NAO_VAZIO,
              "não remove diretório não vazio");
    VERIFICAR(ufs_remover(&volume, "/dir1/b.bin") == UFS_OK, "remover b.bin");
    VERIFICAR(ufs_remover(&volume, "/dir1/arquivo.txt") == UFS_OK, "remover arquivo");
    VERIFICAR(ufs_remover(&volume, "/dir1/atalho") == UFS_OK, "remover symlink");
    VERIFICAR(ufs_remover_dir(&volume, "/dir1/dir2") == UFS_OK, "remover dir2");
    VERIFICAR(ufs_remover_dir(&volume, "/dir1") == UFS_OK, "remover dir1");
    VERIFICAR(ufs_caminho_resolver(&volume, "/dir1", &ino_a) == UFS_ERRO_NAO_ACHADO,
              "dir1 sumiu");

    {
        ultrafs_opcoes_fsck fo;
        ultrafs_relatorio_fsck rel;
        memset(&fo, 0, sizeof fo);
        VERIFICAR(ufs_fsck(&volume, &fo, &rel) == UFS_OK && rel.problemas == 0,
                  "fsck limpo depois das remoções");
    }

    /* Expansão. */
    {
        ultrafs_opcoes_expandir eo;
        uint64_t finais = 0;
        uint64_t antes = ufs_le64(volume.sb.blocos_total);

        VERIFICAR(ufs_host_arquivo_ajustar_tamanho(&arquivo, 48 * 1024 * 1024) == UFS_OK,
                  "crescer a imagem");
        memset(&eo, 0, sizeof eo);
        VERIFICAR(ufs_expandir(&volume, &eo, &finais) == UFS_OK,
                  "expandir");
        VERIFICAR(finais > antes && finais == 48 * 1024 * 1024 / ULTRAFS_BLOCO,
                  "tamanho expandido");
    }

    /* Ajuste exato (encolher até o último bloco usado). */
    {
        ultrafs_opcoes_expandir eo;
        uint64_t finais = 0;
        memset(&eo, 0, sizeof eo);
        eo.ajustar_exato = 1;
        VERIFICAR(ufs_expandir(&volume, &eo, &finais) == UFS_OK,
                  "ajuste exato");
        VERIFICAR(finais < ufs_le64(volume.sb.blocos_total) + 1,
                  "volume encolhido");
        VERIFICAR(ufs_host_arquivo_ajustar_tamanho(&arquivo,
                                                   finais * ULTRAFS_BLOCO) == UFS_OK,
                  "cortar a imagem");
    }

    {
        ultrafs_opcoes_fsck fo;
        ultrafs_relatorio_fsck rel;
        memset(&fo, 0, sizeof fo);
        VERIFICAR(ufs_fsck(&volume, &fo, &rel) == UFS_OK && rel.problemas == 0,
                  "fsck depois da expansão");
    }

    ufs_volume_fechar(&volume);
    ufs_host_arquivo_fechar(&arquivo);
    unlink(caminho);

    if (falhas == 0)
        printf("teste-nucleo: OK\n");
    return falhas ? 1 : 0;
}
