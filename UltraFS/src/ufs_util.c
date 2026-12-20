/* UltraFS - utilitários comuns do núcleo. */
#include "ultrafs_nucleo.h"

#ifndef ULTRAFS_KERNEL
#include <time.h>
#else
#include <linux/timekeeping.h>
#endif

uint64_t ufs_tempo_atual(void)
{
#ifdef ULTRAFS_KERNEL
    return (uint64_t)ktime_get_real_seconds();
#else
    return (uint64_t)time(NULL);
#endif
}

uint32_t ufs_modo_de_tipo(uint8_t tipo)
{
    switch (tipo) {
    case ULTRAFS_TIPO_DIRETORIO: return UFS_S_IFDIR;
    case ULTRAFS_TIPO_SYMLINK:   return UFS_S_IFLNK;
    case ULTRAFS_TIPO_CARACTERE: return UFS_S_IFCHR;
    case ULTRAFS_TIPO_BLOCO:     return UFS_S_IFBLK;
    case ULTRAFS_TIPO_FIFO:      return UFS_S_IFIFO;
    case ULTRAFS_TIPO_SOCKET:    return UFS_S_IFSOCK;
    case ULTRAFS_TIPO_ARQUIVO:
    default:                    return UFS_S_IFREG;
    }
}

uint8_t ufs_tipo_de_modo(uint32_t modo)
{
    switch (modo & UFS_S_IFMT) {
    case UFS_S_IFDIR:  return ULTRAFS_TIPO_DIRETORIO;
    case UFS_S_IFLNK:  return ULTRAFS_TIPO_SYMLINK;
    case UFS_S_IFCHR:  return ULTRAFS_TIPO_CARACTERE;
    case UFS_S_IFBLK:  return ULTRAFS_TIPO_BLOCO;
    case UFS_S_IFIFO:  return ULTRAFS_TIPO_FIFO;
    case UFS_S_IFSOCK: return ULTRAFS_TIPO_SOCKET;
    default:          return ULTRAFS_TIPO_ARQUIVO;
    }
}

const char *ufs_descricao_erro(int erro)
{
    switch (erro) {
    case UFS_OK:                 return "sucesso";
    case UFS_ERRO:               return "erro genérico";
    case UFS_ERRO_NOMEM:         return "memória insuficiente";
    case UFS_ERRO_IO:            return "erro de entrada/saída";
    case UFS_ERRO_CORRUPTO:      return "estrutura corrompida";
    case UFS_ERRO_CHEIO:         return "sem espaço livre";
    case UFS_ERRO_EXISTE:        return "já existe";
    case UFS_ERRO_NAO_ACHADO:    return "não encontrado";
    case UFS_ERRO_INVALIDO:      return "argumento inválido";
    case UFS_ERRO_NAO_VAZIO:     return "diretório não vazio";
    case UFS_ERRO_JOURNAL:       return "journal inconsistente";
    case UFS_ERRO_NAO_SUPORTADO: return "recurso não suportado";
    default:                    return "erro desconhecido";
    }
}

int ufs_nome_valido(const char *nome)
{
    size_t tamanho;

    if (nome == NULL || nome[0] == '\0')
        return 0;
    if (strcmp(nome, ".") == 0 || strcmp(nome, "..") == 0)
        return 0;
    if (strchr(nome, '/') != NULL)
        return 0;

    tamanho = strlen(nome);
    return tamanho <= ULTRAFS_NOME_MAX;
}

/* CRC32C de uma estrutura com o campo "crc" tratado como zero, sem copiar o
 * bloco inteiro: calcula antes e depois do campo e encadeia. */
static uint32_t ufs_crc_com_campo_zerado(const void *dados, size_t tamanho,
                                        size_t deslocamento_crc)
{
    const uint8_t *bytes = dados;
    uint32_t crc = ufs_crc32c(0, bytes, deslocamento_crc);

    return ufs_crc32c(crc, bytes + deslocamento_crc + sizeof(uint32_t),
                      tamanho - deslocamento_crc - sizeof(uint32_t));
}

uint32_t ufs_crc_superbloco(const ultrafs_superbloco *sb)
{
    return ufs_crc_com_campo_zerado(sb, sizeof *sb,
                                   offsetof(ultrafs_superbloco, crc));
}

uint32_t ufs_crc_inode(const ultrafs_inode *inode)
{
    return ufs_crc_com_campo_zerado(inode, sizeof *inode,
                                   offsetof(ultrafs_inode, crc));
}

uint32_t ufs_crc_dir(const ultrafs_dir_bloco *bloco)
{
    return ufs_crc_com_campo_zerado(bloco, sizeof *bloco,
                                   offsetof(ultrafs_dir_bloco, crc));
}

uint32_t ufs_crc_indice(const ultrafs_indice *bloco)
{
    return ufs_crc_com_campo_zerado(bloco, sizeof *bloco,
                                   offsetof(ultrafs_indice, crc));
}
