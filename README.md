# BoLinux

**BoLinux v0.1 Build 0.9.2026** - distribuição Linux independente,
mínima e modular, com terminal interativo, feita para rodar no QEMU.

O BoLinux usa o kernel Linux presente em `linux-7.3.9/`, compilado com uma
configuração mínima própria, e um sistema raiz construído do zero:
processo `iniciar` (PID 1) e o shell `bolsh`, com 8 comandos internos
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

- Inicialização por BIOS em QEMU e VirtualBox (controlador IDE ou
  SATA), além de emuladores baseados em QEMU, como o Limbo
- SYSLINUX como bootloader, com menu identificando a versão (sempre legível e selecionado)
- Sistema de arquivos próprio **UltraFS** (em `UltraFS/`): formato
  binário original com assinatura `ULTRAFS`, journal próprio, CRC32C,
  extensões e expansão de volume - a raiz do BoLinux fica nele; uma área
  FAT mínima permanece só para o SYSLINUX carregar o kernel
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
  baixam o índice assinado e os pacotes do GitHub Releases (com retomada
  de downloads interrompidos), sem pacote embutido na imagem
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
- `sergra -bolsh`: janela gráfica com o `bolsh` dentro - a janela pode ser
  movida (arrastando a barra de título) e redimensionada (arrastando o canto
  inferior direito) e o terminal acompanha o tamanho; barra de rolagem
  automática (roda do mouse e Page Up/Down); o botão X pergunta antes de
  fechar (diálogo Sim/Não; o comando `sair` ou Alt Gr fecham direto), e a
  janela volta ao texto
- Bibliotecas do sistema em `/bib` (`libbo.bib`, `libterminal.bib`,
  `libgrafica.bib`, `libdisco.bib` e `libbolsh.bib`), com extensão própria
  `.bib`, carregadas em tempo de execução pelo carregador `carregador.bib`
- `boinstall`: instalador no disco - particiona, copia o sistema e deixa
  o disco inicializável (menu de terminal no estilo do archinstall)
- Console de vídeo (tty1, com rolagem pela roda do mouse) e serial (ttyS0)

## Estrutura resumida

| Caminho | Conteúdo |
| --- | --- |
| `compilar.sh` | Compila tudo e gera `BoLinux.img`. |
| `rodar.sh` | Executa no QEMU (terminal serial ou `--janela`) com `BoLinux.img` e o disco de instalação. |
| `sistema/` | Código do init, do shell `bolsh`, do servidor gráfico `sergra`, do instalador `boinstall`, das bibliotecas do sistema (incluindo rede e pacotes `.bop`) e do carregador. |
| `raiz/` | Conteúdo do sistema raiz (configurações e usuários). |
| `kernel/bolinux.fragmento` | Configuração mínima do kernel. |
| `bootloader/syslinux/syslinux.cfg` | Configuração do SYSLINUX. |
| `UltraFS/` | Sistema de arquivos próprio: núcleo, ferramentas, driver do kernel, testes e docs. |
| `linux-7.3.9/` | Código-fonte do kernel (com o driver do UltraFS integrado pelo `compilar.sh`). |
| `build/` | Artefatos intermediários (gerado). |
| `wiki/` | Documentação completa. |

## Documentação

| Documento | Assunto |
| --- | --- |
| [wiki/Home.md](wiki/Home.md) | Índice da wiki. |
| [wiki/visao-geral.md](wiki/visao-geral.md) | O que é o BoLinux, identidade e recursos. |
| [wiki/dependencias.md](wiki/dependencias.md) | Ferramentas e dependências. |
| [wiki/instalacao.md](wiki/instalacao.md) | Como instalar e verificar. |
| [wiki/compilacao.md](wiki/compilacao.md) | Processo de compilação. |
| [wiki/execucao.md](wiki/execucao.md) | Como executar e comandos. |
| [wiki/iniciacao.md](wiki/iniciacao.md) | Do firmware ao shell, etapa por etapa. |
| [wiki/modo-ao-vivo.md](wiki/modo-ao-vivo.md) | Modo ao vivo (RAM) x sistema instalado. |
| [wiki/kernel-minimo.md](wiki/kernel-minimo.md) | O kernel Linux 7.3.9-BoLinux. |
| [wiki/bibliotecas.md](wiki/bibliotecas.md) | Bibliotecas `.bib` e carregador. |
| [wiki/comandos.md](wiki/comandos.md) | Referência dos comandos do `bolsh`. |
| [wiki/interface-grafica.md](wiki/interface-grafica.md) | O servidor gráfico `sergra`. |
| [wiki/instalador.md](wiki/instalador.md) | O instalador `boinstall`. |
| [wiki/rede-e-pacotes.md](wiki/rede-e-pacotes.md) | Rede, formato `.bop` e comando `bop`. |
| [wiki/estrutura.md](wiki/estrutura.md) | Estrutura de arquivos. |
| [wiki/arquitetura.md](wiki/arquitetura.md) | Arquitetura e decisões de projeto. |
| [wiki/glossario.md](wiki/glossario.md) | Glossário de termos. |
| [wiki/perguntas-frequentes.md](wiki/perguntas-frequentes.md) | Perguntas frequentes. |
| [wiki/solucao-de-problemas.md](wiki/solucao-de-problemas.md) | Problemas conhecidos e soluções. |
| [wiki/desenvolvimento.md](wiki/desenvolvimento.md) | Convenções para mexer no código. |

## Limitações da v0.1

Sem rede nem multiusuário; a interface gráfica se resume à janela do
`sergra` e o shell não tem pipes nem redirecionamento. O instalador
`boinstall` só funciona no sistema ao vivo
(`BoLinux.img`), só oferece BIOS/MBR, uma partição (área FAT de boot +
raiz UltraFS, expandida para todo o disco na instalação) e assume que o
disco instalado será `/dev/sda` no boot.
É uma primeira versão real e funcional, com espaço para crescer.
