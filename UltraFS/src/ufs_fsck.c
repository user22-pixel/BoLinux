/* UltraFS - verificação e reparo (fsck).
 *
 * Confere: superbloco e cópia, geometria das regiões, CRC de cada inode e de
 * cada bloco de diretório/índice, extensões (dentro do volume, sem
 * sobreposição), entradas de diretório ("." e ".." corretos, nomes válidos,
 * alvos existentes), contagem de ligações e o bitmap de alocação.
 *
 * Sem --corrigir apenas relata. Com --corrigir:
 *  - inodes corrompidos ou sem dono são reaproveitados/religados em /perdidos;
 *  - contagem de ligações é recalculada;
 *  - o bitmap é regravado a partir do que é realmente usado.
 */
#include "ultrafs_ferramentas.h"

#include <stdio.h>

#define UFS_MAX_PROBLEMAS 64

typedef struct {
    ultrafs_volume *volume;
    uint8_t *mapa;              /* blocos realmente usados (calculado) */
    uint32_t *referencias;       /* quantas entradas apontam para cada inode */
    uint8_t *estado_inode;       /* 0 = livre, 1 = em uso */
    ultrafs_relatorio_fsck *relatorio;
    ultrafs_opcoes_fsck opcoes;
    int problemas_mostrados;
} ufs_fsck_contexto;

static void ufs_fsck_problema(ufs_fsck_contexto *c, const char *formato,
                              const char *a, const char *b)
{
    char mensagem[256];

    c->relatorio->problemas++;
    if (c->problemas_mostrados < UFS_MAX_PROBLEMAS) {
        /* Formatação mínima: apenas %s, %llu via snprintf do hospedeiro. */
        snprintf(mensagem, sizeof mensagem, formato, a, b);
        ufs_host_relatar(&c->volume->host, mensagem);
        c->problemas_mostrados++;
    } else if (c->problemas_mostrados == UFS_MAX_PROBLEMAS) {
        ufs_host_relatar(&c->volume->host, "[fsck] mais problemas omitidos...");
        c->problemas_mostrados++;
    }
}

static int ufs_bit(const uint8_t *mapa, uint64_t i)
{
    return (mapa[i >> 3] >> (i & 7u)) & 1u;
}

static void ufs_marcar_bit(uint8_t *mapa, uint64_t i, int v)
{
    if (v)
        mapa[i >> 3] |= (uint8_t)(1u << (i & 7u));
    else
        mapa[i >> 3] &= (uint8_t)~(1u << (i & 7u));
}

/* Marca um bloco no mapa esperado; detecta repetição. */
static int ufs_fsck_marcar(ufs_fsck_contexto *c, uint64_t bloco,
                          uint64_t dono, uint64_t lento)
{
    char a[32], b[32];
    uint64_t total = ufs_le64(c->volume->sb.blocos_total);
    (void)lento;

    if (bloco >= total) {
        snprintf(a, sizeof a, "%llu", (unsigned long long)bloco);
        snprintf(b, sizeof b, "%llu", (unsigned long long)dono);
        ufs_fsck_problema(c, "bloco %s fora do volume (inode %s)", a, b);
        return UFS_ERRO_CORRUPTO;
    }

    if (ufs_bit(c->mapa, bloco)) {
        snprintf(a, sizeof a, "%llu", (unsigned long long)bloco);
        snprintf(b, sizeof b, "%llu", (unsigned long long)dono);
        ufs_fsck_problema(c, "bloco %s usado por mais de um dono (inode %s)", a, b);
        return UFS_ERRO_CORRUPTO;
    }

    ufs_marcar_bit(c->mapa, bloco, 1);
    return UFS_OK;
}

/* -------------------------------------------------------------------------
 * 1. Geometria do superbloco
 * ------------------------------------------------------------------------- */
