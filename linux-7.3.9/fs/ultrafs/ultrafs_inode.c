/* UltraFS - driver do kernel: inodes e atributos. */
#include "ultrafs_kernel.h"

static void ultrafs_definir_ops(struct inode *inode, uint32_t rdev)
{
    switch (inode->i_mode & S_IFMT) {
    case S_IFREG:
        inode->i_op = &ultrafs_file_inode_operations;
        inode->i_fop = &ultrafs_file_operations;
        ultrafs_configurar_aops(inode);
        break;
    case S_IFDIR:
        inode->i_op = &ultrafs_dir_inode_operations;
        inode->i_fop = &ultrafs_dir_operations;
        ultrafs_configurar_aops(inode);
        break;
    case S_IFLNK:
        inode->i_op = &ultrafs_symlink_inode_operations;
        inode_nohighmem(inode);
        ultrafs_configurar_aops(inode);
        break;
    default:
        init_special_inode(inode, inode->i_mode, (dev_t)rdev);
        break;
    }
}

/* Preenche os campos do inode do VFS a partir do inode em disco. */
static int ultrafs_preencher_inode(struct inode *inode, const ultrafs_inode *dados)
{
    struct ultrafs_sb_info *info = ufs_sb(inode->i_sb);
    uint32_t rdev = ufs_le32(dados->rdev);

    inode->i_mode = (umode_t)ufs_le32(dados->modo);
    i_uid_write(inode, (uid_t)ufs_le32(dados->uid));
    i_gid_write(inode, (gid_t)ufs_le32(dados->gid));
    set_nlink(inode, (unsigned int)ufs_le32(dados->ligacoes));
    inode->i_size = (loff_t)ufs_le64(dados->tamanho);
    inode_set_atime(inode, (time64_t)ufs_le64(dados->atime), 0);
    inode_set_mtime(inode, (time64_t)ufs_le64(dados->mtime), 0);
    inode_set_ctime(inode, (time64_t)ufs_le64(dados->ctime), 0);
    inode->i_blocks = ufs_le64(dados->blocos_usados) *
                      (ULTRAFS_BLOCO / 512);

    ultrafs_definir_ops(inode, rdev);

    /* Symlink rápido: lê o alvo para a memória (i_link). */
    if (S_ISLNK(inode->i_mode)) {
        size_t tamanho = (size_t)inode->i_size;
        char *alvo = kmalloc(tamanho + 1, GFP_KERNEL);
        size_t lidos = 0;

        if (alvo == NULL)
            return -ENOMEM;
        if (ufs_arquivo_ler(&info->volume, inode->i_ino, 0, alvo,
                            tamanho, &lidos) != UFS_OK) {
            kfree(alvo);
            return -EIO;
        }
        alvo[lidos] = '\0';
        inode->i_link = alvo;
    }

    return 0;
}

struct inode *ultrafs_iget(struct super_block *sb, uint64_t ino)
{
    struct ultrafs_sb_info *info = ufs_sb(sb);
    struct inode *inode = iget_locked(sb, (unsigned long)ino);
    ultrafs_inode dados;
    int resultado;

    if (inode == NULL)
        return ERR_PTR(-ENOMEM);
    if (!(inode_state_read_once(inode) & I_NEW))
        return inode;

    mutex_lock(&info->trava);
    resultado = ufs_inode_ler(&info->volume, ino, &dados);
    if (resultado == UFS_OK && ufs_le32(dados.modo) == 0)
        resultado = UFS_ERRO_NAO_ACHADO;
    if (resultado == UFS_OK)
        resultado = ultrafs_preencher_inode(inode, &dados);
    mutex_unlock(&info->trava);

    if (resultado != UFS_OK) {
        iget_failed(inode);
        return ERR_PTR(resultado == UFS_ERRO_NAO_ACHADO ? -ESTALE : -EIO);
    }

    unlock_new_inode(inode);
    return inode;
}

