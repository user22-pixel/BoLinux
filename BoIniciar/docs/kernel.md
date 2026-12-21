# BoIniciar - transferência ao kernel

## Kernel necessário

O BoIniciar inicia o kernel como **imagem EFI**: o `bzImage` do Linux x86-64
traz o *EFI stub* quando o kernel é configurado com `CONFIG_EFI=y` e
`CONFIG_EFI_STUB=y` (já habilitados em `kernel/bolinux.fragmento`). Sem o
stub, o bzImage não é um aplicativo EFI e não pode ser iniciado desta forma.

## Sequência

`src/carregador.c`:

1. lê o arquivo indicado por `kernel = ...` do UltraFS para a memória
   (alocada nos serviços de boot);
2. obtém o `EFI_LOADED_IMAGE_PROTOCOL` da própria imagem do BoIniciar;
3. chama `LoadImage(FALSE, imagem_pai, NULL, buffer, tamanho, &kernel)`;
4. obtém o `EFI_LOADED_IMAGE_PROTOCOL` do kernel e grava a linha de
   comando em `LoadOptions` (texto ASCII) e seu tamanho em
   `LoadOptionsSize`;
5. chama `StartImage(kernel, ...)`.

O `StartImage` do stub EFI configura a memória, chama `ExitBootServices` e
segue o boot do kernel. O BoIniciar só recupera o controle se o kernel
falhar ou terminar; nesse caso a mensagem de saída é impressa na serial.

## Linha de comando

Vem do campo `linha` da entrada escolhida. A configuração padrão do BoLinux:

```
console=tty0 console=ttyS0,115200 quiet loglevel=3 root=/dev/sda rootfstype=ultrafs
ro rootwait=15 ip=dhcp init=/iniciar
```

No sistema instalado, `/inicio/boiniciar.conf` é ajustado pelo `boinstall`
para `root=/dev/sdX2` (a segunda partição; a primeira é a ESP) e `rw`
(raiz gravável). Em tempo de execução, o BoIniciar troca o `root=` por
`root=PARTUUID=<partição onde achou o UltraFS>`, então o nome do disco não
importa.

## Sem initramfs

O BoLinux monta o UltraFS diretamente como raiz (`CONFIG_BLK_DEV_INITRD=n`).
Nenhuma imagem initrd é carregada: o kernel encontra a raiz pelo
`PARTUUID` (ou pelo nome do dispositivo, no modo ao vivo) e pelo tipo de
sistema de arquivos.
