/* UltraFS - formato em disco do sistema de arquivos próprio do BoLinux.
 *
 * Este cabeçalho descreve apenas o que fica gravado no disco: assinaturas,
 * estruturas binárias e constantes. Ele é compartilhado entre o núcleo do
 * sistema de arquivos (espaço de usuário e kernel) e as ferramentas.
 *
 * Regras do formato:
 *  - blocos básicos de 4096 bytes;
 *  - todos os números são Little-endian;
 *  - toda estrutura de metadados tem CRC32C (polinômio Castagnoli).
 *
 * Documentação completa: UltraFS/docs/formato.md
 */
#ifndef ULTRAFS_H
#define ULTRAFS_H

/* -------------------------------------------------------------------------
 * Portabilidade: o mesmo núcleo compila no espaço de usuário e no kernel.
 * ------------------------------------------------------------------------- */
#ifdef ULTRAFS_KERNEL
#include <linux/types.h>
#include <linux/string.h>
#include <linux/kernel.h>
#else
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#endif

/* -------------------------------------------------------------------------
 * Constantes gerais
 * ------------------------------------------------------------------------- */
#define ULTRAFS_BLOCO              4096u
#define ULTRAFS_SETOR              512u
#define ULTRAFS_FORMATO            1u
#define ULTRAFS_ASSINATURA_TAM     8u
#define ULTRAFS_ASSINATURA         "ULTRAFS"

/* Bloco lógico 0 é o superbloco principal; o 1 é a cópia de segurança. */
#define ULTRAFS_BLOCO_SUPER        0u
#define ULTRAFS_BLOCO_SUPER_COPIA  1u

/* Recursos do superbloco. */
#define ULTRAFS_COMPAT_NENHUM     0x0u
#define ULTRAFS_INCOMPAT_JOURNAL  0x1u   /* journal presente */
#define ULTRAFS_INCOMPAT_EXTENSOES 0x2u  /* arquivos usam extensões */
#define ULTRAFS_SO_LM_NENHUM      0x0u

/* Assinaturas das estruturas internas (4 bytes ASCII). */
#define ULTRAFS_ASSINATURA_DIR     "UDIR"
#define ULTRAFS_ASSINATURA_INDICE  "UEXI"
#define ULTRAFS_ASSINATURA_JORNAL  "UJRN"
#define ULTRAFS_ASSINATURA_COMMIT  "UJCM"

/* Limites. */
#define ULTRAFS_NOME_MAX          255u
#define ULTRAFS_ROTULO_MAX        64u
#define ULTRAFS_INODES_POR_BLOCO  16u
#define ULTRAFS_INODE_TAM         256u
#define ULTRAFS_EXTENSOES_DIRETAS 4u
#define ULTRAFS_INDICES_POR_BLOCO  254u
#define ULTRAFS_EXTENSOES_POR_INODE \
    (ULTRAFS_EXTENSOES_DIRETAS + ULTRAFS_INDICES_POR_BLOCO)

/* Tipos de entrada de diretório (campo "tipo"). */
#define ULTRAFS_TIPO_DESCONHECIDO 0u
#define ULTRAFS_TIPO_ARQUIVO     1u
#define ULTRAFS_TIPO_DIRETORIO   2u
#define ULTRAFS_TIPO_SYMLINK     3u
#define ULTRAFS_TIPO_CARACTERE   4u
#define ULTRAFS_TIPO_BLOCO       5u
#define ULTRAFS_TIPO_FIFO        6u
#define ULTRAFS_TIPO_SOCKET      7u

/* Modos POSIX guardados no inode. */
#define UFS_S_IFMT   0170000u
#define UFS_S_IFREG  0100000u
#define UFS_S_IFDIR  0040000u
#define UFS_S_IFLNK  0120000u
#define UFS_S_IFCHR  0020000u
#define UFS_S_IFBLK  0060000u
#define UFS_S_IFIFO  0010000u
#define UFS_S_IFSOCK 0140000u

/* -------------------------------------------------------------------------
 * Ajudantes de Little-endian.
 *
 * Em x86-64 a máquina já é Little-endian e nada é convertido; nas demais a
 * conversão é feita byte a byte.
 * ------------------------------------------------------------------------- */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
static inline uint16_t ufs_le16(uint16_t valor) { return __builtin_bswap16(valor); }
static inline uint32_t ufs_le32(uint32_t valor) { return __builtin_bswap32(valor); }
static inline uint64_t ufs_le64(uint64_t valor) { return __builtin_bswap64(valor); }
#else
static inline uint16_t ufs_le16(uint16_t valor) { return valor; }
static inline uint32_t ufs_le32(uint32_t valor) { return valor; }
static inline uint64_t ufs_le64(uint64_t valor) { return valor; }
#endif

