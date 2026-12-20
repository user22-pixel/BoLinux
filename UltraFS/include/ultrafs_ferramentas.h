/* UltraFS - API das ferramentas (formatação, verificação e expansão).
 *
 * Separada do núcleo porque essas operações são exclusivas do espaço de
 * usuário: rodam com o volume desmontado.
 */
#ifndef ULTRAFS_FERRAMENTAS_H
#define ULTRAFS_FERRAMENTAS_H

#include "ultrafs_nucleo.h"

/* -------------------------------------------------------------------------
 * Formatação (mkfs.ultrafs)
 * ------------------------------------------------------------------------- */
typedef struct {
    uint64_t blocos;        /* tamanho do volume em blocos */
    uint64_t blocos_journal;
    char     rotulo[ULTRAFS_ROTULO_MAX];
    int      verboso;
} ultrafs_opcoes_mkfs;

int  ufs_mkfs(ultrafs_volume *volume, const ultrafs_opcoes_mkfs *opcoes);

/* -------------------------------------------------------------------------
 * Verificação (fsck.ultrafs)
 * ------------------------------------------------------------------------- */
typedef struct {
    int corrigir;          /* --corrigir: repara o que for seguro */
    int reproduzir;        /* aplica o journal antes de verificar */
    int verboso;
} ultrafs_opcoes_fsck;

typedef struct {
    uint64_t inodes_usados;
    uint64_t inodes_orfaos;
    uint64_t blocos_usados;
    uint64_t blocos_vazados;   /* marcados no bitmap sem dono */
    uint64_t blocos_perdidos;  /* usados por arquivos sem marca no bitmap */
    uint64_t problemas;
    uint64_t corrigidos;
} ultrafs_relatorio_fsck;

int  ufs_fsck(ultrafs_volume *volume, const ultrafs_opcoes_fsck *opcoes,
              ultrafs_relatorio_fsck *relatorio);

/* -------------------------------------------------------------------------
 * Expansão (ultrafs-expandir)
 * ------------------------------------------------------------------------- */
typedef struct {
    int      ajustar_exato;  /* encolhe até o último bloco usado (criação de imagem) */
    uint64_t blocos;         /* 0 = usar o tamanho atual do meio */
    int      verboso;
} ultrafs_opcoes_expandir;

int  ufs_expandir(ultrafs_volume *volume, const ultrafs_opcoes_expandir *opcoes,
                  uint64_t *blocos_finais);

#endif /* ULTRAFS_FERRAMENTAS_H */