static int ufs_fsck_geometria(ufs_fsck_contexto *c, uint64_t *bloco_dados)
{
    ultrafs_superbloco *sb = &c->volume->sb;
    uint64_t total = ufs_le64(sb->blocos_total);
    uint64_t j = ufs_le64(sb->bloco_journal);
    uint64_t jn = ufs_le64(sb->blocos_journal);
    uint64_t i = ufs_le64(sb->bloco_tabela_inodes);
    uint64_t in = ufs_le64(sb->blocos_tabela_inodes);
    uint64_t b = ufs_le64(sb->bloco_bitmap);
    uint64_t bn = ufs_le64(sb->blocos_bitmap);
    uint64_t d = ufs_le64(sb->bloco_dados);
    uint64_t k;

    if (ufs_superbloco_validar(sb) != UFS_OK) {
        ufs_fsck_problema(c, "superbloco inválido (%s)", "", "");
        return UFS_ERRO_CORRUPTO;
    }

    /* As regiões de metadados não podem se sobrepor. O bitmap pode estar
     * em qualquer lugar do volume: a expansão o reloca para depois dos
     * dados antigos quando precisa crescer. */
    {
        uint64_t regioes[5][2] = {
            { 0, 2 }, { j, jn }, { i, in }, { b, bn }, { 0, 0 }
        };
        int r1, r2;

        if (j < 2 || d < i + in || d >= total) {
            ufs_fsck_problema(c, "geometria do volume inválida (%s)", "", "");
            return UFS_ERRO_CORRUPTO;
        }

        for (r1 = 0; r1 < 4; r1++) {
            if (regioes[r1][0] + regioes[r1][1] > total) {
                ufs_fsck_problema(c, "região de metadados fora do volume (%s)", "", "");
                return UFS_ERRO_CORRUPTO;
            }
            for (r2 = r1 + 1; r2 < 4; r2++) {
                uint64_t a1 = regioes[r1][0], f1 = a1 + regioes[r1][1];
                uint64_t a2 = regioes[r2][0], f2 = a2 + regioes[r2][1];
                if (a1 < f2 && a2 < f1) {
                    ufs_fsck_problema(c, "regiões do volume se sobrepõem (%s)", "", "");
                    return UFS_ERRO_CORRUPTO;
                }
            }
        }
    }

    /* Metadados fixos. */
    ufs_marcar_bit(c->mapa, 0, 1);
    ufs_marcar_bit(c->mapa, 1, 1);
    for (k = 0; k < jn; k++)
        ufs_marcar_bit(c->mapa, j + k, 1);
    for (k = 0; k < in; k++)
        ufs_marcar_bit(c->mapa, i + k, 1);
    for (k = 0; k < bn; k++)
        ufs_marcar_bit(c->mapa, b + k, 1);

    *bloco_dados = d;
    return UFS_OK;
}

/* -------------------------------------------------------------------------
 * 2. Extensões de um inode
 * ------------------------------------------------------------------------- */
