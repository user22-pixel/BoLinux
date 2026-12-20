/* UltraFS - driver do kernel: operações de diretório e espaço de nomes. */
#include "ultrafs_kernel.h"

static int ultrafs_nome_dentry(struct dentry *dentry, char *destino)
{
    if (dentry->d_name.len > ULTRAFS_NOME_MAX)
        return -ENAMETOOLONG;
    memcpy(destino, dentry->d_name.name, dentry->d_name.len);
    destino[dentry->d_name.len] = '\0';
    return 0;
}

static unsigned char ultrafs_dt(uint8_t tipo)
{
    switch (tipo) {
    case ULTRAFS_TIPO_ARQUIVO:   return DT_REG;
    case ULTRAFS_TIPO_DIRETORIO: return DT_DIR;
    case ULTRAFS_TIPO_SYMLINK:   return DT_LNK;
    case ULTRAFS_TIPO_CARACTERE: return DT_CHR;
    case ULTRAFS_TIPO_BLOCO:     return DT_BLK;
    case ULTRAFS_TIPO_FIFO:      return DT_FIFO;
    case ULTRAFS_TIPO_SOCKET:    return DT_SOCK;
    default:                    return DT_UNKNOWN;
    }
}

/* -------------------------------------------------------------------------
 * Leitura de diretório
 * ------------------------------------------------------------------------- */
struct ultrafs_contexto_leitura {
    struct dir_context *contexto;
    uint64_t indice; /* posição da entrada na varredura atual */
};

static int ultrafs_emitir(void *contexto, const char *nome, uint64_t ino,
                           uint8_t tipo)
{
    struct ultrafs_contexto_leitura *c = contexto;
    uint64_t atual = c->indice++;

    /* A varredura recomeça do início a cada chamada: pula o que o VFS já
     * recebeu (ctx->pos é a entrada seguinte a entregar). */
    if (atual < (uint64_t)c->contexto->pos)
        return UFS_OK;

    if (!dir_emit(c->contexto, nome, strlen(nome), ino, ultrafs_dt(tipo)))
        return 1; /* buffer cheio: pede para parar */

    c->contexto->pos = atual + 1;
    return UFS_OK;
}

static int ultrafs_readdir(struct file *arquivo, struct dir_context *contexto)
{
    struct inode *inode = file_inode(arquivo);
    struct ultrafs_sb_info *info = ufs_sb(inode->i_sb);
    struct ultrafs_contexto_leitura c = { .contexto = contexto };
    int resultado;

    mutex_lock(&info->trava);
    resultado = ufs_diretorio_iterar(&info->volume, inode->i_ino,
                                      ultrafs_emitir, &c);
    mutex_unlock(&info->trava);

    return ultrafs_errno(resultado);
}

const struct file_operations ultrafs_dir_operations = {
    .llseek         = generic_file_llseek,
    .iterate_shared = ultrafs_readdir,
};

/* -------------------------------------------------------------------------
 * Procura
 * ------------------------------------------------------------------------- */
static struct dentry *ultrafs_lookup(struct inode *dir, struct dentry *dentry,
                                     unsigned int flags)
{
    struct ultrafs_sb_info *info = ufs_sb(dir->i_sb);
    struct inode *inode = NULL;
    uint64_t ino;
    char nome[ULTRAFS_NOME_MAX + 1];
    int erro;

    (void)flags;
    erro = ultrafs_nome_dentry(dentry, nome);
    if (erro)
        return ERR_PTR(erro);

    mutex_lock(&info->trava);
    erro = ufs_diretorio_procurar(&info->volume, dir->i_ino, nome, &ino, NULL);
    mutex_unlock(&info->trava);

    if (erro == UFS_OK) {
        inode = ultrafs_iget(dir->i_sb, ino);
        if (IS_ERR(inode))
            return ERR_CAST(inode);
    } else if (erro != UFS_ERRO_NAO_ACHADO) {
        return ERR_PTR(ultrafs_errno(erro));
    }

    return d_splice_alias(inode, dentry);
}

