# UltraFS - driver do kernel

O driver fica em `UltraFS/kernel` e é integrado à árvore do kernel do
BoLinux (`linux-7.3.9`) pelo script `scripts/integrar-kernel.sh`.

## Integração

```bash
make kernel          # dentro de UltraFS/ (roda o script)
# ou
scripts/integrar-kernel.sh [caminho-do-kernel]
```

O script:

1. copia os cabeçalhos compartilhados (`ultrafs.h`, `ultrafs_nucleo.h`);
2. copia a cola do VFS e o núcleo portável para `<kernel>/fs/ultrafs/`;
3. registra `source "fs/ultrafs/Kconfig"` em `fs/Kconfig` e
   `obj-$(CONFIG_ULTRAFS_FS) += ultrafs/` em `fs/Makefile` (idempotente).

O kernel é configurado com `CONFIG_ULTRAFS_FS=y` pelo fragmento
`kernel/bolinux.fragmento`. Nenhum sistema de arquivos convencional é
necessário no BoLinux: o bootloader BoIniciar também lê o UltraFS
diretamente.

## Montagem

```
mount -t ultrafs -o offset=<bytes> /dev/sda2 /mnt
```

`offset` (múltiplo de 4096) indica onde o volume começa dentro do
dispositivo, quando o UltraFS não está no início dele.

O kernel monta a raiz pela linha de comando definida no
`/inicio/boiniciar.conf`:

```
root=/dev/sda rootfstype=ultrafs ro ...
```

No sistema instalado o `boinstall` troca para `root=/dev/sdX2` e `rw`; no
boot, o BoIniciar troca o `root=` pelo `PARTUUID` da partição encontrada.

## O que o driver implementa no VFS

- montagem/desmontagem (`get_tree_bdev`, `kill_block_super`);
- superbloco: `statfs`, `sync_fs`, `put_super`, `evict_inode`,
  `write_inode`, `sync_inode_metadata`;
- inodes: leitura (`iget_locked`), atributos (`getattr`/`setattr`,
  truncamento, permissões);
- diretórios: `lookup`, `iterate_shared`, `create`, `mkdir`, `unlink`,
  `rmdir`, `symlink`, `mknod`, `rename`;
- arquivos: `read_iter`, `write_iter`, `llseek`, `fsync`, `open`.

Toda a lógica de formato, extensões, bitmap e journal vem do núcleo
portável - o driver só traduz chamadas.

## Limitações conhecidas (v1)

- Sem `mmap` de arquivos (o conteúdo é lido/escrito por `read_iter`/
  `write_iter`, sem página do VFS).
- Uma trava global por volume serializa as operações do núcleo.
- Sem ACLs, xattrs, criptografia ou casos especiais de compressão.
- `rename` não sobrescreve destino existente (`RENAME_NOREPLACE`).
- Alguns caminhos do núcleo usam um buffer de bloco de 4 KiB na pilha; o
  kernel avisa sobre isso na compilação (`-Wframe-larger-than`). A pilha do
  kernel (16 KiB) comporta o uso atual, verificado em execução no QEMU.

## Recuperação

Ao montar em leitura e escrita, o journal é reproduzido automaticamente
(`ufs_volume_abrir` com recuperação). Montagens somente leitura não gravam
nada; se houver transação pendente, use `fsck.ultrafs --reproduzir-journal`
com o volume desmontado.
