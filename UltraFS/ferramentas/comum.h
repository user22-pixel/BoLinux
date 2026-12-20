/* UltraFS - hospedeiro de espaço de usuário sobre um descritor de arquivo.
 *
 * Implementa ultrafs_host com pread/pwrite/fsync/malloc, permitindo que as
 * ferramentas usem o núcleo do UltraFS em arquivos de imagem ou dispositivos
 * de bloco comuns.
 */
#ifndef ULTRAFS_FERRAMENTA_COMUM_H
#define ULTRAFS_FERRAMENTA_COMUM_H

#include <stdio.h>

#include "ultrafs_ferramentas.h"

typedef struct {
    int fd;
    uint64_t tamanho;
    uint64_t deslocamento; /* bytes antes do início do UltraFS */
    const char *caminho;
    int verboso;
} ufs_host_arquivo;

/* Abre "caminho" e preenche "host". "escrita" decide O_RDWR x O_RDONLY.
 * "criar" permite criar um arquivo novo. */
int ufs_host_arquivo_abrir(ufs_host_arquivo *arquivo, ultrafs_host *host,
                          const char *caminho, int escrita, int criar);

/* Fecha o descritor. */
int ufs_host_arquivo_fechar(ufs_host_arquivo *arquivo);

/* Ajusta o tamanho do arquivo (só arquivos regulares). */
int ufs_host_arquivo_ajustar_tamanho(ufs_host_arquivo *arquivo, uint64_t bytes);

/* Remove um arquivo comum. */
int ufs_apagar_arquivo(const char *caminho);

/* Mensagens padronizadas das ferramentas. */
void ufs_falha(const char *ferramenta, const char *mensagem, int erro);

/* Converte um modo POSIX em texto tipo "drwxr-xr-x". */
const char *ufs_modo_texto(uint32_t modo, char saida[11]);

#endif /* ULTRAFS_FERRAMENTA_COMUM_H */