/* -------------------------------------------------------------------------
 * Criação e remoção
 * ------------------------------------------------------------------------- */
static int ultrafs_create(struct mnt_idmap *idmap, struct inode *dir,
                           struct dentry *dentry, umode_t modo)
{
    struct ultrafs_sb_info *info = ufs_sb(dir->i_sb);
    struct inode *inode;
    uint64_t ino = 0;
    char nome[ULTRAFS_NOME_MAX + 1];
    int erro;

    erro = ultrafs_nome_dentry(dentry, nome);
    if (erro)
        return erro;

    mutex_lock(&info->trava);
    erro = ufs_criar_em(&info->volume, dir->i_ino, nome,
                         (uint32_t)modo, &ino);
    mutex_unlock(&info->trava);
    if (erro != UFS_OK)
        return ultrafs_errno(erro);

    inode = ultrafs_iget(dir->i_sb, ino);
    if (IS_ERR(inode))
        return PTR_ERR(inode);

    d_instantiate(dentry, inode);
    ultrafs_atualizar_inode(dir);
    return 0;
}

static struct dentry *ultrafs_mkdir(struct mnt_idmap *idmap,
                                     struct inode *dir,
                                     struct dentry *dentry, umode_t modo)
{
    struct ultrafs_sb_info *info = ufs_sb(dir->i_sb);
    struct inode *inode;
    uint64_t ino = 0;
    char nome[ULTRAFS_NOME_MAX + 1];
    int erro;

    erro = ultrafs_nome_dentry(dentry, nome);
    if (erro)
        return ERR_PTR(erro);

    mutex_lock(&info->trava);
    erro = ufs_mkdir_em(&info->volume, dir->i_ino, nome,
                         (uint32_t)modo, &ino);
    mutex_unlock(&info->trava);
    if (erro != UFS_OK)
        return ERR_PTR(ultrafs_errno(erro));

    inode = ultrafs_iget(dir->i_sb, ino);
    if (IS_ERR(inode))
        return ERR_CAST(inode);

    d_instantiate(dentry, inode);
    ultrafs_atualizar_inode(dir);
    return NULL;
}

static int ultrafs_unlink(struct inode *dir, struct dentry *dentry)
{
    struct inode *inode = d_inode(dentry);
    struct ultrafs_sb_info *info = ufs_sb(dir->i_sb);
    char nome[ULTRAFS_NOME_MAX + 1];
    int erro;

    erro = ultrafs_nome_dentry(dentry, nome);
    if (erro)
        return erro;

    mutex_lock(&info->trava);
    erro = ufs_remover_em(&info->volume, dir->i_ino, nome);
    mutex_unlock(&info->trava);
    if (erro != UFS_OK)
        return ultrafs_errno(erro);

    inode_set_ctime_current(inode);
    if (inode->i_nlink > 1)
        drop_nlink(inode);
    else
        clear_nlink(inode);
    mark_inode_dirty(inode);
    ultrafs_atualizar_inode(dir);
    return 0;
}

static int ultrafs_rmdir(struct inode *dir, struct dentry *dentry)
{
    struct inode *inode = d_inode(dentry);
    struct ultrafs_sb_info *info = ufs_sb(dir->i_sb);
    char nome[ULTRAFS_NOME_MAX + 1];
    int erro;

    erro = ultrafs_nome_dentry(dentry, nome);
    if (erro)
        return erro;

    mutex_lock(&info->trava);
    erro = ufs_remover_dir_em(&info->volume, dir->i_ino, nome);
    mutex_unlock(&info->trava);
    if (erro != UFS_OK)
        return ultrafs_errno(erro);

    clear_nlink(inode);
    inode_set_ctime_current(inode);
    mark_inode_dirty(inode);
    ultrafs_atualizar_inode(dir);
    return 0;
}

static int ultrafs_symlink(struct mnt_idmap *idmap, struct inode *dir,
                            struct dentry *dentry, const char *alvo)
{
    struct ultrafs_sb_info *info = ufs_sb(dir->i_sb);
    struct inode *inode;
    uint64_t ino = 0;
    char nome[ULTRAFS_NOME_MAX + 1];
    int erro;

