# UltraFS - formato em disco

Sistema de arquivos próprio do BoLinux. Não usa EXT4, FAT, NTFS, SquashFS
nem qualquer outro formato como base: a estrutura foi projetada do zero.

## Princípios

- **Bloco básico de 4096 bytes.** Todo o volume é medido em blocos.
- **Little-endian.** Todos os números inteiros multi-byte são gravados nessa
  ordem (a máquina x86-64 já é Little-endian; em outras arquiteturas o núcleo
  faz a conversão).
- **CRC32C (Castagnoli)** em todo bloco de metadados: superbloco, inode,
  bloco de diretório, bloco de índice e blocos do journal.
- **Sem compressão de dados.**
- **Journal próprio** (write-ahead log) para integridade e recuperação.
- **Extensões** para alocação dinâmica de blocos.

## Identificação

O primeiro campo do superbloco é a assinatura de 8 bytes:

```
55 4C 54 52 41 46 53 00   "ULTRAFS\0"
```

## Layout do volume

```
+----------------------------+ bloco 0     superbloco principal
+----------------------------+ bloco 1     cópia do superbloco
+----------------------------+ bloco 2     início do journal (J blocos)
+----------------------------+ ...         tabela de inodes (I blocos)
+----------------------------+ ...         bitmap de alocação (B blocos)
+----------------------------+ ...         blocos de dados
+----------------------------+
```

As regiões são listadas no superbloco, então o layout pode evoluir sem
quebrar volumes antigos (a versão do formato fica em `formato`).

## Superbloco (4096 bytes)

| Campo | Tipo | Descrição |
|---|---|---|
| `assinatura[8]` | bytes | `"ULTRAFS\0"` |
| `formato` | u32 | versão do formato (1) |
| `compat` / `incompat` / `somente_leitura` | u32 | recursos |
| `uuid[16]` | bytes | identidade do volume |
| `blocos_total` | u64 | blocos do dispositivo |
| `blocos_livres` | u64 | blocos livres (dica; o fsck recalcula) |
| `bloco_bitmap`, `blocos_bitmap` | u64 | região do bitmap |
| `bloco_journal`, `blocos_journal` | u64 | região do journal |
| `bloco_tabela_inodes`, `blocos_tabela_inodes` | u64 | tabela de inodes |
| `total_inodes` | u64 | capacidade de inodes |
| `ino_raiz` | u64 | inode do diretório raiz (1) |
| `proximo_ino` | u64 | dica de alocação |
| `geracao` | u64 | geração do volume |
| `montagens` | u64 | contador de montagens |
| `seq_journal` | u64 | última transação aplicada (checkpoint) |
| `journal_inicio`, `journal_fim` | u64 | rotação do journal |
| `bloco_dados` | u64 | primeiro bloco de dados |
| `rotulo[64]` | texto | nome do volume |
| `data_criacao`, `ultima_montagem` | u64 | segundos desde 1970 |
| `crc` | u32 | CRC32C do bloco com este campo zerado |

O bloco 1 guarda uma cópia idêntica; se o principal estiver corrompido, a
cópia pode ser usada na recuperação.

## Inodes (256 bytes, 16 por bloco)

O inode N (1-based) fica no bloco `tabela + (N-1)/16`, na posição
`(N-1)%16`. A raiz é o inode 1. Campos:

- `numero` (u64) - o próprio número (verificação);
- `modo` (u32) - tipo POSIX + permissões; `modo == 0` significa inode livre;
- `ligacoes` (u32), `uid`, `gid` (u32);
- `tamanho` (u64), `blocos_usados` (u64);
- `atime`, `mtime`, `ctime` (u64, segundos);
- `flags`, `rdev` (u32);
- `bloco_indice` (u64), `n_indices` (u32), `n_extents` (u32);
- `crc` (u32);
- `direto[4]` - quatro extensões diretas (16 bytes cada);
- reserva (usada também para guardar o alvo de symlinks curtos).

Cada inode tem CRC próprio, então um inode corrompido não derruba o bloco
inteiro - apenas ele é detectado.

## Extensões

Uma extensão é uma sequência contígua de blocos:

```
inicio  u64   primeiro bloco físico
blocos  u32   quantidade
logico  u32   primeiro bloco lógico do arquivo
```

Os quatro primeiros descritores ficam no inode. Quando o arquivo se
fragmenta além disso, blocos de índice ("UEXI") encadeados guardam mais 254
extensões cada. A consulta é linear com cache da última extensão, o que
mantém a leitura sequencial barata.

## Diretórios

O conteúdo de um diretório é um arquivo formado por blocos "UDIR":

| Campo | Tipo | Descrição |
|---|---|---|
| `assinatura[4]` | bytes | `"UDIR"` |
| `crc` | u32 | CRC32C do bloco |
| `ino` | u64 | inode dono |
| `usado` | u16 | bytes usados |
| `n_entradas` | u16 | entradas vivas |
| `entradas[]` | - | registros variáveis |

Cada entrada:

```
ino          u64   inode apontado (0 = buraco reaproveitável)
tam_registro u16   tamanho total do registro (múltiplo de 8)
tipo         u8    tipo do alvo
tam_nome     u8
nome[]       bytes
```

Um diretório sempre tem `"."` (ele mesmo) e `".."` (o pai). Entradas
apagadas viram buracos reaproveitados.

## Alocação

O bitmap tem 1 bit por bloco (1 = usado, 0 = livre). Ele fica em uma região
contígua logo depois da tabela de inodes e pode ser **relocado** quando o
volume cresce: a expansão reserva uma região nova, reescreve o bitmap e
libera a antiga.

## Integridade

- Superbloco: CRC32C no próprio bloco.
- Inode: CRC32C sobre os 256 bytes.
- Bloco de diretório e bloco de índice: CRC32C no cabeçalho.
- Journal: CRC32C no cabeçalho da transação e no bloco de confirmação.

O `fsck.ultrafs` verifica todos esses pontos, além de sobreposição de blocos,
entradas de diretório inválidas e divergências do bitmap.