static int ufs_fsck_extensoes(ufs_fsck_contexto *c, ultrafs_inode *inode,
                              uint64_t bloco_dados)
{
    uint64_t total = ufs_le64(c->volume->sb.blocos_total);
    uint64_t ino = ufs_le64(inode->numero);
    uint64_t blocos_contados = 0;
    uint64_t anterior_logico = 0;
    uint32_t i;
    int primeiro = 1;

    for (i = 0; i < ufs_le32(inode->n_extents) && i < ULTRAFS_EXTENSOES_DIRETAS; i++) {
        ultrafs_extent *ext = &inode->direto[i];
        uint64_t inicio = ufs_le64(ext->inicio);
        uint32_t blocos = ufs_le32(ext->blocos);
        uint32_t logico = ufs_le32(ext->logico);
        uint32_t k;

        if (blocos == 0 || inicio < bloco_dados || inicio + blocos > total) {
            char a[32];
            snprintf(a, sizeof a, "%llu", (unsigned long long)ino);
            ufs_fsck_problema(c, "extensão inválida no inode %s", a, "");
            continue;
        }
        if (!primeiro && logico < anterior_logico)
            ufs_fsck_problema(c, "extensões fora de ordem", "", "");
        primeiro = 0;
        anterior_logico = (uint64_t)logico + blocos;

        for (k = 0; k < blocos; k++)
            ufs_fsck_marcar(c, inicio + k, ino, 0);
        blocos_contados += blocos;
    }

    {
        uint64_t bloco_indice = ufs_le64(inode->bloco_indice);
        uint32_t cadeia = 0;

        while (bloco_indice != 0) {
            ultrafs_indice *indice = ufs_host_alocar(&c->volume->host,
                                                     ULTRAFS_BLOCO);
            char a[32];
            int resultado;

            if (indice == NULL)
                return UFS_ERRO_NOMEM;

            snprintf(a, sizeof a, "%llu", (unsigned long long)ino);
            if (bloco_indice < bloco_dados || bloco_indice >= total) {
                ufs_fsck_problema(c, "bloco de índice fora do volume (inode %s)", a, "");
                ufs_host_liberar(&c->volume->host, indice);
                break;
            }
            ufs_fsck_marcar(c, bloco_indice, ino, 0);

            resultado = ufs_bloco_ler(c->volume, bloco_indice, indice);
            if (resultado != UFS_OK ||
                memcmp(indice->assinatura, ULTRAFS_ASSINATURA_INDICE, 4) != 0 ||
                ufs_crc_indice(indice) != ufs_le32(indice->crc) ||
                ufs_le64(indice->ino) != ino) {
                ufs_fsck_problema(c, "bloco de índice corrompido (inode %s)", a, "");
                ufs_host_liberar(&c->volume->host, indice);
                break;
            }

            for (i = 0; i < ufs_le32(indice->n_entradas) &&
                        i < ULTRAFS_INDICES_POR_BLOCO; i++) {
                ultrafs_extent *ext = &indice->entradas[i];
                uint64_t inicio = ufs_le64(ext->inicio);
                uint32_t blocos = ufs_le32(ext->blocos);
                uint32_t k;

                if (blocos == 0 || inicio < bloco_dados || inicio + blocos > total) {
                    ufs_fsck_problema(c, "extensão inválida no índice do inode %s", a, "");
                    continue;
                }
                for (k = 0; k < blocos; k++)
                    ufs_fsck_marcar(c, inicio + k, ino, 0);
                blocos_contados += blocos;
            }

            bloco_indice = ufs_le32(indice->proximo);
            ufs_host_liberar(&c->volume->host, indice);
            if (++cadeia > total) {
                ufs_fsck_problema(c, "cadeia de índices circular (inode %s)", a, "");
                break;
            }
        }
    }

    if (blocos_contados != ufs_le64(inode->blocos_usados)) {
        char a[32], b[32];
        snprintf(a, sizeof a, "%llu", (unsigned long long)ufs_le64(inode->numero));
        snprintf(b, sizeof b, "%llu", (unsigned long long)blocos_contados);
        ufs_fsck_problema(c, "contagem de blocos divergente no inode %s (real: %s)", a, b);
        if (c->opcoes.corrigir)
            inode->blocos_usados = ufs_le64(blocos_contados);
    }

    if (ufs_le64(inode->tamanho) > (blocos_contados + 1) * ULTRAFS_BLOCO) {
        ufs_fsck_problema(c, "tamanho maior que os blocos alocados (%s)", "", "");
        if (c->opcoes.corrigir)
            inode->tamanho = ufs_le64(blocos_contados * ULTRAFS_BLOCO);
    }

    return UFS_OK;
}

/* -------------------------------------------------------------------------
 * 3. Entradas de diretório
 * ------------------------------------------------------------------------- */
typedef struct {
    ufs_fsck_contexto *fsck;
    uint64_t ino_dir;
    int eh_raiz;
    int tem_ponto;
    int tem_ponto_ponto;
} ufs_fsck_dir_contexto;