    erro = ultrafs_nome_dentry(dentry, nome);
    if (erro)
        return erro;

    mutex_lock(&info->trava);
    erro = ufs_symlink_em(&info->volume, dir->i_ino, nome, alvo, &ino);
    mutex_unlock(&info->trava);
    if (erro != UFS_OK)
        return ultrafs_errno(erro);

    inode = ultrafs_iget(dir->i_sb, ino);
    if (IS_ERR(inode))
        return PTR_ERR(inode);

    d_instantiate(dentry, inode);
    ultrafs_atualizar_inode(dir);
    return 0;
}

static int ultrafs_mknod(struct mnt_idmap *idmap, struct inode *dir,
                          struct dentry *dentry, umode_t modo, dev_t rdev)
{
    struct ultrafs_sb_info *info = ufs_sb(dir->i_sb);
    struct inode *inode;
    uint64_t ino = 0;
    char nome[ULTRAFS_NOME_MAX + 1];
    uint32_t tipo = (uint32_t)modo & UFS_S_IFMT;
    int erro;

    /* O formato guarda apenas tipos conhecidos. */
    switch (tipo) {
    case S_IFREG:
    case S_IFIFO:
    case S_IFSOCK:
    case S_IFCHR:
    case S_IFBLK:
        break;
    default:
        return -EINVAL;
    }

    erro = ultrafs_nome_dentry(dentry, nome);
    if (erro)
        return erro;

    mutex_lock(&info->trava);
    erro = ufs_mknod_em(&info->volume, dir->i_ino, nome, (uint32_t)modo,
                         (uint32_t)rdev, &ino);
    mutex_unlock(&info->trava);
    if (erro != UFS_OK)
        return ultrafs_errno(erro);

    inode = ultrafs_iget(dir->i_sb, ino);
    if (IS_ERR(inode))
        return PTR_ERR(inode);

    d_instantiate(dentry, inode);
    ultrafs_atualizar_inode(dir);
    return 0;
}

static int ultrafs_rename(struct mnt_idmap *idmap, struct inode *old_dir,
                           struct dentry *old_dentry, struct inode *new_dir,
                           struct dentry *new_dentry, unsigned int flags)
{
    struct ultrafs_sb_info *info = ufs_sb(old_dir->i_sb);
    char nome_antigo[ULTRAFS_NOME_MAX + 1];
    char nome_novo[ULTRAFS_NOME_MAX + 1];
    struct inode *inode = d_inode(old_dentry);
    int erro;

    if (flags & ~RENAME_NOREPLACE)
        return -EINVAL;

    erro = ultrafs_nome_dentry(old_dentry, nome_antigo);
    if (erro)
        return erro;
    erro = ultrafs_nome_dentry(new_dentry, nome_novo);
    if (erro)
        return erro;

    mutex_lock(&info->trava);
    erro = ufs_renomear_em(&info->volume, old_dir->i_ino, nome_antigo,
                            new_dir->i_ino, nome_novo);
    mutex_unlock(&info->trava);
    if (erro != UFS_OK)
        return ultrafs_errno(erro);

    d_move(old_dentry, new_dentry);
    ultrafs_atualizar_inode(old_dir);
    if (old_dir != new_dir)
        ultrafs_atualizar_inode(new_dir);
    if (inode)
        inode_set_ctime_current(inode);
    return 0;
}

const struct inode_operations ultrafs_dir_inode_operations = {
    .lookup  = ultrafs_lookup,
    .create  = ultrafs_create,
    .mkdir   = ultrafs_mkdir,
    .unlink  = ultrafs_unlink,
    .rmdir   = ultrafs_rmdir,
    .symlink = ultrafs_symlink,
    .mknod   = ultrafs_mknod,
    .rename  = ultrafs_rename,
    .setattr = ultrafs_setattr,
    .getattr = ultrafs_getattr,
};
