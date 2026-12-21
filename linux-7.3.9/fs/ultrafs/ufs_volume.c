/* UltraFS - volume: abrir, validar o superbloco, ler e gravar blocos.
 *
 * Esta camada conversa somente com ultrafs_host; por isso é compartilhada
 * entre as ferramentas (espaço de usuário) e o driver do kernel.
 */
#include "ultrafs_nucleo.h"

int ufs_superbloco_validar(const ultrafs_superbloco *sb)
{
    if (memcmp(sb->assinatura, ULTRAFS_ASSINATURA, 7) != 0)
        return UFS_ERRO_INVALIDO;
    if (ufs_le32(sb->formato) != ULTRAFS_FORMATO)
        return UFS_ERRO_NAO_SUPORTADO;
    if (ufs_crc_superbloco(sb) != ufs_le32(sb->crc))
        return UFS_ERRO_CORRUPTO;

    {
        uint64_t total = ufs_le64(sb->blocos_total);
        uint64_t bitmap = ufs_le64(sb->bloco_bitmap);
        uint64_t blocos_bitmap = ufs_le64(sb->blocos_bitmap);
        uint64_t journal = ufs_le64(sb->bloco_journal);
        uint64_t blocos_journal = ufs_le64(sb->blocos_journal);
        uint64_t inodes = ufs_le64(sb->bloco_tabela_inodes);
        uint64_t blocos_inodes = ufs_le64(sb->blocos_tabela_inodes);
        uint64_t dados = ufs_le64(sb->bloco_dados);

        if (total < 8)
            return UFS_ERRO_INVALIDO;
        if (bitmap + blocos_bitmap > total)
            return UFS_ERRO_INVALIDO;
        if (journal + blocos_journal > total)
            return UFS_ERRO_INVALIDO;
        if (inodes + blocos_inodes > total)
            return UFS_ERRO_INVALIDO;
        if (dados >= total)
            return UFS_ERRO_INVALIDO;
        if (blocos_journal < 4)
            return UFS_ERRO_INVALIDO;
    }

    return UFS_OK;
}

int ufs_bloco_ler(ultrafs_volume *volume, uint64_t bloco, void *destino)
{
    if (bloco >= ufs_le64(volume->sb.blocos_total))
        return UFS_ERRO_INVALIDO;

    /* Dentro de uma transação, o estado mais novo está no journal. */
    if (volume->transacao_atual != NULL) {
        ultrafs_transacao *t = volume->transacao_atual;
        uint32_t i;

        for (i = 0; i < t->n_blocos; i++) {
            if (t->blocos[i].alvo == bloco) {
                memcpy(destino, t->blocos[i].dados, ULTRAFS_BLOCO);
                return UFS_OK;
            }
        }
    }

    {
        int resultado = ufs_host_ler(&volume->host, bloco, destino);
        if (resultado == UFS_OK)
            volume->blocos_lidos++;
        return resultado;
    }
}

int ufs_bloco_escrever(ultrafs_volume *volume, uint64_t bloco, const void *origem)
{
    if (volume->somente_leitura)
        return UFS_ERRO_NAO_SUPORTADO;
    if (bloco >= ufs_le64(volume->sb.blocos_total))
        return UFS_ERRO_INVALIDO;

    /* Metadados dentro de uma transação ficam no journal até o checkpoint. */
    if (volume->transacao_atual != NULL)
        return ufs_transacao_adicionar(volume->transacao_atual, bloco, origem);

    {
        int resultado = ufs_host_escrever(&volume->host, bloco, origem);
        if (resultado == UFS_OK)
            volume->blocos_escritos++;
        return resultado;
    }
}

int ufs_superbloco_gravar(ultrafs_volume *volume)
{
    ultrafs_superbloco *copia = ufs_temporario_alocar(volume);
    int resultado;

    if (copia == NULL)
        return UFS_ERRO_NOMEM;

    *copia = volume->sb;
    copia->crc = ufs_le32(ufs_crc_superbloco(copia));

    /* O superbloco nunca entra no journal: ele é o registro do checkpoint. */
    resultado = ufs_host_escrever(&volume->host, ULTRAFS_BLOCO_SUPER, copia);
    if (resultado == UFS_OK)
        resultado = ufs_host_escrever(&volume->host, ULTRAFS_BLOCO_SUPER_COPIA,
                                      copia);

    ufs_temporario_liberar(volume, copia);
    return resultado;
}

int ufs_volume_abrir(ultrafs_volume *volume, const ultrafs_host *host,
                     int reproduzir_journal)
{
    int resultado;

    memset(volume, 0, sizeof *volume);
    volume->host = *host;
    volume->somente_leitura = 0;

    resultado = ufs_host_ler(host, ULTRAFS_BLOCO_SUPER, &volume->sb);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_superbloco_validar(&volume->sb);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_bitmap_carregar(volume);
    if (resultado != UFS_OK)
        return resultado;

    if (reproduzir_journal && (ufs_le32(volume->sb.incompat) & ULTRAFS_INCOMPAT_JOURNAL)) {
        resultado = ufs_journal_recuperar(volume);
        if (resultado != UFS_OK)
            return resultado;
    }

    volume->journal_posicao = ufs_le64(volume->sb.journal_fim);
    volume->geracao_transacao = ufs_le64(volume->sb.seq_journal);

    return UFS_OK;
}

int ufs_volume_sincronizar(ultrafs_volume *volume)
{
    return ufs_host_sincronizar(&volume->host);
}

int ufs_volume_fechar(ultrafs_volume *volume)
{
    int resultado = UFS_OK;

    if (!volume->somente_leitura)
        resultado = ufs_volume_sincronizar(volume);

    ufs_host_liberar(&volume->host, volume->bitmap);
    volume->bitmap = NULL;
    volume->bitmap_bytes = 0;

    return resultado;
}