/* Recarrega do disco os campos que o núcleo alterou (tamanho, tempos...). */
int ultrafs_atualizar_inode(struct inode *inode)
{
    struct ultrafs_sb_info *info = ufs_sb(inode->i_sb);
    ultrafs_inode dados;
    int resultado;

    mutex_lock(&info->trava);
    resultado = ufs_inode_ler(&info->volume, inode->i_ino, &dados);
    if (resultado == UFS_OK) {
        inode->i_mode = (umode_t)ufs_le32(dados.modo);
        i_uid_write(inode, (uid_t)ufs_le32(dados.uid));
        i_gid_write(inode, (gid_t)ufs_le32(dados.gid));
        set_nlink(inode, (unsigned int)ufs_le32(dados.ligacoes));
        i_size_write(inode, (loff_t)ufs_le64(dados.tamanho));
        inode_set_atime(inode, (time64_t)ufs_le64(dados.atime), 0);
        inode_set_mtime(inode, (time64_t)ufs_le64(dados.mtime), 0);
        inode_set_ctime(inode, (time64_t)ufs_le64(dados.ctime), 0);
        inode->i_blocks = ufs_le64(dados.blocos_usados) * (ULTRAFS_BLOCO / 512);
    }
    mutex_unlock(&info->trava);

    return ultrafs_errno(resultado);
}

int ultrafs_getattr(struct mnt_idmap *idmap, const struct path *caminho,
                            struct kstat *stat, u32 mascara, unsigned int flags)
{
    struct inode *inode = d_inode(caminho->dentry);

    generic_fillattr(idmap, mascara, inode, stat);
    stat->blocks = inode->i_blocks;
    stat->blksize = inode->i_sb->s_blocksize;
    return 0;
}

int ultrafs_setattr(struct mnt_idmap *idmap, struct dentry *dentry,
                            struct iattr *attr)
{
    struct inode *inode = d_inode(dentry);
    struct ultrafs_sb_info *info = ufs_sb(inode->i_sb);
    ultrafs_inode dados;
    int resultado;

    resultado = setattr_prepare(idmap, dentry, attr);
    if (resultado)
        return resultado;

    mutex_lock(&info->trava);
    resultado = ufs_inode_ler(&info->volume, inode->i_ino, &dados);

    if (resultado == UFS_OK && (attr->ia_valid & ATTR_SIZE)) {
        resultado = ufs_arquivo_truncar(&info->volume, inode->i_ino,
                                         (uint64_t)attr->ia_size);
        if (resultado != UFS_OK)
            goto sair;
        truncate_setsize(inode, attr->ia_size);
        resultado = ufs_inode_ler(&info->volume, inode->i_ino, &dados);
    }

    if (resultado == UFS_OK &&
        (attr->ia_valid & (ATTR_MODE | ATTR_UID | ATTR_GID))) {
        ultrafs_transacao t;
        uint32_t modo = ufs_le32(dados.modo);

        if (attr->ia_valid & ATTR_MODE)
            modo = (modo & UFS_S_IFMT) | ((uint32_t)attr->ia_mode & 07777u);
        if (attr->ia_valid & ATTR_UID)
            dados.uid = ufs_le32((uint32_t)from_kuid(&init_user_ns, attr->ia_uid));
        if (attr->ia_valid & ATTR_GID)
            dados.gid = ufs_le32((uint32_t)from_kgid(&init_user_ns, attr->ia_gid));
        dados.modo = ufs_le32(modo);
        dados.ctime = ufs_le64(ktime_get_real_seconds());

        resultado = ufs_transacao_iniciar(&info->volume, &t);
        if (resultado == UFS_OK) {
            resultado = ufs_inode_gravar(&info->volume, &dados);
            if (resultado == UFS_OK)
                resultado = ufs_transacao_confirmar(&t);
            else
                ufs_transacao_abortar(&t);
        }
    }

sair:
    mutex_unlock(&info->trava);

    if (resultado != UFS_OK)
        return ultrafs_errno(resultado);

    setattr_copy(idmap, inode, attr);
    mark_inode_dirty(inode);
    return 0;
}

const struct inode_operations ultrafs_file_inode_operations = {
    .setattr = ultrafs_setattr,
    .getattr = ultrafs_getattr,
};

const struct inode_operations ultrafs_symlink_inode_operations = {
    .get_link = simple_get_link,
    .getattr = ultrafs_getattr,
};
