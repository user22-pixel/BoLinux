/* UltraFS - driver do kernel: montagem, superbloco e ciclo de vida. */
#include "ultrafs_kernel.h"

#include <linux/blkdev.h>
#include <linux/fs_context.h>
#include <linux/fs_parser.h>
#include <linux/module.h>

/* Opções de montagem: offset=<bytes> (início do UltraFS no dispositivo). */
struct ultrafs_opcoes_montagem {
    uint64_t deslocamento;
};

enum {
    Opt_offset,
    Opt_err,
};

static const struct fs_parameter_spec ultrafs_parametros[] = {
    fsparam_u64("offset", Opt_offset),
    {}
};

static int ultrafs_parse_param(struct fs_context *fc, struct fs_parameter *param)
{
    struct ultrafs_opcoes_montagem *opcoes = fc->s_fs_info;
    struct fs_parse_result resultado;
    int opcao = fs_parse(fc, ultrafs_parametros, param, &resultado);

    if (opcao < 0)
        return opcao;

    switch (opcao) {
    case Opt_offset:
        if (resultado.uint_64 % ULTRAFS_BLOCO)
            return invalf(fc, "UltraFS: offset deve ser múltiplo de %u",
                          ULTRAFS_BLOCO);
        opcoes->deslocamento = resultado.uint_64;
        return 0;
    default:
        return -EINVAL;
    }
}

static void ultrafs_free_fs_context(struct fs_context *fc)
{
    kfree(fc->s_fs_info);
    fc->s_fs_info = NULL;
}

static void ultrafs_put_super(struct super_block *sb)
{
    struct ultrafs_sb_info *info = ufs_sb(sb);

    if (info == NULL)
        return;

    mutex_lock(&info->trava);
    ufs_volume_fechar(&info->volume);
    mutex_unlock(&info->trava);

    mutex_destroy(&info->trava);
    kfree(info);
    sb->s_fs_info = NULL;
}

static int ultrafs_statfs(struct dentry *dentry, struct kstatfs *buf)
{
    struct super_block *sb = dentry->d_sb;
    struct ultrafs_sb_info *info = ufs_sb(sb);
    u64 id = huge_encode_dev(sb->s_bdev->bd_dev);

    buf->f_type = ULTRAFS_SUPER_MAGIC;
    buf->f_bsize = sb->s_blocksize;
    buf->f_blocks = ufs_le64(info->volume.sb.blocos_total);
    buf->f_bfree = buf->f_bavail = ufs_le64(info->volume.sb.blocos_livres);
    buf->f_files = ufs_le64(info->volume.sb.total_inodes);
    buf->f_ffree = 0;
    buf->f_namelen = ULTRAFS_NOME_MAX;
    buf->f_fsid = u64_to_fsid(id);
    return 0;
}

static int ultrafs_sync_fs(struct super_block *sb, int wait)
{
    struct ultrafs_sb_info *info = ufs_sb(sb);
    int resultado;

    mutex_lock(&info->trava);
    resultado = ufs_volume_sincronizar(&info->volume);
    mutex_unlock(&info->trava);

    return resultado == UFS_OK ? 0 : -EIO;
}

static int ultrafs_write_inode(struct inode *inode, struct writeback_control *wbc)
{
    struct ultrafs_sb_info *info = ufs_sb(inode->i_sb);
    ultrafs_inode dados;
    ultrafs_transacao t;
    int resultado;

    mutex_lock(&info->trava);
    resultado = ufs_inode_ler(&info->volume, inode->i_ino, &dados);

    /* Inode já apagado no disco (última ligação removida): não ressuscita. */
    if (resultado == UFS_OK && ufs_le32(dados.modo) == 0) {
        mutex_unlock(&info->trava);
        return 0;
    }

    if (resultado == UFS_OK) {
        dados.modo = ufs_le32(inode->i_mode);
        dados.uid = ufs_le32((uint32_t)i_uid_read(inode));
        dados.gid = ufs_le32((uint32_t)i_gid_read(inode));
        dados.ligacoes = ufs_le32((uint32_t)inode->i_nlink);
        /* O tamanho vive no inode do UltraFS: sem gravá-lo aqui, o conteúdo
         * escrito some depois de reiniciar (o arquivo reaparece vazio). */
        dados.tamanho = ufs_le64((uint64_t)inode->i_size);
        dados.atime = ufs_le64((uint64_t)inode_get_atime_sec(inode));
        dados.mtime = ufs_le64((uint64_t)inode_get_mtime_sec(inode));
        dados.ctime = ufs_le64((uint64_t)inode_get_ctime_sec(inode));

        resultado = ufs_transacao_iniciar(&info->volume, &t);
        if (resultado == UFS_OK) {
            resultado = ufs_inode_gravar(&info->volume, &dados);
            if (resultado == UFS_OK)
                resultado = ufs_transacao_confirmar(&t);
            else
                ufs_transacao_abortar(&t);
        }
    }
    mutex_unlock(&info->trava);

    if (resultado != UFS_OK)
        return ultrafs_errno(resultado);

    set_inode_metadata_writeback(inode);
    return 0;
}

