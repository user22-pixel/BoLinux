/* UltraFS - inodes: leitura, gravação, alocação e liberação.
 *
 * A tabela de inodes é uma região contígua do volume. Cada bloco guarda
 * 16 inodes de 256 bytes; o inode de número N fica no bloco
 * (N-1)/16 da tabela, na posição (N-1)%16. Cada inode tem CRC32C próprio.
 */
#include "ultrafs_nucleo.h"

static int ufs_inode_localizar(const ultrafs_volume *volume, uint64_t ino,
                               uint64_t *bloco, uint32_t *posicao)
{
    uint64_t indice;

    if (ino == 0 || ino > ufs_le64(volume->sb.total_inodes))
        return UFS_ERRO_INVALIDO;

    indice = ino - 1;
    *bloco = ufs_le64(volume->sb.bloco_tabela_inodes) +
             indice / ULTRAFS_INODES_POR_BLOCO;
    *posicao = (uint32_t)(indice % ULTRAFS_INODES_POR_BLOCO);
    return UFS_OK;
}

void ufs_inode_zerar(ultrafs_inode *inode)
{
    memset(inode, 0, sizeof *inode);
}

int ufs_inode_ler(ultrafs_volume *volume, uint64_t ino, ultrafs_inode *saida)
{
    uint64_t bloco;
    uint32_t posicao;
    uint8_t *dados;
    int resultado = ufs_inode_localizar(volume, ino, &bloco, &posicao);

    if (resultado != UFS_OK)
        return resultado;

    dados = ufs_temporario_alocar(volume);
    if (dados == NULL)
        return UFS_ERRO_NOMEM;

    resultado = ufs_bloco_ler(volume, bloco, dados);
    if (resultado == UFS_OK) {
        memcpy(saida, dados + posicao * ULTRAFS_INODE_TAM, ULTRAFS_INODE_TAM);
        if (ufs_le64(saida->numero) != ino)
            resultado = UFS_ERRO_CORRUPTO;
        else if (ufs_crc_inode(saida) != ufs_le32(saida->crc))
            resultado = UFS_ERRO_CORRUPTO;
    }

    ufs_temporario_liberar(volume, dados);
    return resultado;
}

int ufs_inode_gravar(ultrafs_volume *volume, const ultrafs_inode *inode)
{
    uint64_t ino = ufs_le64(inode->numero);
    uint64_t bloco;
    uint32_t posicao;
    uint8_t *dados;
    ultrafs_inode copia = *inode;
    int resultado = ufs_inode_localizar(volume, ino, &bloco, &posicao);

    if (resultado != UFS_OK)
        return resultado;

    dados = ufs_temporario_alocar(volume);
    if (dados == NULL)
        return UFS_ERRO_NOMEM;

    resultado = ufs_bloco_ler(volume, bloco, dados);
    if (resultado == UFS_OK) {
        copia.crc = ufs_le32(ufs_crc_inode(&copia));
        memcpy(dados + posicao * ULTRAFS_INODE_TAM, &copia, ULTRAFS_INODE_TAM);
        resultado = ufs_bloco_escrever(volume, bloco, dados);
    }

    ufs_temporario_liberar(volume, dados);
    return resultado;
}

