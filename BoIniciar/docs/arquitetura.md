# BoIniciar - arquitetura

## Visão geral

O BoIniciar é um aplicativo EFI (PE/COFF, subsistema `EFI application`)
que roda em firmware UEFI x86-64. Ele não usa nenhum bootloader existente
nem bibliotecas UEFI externas: os bindings do firmware (tabela do sistema,
serviços de boot, protocolos de bloco e de saída gráfica) são declarados em
`include/efi/efi.h`, seguindo a especificação UEFI 2.x.

```
efi_main (src/principal.c)
   │
   ├── serial_iniciar          console de diagnóstico e de texto (COM1)
   ├── tela_iniciar            grade de 80x25: GOP (gráfico) ou serial (texto)
   ├── dispositivo_procurar    varre Block I/O e monta o primeiro UltraFS
   │       └── ufs_montar      núcleo portável do UltraFS + hospedeiro UEFI
   ├── configuracao_analisar   lê /inicio/boiniciar.conf do UltraFS
   ├── menu_executar          menu clássico (só a caixa azul na tela)
   └── carregador_iniciar      carrega /inicio/vmlinuz e o inicia
```

## Módulos

| Módulo | Arquivo | Responsabilidade |
|---|---|---|
| Entrada | `src/principal.c` | `efi_main`, fluxo geral e mensagens de erro |
| Firmware | `src/efi_util.c` | alocação, protocolos, texto, GUIDs |
| Biblioteca C | `src/libc.c` | memória, texto, formatação e `time()` |
| Serial | `src/serial.c` | COM1/16550 (texto e diagnóstico) |
| Tela | `src/tela.c` | grade 80x25, paleta VGA, GOP e saída ANSI |
| Fonte | `src/fonte.c` | fonte 8x16 do console (CP437) |
| Menu | `src/menu.c` | aparência e comportamento do menu clássico |
| Configuração | `src/configuracao.c` | análise de `/inicio/boiniciar.conf` |
| Dispositivo | `src/dispositivo.c` | localização do volume UltraFS |
| UltraFS | `src/ufs_leitor.c` | hospedeiro UEFI para o núcleo do UltraFS |
| Kernel | `src/carregador.c` | carga e transferência ao kernel |

## Compilação

1. Cada módulo C é compilado como posição-independente (`-fPIC`),
   `freestanding` (sem libc) e com `-mno-red-zone` (ABI exigida pela UEFI).
2. Os objetos do núcleo do UltraFS (`../UltraFS/src`) entram como biblioteca,
   com o mesmo código usado pelo kernel e pelas ferramentas.
3. O `ld` liga tudo como um ELF compartilhado segundo `efi.lds`.
4. A ferramenta `gerar-reloc` converte as relocações dinâmicas do ELF em uma
   seção `.reloc` do PE e corrige os ponteiros absolutos do ELF (GOT/PLT).
5. O `objcopy` converte o ELF em PE/COFF com o alvo `efi-app-x86_64`.

Nenhuma etapa depende do SYSLINUX, de FAT ou de outro bootloader.

## Decisões

- **FAT só para o firmware:** o firmware carrega o aplicativo EFI de algum
  modo (no QEMU, pelo mecanismo `-kernel`/fw_cfg; em hardware real, pela
  ESP do firmware - o instalador grava `/EFI/BOOT/BOOTX64.EFI` - ou
  embutido no firmware). A partir daí o BoIniciar fala diretamente com o
  protocolo de bloco e interpreta o UltraFS - nenhum sistema de arquivos
  convencional é usado para localizar o kernel.
- **UltraFS como biblioteca:** reaproveita o núcleo portável do UltraFS em
  vez de duplicar o formato.
- **Modo somente leitura:** o bootloader nunca grava no disco; a montagem
  ignora o journal (nenhuma recuperação é feita no boot).
- **Tela em duas camadas:** a mesma grade 80x25 é renderizada por GOP
  (framebuffer) ou por texto ANSI na serial, o que mantém o menu idêntico
  nos dois modos.
