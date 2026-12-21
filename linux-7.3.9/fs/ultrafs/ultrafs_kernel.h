/* UltraFS - driver do kernel: declarações internas.
 *
 * O núcleo do UltraFS (UltraFS/src) é portável e compilado dentro do kernel
 * com ULTRAFS_KERNEL definido. Este driver é apenas a cola com o VFS: traduz
 * inodes/dentries/arquivos do Linux para as operações do núcleo.
 */
#ifndef ULTRAFS_KERNEL_H
#define ULTRAFS_KERNEL_H

#include <linux/fs.h>
#include <linux/buffer_head.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/statfs.h>

#include "ultrafs.h"
#include "ultrafs_nucleo.h"

/* Número mágico do UltraFS visto pelo VFS/statfs ("UFRS"). */
#define ULTRAFS_SUPER_MAGIC 0x55465253u

/* Estado do sistema de arquivos montado. */
struct ultrafs_sb_info {
    struct super_block *sb;
    ultrafs_volume volume;
    struct mutex trava;   /* serializa todas as operações do núcleo */
    uint64_t ino_raiz;
    uint64_t deslocamento; /* bloco inicial do UltraFS dentro do dispositivo */
};

static inline struct ultrafs_sb_info *ufs_sb(struct super_block *sb)
{
    return sb->s_fs_info;
}

/* Preenche ultrafs_host com a implementação sobre buffer heads. */
void ultrafs_preparar_host(struct ultrafs_sb_info *info, ultrafs_host *host);

/* Liga as operações de página do VFS ao inode. */
void ultrafs_configurar_aops(struct inode *inode);

/* Traduz códigos do núcleo para errno do kernel. */
static inline int ultrafs_errno(int erro)
{
    switch (erro) {
    case UFS_OK:                 return 0;
    case UFS_ERRO_NOMEM:         return -ENOMEM;
    case UFS_ERRO_CHEIO:         return -ENOSPC;
    case UFS_ERRO_EXISTE:        return -EEXIST;
    case UFS_ERRO_NAO_ACHADO:    return -ENOENT;
    case UFS_ERRO_NAO_VAZIO:     return -ENOTEMPTY;
    case UFS_ERRO_INVALIDO:      return -EINVAL;
    case UFS_ERRO_NAO_SUPORTADO: return -EOPNOTSUPP;
    default:                    return -EIO;
    }
}

/* inode.c */
struct inode *ultrafs_iget(struct super_block *sb, uint64_t ino);
int  ultrafs_atualizar_inode(struct inode *inode);
int  ultrafs_getattr(struct mnt_idmap *idmap, const struct path *caminho,
                     struct kstat *stat, u32 mascara, unsigned int flags);
int  ultrafs_setattr(struct mnt_idmap *idmap, struct dentry *dentry,
                     struct iattr *attr);

extern const struct inode_operations ultrafs_dir_inode_operations;
extern const struct inode_operations ultrafs_file_inode_operations;
extern const struct inode_operations ultrafs_symlink_inode_operations;
extern const struct file_operations ultrafs_dir_operations;
extern const struct file_operations ultrafs_file_operations;

#endif /* ULTRAFS_KERNEL_H */