static int ultrafs_sync_inode_metadata(struct inode *inode,
                                        struct writeback_control *wbc)
{
    struct ultrafs_sb_info *info = ufs_sb(inode->i_sb);
    int resultado;

    /* Primeiro grava os metadados do inode (inclusive o tamanho), depois
     * descarrega o volume: o fsync só é confiável nessa ordem. */
    resultado = ultrafs_write_inode(inode, wbc);
    if (resultado != 0)
        return resultado;

    mutex_lock(&info->trava);
    resultado = ufs_volume_sincronizar(&info->volume);
    mutex_unlock(&info->trava);

    return resultado == UFS_OK ? 0 : -EIO;
}

static void ultrafs_evict_inode(struct inode *inode)
{
    truncate_inode_pages_final(&inode->i_data);
    clear_inode(inode);

    kfree(inode->i_link);
    inode->i_link = NULL;
}

static const struct super_operations ultrafs_super_operations = {
    .put_super          = ultrafs_put_super,
    .statfs             = ultrafs_statfs,
    .sync_fs            = ultrafs_sync_fs,
    .write_inode        = ultrafs_write_inode,
    .sync_inode_metadata = ultrafs_sync_inode_metadata,
    .evict_inode        = ultrafs_evict_inode,
};

static int ultrafs_fill_super(struct super_block *sb, struct fs_context *fc)
{
    /* O VFS move as opções de montagem de fc->s_fs_info para sb->s_fs_info
     * antes de chamar o fill_super. */
    struct ultrafs_opcoes_montagem *opcoes = sb->s_fs_info;
    struct ultrafs_sb_info *info;
    ultrafs_host host;
    struct inode *raiz;
    int erro;

    (void)fc;
    sb->s_fs_info = NULL;

    info = kzalloc(sizeof *info, GFP_KERNEL);
    if (info == NULL) {
        kfree(opcoes);
        return -ENOMEM;
    }

    mutex_init(&info->trava);
    info->sb = sb;
    info->deslocamento = opcoes ? opcoes->deslocamento / ULTRAFS_BLOCO : 0;
    kfree(opcoes);
    sb->s_fs_info = info;

    if (!sb_set_blocksize(sb, ULTRAFS_BLOCO)) {
        erro = -EINVAL;
        goto falhar;
    }

    ultrafs_preparar_host(info, &host);
    info->volume.host = host;

    erro = ufs_volume_abrir(&info->volume, &host, 1);
    if (erro != UFS_OK) {
        pr_err("UltraFS: volume inválido em %s (%s)\n", sb->s_id,
               ufs_descricao_erro(erro));
        erro = -EINVAL;
        goto falhar;
    }

    info->ino_raiz = ufs_le64(info->volume.sb.ino_raiz);
    sb->s_magic = ULTRAFS_SUPER_MAGIC;
    sb->s_op = &ultrafs_super_operations;
    sb->s_time_gran = NSEC_PER_SEC;
    sb->s_maxbytes = MAX_LFS_FILESIZE;

    raiz = ultrafs_iget(sb, info->ino_raiz);
    if (IS_ERR(raiz)) {
        erro = PTR_ERR(raiz);
        ufs_volume_fechar(&info->volume);
        goto falhar;
    }

    sb->s_root = d_make_root(raiz);
    if (sb->s_root == NULL) {
        ufs_volume_fechar(&info->volume);
        erro = -ENOMEM;
        goto falhar;
    }

    return 0;

falhar:
    mutex_destroy(&info->trava);
    kfree(info);
    sb->s_fs_info = NULL;
    return erro;
}

static int ultrafs_get_tree(struct fs_context *fc)
{
    return get_tree_bdev(fc, ultrafs_fill_super);
}

static const struct fs_context_operations ultrafs_context_operations = {
    .parse_param = ultrafs_parse_param,
    .get_tree    = ultrafs_get_tree,
    .free        = ultrafs_free_fs_context,
};

static int ultrafs_init_fs_context(struct fs_context *fc)
{
    struct ultrafs_opcoes_montagem *opcoes;

    opcoes = kzalloc(sizeof *opcoes, GFP_KERNEL);
    if (opcoes == NULL)
        return -ENOMEM;

    fc->s_fs_info = opcoes;
    fc->ops = &ultrafs_context_operations;
    return 0;
}

static struct file_system_type ultrafs_fs_type = {
    .owner           = THIS_MODULE,
    .name            = "ultrafs",
    .init_fs_context = ultrafs_init_fs_context,
    .kill_sb         = kill_block_super,
    .fs_flags        = FS_REQUIRES_DEV,
};

static int __init ultrafs_init(void)
{
    return register_filesystem(&ultrafs_fs_type);
}

static void __exit ultrafs_exit(void)
{
    unregister_filesystem(&ultrafs_fs_type);
}

module_init(ultrafs_init);
module_exit(ultrafs_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("UltraFS - sistema de arquivos nativo do BoLinux");
MODULE_AUTHOR("BoLinux");
