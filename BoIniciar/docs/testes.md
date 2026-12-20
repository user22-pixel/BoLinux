# BoIniciar - testes

## Testes de host

Rodam no Linux do desenvolvedor, sem firmware:

```bash
make testes
```

- `testes/teste_leitor.c` - monta um UltraFS criado pelas ferramentas do
  projeto através de um `EFI_BLOCK_IO_PROTOCOL` falso (apoiado em arquivo),
  lê arquivos, testa deslocamento inicial, blocos lógicos de 512 e 4096
  bytes e recusa de assinatura inválida.
- `testes/teste_configuracao.c` - analisa o arquivo de configuração do
  menu: chaves globais, seções de entrada, valores booleanos e padrões.

## Teste de integração

`testes/integracao.sh` inicializa o BoLinux no QEMU com firmware UEFI
(OVMF):

```bash
sudo ./compilar.sh      # gera BoLinux.img e BoIniciar.efi
BoIniciar/testes/integracao.sh
```

O script:

1. inicia o QEMU com OVMF e entrega o `BoIniciar.efi` ao firmware pelo
   mecanismo `-kernel` (fw_cfg) - nenhuma partição FAT é usada;
2. anexa `BoLinux.img` (disco UEFI: ESP + UltraFS) como disco;
3. captura a saída serial em arquivo;
4. verifica a presença das mensagens esperadas do bootloader, do menu e do
   kernel;
5. encerra o QEMU.

Requisitos: `qemu-system-x86` e `ovmf`.

## Teste da instalação

`testes/instalacao.py` valida o ciclo completo em discos temporários (o
`disco-instalacao.img` do projeto não é tocado):

1. inicia o BoLinux ao vivo, espera o shell e executa
   `boinstall --automatico /dev/sdb` em um disco descartável;
2. confere o UltraFS instalado com o `fsck` e a configuração ajustada
   (`root=/dev/sdX2`, `rw`; no boot o BoIniciar usa `root=PARTUUID=`);
3. inicia o sistema instalado a partir do disco e espera o shell.

```bash
python3 BoIniciar/testes/instalacao.py
```
