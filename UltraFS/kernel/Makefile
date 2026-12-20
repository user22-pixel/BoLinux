# SPDX-License-Identifier: GPL-2.0
# UltraFS - driver do kernel + núcleo portável.

obj-$(CONFIG_ULTRAFS_FS) += ultrafs.o

ultrafs-y := ultrafs_super.o ultrafs_inode.o ultrafs_dir.o ultrafs_file.o \
             ultrafs_host.o \
             ufs_crc32c.o ufs_util.o ufs_volume.o ufs_bitmap.o ufs_journal.o \
             ufs_inode.o ufs_extent.o ufs_diretorio.o ufs_caminho.o ufs_arquivo.o

ccflags-y += -DULTRAFS_KERNEL
