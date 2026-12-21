/* UltraFS - driver do kernel: arquivos regulares.
 *
 * Usa o caminho padrão do VFS (página + get_block), o mesmo dos sistemas de
 * arquivos clássicos: leitura/escrita pelo cache de páginas, mmap e execução
 * de binários funcionam. A alocação de blocos passa pelo núcleo (extensões),
 * e cada alocação é journalada antes de valer.
 */
#include "ultrafs_kernel.h"
#include <linux/blkdev.h>
#include <linux/buffer_head.h>
#include <linux/mpage.h>
#include <linux/uio.h>

/* Traduz bloco lógico de um arquivo para o bloco físico do dispositivo.
 * Com "criar", aloca um bloco novo dentro de uma transação do journal. */
static int ultrafs_get_block(struct inode *inode, sector_t bloco,
                              struct buffer_head *bh, int criar)
{
    struct ultrafs_sb_info *info = ufs_sb(inode->i_sb);
    uint64_t fisico = 0;
    int resultado;

    mutex_lock(&info->trava);

    if (criar) {
        ultrafs_inode dados;
        ultrafs_transacao t;

        resultado = ufs_inode_ler(&info->volume, inode->i_ino, &dados);
        if (resultado == UFS_OK)
            resultado = ufs_transacao_iniciar(&info->volume, &t);
        if (resultado == UFS_OK) {
            resultado = ufs_inode_bloco_obter(&info->volume, &dados,
                                               (uint32_t)bloco, &fisico);
            if (resultado == UFS_OK)
                resultado = ufs_inode_gravar(&info->volume, &dados);
            if (resultado == UFS_OK)
                resultado = ufs_transacao_confirmar(&t);
            else
                ufs_transacao_abortar(&t);
        }
    } else {
        ultrafs_inode dados;

        resultado = ufs_inode_ler(&info->volume, inode->i_ino, &dados);
        if (resultado == UFS_OK)
            resultado = ufs_extent_mapear(&info->volume, &dados,
                                           (uint32_t)bloco, &fisico);
        if (resultado == UFS_ERRO_NAO_ACHADO)
            resultado = UFS_OK; /* buraco: o VFS preenche com zeros */
    }

    mutex_unlock(&info->trava);

    if (resultado != UFS_OK)
        return ultrafs_errno(resultado);
    if (fisico != 0)
        map_bh(bh, inode->i_sb, (sector_t)(fisico + info->deslocamento));
    return 0;
}

static int ultrafs_read_folio(struct file *arquivo, struct folio *folio)
{
    return block_read_full_folio(folio, ultrafs_get_block);
}

static int ultrafs_writepages(struct address_space *mapeamento,
                              struct writeback_control *wbc)
{
    return mpage_writepages(mapeamento, wbc, ultrafs_get_block);
}

static void ultrafs_write_failed(struct address_space *mapeamento, loff_t fim)
{
    struct inode *inode = mapeamento->host;

    if (fim > inode->i_size) {
        struct ultrafs_sb_info *info = ufs_sb(inode->i_sb);

        truncate_pagecache(inode, inode->i_size);
        mutex_lock(&info->trava);
        ufs_arquivo_truncar(&info->volume, inode->i_ino,
                             (uint64_t)inode->i_size);
        mutex_unlock(&info->trava);
    }
}

static int ultrafs_write_begin(const struct kiocb *iocb,
                                struct address_space *mapeamento,
                                loff_t posicao, unsigned tamanho,
                                struct folio **foliop, void **fsdata)
{
    int resultado;

    resultado = block_write_begin(mapeamento, posicao, tamanho, foliop,
                                   ultrafs_get_block);
    if (resultado)
        ultrafs_write_failed(mapeamento, posicao + tamanho);
    return resultado;
}

static sector_t ultrafs_bmap(struct address_space *mapeamento, sector_t bloco)
{
    return generic_block_bmap(mapeamento, bloco, ultrafs_get_block);
}

static const struct address_space_operations ultrafs_aops = {
    .dirty_folio     = block_dirty_folio,
    .invalidate_folio = block_invalidate_folio,
    .read_folio      = ultrafs_read_folio,
    .writepages      = ultrafs_writepages,
    .write_begin     = ultrafs_write_begin,
    .write_end       = generic_write_end,
    .migrate_folio   = buffer_migrate_folio,
    .bmap            = ultrafs_bmap,
};

void ultrafs_configurar_aops(struct inode *inode)
{
    inode->i_mapping->a_ops = &ultrafs_aops;
}

static int ultrafs_fsync(struct file *arquivo, loff_t inicio, loff_t fim,
                          int somente_dados)
{
    struct inode *inode = file_inode(arquivo);
    struct ultrafs_sb_info *info = ufs_sb(inode->i_sb);
    int resultado;

    mutex_lock(&info->trava);
    resultado = ufs_volume_sincronizar(&info->volume);
    mutex_unlock(&info->trava);

    return resultado == UFS_OK ? 0 : -EIO;
}

const struct file_operations ultrafs_file_operations = {
    .open         = generic_file_open,
    .llseek       = generic_file_llseek,
    .read_iter    = generic_file_read_iter,
    .write_iter   = generic_file_write_iter,
    .mmap_prepare = generic_file_mmap_prepare,
    .fsync        = ultrafs_fsync,
};