/* -------------------------------------------------------------------------
 * Superbloco (bloco 0, com cópia no bloco 1)
 * ------------------------------------------------------------------------- */
typedef struct {
    uint8_t  assinatura[ULTRAFS_ASSINATURA_TAM]; /* "ULTRAFS\0" */
    uint32_t formato;
    uint32_t compat;
    uint32_t incompat;
    uint32_t somente_leitura;
    uint8_t  uuid[16];
    uint64_t blocos_total;          /* blocos da unidade inteira */
    uint64_t blocos_livres;
    uint64_t bloco_bitmap;          /* início do bitmap de alocação */
    uint64_t blocos_bitmap;
    uint64_t bloco_journal;
    uint64_t blocos_journal;
    uint64_t bloco_tabela_inodes;
    uint64_t blocos_tabela_inodes;
    uint64_t total_inodes;
    uint64_t ino_raiz;
    uint64_t proximo_ino;           /* dica de onde procurar inode livre */
    uint64_t geracao;
    uint64_t montagens;
    uint64_t seq_journal;           /* última transação já aplicada (checkpoint) */
    uint64_t journal_inicio;        /* início da área livre do journal (bloco relativo) */
    uint64_t journal_fim;           /* fim usado do journal (bloco relativo) */
    uint64_t bloco_dados;           /* primeiro bloco disponível para dados */
    char     rotulo[ULTRAFS_ROTULO_MAX];
    uint64_t data_criacao;
    uint64_t ultima_montagem;
    uint32_t crc;                   /* CRC32C do bloco com este campo zerado */
    uint8_t  reservado[ULTRAFS_BLOCO - 260];
} __attribute__((packed)) ultrafs_superbloco;

/* -------------------------------------------------------------------------
 * Extensão: uma sequência contígua de blocos físicos que representa uma
 * sequência contígua de blocos lógicos de um arquivo.
 * ------------------------------------------------------------------------- */
typedef struct {
    uint64_t inicio;   /* primeiro bloco físico */
    uint32_t blocos;   /* quantidade de blocos */
    uint32_t logico;   /* primeiro bloco lógico */
} __attribute__((packed)) ultrafs_extent;

/* -------------------------------------------------------------------------
 * Inode (256 bytes; 16 por bloco)
 *
 * Os quatro primeiros descritores de extensão ficam dentro do próprio inode.
 * Quando o arquivo precisa de mais extensões, blocos de índice encadeados
 * (ultrafs_indice) guardam os demais.
 * ------------------------------------------------------------------------- */
typedef struct {
    uint64_t numero;        /* número do próprio inode (verificação) */
    uint32_t modo;          /* tipo POSIX + permissões */
    uint32_t ligacoes;      /* número de nomes apontando para ele */
    uint32_t uid;
    uint32_t gid;
    uint64_t tamanho;       /* tamanho em bytes */
    uint64_t blocos_usados; /* blocos de dados alocados */
    uint64_t atime;
    uint64_t mtime;
    uint64_t ctime;
    uint32_t flags;
    uint32_t rdev;          /* dispositivo (para nós de dispositivo) */
    uint64_t bloco_indice;  /* primeiro bloco de índice (0 = nenhum) */
    uint32_t n_indices;     /* extensões guardadas nos blocos de índice */
    uint32_t n_extents;     /* extensões diretas em uso (0..4) */
    uint32_t crc;
    uint32_t reservado;
    ultrafs_extent direto[ULTRAFS_EXTENSOES_DIRETAS];
    uint8_t  reservado2[ULTRAFS_INODE_TAM - 160];
} __attribute__((packed)) ultrafs_inode;

/* -------------------------------------------------------------------------
 * Bloco de índice de extensões.
 * ------------------------------------------------------------------------- */
typedef struct {
    char     assinatura[4]; /* "UEXI" */
    uint32_t crc;
    uint64_t ino;           /* dono do bloco */
    uint32_t n_entradas;
    uint32_t proximo;       /* próximo bloco de índice ou 0 */
    uint8_t  reservado[8];
    ultrafs_extent entradas[ULTRAFS_INDICES_POR_BLOCO];
} __attribute__((packed)) ultrafs_indice;

/* -------------------------------------------------------------------------
 * Bloco de diretório.
 *
 * O conteúdo de um diretório é uma sequência desses blocos. Cada entrada usa
 * tamanho variável (múltiplo de 8) e as entradas livres têm ino = 0.
 * ------------------------------------------------------------------------- */
