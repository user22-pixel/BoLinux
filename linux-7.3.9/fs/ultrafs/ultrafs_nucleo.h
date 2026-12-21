/* UltraFS - API do núcleo, independente do kernel.
 *
 * O núcleo não conhece arquivos do sistema operacional: ele conversa com o
 * "hospedeiro" através de ultrafs_host (leitura/escrita de blocos, memória e
 * mensagens). O espaço de usuário implementa o hospedeiro sobre um descritor
 * de arquivo; o driver do kernel implementa sobre buffer heads.
 *
 * Documentação: UltraFS/docs/arquitetura.md
 */
#ifndef ULTRAFS_NUCLEO_H
#define ULTRAFS_NUCLEO_H

#include "ultrafs.h"

/* -------------------------------------------------------------------------
 * Códigos de erro (sempre negativos; 0 = sucesso)
 * ------------------------------------------------------------------------- */
#define UFS_OK                 0
#define UFS_ERRO              (-1)
#define UFS_ERRO_NOMEM        (-2)
#define UFS_ERRO_IO           (-3)
#define UFS_ERRO_CORRUPTO     (-4)
#define UFS_ERRO_CHEIO        (-5)
#define UFS_ERRO_EXISTE       (-6)
#define UFS_ERRO_NAO_ACHADO   (-7)
#define UFS_ERRO_INVALIDO     (-8)
#define UFS_ERRO_NAO_VAZIO    (-9)
#define UFS_ERRO_JOURNAL      (-10)
#define UFS_ERRO_NAO_SUPORTADO (-11)
#define UFS_ERRO_SEM_LICENCA  (-12)

/* -------------------------------------------------------------------------
 * Hospedeiro: tudo o que o núcleo precisa do sistema operacional.
 * ------------------------------------------------------------------------- */
typedef struct ultrafs_host {
    void *contexto;

    /* Lê/escreve um bloco de 4096 bytes. Retornam 0 em sucesso. */
    int (*ler_bloco)(void *contexto, uint64_t bloco, void *destino);
    int (*escrever_bloco)(void *contexto, uint64_t bloco, const void *origem);

    /* Garante que tudo o que foi escrito chegou ao meio físico. */
    int (*sincronizar)(void *contexto);

    /* Memória. */
    void *(*alocar)(void *contexto, size_t tamanho);
    void (*liberar)(void *contexto, void *ponteiro);

    /* Mensagem opcional (diagnóstico). Pode ser NULL. */
    void (*relatar)(void *contexto, const char *mensagem);

    /* Tamanho do meio em bytes (opcional; usado pela expansão). */
    uint64_t (*tamanho)(void *contexto);
} ultrafs_host;

/* Atalhos para as operações do hospedeiro. */
static inline int ufs_host_ler(const ultrafs_host *h, uint64_t bloco, void *destino)
{
    return h->ler_bloco(h->contexto, bloco, destino);
}
static inline int ufs_host_escrever(const ultrafs_host *h, uint64_t bloco, const void *origem)
{
    return h->escrever_bloco(h->contexto, bloco, origem);
}
static inline int ufs_host_sincronizar(const ultrafs_host *h)
{
    return h->sincronizar ? h->sincronizar(h->contexto) : 0;
}
static inline void *ufs_host_alocar(const ultrafs_host *h, size_t tamanho)
{
    return h->alocar(h->contexto, tamanho);
}
static inline void ufs_host_liberar(const ultrafs_host *h, void *ponteiro)
{
    if (ponteiro)
        h->liberar(h->contexto, ponteiro);
}
static inline void ufs_host_relatar(const ultrafs_host *h, const char *mensagem)
{
    if (h->relatar)
        h->relatar(h->contexto, mensagem);
}

/* -------------------------------------------------------------------------
 * Volume montado (ou aberto por uma ferramenta).
 * ------------------------------------------------------------------------- */
typedef struct ultrafs_volume {
    ultrafs_host host;
    ultrafs_superbloco sb;

    uint8_t *bitmap;       /* cópia em memória do bitmap de alocação */
    size_t   bitmap_bytes;
    int      somente_leitura;

    /* Rotação do journal em memória. */
    uint64_t journal_posicao; /* próximo bloco relativo a usar */
    uint64_t geracao_transacao;

    /* Transação aberta neste volume (NULL quando não há). */
    struct ultrafs_transacao *transacao_atual;

    /* Dica de busca de blocos livres no bitmap (first-fit a partir dela). */
    uint64_t sugestao_livre;

    /* Cache da última extensão consultada (acelera leitura sequencial). */
    uint64_t cache_ino;
    uint32_t cache_logico;
    uint32_t cache_blocos;
    uint64_t cache_fisico;

    /* Estatísticas simples. */
    uint64_t blocos_lidos;
    uint64_t blocos_escritos;
} ultrafs_volume;

