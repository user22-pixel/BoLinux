/* UltraFS - hospedeiro de espaço de usuário (implementação). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "comum.h"

static int ufs_ler_bloco(void *contexto, uint64_t bloco, void *destino)
{
    ufs_host_arquivo *arquivo = contexto;
    size_t feito = 0;

    while (feito < ULTRAFS_BLOCO) {
        ssize_t lidos = pread(arquivo->fd, (uint8_t *)destino + feito,
                              ULTRAFS_BLOCO - feito,
                              (off_t)arquivo->deslocamento +
                              (off_t)(bloco * ULTRAFS_BLOCO) + (off_t)feito);
        if (lidos < 0) {
            if (errno == EINTR)
                continue;
            return UFS_ERRO_IO;
        }
        if (lidos == 0) {
            /* Leitura além do fim do arquivo: completa com zeros. */
            memset((uint8_t *)destino + feito, 0, ULTRAFS_BLOCO - feito);
            return UFS_OK;
        }
        feito += (size_t)lidos;
    }

    return UFS_OK;
}

static int ufs_escrever_bloco(void *contexto, uint64_t bloco, const void *origem)
{
    ufs_host_arquivo *arquivo = contexto;
    size_t feito = 0;

    while (feito < ULTRAFS_BLOCO) {
        ssize_t escritos = pwrite(arquivo->fd, (const uint8_t *)origem + feito,
                                 ULTRAFS_BLOCO - feito,
                                 (off_t)arquivo->deslocamento +
                                 (off_t)(bloco * ULTRAFS_BLOCO) + (off_t)feito);
        if (escritos < 0) {
            if (errno == EINTR)
                continue;
            return UFS_ERRO_IO;
        }
        feito += (size_t)escritos;
    }

    return UFS_OK;
}

static int ufs_sincronizar(void *contexto)
{
    ufs_host_arquivo *arquivo = contexto;

    return fsync(arquivo->fd) == 0 ? UFS_OK : UFS_ERRO_IO;
}

static void *ufs_alocar(void *contexto, size_t tamanho)
{
    (void)contexto;
    return malloc(tamanho);
}

static void ufs_liberar(void *contexto, void *ponteiro)
{
    (void)contexto;
    free(ponteiro);
}

static void ufs_relatar(void *contexto, const char *mensagem)
{
    (void)contexto;
    fprintf(stderr, "%s\n", mensagem);
}

static uint64_t ufs_tamanho(void *contexto)
{
    ufs_host_arquivo *arquivo = contexto;

    if (arquivo->tamanho <= arquivo->deslocamento)
        return 0;
    return arquivo->tamanho - arquivo->deslocamento;
}

int ufs_host_arquivo_abrir(ufs_host_arquivo *arquivo, ultrafs_host *host,
                          const char *caminho, int escrita, int criar)
{
    struct stat info;
    int flags = escrita ? O_RDWR : O_RDONLY;

    if (criar)
        flags |= O_CREAT;

    memset(arquivo, 0, sizeof *arquivo);
    arquivo->caminho = caminho;
    arquivo->fd = open(caminho, flags, 0644);
    if (arquivo->fd < 0)
        return UFS_ERRO_IO;

    if (fstat(arquivo->fd, &info) != 0) {
        close(arquivo->fd);
        return UFS_ERRO_IO;
    }

    if (S_ISREG(info.st_mode))
        arquivo->tamanho = (uint64_t)info.st_size;
    else if (S_ISBLK(info.st_mode))
        arquivo->tamanho = (uint64_t)lseek(arquivo->fd, 0, SEEK_END);
    else {
        close(arquivo->fd);
        return UFS_ERRO_INVALIDO;
    }

    memset(host, 0, sizeof *host);
    host->contexto = arquivo;
    host->ler_bloco = ufs_ler_bloco;
    host->escrever_bloco = ufs_escrever_bloco;
    host->sincronizar = ufs_sincronizar;
    host->alocar = ufs_alocar;
    host->liberar = ufs_liberar;
    host->relatar = ufs_relatar;
    host->tamanho = ufs_tamanho;
    return UFS_OK;
}

int ufs_host_arquivo_fechar(ufs_host_arquivo *arquivo)
{
    int resultado = 0;

    if (arquivo->fd >= 0)
        resultado = close(arquivo->fd);
    arquivo->fd = -1;
    return resultado == 0 ? UFS_OK : UFS_ERRO_IO;
}

int ufs_host_arquivo_ajustar_tamanho(ufs_host_arquivo *arquivo, uint64_t bytes)
{
    if (ftruncate(arquivo->fd, (off_t)bytes) != 0)
        return UFS_ERRO_IO;
    arquivo->tamanho = bytes;
    return UFS_OK;
}

int ufs_apagar_arquivo(const char *caminho)
{
    return unlink(caminho) == 0 ? UFS_OK : UFS_ERRO_IO;
}

void ufs_falha(const char *ferramenta, const char *mensagem, int erro)
{
    if (erro != UFS_OK)
        fprintf(stderr, "%s: %s (%s)\n", ferramenta, mensagem,
                ufs_descricao_erro(erro));
    else
        fprintf(stderr, "%s: %s\n", ferramenta, mensagem);
}

const char *ufs_modo_texto(uint32_t modo, char saida[11])
{
    static const char letras[] = "rwx";
    uint32_t tipo = modo & UFS_S_IFMT;
    int i;

    switch (tipo) {
    case UFS_S_IFDIR: saida[0] = 'd'; break;
    case UFS_S_IFLNK: saida[0] = 'l'; break;
    case UFS_S_IFCHR: saida[0] = 'c'; break;
    case UFS_S_IFBLK: saida[0] = 'b'; break;
    case UFS_S_IFIFO: saida[0] = 'p'; break;
    case UFS_S_IFSOCK: saida[0] = 's'; break;
    default: saida[0] = '-'; break;
    }

    for (i = 0; i < 9; i++) {
        if (modo & (1u << (8 - i)))
            saida[i + 1] = letras[i % 3];
        else
            saida[i + 1] = '-';
    }

    if (modo & 04000)
        saida[3] = 's';
    if (modo & 02000)
        saida[6] = 's';
    if (modo & 01000)
        saida[9] = 't';

    saida[10] = '\0';
    return saida;
}