static int ufs_fsck_visitar_entrada(void *contexto, const char *nome,
                                    uint64_t ino, uint8_t tipo)
{
    ufs_fsck_dir_contexto *d = contexto;
    ufs_fsck_contexto *c = d->fsck;
    uint64_t total_inodes = ufs_le64(c->volume->sb.total_inodes);
    char a[32];

    (void)tipo;

    if (strcmp(nome, ".") == 0) {
        d->tem_ponto = 1;
        if (ino != d->ino_dir)
            ufs_fsck_problema(c, "entrada \".\" não aponta para o próprio diretório", "", "");
    } else if (strcmp(nome, "..") == 0) {
        d->tem_ponto_ponto = 1;
        if (ino > total_inodes)
            ufs_fsck_problema(c, "entrada \"..\" inválida", "", "");
    } else {
        size_t tamanho = strlen(nome);
        if (tamanho == 0 || tamanho > ULTRAFS_NOME_MAX || strchr(nome, '/')) {
            ufs_fsck_problema(c, "nome inválido no diretório: %s", nome, "");
        }
    }

    if (ino == 0 || ino > total_inodes) {
        snprintf(a, sizeof a, "%llu", (unsigned long long)ino);
        ufs_fsck_problema(c, "entrada aponta para inode inexistente (%s)", a, "");
        return UFS_OK;
    }

    c->referencias[ino]++;

    if (c->estado_inode[ino] == 0) {
        snprintf(a, sizeof a, "%llu", (unsigned long long)ino);
        ufs_fsck_problema(c, "entrada aponta para inode livre (%s)", a, "");
    }

    return UFS_OK;
}

/* -------------------------------------------------------------------------
 * 4. Religação de órfãos em /perdidos
 * ------------------------------------------------------------------------- */
static int ufs_fsck_garantir_perdidos(ufs_fsck_contexto *c, uint64_t *ino_perdidos)
{
    uint64_t raiz = ufs_le64(c->volume->sb.ino_raiz);
    int resultado = ufs_diretorio_procurar(c->volume, raiz, "perdidos",
                                            ino_perdidos, NULL);

    if (resultado == UFS_OK)
        return UFS_OK;
    if (resultado != UFS_ERRO_NAO_ACHADO)
        return resultado;

    return ufs_mkdir_em(c->volume, raiz, "perdidos", 0700, ino_perdidos);
}

static int ufs_fsck_religar(ufs_fsck_contexto *c, uint64_t ino)
{
    uint64_t perdidos = 0;
    ultrafs_inode inode;
    char nome[32];
    int resultado = ufs_fsck_garantir_perdidos(c, &perdidos);

    if (resultado != UFS_OK)
        return resultado;
    if (ufs_inode_ler(c->volume, ino, &inode) != UFS_OK)
        return UFS_ERRO_CORRUPTO;

    snprintf(nome, sizeof nome, "perdido_%llu", (unsigned long long)ino);
    resultado = ufs_diretorio_adicionar(c->volume, perdidos, nome, ino,
                                         ufs_tipo_de_modo(ufs_le32(inode.modo)));
    if (resultado != UFS_OK)
        return resultado;

    inode.ligacoes = ufs_le32(ufs_le32(inode.ligacoes) + 1);
    return ufs_inode_gravar(c->volume, &inode);
}

/* -------------------------------------------------------------------------
 * Verificação completa
 * ------------------------------------------------------------------------- */
