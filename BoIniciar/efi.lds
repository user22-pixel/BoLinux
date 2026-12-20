/* BoIniciar - layout de ligação do executável EFI (ELF compartilhado).
 *
 * O executável final é convertido para PE/COFF pelo objcopy. Regras que o
 * formato PE da UEFI exige:
 *  - todas as seções alinhadas a 4096 bytes;
 *  - uma seção .reloc presente (mesmo sem entradas de correção);
 *  - .bss convertida em .data (o PE não aceita seção sem conteúdo).
 */
OUTPUT_FORMAT("elf64-x86-64")
OUTPUT_ARCH(i386:x86-64)
ENTRY(efi_main)

SECTIONS
{
    . = 0;
    ImagemBase = .;

    .gnu.hash : { *(.gnu.hash) }
    .hash     : { *(.hash) }

    . = ALIGN(4096);
    .text :
    {
        _texto_inicio = .;
        *(.text)
        *(.text.*)
        *(.plt)
        *(.plt.*)
        . = ALIGN(16);
    }
    _texto_fim = .;

    . = ALIGN(4096);
    .rodata : { *(.rodata) *(.rodata.*) }

    . = ALIGN(4096);
    .data :
    {
        _dados_inicio = .;
        *(.got.plt) *(.got)
        *(.data) *(.data.*) *(.sdata)
        *(.dynbss)
        *(.bss) *(.bss.*) *(COMMON)

        . = ALIGN(16);
        __construtores_inicio = .;
        *(SORT(.init_array.*))
        *(.init_array)
        __construtores_fim = .;
    }
    _dados_fim = .;

    . = ALIGN(4096);
    .dynamic : { *(.dynamic) }

    . = ALIGN(4096);
    .rela :
    {
        *(.rela.text*)
        *(.rela.data*)
        *(.rela.got)
        *(.rela.dyn)
    }
    .rela.plt : { *(.rela.plt) }

    . = ALIGN(4096);
    .dynsym : { *(.dynsym) }
    . = ALIGN(4096);
    .dynstr : { *(.dynstr) }

    /* Seção de correções de base do PE. O bloco de 12 bytes é um bloco
     * vazio válido (cabeçalho com entradas de preenchimento). */
    . = ALIGN(4096);
    .reloc :
    {
        KEEP (*(.reloc))
        LONG(0)      /* RVA da página */
        LONG(12)     /* tamanho do bloco */
        LONG(0)      /* duas entradas de preenchimento (tipo ABSOLUTE) */
    }

    /DISCARD/ : {
        *(.note*)
        *(.comment)
        *(.eh_frame*)
        *(.rela.gnu.linkonce*)
    }
}
