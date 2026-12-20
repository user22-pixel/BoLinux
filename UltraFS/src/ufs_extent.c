/* UltraFS - extensões: mapeamento bloco lógico -> bloco físico.
 *
 * Um inode guarda quatro extensões diretas. Quando precisa de mais, blocos
 * de índice encadeados (ultrafs_indice) completam a lista. A consulta é
 * sequencial com cache da última extensão, o que basta para leitura
 * sequencial de arquivos.
 */
#include "ultrafs_nucleo.h"

static int ufs_extent_pertence(const ultrafs_extent *ext, uint32_t logico)
{
    uint32_t inicio = ufs_le32(ext->logico);
    uint32_t fim = inicio + ufs_le32(ext->blocos);

    return logico >= inicio && logico < fim;
}

static int ufs_indice_ler(ultrafs_volume *volume, uint64_t bloco,
                          ultrafs_indice *saida)
{
    int resultado = ufs_bloco_ler(volume, bloco, saida);

    if (resultado != UFS_OK)
        return resultado;
    if (memcmp(saida->assinatura, ULTRAFS_ASSINATURA_INDICE, 4) != 0)
        return UFS_ERRO_CORRUPTO;
    if (ufs_crc_indice(saida) != ufs_le32(saida->crc))
        return UFS_ERRO_CORRUPTO;
    return UFS_OK;
}

int ufs_extent_mapear(ultrafs_volume *volume, ultrafs_inode *inode,
                      uint32_t logico, uint64_t *fisico)
{
    uint64_t ino = ufs_le64(inode->numero);

    /* Cache: a última extensão consultada continua valendo? */
    if (volume->cache_ino == ino && logico >= volume->cache_logico &&
        logico < volume->cache_logico + volume->cache_blocos) {
        *fisico = volume->cache_fisico + (logico - volume->cache_logico);
        return UFS_OK;
    }

    {
        uint32_t i;
        for (i = 0; i < ufs_le32(inode->n_extents) && i < ULTRAFS_EXTENSOES_DIRETAS; i++) {
            if (ufs_extent_pertence(&inode->direto[i], logico)) {
                volume->cache_ino = ino;
                volume->cache_logico = ufs_le32(inode->direto[i].logico);
                volume->cache_blocos = ufs_le32(inode->direto[i].blocos);
                volume->cache_fisico = ufs_le64(inode->direto[i].inicio);
                *fisico = volume->cache_fisico + (logico - volume->cache_logico);
                return UFS_OK;
            }
        }
    }

    {
        uint64_t bloco_indice = ufs_le64(inode->bloco_indice);
        uint32_t vistos = 0;

        while (bloco_indice != 0) {
            ultrafs_indice *indice = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
            int resultado;

            if (indice == NULL)
                return UFS_ERRO_NOMEM;

            resultado = ufs_indice_ler(volume, bloco_indice, indice);
            if (resultado != UFS_OK) {
                ufs_host_liberar(&volume->host, indice);
                return resultado;
            }

            {
                uint32_t n = ufs_le32(indice->n_entradas);
                uint32_t i;

                if (n > ULTRAFS_INDICES_POR_BLOCO) {
                    ufs_host_liberar(&volume->host, indice);
                    return UFS_ERRO_CORRUPTO;
                }

                for (i = 0; i < n; i++, vistos++) {
                    if (ufs_extent_pertence(&indice->entradas[i], logico)) {
                        volume->cache_ino = ino;
                        volume->cache_logico = ufs_le32(indice->entradas[i].logico);
                        volume->cache_blocos = ufs_le32(indice->entradas[i].blocos);
                        volume->cache_fisico = ufs_le64(indice->entradas[i].inicio);
                        *fisico = volume->cache_fisico +
                                  (logico - volume->cache_logico);
                        ufs_host_liberar(&volume->host, indice);
                        return UFS_OK;
                    }
                }
            }

            bloco_indice = ufs_le32(indice->proximo);
            ufs_host_liberar(&volume->host, indice);
        }

        (void)vistos;
    }

    return UFS_ERRO_NAO_ACHADO;
}