/* Buffer temporário de um bloco, fora da pilha: no kernel a pilha é
 * pequena para buffers de 4096 bytes. Libere com ufs_temporario_liberar. */
static inline void *ufs_temporario_alocar(ultrafs_volume *volume)
{
    return ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
}

static inline void ufs_temporario_liberar(ultrafs_volume *volume, void *ponteiro)
{
    ufs_host_liberar(&volume->host, ponteiro);
}

/* -------------------------------------------------------------------------
 * Transação do journal.
 *
 * Toda alteração de metadados deve ser feita dentro de uma transação: as
 * cópias dos blocos ficam no journal antes de sobrescrever o original.
 * ------------------------------------------------------------------------- */
typedef struct ultrafs_transacao {
    ultrafs_volume *volume;
    struct {
        uint64_t alvo;
        uint8_t *dados;
    } *blocos;
    uint32_t n_blocos;
    uint32_t capacidade;
    int      aberta;
} ultrafs_transacao;

/* -------------------------------------------------------------------------
 * Volume: abrir/fechar/criar.
 * ------------------------------------------------------------------------- */
int  ufs_volume_abrir(ultrafs_volume *volume, const ultrafs_host *host,
                      int reproduzir_journal);
int  ufs_volume_fechar(ultrafs_volume *volume);
int  ufs_volume_sincronizar(ultrafs_volume *volume);
int  ufs_superbloco_gravar(ultrafs_volume *volume);
int  ufs_superbloco_validar(const ultrafs_superbloco *sb);

/* Leitura/escrita direta de blocos (sem journal). */
int  ufs_bloco_ler(ultrafs_volume *volume, uint64_t bloco, void *destino);
int  ufs_bloco_escrever(ultrafs_volume *volume, uint64_t bloco, const void *origem);

/* Bitmap de alocação. */
int  ufs_bitmap_carregar(ultrafs_volume *volume);
int  ufs_bitmap_gravar(ultrafs_volume *volume, uint64_t *bloco_bitmap,
                      uint64_t *blocos_bitmap);
int  ufs_bitmap_contar_livres(const ultrafs_volume *volume, uint64_t *livres);
int  ufs_bloco_alocar(ultrafs_volume *volume, uint64_t *bloco);
int  ufs_bloco_alocar_contiguo(ultrafs_volume *volume, uint32_t quantidade,
                              uint64_t *inicio);
int  ufs_bloco_liberar(ultrafs_volume *volume, uint64_t bloco);

/* Journal. */
int  ufs_journal_recuperar(ultrafs_volume *volume);
int  ufs_transacao_iniciar(ultrafs_volume *volume, ultrafs_transacao *t);
int  ufs_transacao_adicionar(ultrafs_transacao *t, uint64_t bloco,
                            const void *dados);
int  ufs_transacao_confirmar(ultrafs_transacao *t);
void ufs_transacao_abortar(ultrafs_transacao *t);

/* Inodes. */
int  ufs_inode_ler(ultrafs_volume *volume, uint64_t ino, ultrafs_inode *saida);
int  ufs_inode_gravar(ultrafs_volume *volume, const ultrafs_inode *inode);
int  ufs_inode_alocar(ultrafs_volume *volume, uint32_t modo, uint64_t *ino);
int  ufs_inode_liberar(ultrafs_volume *volume, uint64_t ino);
int  ufs_inode_truncar(ultrafs_volume *volume, ultrafs_inode *inode);
void ufs_inode_zerar(ultrafs_inode *inode);

/* Extensões. */
int  ufs_extent_mapear(ultrafs_volume *volume, ultrafs_inode *inode,
                      uint32_t logico, uint64_t *fisico);
int  ufs_extent_acrescentar(ultrafs_volume *volume, ultrafs_inode *inode,
                           uint32_t logico, uint64_t fisico, uint32_t blocos);
int  ufs_inode_bloco_obter(ultrafs_volume *volume, ultrafs_inode *inode,
                          uint32_t logico, uint64_t *fisico);
int  ufs_inode_calcular_blocos(const ultrafs_inode *inode);

