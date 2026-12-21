# BoIniciar

Bootloader próprio do BoLinux, feito do zero para firmware **UEFI** (x86-64).
Ele substitui completamente o SYSLINUX na inicialização do BoLinux:

- lê o kernel **diretamente do UltraFS**, o sistema de arquivos nativo do
  BoLinux - a ESP FAT serve só para o firmware carregar o `.efi`;
- desenha um menu de texto com a mesma aparência do menu clássico do
  SYSLINUX (caixa azul, título em ciano e barra de seleção branca) - na
  tela aparece só o menu, sem mensagens; falhas mostram o erro com código;
- carrega o kernel Linux (`bzImage` com stub EFI) do UltraFS e transfere a
  execução para ele com a linha de comando configurada.

```
BoIniciar/
├── include/       cabeçalhos (bindings UEFI mínimos, tela, menu, UltraFS)
├── src/           código-fonte do bootloader
├── ferramentas/   ferramentas de compilação (conversão de relocações)
├── testes/        testes de host (leitor UltraFS e configuração)
├── docs/          documentação de arquitetura, interface e teste
├── efi.lds        script de ligação do executável EFI
└── Makefile
```

## Compilar

```bash
make            # gera bin/BoIniciar.efi
make testes     # compila e roda os testes de host
make limpar
```

Requisitos: `gcc`, `binutils` (com o alvo PE/COFF `efi-app-x86_64`) e o
código-fonte do UltraFS em `../UltraFS`. Nenhuma biblioteca UEFI externa é
usada: os bindings do firmware são próprios.

## Configuração

O arquivo `/inicio/boiniciar.conf` do UltraFS define o menu:

```ini
titulo = BoLinux
tempo = 3
padrao = 1
menu = sim

[entrada]
rotulo = BoLinux v0.2 Build 0.16.2026
desativada = sim

[entrada]
oculta = sim
kernel = /inicio/vmlinuz
linha = console=tty0 console=ttyS0,115200 quiet root=/dev/sda \
        rootfstype=ultrafs ro rootwait=15 ip=dhcp init=/iniciar
```

Quando o UltraFS está numa partição, o BoIniciar substitui o `root=` por
`root=PARTUUID=<partição>` antes de iniciar o kernel.

## Documentação

- `docs/arquitetura.md` - módulos, fluxo de inicialização e decisões.
- `docs/interface.md` - o menu e a configuração.
- `docs/ultrafs.md` - como o bootloader lê o UltraFS.
- `docs/kernel.md` - como o kernel é carregado e iniciado.
- `docs/testes.md` - testes de host e de integração.

## Licença

GPL-2.0-only, a mesma do BoLinux.