int ufs_fsck(ultrafs_volume *volume, const ultrafs_opcoes_fsck *opcoes,
              ultrafs_relatorio_fsck *relatorio)
{
    ufs_fsck_contexto c;
    uint64_t total;
    uint64_t total_inodes;
    uint64_t bloco_dados = 0;
    uint64_t ino;
    int resultado;

    memset(&c, 0, sizeof c);
    memset(relatorio, 0, sizeof *relatorio);
    c.volume = volume;
    c.relatorio = relatorio;
    c.opcoes = *opcoes;

    if (opcoes->corrigir && volume->somente_leitura)
        return UFS_ERRO_NAO_SUPORTADO;

    /* O disco é a fonte da verdade: relê o superbloco (o da memória pode ter
     * campos mais novos que o CRC gravado). */
    {
        ultrafs_superbloco disco;
        resultado = ufs_host_ler(&volume->host, ULTRAFS_BLOCO_SUPER, &disco);
        if (resultado != UFS_OK)
            return resultado;
        if (ufs_superbloco_validar(&disco) == UFS_OK) {
            volume->sb = disco;
            resultado = ufs_bitmap_carregar(volume);
            if (resultado != UFS_OK)
                return resultado;
        }
    }

    if (opcoes->reproduzir) {
        resultado = ufs_journal_recuperar(volume);
        if (resultado != UFS_OK)
            return resultado;
        resultado = ufs_bitmap_carregar(volume);
        if (resultado != UFS_OK)
            return resultado;
    }

    total = ufs_le64(volume->sb.blocos_total);
    total_inodes = ufs_le64(volume->sb.total_inodes);

    c.mapa = ufs_host_alocar(&volume->host, (size_t)((total + 7) / 8));
    c.referencias = ufs_host_alocar(&volume->host,
                                    (size_t)(total_inodes + 1) * sizeof(uint32_t));
    c.estado_inode = ufs_host_alocar(&volume->host, (size_t)(total_inodes + 1));
    if (c.mapa == NULL || c.referencias == NULL || c.estado_inode == NULL) {
        resultado = UFS_ERRO_NOMEM;
        goto sair;
    }
    memset(c.mapa, 0, (size_t)((total + 7) / 8));
    memset(c.referencias, 0, (size_t)(total_inodes + 1) * sizeof(uint32_t));
    memset(c.estado_inode, 0, (size_t)(total_inodes + 1));

    resultado = ufs_fsck_geometria(&c, &bloco_dados);
    if (resultado != UFS_OK)
        goto sair;

    /* Verifica a cópia do superbloco. */
    {
        ultrafs_superbloco copia;
        if (ufs_host_ler(&volume->host, 1, &copia) != UFS_OK ||
            ufs_superbloco_validar(&copia) != UFS_OK) {
            ufs_fsck_problema(&c, "cópia do superbloco inválida (%s)", "", "");
            if (opcoes->corrigir)
                ufs_superbloco_gravar(volume);
        }
    }

    /* Inodes e extensões. */
    for (ino = 1; ino <= total_inodes; ino++) {
        ultrafs_inode inode;
        resultado = ufs_inode_ler(volume, ino, &inode);

        if (resultado == UFS_ERRO_CORRUPTO) {
            char a[32];
            snprintf(a, sizeof a, "%llu", (unsigned long long)ino);
            ufs_fsck_problema(&c, "inode corrompido (%s) -> zerado", a, "");
            if (opcoes->corrigir) {
                ufs_inode_zerar(&inode);
                inode.numero = ufs_le64(ino);
                ufs_inode_gravar(volume, &inode);
            }
            continue;
        }
        if (resultado != UFS_OK) {
            /* Erro de E/S real: aborta. */
            goto sair;
        }

        if (ufs_le32(inode.modo) == 0)
            continue;

        c.estado_inode[ino] = 1;
        relatorio->inodes_usados++;
        if (ufs_le32(inode.modo) & UFS_S_IFMT) {
            /* ok */
        } else {
            ufs_fsck_problema(&c, "inode sem tipo POSIX (%s)", "", "");
        }

        resultado = ufs_fsck_extensoes(&c, &inode, bloco_dados);
        if (resultado != UFS_OK)
            goto sair;

        if (opcoes->corrigir && ufs_crc_inode(&inode) != ufs_le32(inode.crc))
            ufs_inode_gravar(volume, &inode);
    }

    /* Entradas de diretório. */
    for (ino = 1; ino <= total_inodes; ino++) {
        ultrafs_inode inode;

        if (!c.estado_inode[ino])
            continue;
        if (ufs_inode_ler(volume, ino, &inode) != UFS_OK)
            continue;
        if ((ufs_le32(inode.modo) & UFS_S_IFMT) != UFS_S_IFDIR)
            continue;

        {
            ufs_fsck_dir_contexto d;
            memset(&d, 0, sizeof d);
            d.fsck = &c;
            d.ino_dir = ino;
            d.eh_raiz = ino == ufs_le64(volume->sb.ino_raiz);

            resultado = ufs_diretorio_iterar(volume, ino,
                                              ufs_fsck_visitar_entrada, &d);
            if (resultado != UFS_OK) {
                char a[32];
                snprintf(a, sizeof a, "%llu", (unsigned long long)ino);
                ufs_fsck_problema(&c, "diretório com bloco inválido (%s)", a, "");
                resultado = UFS_OK;
            }

            if (!d.tem_ponto)
                ufs_fsck_problema(&c, "diretório sem entrada '.' (%s)", "", "");
            if (!d.tem_ponto_ponto && !d.eh_raiz)
                ufs_fsck_problema(&c, "diretório sem entrada '..' (%s)", "", "");
        }
    }

    /* Ligações e órfãos. */
    for (ino = 1; ino <= total_inodes; ino++) {
        ultrafs_inode inode;
        uint32_t refs;

        if (!c.estado_inode[ino])
            continue;
        if (ufs_inode_ler(volume, ino, &inode) != UFS_OK)
            continue;

        refs = c.referencias[ino];
        if (refs == 0) {
            relatorio->inodes_orfaos++;
            if (opcoes->corrigir && ino != ufs_le64(volume->sb.ino_raiz))
                ufs_fsck_religar(&c, ino);
            continue;
        }

        if (ufs_le32(inode.ligacoes) != refs) {
            char a[32], b[32];
            snprintf(a, sizeof a, "%llu", (unsigned long long)ino);
            snprintf(b, sizeof b, "%u", refs);
            ufs_fsck_problema(&c, "contagem de ligações errada no inode %s (correto: %s)", a, b);
            if (opcoes->corrigir) {
                inode.ligacoes = ufs_le32(refs);
                ufs_inode_gravar(volume, &inode);
                relatorio->corrigidos++;
            }
        }
    }

    /* Bitmap: compara o que está marcado com o que é realmente usado. */
    for (ino = 0; ino < total; ino++) {
        int no_disco = (volume->bitmap[ino >> 3] >> (ino & 7u)) & 1u;
        int esperado = ufs_bit(c.mapa, ino);

        if (no_disco && !esperado) {
            relatorio->blocos_vazados++;
            if (opcoes->corrigir)
                volume->bitmap[ino >> 3] &= (uint8_t)~(1u << (ino & 7u));
        } else if (!no_disco && esperado) {
            relatorio->blocos_perdidos++;
            if (opcoes->corrigir)
                volume->bitmap[ino >> 3] |= (uint8_t)(1u << (ino & 7u));
        }
        if (esperado)
            relatorio->blocos_usados++;
    }

    resultado = UFS_OK;

    if (opcoes->corrigir) {
        uint64_t livres = 0;
        for (ino = 0; ino < total; ino++)
            if (!((volume->bitmap[ino >> 3] >> (ino & 7u)) & 1u))
                livres++;
        volume->sb.blocos_livres = ufs_le64(livres);
        ufs_bitmap_gravar(volume, NULL, NULL);
        ufs_superbloco_gravar(volume);
        ufs_volume_sincronizar(volume);
        relatorio->corrigidos += relatorio->problemas;
    }

sair:
    ufs_host_liberar(&volume->host, c.mapa);
    ufs_host_liberar(&volume->host, c.referencias);
    ufs_host_liberar(&volume->host, c.estado_inode);
    return resultado;
}