typedef struct {
    uint64_t ino;        /* 0 = espaço livre */
    uint16_t tam_registro;
    uint8_t  tipo;
    uint8_t  tam_nome;
    /* char nome[tam_nome]; o restante do registro é preenchimento */
} __attribute__((packed)) ultrafs_entrada_dir;

#define ULTRAFS_ENTRADA_CABECALHO ((uint32_t)sizeof(ultrafs_entrada_dir))
#define ULTRAFS_ENTRADAS_POR_BLOCO \
    ((ULTRAFS_BLOCO - 24u) / (ULTRAFS_ENTRADA_CABECALHO + 8u))

typedef struct {
    char     assinatura[4]; /* "UDIR" */
    uint32_t crc;
    uint64_t ino;           /* inode dono do diretório */
    uint16_t usado;         /* bytes usados no bloco */
    uint16_t n_entradas;
    uint32_t reservado;
    uint8_t  entradas[ULTRAFS_BLOCO - 24];
} __attribute__((packed)) ultrafs_dir_bloco;

/* -------------------------------------------------------------------------
 * Journal: cabeçalho de transação e bloco de confirmação.
 *
 * Uma transação ocupa blocos consecutivos:
 *   [cabeçalho][cópia 1][cópia 2]...[cópia N][confirmação]
 * O cabeçalho lista o bloco de destino de cada cópia. A confirmação só é
 * gravada depois que todas as cópias estão no disco (write-ahead log).
 * ------------------------------------------------------------------------- */
typedef struct {
    char     assinatura[4]; /* "UJRN" */
    uint32_t crc;
    uint64_t seq;
    uint64_t n_blocos;
    uint64_t alvos[(ULTRAFS_BLOCO - 24u) / sizeof(uint64_t)];
} __attribute__((packed)) ultrafs_journal_cabecalho;

#define ULTRAFS_JOURNAL_ALVOS_MAX ((ULTRAFS_BLOCO - 24u) / sizeof(uint64_t))

typedef struct {
    char     assinatura[4]; /* "UJCM" */
    uint32_t crc;
    uint64_t seq;
    uint64_t n_blocos;
    uint32_t estado;
    uint32_t reservado;
    uint8_t  resto[ULTRAFS_BLOCO - 32];
} __attribute__((packed)) ultrafs_journal_commit;

#define ULTRAFS_JOURNAL_ESTADO_CONFIRMADO 1u

/* -------------------------------------------------------------------------
 * Verificações de tamanho em tempo de compilação.
 * ------------------------------------------------------------------------- */
#ifdef ULTRAFS_KERNEL
/* BUILD_BUG_ON do kernel só vale dentro de funções; aqui usamos um vetor
 * com tamanho negativo para falhar a compilação no escopo de arquivo. */
#define UFS_CAT_(a, b) a##b
#define UFS_CAT(a, b) UFS_CAT_(a, b)
#define UFS_TAMANHO_CONFERIR(condicao, mensagem) \
    typedef char UFS_CAT(ufs_tamanho_conferir_, __LINE__)[(condicao) ? 1 : -1]
#else
#define UFS_TAMANHO_CONFERIR(condicao, mensagem) \
    _Static_assert(condicao, mensagem)
#endif

UFS_TAMANHO_CONFERIR(sizeof(ultrafs_superbloco) == ULTRAFS_BLOCO,
                     "superbloco deve ocupar um bloco");
UFS_TAMANHO_CONFERIR(sizeof(ultrafs_inode) == ULTRAFS_INODE_TAM,
                     "inode deve ter 256 bytes");
UFS_TAMANHO_CONFERIR(sizeof(ultrafs_extent) == 16,
                     "extensão deve ter 16 bytes");
UFS_TAMANHO_CONFERIR(sizeof(ultrafs_indice) == ULTRAFS_BLOCO,
                     "bloco de índice deve ocupar um bloco");
UFS_TAMANHO_CONFERIR(sizeof(ultrafs_dir_bloco) == ULTRAFS_BLOCO,
                     "bloco de diretório deve ocupar um bloco");
UFS_TAMANHO_CONFERIR(sizeof(ultrafs_journal_cabecalho) == ULTRAFS_BLOCO,
                     "cabeçalho do journal deve ocupar um bloco");
UFS_TAMANHO_CONFERIR(sizeof(ultrafs_journal_commit) == ULTRAFS_BLOCO,
                     "confirmação do journal deve ocupar um bloco");

/* -------------------------------------------------------------------------
 * CRC32C (Castagnoli) - assinatura da função.
 *
 * O valor inicial convencional é 0. A função pode ser encadeada passando o
 * resultado anterior como "inicial".
 * ------------------------------------------------------------------------- */
uint32_t ufs_crc32c(uint32_t inicial, const void *dados, size_t tamanho);

#endif /* ULTRAFS_H */