/* Acrescenta uma extensão física contígua ao inode. */
int ufs_extent_acrescentar(ultrafs_volume *volume, ultrafs_inode *inode,
                                 uint32_t logico, uint64_t fisico,
                                 uint32_t blocos)
{
    uint32_t n = ufs_le32(inode->n_extents);
    uint32_t i;

    /* 1. Tenta estender uma extensão existente (arquivo sequencial). */
    for (i = 0; i < n && i < ULTRAFS_EXTENSOES_DIRETAS; i++) {
        ultrafs_extent *ext = &inode->direto[i];
        if (ufs_le32(ext->logico) + ufs_le32(ext->blocos) == logico &&
            ufs_le64(ext->inicio) + ufs_le32(ext->blocos) == fisico) {
            ext->blocos = ufs_le32(ufs_le32(ext->blocos) + blocos);
            return UFS_OK;
        }
    }

    {
        uint64_t bloco_indice = ufs_le64(inode->bloco_indice);
        uint64_t anterior = 0;

        while (bloco_indice != 0) {
            ultrafs_indice *indice = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
            int resultado;

            if (indice == NULL)
                return UFS_ERRO_NOMEM;

            resultado = ufs_indice_ler(volume, bloco_indice, indice);
            if (resultado != UFS_OK) {
                ufs_host_liberar(&volume->host, indice);
                return resultado;
            }

            {
                uint32_t qtd = ufs_le32(indice->n_entradas);
                uint32_t j;

                for (j = 0; j < qtd; j++) {
                    ultrafs_extent *ext = &indice->entradas[j];
                    if (ufs_le32(ext->logico) + ufs_le32(ext->blocos) == logico &&
                        ufs_le64(ext->inicio) + ufs_le32(ext->blocos) == fisico) {
                        ext->blocos = ufs_le32(ufs_le32(ext->blocos) + blocos);
                        indice->crc = ufs_le32(ufs_crc_indice(indice));
                        resultado = ufs_bloco_escrever(volume, bloco_indice, indice);
                        ufs_host_liberar(&volume->host, indice);
                        return resultado;
                    }
                }

                if (qtd < ULTRAFS_INDICES_POR_BLOCO) {
                    ultrafs_extent *ext = &indice->entradas[qtd];
                    ext->inicio = ufs_le64(fisico);
                    ext->logico = ufs_le32(logico);
                    ext->blocos = ufs_le32(blocos);
                    indice->n_entradas = ufs_le32(qtd + 1);
                    indice->crc = ufs_le32(ufs_crc_indice(indice));
                    resultado = ufs_bloco_escrever(volume, bloco_indice, indice);
                    inode->n_indices = ufs_le32(ufs_le32(inode->n_indices) + 1);
                    ufs_host_liberar(&volume->host, indice);
                    return resultado;
                }
            }

            anterior = bloco_indice;
            bloco_indice = ufs_le32(indice->proximo);
            ufs_host_liberar(&volume->host, indice);
        }

        (void)anterior;
    }

    /* 2. Sem espaço nas extensões diretas: usa um bloco de índice. */
    if (n < ULTRAFS_EXTENSOES_DIRETAS || ufs_le64(inode->bloco_indice) == 0) {
        if (n < ULTRAFS_EXTENSOES_DIRETAS) {
            ultrafs_extent *ext = &inode->direto[n];
            ext->inicio = ufs_le64(fisico);
            ext->logico = ufs_le32(logico);
            ext->blocos = ufs_le32(blocos);
            inode->n_extents = ufs_le32(n + 1);
            return UFS_OK;
        }
    }

    {
        uint64_t novo;
        ultrafs_indice *indice;
        int resultado;

        resultado = ufs_bloco_alocar(volume, &novo);
        if (resultado != UFS_OK)
            return resultado;

        indice = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
        if (indice == NULL)
            return UFS_ERRO_NOMEM;

        memset(indice, 0, ULTRAFS_BLOCO);
        memcpy(indice->assinatura, ULTRAFS_ASSINATURA_INDICE, 4);
        indice->ino = inode->numero;
        indice->n_entradas = ufs_le32(1);
        indice->entradas[0].inicio = ufs_le64(fisico);
        indice->entradas[0].logico = ufs_le32(logico);
        indice->entradas[0].blocos = ufs_le32(blocos);
        indice->proximo = ufs_le32((uint32_t)ufs_le64(inode->bloco_indice));
        indice->crc = ufs_le32(ufs_crc_indice(indice));

        resultado = ufs_bloco_escrever(volume, novo, indice);
        ufs_host_liberar(&volume->host, indice);
        if (resultado != UFS_OK)
            return resultado;

        inode->bloco_indice = ufs_le64(novo);
        inode->n_indices = ufs_le32(ufs_le32(inode->n_indices) + 1);
    }

    return UFS_OK;
}

int ufs_inode_bloco_obter(ultrafs_volume *volume, ultrafs_inode *inode,
                          uint32_t logico, uint64_t *fisico)
{
    int resultado = ufs_extent_mapear(volume, inode, logico, fisico);

    if (resultado == UFS_OK)
        return UFS_OK;
    if (resultado != UFS_ERRO_NAO_ACHADO)
        return resultado;

    {
        uint64_t novo;
        resultado = ufs_bloco_alocar(volume, &novo);
        if (resultado != UFS_OK)
            return resultado;

        resultado = ufs_extent_acrescentar(volume, inode, logico, novo, 1);
        if (resultado != UFS_OK) {
            ufs_bloco_liberar(volume, novo);
            return resultado;
        }

        inode->blocos_usados = ufs_le64(ufs_le64(inode->blocos_usados) + 1);
        *fisico = novo;
    }

    return UFS_OK;
}

/* Soma os blocos representados pelas extensões do inode. */
int ufs_inode_calcular_blocos(const ultrafs_inode *inode)
{
    uint64_t total = 0;
    uint32_t i;

    for (i = 0; i < ufs_le32(inode->n_extents) && i < ULTRAFS_EXTENSOES_DIRETAS; i++)
        total += ufs_le32(inode->direto[i].blocos);

    return (int)total;
}
