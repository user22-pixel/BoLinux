# UltraFS - arquitetura do núcleo

O núcleo do UltraFS é uma biblioteca em C que **não depende do kernel**.
Ele conversa com o sistema operacional através de uma interface pequena
(`ultrafs_host`), implementada de duas formas:

- **espaço de usuário** (`ferramentas/comum.c`): pread/pwrite/fsync/malloc;
- **kernel** (`kernel/host.c`): buffer heads do dispositivo de bloco.

```
+----------------------------------------------------------+
|  ferramentas (mkfs, fsck, ultrafs, ultrafs-expandir)      |
+----------------------------------------------------------+
|  núcleo portável (src/ufs_*.c)                             |
|   volume · bitmap · journal · inode · extensões ·         |
|   diretórios · caminhos · conteúdo de arquivos            |
+----------------------------------------------------------+
|  ultrafs_host                                             |
|   ler_bloco · escrever_bloco · sincronizar ·               |
|   alocar · liberar · relatar · tamanho                     |
+---------------------------+------------------------------+
|  usuário: descritor       |  kernel: buffer heads        |
+---------------------------+------------------------------+
```

## Camadas

### Hospedeiro (`ultrafs_host`)

Tudo o que o núcleo precisa do sistema: ler/gravar um bloco de 4096 bytes,
sincronizar, alocar memória, relatar mensagens e informar o tamanho do meio.
Nenhuma função do núcleo chama `printf`, `open` ou `kmalloc` diretamente.

### Volume (`ufs_volume.c`)

Abre o superbloco, valida assinatura/formato/CRC/geometria, carrega o
bitmap e (opcionalmente) recupera o journal. Guarda também o cache da última
extensão consultada e a sugestão de bloco livre.

### Bitmap (`ufs_bitmap.c`)

Alocação first-fit com dica. Quando há transação aberta, cada mudança de bit
é refletida no bloco do bitmap dentro da transação - o bitmap nunca fica
meio gravado.

### Journal e transações (`ufs_journal.c`)

`ufs_transacao_iniciar` → alterações → `ufs_transacao_confirmar`. Enquanto
uma transação está aberta, `ufs_bloco_escrever` guarda os metadados nela em
vez de gravar direto; `ufs_bloco_ler` enxerga o estado mais novo. Ver
`journal.md`.

### Inodes (`ufs_inode.c`)

Leitura/gravação com validação de número e CRC, alocação linear com dica,
liberação (trunca extensões e devolve os blocos).

### Extensões (`ufs_extent.c`)

Mapeia bloco lógico → físico; acrescenta extensões estendendo a última
quando possível ou criando blocos de índice.

### Diretórios (`ufs_diretorio.c`)

Lista, procura, cria, remove e itera entradas; valida CRC e dono de cada
bloco.

### Caminhos e operações (`ufs_caminho.c`)

Resolve caminhos e executa criar/mkdir/remover/symlink/rename/chmod/chown,
cada uma em uma transação própria.

### Conteúdo (`ufs_arquivo.c`)

Leitura com suporte a buracos (arquivos esparsos), escrita em lotes de 64
blocos por transação no modo ordenado, e truncamento (com reconstrução das
extensões).

## Ferramentas

| Ferramenta | Papel |
|---|---|
| `mkfs.ultrafs` | formata um arquivo ou dispositivo |
| `ultrafs` | lista, lê, grava, copia árvores, permissões |
| `fsck.ultrafs` | verifica e repara |
| `ultrafs-expandir` | expande até o tamanho do dispositivo ou recorta |

## Kernel

O driver em `UltraFS/kernel` é integrado ao VFS: montagem, inodes,
dentries, diretórios, leitura/escrita e atributos. O núcleo é reaproveitado
integralmente com `ULTRAFS_KERNEL` definido. Detalhes em `kernel.md`.
