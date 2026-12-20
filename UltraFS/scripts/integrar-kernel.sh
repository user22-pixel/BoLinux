#!/usr/bin/env bash
# UltraFS - integra o driver na árvore do kernel do BoLinux.
#
# Uso: scripts/integrar-kernel.sh [diretório do kernel]
#
# Copia os cabeçalhos, o núcleo portável e a cola do VFS para
# <kernel>/fs/ultrafs/ e registra o diretório em fs/Kconfig e fs/Makefile
# (de forma idempotente). O kernel padrão é ../linux-7.3.9.
set -euo pipefail

AQUI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
KERNEL="${1:-$AQUI/../linux-7.3.9}"
DESTINO="$KERNEL/fs/ultrafs"

if [[ ! -d "$KERNEL" ]]; then
    echo "integrar-kernel: árvore do kernel não encontrada: $KERNEL" >&2
    exit 1
fi

mkdir -p "$DESTINO"

# Cabeçalhos compartilhados.
cp "$AQUI/include/ultrafs.h" "$AQUI/include/ultrafs_nucleo.h" "$DESTINO/"

# Cola do kernel.
cp "$AQUI/kernel/ultrafs_kernel.h" \
   "$AQUI/kernel/host.c" \
   "$AQUI/kernel/super.c" \
   "$AQUI/kernel/inode.c" \
   "$AQUI/kernel/dir.c" \
   "$AQUI/kernel/file.c" "$DESTINO/"
mv "$DESTINO/host.c" "$DESTINO/ultrafs_host.c"
mv "$DESTINO/super.c" "$DESTINO/ultrafs_super.c"
mv "$DESTINO/inode.c" "$DESTINO/ultrafs_inode.c"
mv "$DESTINO/dir.c" "$DESTINO/ultrafs_dir.c"
mv "$DESTINO/file.c" "$DESTINO/ultrafs_file.c"

# Núcleo portável (sem as ferramentas exclusivas do espaço de usuário).
for fonte in ufs_crc32c ufs_util ufs_volume ufs_bitmap ufs_journal ufs_inode \
             ufs_extent ufs_diretorio ufs_caminho ufs_arquivo; do
    cp "$AQUI/src/$fonte.c" "$DESTINO/"
done

cp "$AQUI/kernel/Kconfig" "$AQUI/kernel/Makefile" "$DESTINO/"

# Registro na árvore (idempotente).
if ! grep -q 'fs/ultrafs/Kconfig' "$KERNEL/fs/Kconfig"; then
    printf '\nsource "fs/ultrafs/Kconfig"\n' >> "$KERNEL/fs/Kconfig"
fi
if ! grep -q 'ultrafs/' "$KERNEL/fs/Makefile"; then
    printf 'obj-$(CONFIG_ULTRAFS_FS) += ultrafs/\n' >> "$KERNEL/fs/Makefile"
fi

echo "integrar-kernel: driver integrado em $DESTINO"
