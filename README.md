# BoLinux

**BoLinux v0.1 Build 0.2.2026** - distribuição Linux independente,
mínima e modular, com terminal interativo, feita para rodar no QEMU.

O BoLinux usa o kernel Linux presente em `linux-7.3.9/`, compilado com uma
configuração mínima própria, e um sistema raiz construído do zero:
processo `iniciar` (PID 1) e o shell `bolsh`, com 5 comandos internos
em português.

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
- Kernel Linux `7.3.9-BoLinux` mínimo (sem módulos)
- Sistema raiz diretamente na imagem, em diretórios e arquivos comuns
  (sem initramfs)
- `iniciar` (PID 1) que monta `/dis` e `/info` e abre terminais
- `bolsh`: shell interativo com os comandos `ajuda`, `limpar`,
  `desligar`, `reiniciar` e `sergra`
- Console de vídeo (tty1) e serial (ttyS0)

## Estrutura resumida

| Caminho | Conteúdo |
| --- | --- |
| `compilar.sh` | Compila tudo e gera `BoLinux.img`. |
| `rodar.sh` | Executa a imagem no QEMU (terminal serial ou `--janela`). |
| `sistema/` | Código do init, do shell `bolsh` e do servidor gráfico `sergra`. |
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

Sem rede, interface gráfica ou multiusuário; o shell não tem pipes nem
redirecionamento. É uma primeira versão real e funcional, com espaço
para crescer.
