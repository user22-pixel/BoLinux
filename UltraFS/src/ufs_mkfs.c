/* UltraFS - formatação de volumes (mkfs).
 *
 * Distribuição dos blocos:
 *
 *   0                 superbloco principal
 *   1                 cópia do superbloco
 *   2 .. J+1          journal circular
 *   J+2 .. I          tabela de inodes
 *   I+1 .. B          bitmap de alocação
 *   B+1 .. fim        blocos de dados
 *
 * O volume é formatado já com o diretório raiz ("/" com "." e "..").
 */
#include "ultrafs_ferramentas.h"

static uint64_t ufs_gerar_uuid(uint64_t semente, uint8_t uuid[16])
{
    /* xorshift64* simples e determinístico o bastante para um identificador. */
    uint64_t estado = semente ? semente : 0x9E3779B97F4A7C15ull;
    int i;

    for (i = 0; i < 16; i++) {
        estado ^= estado >> 12;
        estado ^= estado << 25;
        estado ^= estado >> 27;
        uuid[i] = (uint8_t)((estado * 0x2545F4914F6CDD1Dull) >> 56);
    }
    return estado;
}

int ufs_mkfs(ultrafs_volume *volume, const ultrafs_opcoes_mkfs *opcoes)
{
    uint64_t blocos = opcoes->blocos;
    uint64_t blocos_journal;
    uint64_t blocos_inodes;
    uint64_t total_inodes;
    uint64_t blocos_bitmap;
    uint64_t bloco_dados;
    uint64_t i;
    int resultado;

    if (blocos < 64)
        return UFS_ERRO_INVALIDO;

    blocos_journal = opcoes->blocos_journal;
    if (blocos_journal == 0)
        blocos_journal = blocos >= 2048 ? 128 : 32;
    if (blocos_journal < 8 || blocos_journal > blocos / 4)
        return UFS_ERRO_INVALIDO;

    /* Um inode para cada 16 blocos (64 KiB), no mínimo 256. */
    total_inodes = blocos / 16;
    if (total_inodes < 256)
        total_inodes = 256;
    if (total_inodes > (1u << 22))
        total_inodes = 1u << 22;
    blocos_inodes = (total_inodes + ULTRAFS_INODES_POR_BLOCO - 1) /
                    ULTRAFS_INODES_POR_BLOCO;
    total_inodes = blocos_inodes * ULTRAFS_INODES_POR_BLOCO;

    blocos_bitmap = (blocos + ULTRAFS_BLOCO * 8 - 1) / (ULTRAFS_BLOCO * 8);
    bloco_dados = 2 + blocos_journal + blocos_inodes + blocos_bitmap;

    if (bloco_dados + 16 >= blocos)
        return UFS_ERRO_INVALIDO;

    {
        ultrafs_host host = volume->host; /* preserva a E/S configurada */
        memset(volume, 0, sizeof *volume);
        volume->host = host;
    }
    volume->somente_leitura = 0;
    volume->bitmap_bytes = (size_t)((blocos + 7) / 8);
    volume->bitmap = ufs_host_alocar(&volume->host, volume->bitmap_bytes);
    if (volume->bitmap == NULL)
        return UFS_ERRO_NOMEM;

    /* Superbloco. */
    memset(&volume->sb, 0, sizeof volume->sb);
    memcpy(volume->sb.assinatura, ULTRAFS_ASSINATURA, 7);
    volume->sb.formato = ufs_le32(ULTRAFS_FORMATO);
    volume->sb.compat = ufs_le32(ULTRAFS_COMPAT_NENHUM);
    volume->sb.incompat = ufs_le32(ULTRAFS_INCOMPAT_JOURNAL |
                                  ULTRAFS_INCOMPAT_EXTENSOES);
    volume->sb.blocos_total = ufs_le64(blocos);
    volume->sb.bloco_journal = ufs_le64(2);
    volume->sb.blocos_journal = ufs_le64(blocos_journal);
    volume->sb.bloco_tabela_inodes = ufs_le64(2 + blocos_journal);
    volume->sb.blocos_tabela_inodes = ufs_le64(blocos_inodes);
    volume->sb.total_inodes = ufs_le64(total_inodes);
    volume->sb.bloco_bitmap = ufs_le64(2 + blocos_journal + blocos_inodes);
    volume->sb.blocos_bitmap = ufs_le64(blocos_bitmap);
    volume->sb.bloco_dados = ufs_le64(bloco_dados);
    volume->sb.ino_raiz = ufs_le64(1);
    volume->sb.proximo_ino = ufs_le64(2);
    volume->sb.geracao = ufs_le64(1);
    volume->sb.data_criacao = ufs_le64(ufs_tempo_atual());
    volume->sb.journal_inicio = ufs_le64(0);
    volume->sb.journal_fim = ufs_le64(0);
    volume->sb.seq_journal = ufs_le64(0);
    if (opcoes->rotulo[0] != '\0') {
        size_t tamanho = strlen(opcoes->rotulo);
        if (tamanho > ULTRAFS_ROTULO_MAX)
            tamanho = ULTRAFS_ROTULO_MAX;
        memcpy(volume->sb.rotulo, opcoes->rotulo, tamanho);
    }
    ufs_gerar_uuid(volume->sb.data_criacao ^ (blocos << 17), volume->sb.uuid);

    /* Bitmap: tudo o que é metadado começa marcado como usado. */
    memset(volume->bitmap, 0, volume->bitmap_bytes);
    for (i = 0; i < bloco_dados; i++)
        volume->bitmap[i >> 3] |= (uint8_t)(1u << (i & 7u));
    for (i = blocos; i < (uint64_t)volume->bitmap_bytes * 8u; i++)
        volume->bitmap[i >> 3] |= (uint8_t)(1u << (i & 7u));

    /* Zera a área do journal (pode conter assinaturas antigas). */
    {
        uint8_t zero[ULTRAFS_BLOCO];
        memset(zero, 0, sizeof zero);
        for (i = 0; i < blocos_journal; i++) {
            resultado = ufs_bloco_escrever(volume, 2 + i, zero);
            if (resultado != UFS_OK)
                return resultado;
        }
    }

    /* Tabela de inodes: cada posição nasce livre, mas com número e CRC
     * válidos (o leitor sempre confere a integridade do que lê). */
    for (i = 0; i < blocos_inodes; i++) {
        uint8_t dados[ULTRAFS_BLOCO];
        uint32_t slot;

        memset(dados, 0, sizeof dados);
        for (slot = 0; slot < ULTRAFS_INODES_POR_BLOCO; slot++) {
            ultrafs_inode *inode =
                (ultrafs_inode *)(dados + slot * ULTRAFS_INODE_TAM);
            uint64_t numero = i * ULTRAFS_INODES_POR_BLOCO + slot + 1;

            inode->numero = ufs_le64(numero);
            inode->crc = ufs_le32(ufs_crc_inode(inode));
        }
        resultado = ufs_bloco_escrever(volume,
                                       ufs_le64(volume->sb.bloco_tabela_inodes) + i,
                                       dados);
        if (resultado != UFS_OK)
            return resultado;
    }

    /* O diretório raiz usa o inode 1 (a alocação desconta do total livre). */
    volume->sugestao_livre = bloco_dados;
    volume->sb.blocos_livres = ufs_le64(blocos - bloco_dados);
    resultado = ufs_diretorio_criar(volume, 1, 1, 0755);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_bitmap_gravar(volume, NULL, NULL);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_superbloco_gravar(volume);
    if (resultado != UFS_OK)
        return resultado;

    return ufs_volume_sincronizar(volume);
}
