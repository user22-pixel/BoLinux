# BoLinux

**BoLinux v0.2 Build 0.19.2026** - distribuição Linux independente,
mínima e modular, com terminal interativo, feita para rodar no QEMU.

O BoLinux usa o kernel Linux presente em `linux-7.3.9/`, compilado com uma
configuração mínima própria, e um sistema raiz construído do zero:
processo `iniciar` (PID 1) e o shell `bolsh`, com 9 comandos internos
em português. O `bolsh` roda em espaço de usuário, totalmente separado do
kernel: o init o inicia por `execve` e toda comunicação acontece por
chamadas de sistema. As bibliotecas do sistema ficam em `/bib` na imagem,
com a extensão própria `.bib` (`libbo.bib`), carregadas em tempo de
execução pelo carregador `carregador.bib`.

## Início rápido

```bash
# 1. Compilar tudo, gerar BoLinux.img (QEMU ou pendrive UEFI) e
#    atualizar o pacote .bop + índice do repositório
./compilar.sh

# 2. Inicializar no QEMU
./rodar.sh --janela   # abre a janela gráfica
# ou: ./rodar.sh      # console serial no terminal
```

Para sair do QEMU: `Ctrl+A` e depois `X`. Para desligar o BoLinux
corretamente, digite `desligar` no terminal.

A mesma imagem serve para pendrive ou hardware real (UEFI): ela já é um
disco GPT com ESP FAT mínima (`/EFI/BOOT/BOOTX64.EFI`) + UltraFS.

```bash
# troque /dev/sdX pelo pendrive certo (todo o conteúdo será apagado)
sudo dd if=BoLinux.img of=/dev/sdX bs=4M conv=fsync status=progress
```

## Requisitos

- Linux x86_64
- `gcc`, `make`, `binutils`
- `qemu-system-x86` e `ovmf` para executar

Instalação em Debian/Ubuntu:

```bash
sudo apt-get install -y build-essential flex bison bc perl python3 \
    libelf-dev qemu-system-x86 qemu-utils ovmf
```

## O que o sistema tem

- Inicialização por **UEFI** (firmware OVMF no QEMU), sem BIOS legado
- **Testado em hardware real**: notebook Samsung 750XGK (Intel Raptor
  Lake-P, disco NVMe), iniciado por pendrive UEFI - boot, menu, kernel e
  shell no console de vídeo funcionando
- **BoIniciar** (`BoIniciar/`): bootloader próprio do BoLinux, com o menu
  clássico do SYSLINUX recriado (caixa azul, título e seleção - na tela só
  aparece o menu; erros são a única exceção),
  escrito do zero em C sobre UEFI - sem SYSLINUX e sem outro bootloader
- Sistema de arquivos próprio **UltraFS** (em `UltraFS/`): formato
  binário original com assinatura `ULTRAFS`, journal próprio, CRC32C,
  extensões e expansão de volume - a raiz do BoLinux fica nele e o
  BoIniciar lê o kernel diretamente dele (a ESP FAT só carrega o `.efi`,
  não o sistema)
- Modo ao vivo (`BoLinux.img`): o sistema roda inteiro na memória RAM -
  a imagem nunca é gravada e as alterações somem ao reiniciar; no sistema
  instalado no disco as alterações são salvas
- Instalador que grava no disco o sistema padrão da imagem (sem as
  alterações feitas na RAM)
- Rede TCP/IP no kernel, com endereço configurado no boot por DHCP
  (`ip=dhcp`) - preparação para acessar repositórios pela internet
- Suporte do sistema a pacotes `.bop` (`libpacote.bib`) e à rede
  (`librede.bib`, com HTTPS via OpenSSL)
- Repositórios acessados pela internet: o `bop listar`/`bop instalar`
  baixam o índice assinado e os pacotes do repositório (com retomada de
  downloads interrompidos e reaproveitamento do cache em `/cache` sem
  rede), sem pacote embutido na imagem; o sistema é publicado em um único
  pacote geral (`bolinux`, com kernel, bootloader, base, shell, gráfico,
  instalador e rede juntos), gerado pelo `gerar-pacotes.sh`
- Kernel Linux `7.3.9-BoLinux` mínimo (sem módulos), com o driver do
  UltraFS embutido
- Sistema raiz diretamente na imagem, em diretórios e arquivos comuns
  (sem initramfs), no UltraFS
- `iniciar` (PID 1) que monta `/dis` e `/info` e abre terminais
- `bolsh`: shell interativo em espaço de usuário, separado do kernel
  (iniciado pelo init via chamada de sistema `execve`), com os comandos
  `ajuda`, `limpar`, `desligar`, `reiniciar`, `sergra -bolsh` e `sair`
  (este último só existe dentro da janela gráfica), além de `boinstall` e
  `bop`; histórico de comandos nas setas acima/abaixo e cursor de texto
  nas setas esquerda/direita (Home/End, Delete e Backspace também)
- `sergra -bolsh`: janela gráfica com o `bolsh` dentro - desenhada por
  DRM/KMS (o kernel detecta a GPU, carrega o driver e configura a
  resolução; a GOP da UEFI só entrega a tela no início do boot); a janela
  pode ser
  movida (arrastando a barra de título) e redimensionada (arrastando o canto
  inferior direito) e o terminal acompanha o tamanho; barra de rolagem
  automática (roda do mouse e Page Up/Down); o botão X pergunta antes de
  fechar (diálogo Sim/Não; o comando `sair` ou Alt Gr fecham direto), e a
  janela volta ao texto
- **Arquivos** (`arquivos`, só dentro do `sergra -bolsh`): gerenciador de
  arquivos gráfico como segunda janela do ambiente, com foco alternável
  (clique ou F1/F2) sem fechar o BoLSh; três áreas reais - Sistema (`/`,
  protegido), Usuário (`/usuario`, pessoal e preservado nas
  atualizações) e Atualizações (`/cache`, pacotes baixados, com exclusão
  segura); navegação por pastas e painel de detalhes (nome, tipo,
  tamanho e data)
- Bibliotecas do sistema em `/bib` (`libbo.bib`, `libterminal.bib`,
  `libgrafica.bib`, `libdisco.bib` e `libbolsh.bib`), com extensão própria
  `.bib`, carregadas em tempo de execução pelo carregador `carregador.bib`
- Bibliotecas gráficas próprias em `sistema/grafica/`: `libbuffer`
  (superfícies), `librender` (2D), `libfonte` (fontes PSF1/PSF2),
  `libtexto` (UTF-8), `libentrada` (teclado, mouse e touchpad por evdev),
  `libcompositor` (composição de camadas por região danificada),
  `libaceleracao` (recursos de GPU/scanout) e `libgrafica` (DRM/KMS) -
  cada uma com documentação e testes próprios
- `boinstall`: instalador no disco - particiona, copia o sistema e deixa
  o disco inicializável (menu de terminal no estilo do archinstall)
- Console de vídeo (tty1, com rolagem pela roda do mouse) e serial (ttyS0)