# BoLinux

**BoLinux v0.1 Build 0.7.2026** - distribuição Linux independente,
mínima e modular, com terminal interativo, feita para rodar no QEMU.

O BoLinux usa o kernel Linux presente em `linux-7.3.9/`, compilado com uma
configuração mínima própria, e um sistema raiz construído do zero:
processo `iniciar` (PID 1) e o shell `bolsh`, com 7 comandos internos
em português. O `bolsh` roda em espaço de usuário, totalmente separado do
kernel: o init o inicia por `execve` e toda comunicação acontece por
chamadas de sistema. As bibliotecas do sistema ficam em `/bib` na imagem,
com a extensão própria `.bib` (`libbo.bib`), carregadas em tempo de
execução pelo carregador `carregador.bib`.

## Início rápido

```bash
# 1. Compilar tudo e gerar BoLinux.img (precisa de root para montar a imagem)
sudo ./compilar.sh

# 2. Inicializar no QEMU
./rodar.sh --janela   # abre a janela gráfica
# ou: ./rodar.sh      # console serial no terminal
```

Para sair do QEMU: `Ctrl+A` e depois `X`. Para desligar o BoLinux
corretamente, digite `desligar` no terminal.

## Requisitos

- Linux x86_64 com acesso root
- `gcc`, `make`, `dosfstools`, `util-linux`
- `syslinux` + `syslinux-common`
- `qemu-system-x86` para executar

Instalação em Debian/Ubuntu:

```bash
sudo apt-get install -y build-essential flex bison bc perl python3 \
    libelf-dev dosfstools util-linux \
    syslinux syslinux-common qemu-system-x86 qemu-utils
```

Detalhes em [wiki/dependencias.md](wiki/dependencias.md) e
[wiki/instalacao.md](wiki/instalacao.md).

## O que o sistema tem

- SYSLINUX como bootloader, com menu identificando a versão (sempre legível e selecionado)
- Imagem FAT montável diretamente pelo gerenciador de arquivos
- Modo ao vivo (`BoLinux.img`): o sistema roda inteiro na memória RAM -
  a imagem nunca é gravada e as alterações somem ao reiniciar; no sistema
  instalado no disco as alterações são salvas
- Instalador que grava no disco o sistema padrão da imagem (sem as
  alterações feitas na RAM)
- Rede TCP/IP no kernel, com endereço configurado no boot por DHCP
  (`ip=dhcp`) - preparação para acessar repositórios pela internet
- Suporte do sistema a pacotes `.bop` (`libpacote.bib`) e à rede
  (`librede.bib`, com HTTPS via OpenSSL)
- Repositórios acessados pela internet: o `bop buscar`/`bop instalar`
  baixam o índice assinado e os pacotes do GitHub Releases (com retomada
  de downloads interrompidos), sem pacote embutido na imagem
- Kernel Linux `7.3.9-BoLinux` mínimo (sem módulos)
- Sistema raiz diretamente na imagem, em diretórios e arquivos comuns
  (sem initramfs)
- `iniciar` (PID 1) que monta `/dis` e `/info` e abre terminais
- `bolsh`: shell interativo em espaço de usuário, separado do kernel
  (iniciado pelo init via chamada de sistema `execve`), com os comandos
  `ajuda`, `limpar`, `desligar`, `reiniciar`, `sergra -bolsh` e `sair`
  (este último só existe dentro da janela gráfica)
- `sergra -bolsh`: janela gráfica com o `bolsh` dentro - a janela pode ser
  movida (arrastando a barra de título) e redimensionada (arrastando o canto
  inferior direito) e o terminal acompanha o tamanho; o botão X (ou o
  comando `sair`, ou Alt Gr) fecha a janela e volta ao texto
- Bibliotecas do sistema em `/bib` (`libbo.bib`, `libterminal.bib`,
  `libgrafica.bib`, `libdisco.bib` e `libbolsh.bib`), com extensão própria
  `.bib`, carregadas em tempo de execução pelo carregador `carregador.bib`
- `boinstall`: instalador no disco - particiona, copia o sistema e deixa
  o disco inicializável (menu de terminal no estilo do archinstall)
- Console de vídeo (tty1) e serial (ttyS0)

## Estrutura resumida

| Caminho | Conteúdo |
| --- | --- |
| `compilar.sh` | Compila tudo e gera `BoLinux.img`. |
| `rodar.sh` | Executa no QEMU (terminal serial ou `--janela`) com `BoLinux.img` e o disco de instalação. |
| `sistema/` | Código do init, do shell `bolsh`, do servidor gráfico `sergra`, do instalador `boinstall`, das bibliotecas do sistema (incluindo rede e pacotes `.bop`) e do carregador. |
| `raiz/` | Conteúdo do sistema raiz (configurações e usuários). |
| `kernel/bolinux.fragmento` | Configuração mínima do kernel. |
| `bootloader/syslinux/syslinux.cfg` | Configuração do SYSLINUX. |
| `linux-7.3.9/` | Código-fonte do kernel (não modificado). |
| `build/` | Artefatos intermediários (gerado). |
| `wiki/` | Documentação completa. |

## Documentação

| Documento | Assunto |
| --- | --- |
| [wiki/dependencias.md](wiki/dependencias.md) | Ferramentas e dependências. |
| [wiki/instalacao.md](wiki/instalacao.md) | Como instalar e verificar. |
| [wiki/estrutura.md](wiki/estrutura.md) | Estrutura de arquivos. |
| [wiki/compilacao.md](wiki/compilacao.md) | Processo de compilação. |
| [wiki/execucao.md](wiki/execucao.md) | Como executar e comandos. |
| [wiki/arquitetura.md](wiki/arquitetura.md) | Arquitetura e limitações. |

## Limitações da v0.1

Sem rede nem multiusuário; a interface gráfica se resume à janela do
`sergra` e o shell não tem pipes nem redirecionamento. O instalador
`boinstall` só funciona no sistema ao vivo
(`BoLinux.img`), só oferece BIOS/MBR, uma partição FAT16 e assume que o
disco instalado será `/dev/sda` no boot.
É uma primeira versão real e funcional, com espaço para crescer.