int ufs_inode_alocar(ultrafs_volume *volume, uint32_t modo, uint64_t *ino)
{
    uint64_t total = ufs_le64(volume->sb.total_inodes);
    uint64_t inicio = ufs_le64(volume->sb.proximo_ino);
    uint64_t i;
    uint64_t agora = ufs_tempo_atual();

    if (volume->somente_leitura)
        return UFS_ERRO_NAO_SUPORTADO;
    if (inicio == 0 || inicio > total)
        inicio = 1;

    for (i = 0; i < total; i++) {
        uint64_t candidato = ((inicio - 1 + i) % total) + 1;
        ultrafs_inode inode;
        int resultado = ufs_inode_ler(volume, candidato, &inode);

        if (resultado == UFS_ERRO_CORRUPTO)
            continue; /* inode corrompido: o fsck cuida dele */
        if (resultado != UFS_OK)
            return resultado;

        if (ufs_le32(inode.modo) == 0) {
            ufs_inode_zerar(&inode);
            inode.numero = ufs_le64(candidato);
            inode.modo = ufs_le32(modo);
            inode.ligacoes = ufs_le32(1);
            inode.uid = ufs_le32(0);
            inode.gid = ufs_le32(0);
            inode.atime = ufs_le64(agora);
            inode.mtime = ufs_le64(agora);
            inode.ctime = ufs_le64(agora);

            resultado = ufs_inode_gravar(volume, &inode);
            if (resultado != UFS_OK)
                return resultado;

            volume->sb.proximo_ino = ufs_le64(candidato + 1);
            *ino = candidato;
            return UFS_OK;
        }
    }

    return UFS_ERRO_CHEIO;
}

int ufs_inode_truncar(ultrafs_volume *volume, ultrafs_inode *inode)
{
    uint32_t i;
    int resultado;

    for (i = 0; i < ufs_le32(inode->n_extents) && i < ULTRAFS_EXTENSOES_DIRETAS; i++) {
        uint64_t inicio = ufs_le64(inode->direto[i].inicio);
        uint32_t blocos = ufs_le32(inode->direto[i].blocos);
        uint32_t k;

        for (k = 0; k < blocos; k++) {
            resultado = ufs_bloco_liberar(volume, inicio + k);
            if (resultado != UFS_OK && resultado != UFS_ERRO_INVALIDO)
                return resultado;
        }
        memset(&inode->direto[i], 0, sizeof(ultrafs_extent));
    }

    {
        uint64_t bloco_indice = ufs_le64(inode->bloco_indice);
        while (bloco_indice != 0) {
            ultrafs_indice *indice = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
            uint64_t proximo;

            if (indice == NULL)
                return UFS_ERRO_NOMEM;

            resultado = ufs_bloco_ler(volume, bloco_indice, indice);
            if (resultado != UFS_OK) {
                ufs_host_liberar(&volume->host, indice);
                return resultado;
            }
            proximo = ufs_le32(indice->proximo);

            for (i = 0; i < ufs_le32(indice->n_entradas) &&
                        i < ULTRAFS_INDICES_POR_BLOCO; i++) {
                uint64_t inicio = ufs_le64(indice->entradas[i].inicio);
                uint32_t blocos = ufs_le32(indice->entradas[i].blocos);
                uint32_t k;

                for (k = 0; k < blocos; k++) {
                    resultado = ufs_bloco_liberar(volume, inicio + k);
                    if (resultado != UFS_OK && resultado != UFS_ERRO_INVALIDO) {
                        ufs_host_liberar(&volume->host, indice);
                        return resultado;
                    }
                }
            }

            ufs_host_liberar(&volume->host, indice);
            resultado = ufs_bloco_liberar(volume, bloco_indice);
            if (resultado != UFS_OK && resultado != UFS_ERRO_INVALIDO)
                return resultado;
            bloco_indice = proximo;
        }
    }

    inode->n_extents = 0;
    inode->n_indices = 0;
    inode->bloco_indice = 0;
    inode->tamanho = 0;
    inode->blocos_usados = 0;
    inode->mtime = ufs_le64(ufs_tempo_atual());
    inode->ctime = inode->mtime;

    return UFS_OK;
}

int ufs_inode_liberar(ultrafs_volume *volume, uint64_t ino)
{
    ultrafs_inode inode;
    int resultado = ufs_inode_ler(volume, ino, &inode);

    if (resultado != UFS_OK)
        return resultado;
    if (ufs_le32(inode.modo) & UFS_S_IFDIR)
        return UFS_ERRO_INVALIDO;

    resultado = ufs_inode_truncar(volume, &inode);
    if (resultado != UFS_OK)
        return resultado;

    ufs_inode_zerar(&inode);
    inode.numero = ufs_le64(ino);

    return ufs_inode_gravar(volume, &inode);
}
