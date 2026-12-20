# BoIniciar - leitura do UltraFS

O bootloader não tem sistema de arquivos próprio para o disco: ele usa o
UltraFS, o mesmo do BoLinux. O núcleo portável (`UltraFS/src/ufs_*.c`) é
compilado dentro do `BoIniciar.efi` e conversa com o disco pelo
"hospedeiro" (`ultrafs_host`) implementado em `src/ufs_leitor.c` sobre o
`EFI_BLOCK_IO_PROTOCOL`.

## Localização do volume

`src/dispositivo.c` percorre todos os handles que expõem
`EFI_BLOCK_IO_PROTOCOL` (discos inteiros e partições) e, para cada um:

1. monta o UltraFS no início do dispositivo (deslocamento 0);
2. verifica se o volume contém a estrutura de inicialização
   (`/inicio/boiniciar.conf`, `/inicio/vmlinuz` ou `/iniciar`);
3. se não contiver, desmonta e tenta o próximo.

Como compatibilidade, discos com o layout antigo (16 MiB de área FAT antes
do UltraFS) também são reconhecidos pelo deslocamento alternativo. O FAT em
si nunca é interpretado.

## Somente leitura

- `ufs_volume_abrir` é chamado sem recuperação de journal;
- `volume.somente_leitura` é forçado a 1 depois da montagem;
- o hospedeiro recusa qualquer escrita (`UFS_ERRO_NAO_SUPORTADO`).

O bitmap de alocação é lido em memória, como em qualquer montagem do
UltraFS, e liberado ao desmontar.

## Alinhamento de I/O

A implementação UEFI lê sempre para um buffer intermediário alinhado da
pilha e copia para o destino. Isso respeita o requisito de alinhamento
(`IoAlign`) do protocolo de bloco, independentemente do alinhamento das
estruturas do UltraFS.

## Blocos lógicos

O protocolo de bloco pode usar 512, 1024, 2048, 4096... bytes por bloco
lógico. O hospedeiro divide cada bloco UltraFS (4096 bytes) em leituras do
tamanho do bloco do dispositivo, tratando deslocamentos e o fim do
dispositivo (preenchimento com zeros).
