/* UltraFS - driver do kernel: hospedeiro sobre buffer heads.
 *
 * Cada bloco do UltraFS é lido/escrito pelo cache de blocos do Linux
 * (sb_bread/sb_getblk), garantindo coerência com o restante do kernel e com
 * o dispositivo de bloco.
 */
#include "ultrafs_kernel.h"
#include <linux/blkdev.h>

static int ultrafs_ler_bloco(void *contexto, uint64_t bloco, void *destino)
{
    struct ultrafs_sb_info *info = contexto;
    struct buffer_head *bh = sb_bread(info->sb, bloco + info->deslocamento);

    if (!bh)
        return UFS_ERRO_IO;
    memcpy(destino, bh->b_data, ULTRAFS_BLOCO);
    brelse(bh);
    return UFS_OK;
}

static int ultrafs_escrever_bloco(void *contexto, uint64_t bloco,
                                   const void *origem)
{
    struct ultrafs_sb_info *info = contexto;
    struct buffer_head *bh = sb_getblk(info->sb, bloco + info->deslocamento);

    if (!bh)
        return UFS_ERRO_IO;

    lock_buffer(bh);
    memcpy(bh->b_data, origem, ULTRAFS_BLOCO);
    set_buffer_uptodate(bh);
    mark_buffer_dirty(bh);
    unlock_buffer(bh);
    brelse(bh);
    return UFS_OK;
}

static int ultrafs_sincronizar(void *contexto)
{
    struct ultrafs_sb_info *info = contexto;

    return sync_blockdev(info->sb->s_bdev) ? UFS_ERRO_IO : UFS_OK;
}

static void *ultrafs_alocar(void *contexto, size_t tamanho)
{
    (void)contexto;
    return kvmalloc(tamanho, GFP_NOFS);
}

static void ultrafs_liberar(void *contexto, void *ponteiro)
{
    (void)contexto;
    kvfree(ponteiro);
}

static void ultrafs_relatar(void *contexto, const char *mensagem)
{
    (void)contexto;
    pr_info("UltraFS: %s\n", mensagem);
}

static uint64_t ultrafs_tamanho(void *contexto)
{
    struct ultrafs_sb_info *info = contexto;
    uint64_t bytes = bdev_nr_bytes(info->sb->s_bdev);
    uint64_t inicio = info->deslocamento * ULTRAFS_BLOCO;

    return bytes > inicio ? bytes - inicio : 0;
}

void ultrafs_preparar_host(struct ultrafs_sb_info *info, ultrafs_host *host)
{
    memset(host, 0, sizeof *host);
    host->contexto = info;
    host->ler_bloco = ultrafs_ler_bloco;
    host->escrever_bloco = ultrafs_escrever_bloco;
    host->sincronizar = ultrafs_sincronizar;
    host->alocar = ultrafs_alocar;
    host->liberar = ultrafs_liberar;
    host->relatar = ultrafs_relatar;
    host->tamanho = ultrafs_tamanho;
}