/* Diretórios. */
int  ufs_diretorio_criar(ultrafs_volume *volume, uint64_t ino_pai,
                        uint64_t ino, uint32_t modo);
int  ufs_diretorio_adicionar(ultrafs_volume *volume, uint64_t ino_dir,
                            const char *nome, uint64_t ino, uint8_t tipo);
int  ufs_diretorio_remover(ultrafs_volume *volume, uint64_t ino_dir,
                          const char *nome, uint64_t *ino_removido);
int  ufs_diretorio_procurar(ultrafs_volume *volume, uint64_t ino_dir,
                           const char *nome, uint64_t *ino, uint8_t *tipo);
int  ufs_diretorio_vazio(ultrafs_volume *volume, uint64_t ino_dir, int *vazio);
typedef int (*ufs_visitante_dir)(void *contexto, const char *nome,
                                uint64_t ino, uint8_t tipo);
int  ufs_diretorio_iterar(ultrafs_volume *volume, uint64_t ino_dir,
                         ufs_visitante_dir visitante, void *contexto);

/* Flags do inode. */
#define UFS_FLAG_SYMLINK_INLINE 0x1u /* alvo do symlink cabe no inode */

/* Caminhos e operações de alto nível (gerenciam as próprias transações). */
int  ufs_caminho_resolver(ultrafs_volume *volume, const char *caminho,
                         uint64_t *ino);
int  ufs_caminho_resolver_pai(ultrafs_volume *volume, const char *caminho,
                             uint64_t *ino_pai, char nome[ULTRAFS_NOME_MAX + 1]);
int  ufs_criar(ultrafs_volume *volume, const char *caminho, uint32_t modo,
               uint64_t *ino_criado);
int  ufs_mkdir(ultrafs_volume *volume, const char *caminho, uint32_t modo);
int  ufs_remover(ultrafs_volume *volume, const char *caminho);
int  ufs_remover_dir(ultrafs_volume *volume, const char *caminho);
int  ufs_symlink(ultrafs_volume *volume, const char *caminho, const char *alvo,
                 uint64_t *ino_criado);
int  ufs_chmod(ultrafs_volume *volume, const char *caminho, uint32_t modo);
int  ufs_chown(ultrafs_volume *volume, const char *caminho, uint32_t uid,
               uint32_t gid);

/* As mesmas operações por (diretório pai, nome), usadas pelo driver VFS. */
int  ufs_criar_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome,
                  uint32_t modo, uint64_t *ino_criado);
int  ufs_mkdir_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome,
                  uint32_t modo, uint64_t *ino_criado);
int  ufs_remover_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome);
int  ufs_remover_dir_em(ultrafs_volume *volume, uint64_t ino_pai,
                       const char *nome);
int  ufs_symlink_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome,
                    const char *alvo, uint64_t *ino_criado);
int  ufs_mknod_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome,
                  uint32_t modo, uint32_t rdev, uint64_t *ino_criado);
int  ufs_renomear_em(ultrafs_volume *volume, uint64_t ino_pai_origem,
                    const char *nome_origem, uint64_t ino_pai_destino,
                    const char *nome_destino);

/* Arquivos (conteúdo). */
int  ufs_arquivo_ler(ultrafs_volume *volume, uint64_t ino, uint64_t posicao,
                    void *buffer, size_t tamanho, size_t *lidos);
int  ufs_arquivo_escrever(ultrafs_volume *volume, uint64_t ino, uint64_t posicao,
                         const void *buffer, size_t tamanho, size_t *escritos);
int  ufs_arquivo_truncar(ultrafs_volume *volume, uint64_t ino, uint64_t tamanho);

/* -------------------------------------------------------------------------
 * Utilitários.
 * ------------------------------------------------------------------------- */
uint64_t ufs_tempo_atual(void);
uint32_t ufs_modo_de_tipo(uint8_t tipo);
uint8_t  ufs_tipo_de_modo(uint32_t modo);
const char *ufs_descricao_erro(int erro);
int  ufs_nome_valido(const char *nome);

/* Cálculo de CRC dos blocos de metadados (usado pelo núcleo e pelo fsck). */
uint32_t ufs_crc_superbloco(const ultrafs_superbloco *sb);
uint32_t ufs_crc_inode(const ultrafs_inode *inode);
uint32_t ufs_crc_dir(const ultrafs_dir_bloco *bloco);
uint32_t ufs_crc_indice(const ultrafs_indice *bloco);

#endif /* ULTRAFS_NUCLEO_H */
