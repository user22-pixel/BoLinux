# UltraFS

Sistema de arquivos próprio do BoLinux - projetado e implementado do zero,
sem usar EXT4, FAT32, NTFS, SquashFS ou qualquer outro formato existente
como base.

## Características

- Blocos de **4096 bytes**, tudo em **Little-endian**.
- Assinatura de identificação **ULTRAFS** no superbloco (com cópia de
  segurança).
- **CRC32C** (Castagnoli) em todos os blocos de metadados.
- Inodes, diretórios, permissões POSIX e alocação dinâmica por
  **extensões** (com blocos de índice encadeados).
- **Journal próprio** (write-ahead log) com recuperação após queda de
  energia.
- Sem compressão de dados.
- Volume **expansível** para ocupar todo o espaço do dispositivo.

## Estrutura do projeto

```
UltraFS/
├── include/       ultrafs.h (formato em disco) e ultrafs_nucleo.h (API)
├── src/           núcleo portável (ufs_*.c)
├── ferramentas/   mkfs, fsck, ultrafs e ultrafs-expandir
├── kernel/        cola do VFS (driver) + Kconfig/Makefile
├── scripts/       integração com o kernel do BoLinux
├── testes/        testes unitários e de ponta a ponta
└── docs/          formato, arquitetura, journal, ferramentas, kernel
```

## Compilar e testar

```bash
make            # compila o núcleo e as ferramentas em bin/
make testes     # roda os testes (CRC, núcleo, journal e CLI)
```

## Uso rápido

```bash
truncate -s 32M disco.ufs
./bin/mkfs.ultrafs -L BOLINUX disco.ufs
./bin/ultrafs mkdir -p disco.ufs /ola/mundo
echo "olá" > mensagem.txt
./bin/ultrafs gravar disco.ufs mensagem.txt /ola/mundo/mensagem.txt
./bin/ultrafs cat disco.ufs /ola/mundo/mensagem.txt
./bin/fsck.ultrafs disco.ufs
./bin/ultrafs-expandir disco.ufs    # usa todo o espaço do arquivo
```

Na compilação do BoLinux, `compilar.sh` cria a raiz do sistema com o
UltraFS, recorta a imagem para o tamanho exato e o instalador a expande
quando o sistema é gravado em um disco físico.

## Documentação

- `docs/formato.md` - formato em disco (superbloco, inodes, extensões,
  diretórios, bitmap).
- `docs/arquitetura.md` - camadas do núcleo portável.
- `docs/journal.md` - journal e recuperação.
- `docs/ferramentas.md` - uso das ferramentas.
- `docs/kernel.md` - driver do kernel.

## Licença

GPL-2.0-only, a mesma do BoLinux.
