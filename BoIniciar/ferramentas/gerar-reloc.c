/* BoIniciar - prepara as correções de base do PE a partir do ELF ligado.
 *
 * O firmware UEFI carrega a imagem PE em qualquer endereço e soma a base de
 * carga aos ponteiros absolutos listados na seção .reloc. O ELF produzido
 * pelo ld guarda esses ponteiros nas tabelas .rela.dyn/.rela.plt, mas as
 * entradas de GOT de símbolos globais nascem zeradas (o carregador dinâmico
 * é que as preencheria em um sistema normal). Esta ferramenta:
 *
 *  1. preenche cada alvo com o endereço (relativo à base 0) do símbolo;
 *  2. gera a seção .reloc com uma entrada DIR64 por alvo;
 *  3. grava o ELF corrigido de volta no arquivo.
 *
 * Uso: gerar-reloc <BoIniciar.so> <saida.reloc>
 */
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint64_t alvo;
    uint64_t valor;
} correcao;

static int comparar_correcoes(const void *a, const void *b)
{
    uint64_t x = ((const correcao *)a)->alvo;
    uint64_t y = ((const correcao *)b)->alvo;

    return x < y ? -1 : x > y ? 1 : 0;
}

static size_t vma_para_arquivo(const Elf64_Ehdr *cabecalho,
                               const unsigned char *dados, uint64_t vma)
{
    const Elf64_Phdr *programas =
        (const Elf64_Phdr *)(dados + cabecalho->e_phoff);
    size_t i;

    for (i = 0; i < cabecalho->e_phnum; i++) {
        const Elf64_Phdr *p = &programas[i];
        if (p->p_type == PT_LOAD && vma >= p->p_vaddr &&
            vma + 8 <= p->p_vaddr + p->p_filesz)
            return (size_t)(p->p_offset + (vma - p->p_vaddr));
    }
    return (size_t)-1;
}

int main(int argc, char **argv)
{
    FILE *arquivo;
    long tamanho;
    unsigned char *dados;
    Elf64_Ehdr *cabecalho;
    Elf64_Shdr *secoes;
    correcao *correcoes = NULL;
    size_t n_correcoes = 0, cap_correcoes = 0;
    unsigned char *saida = NULL;
    size_t n_saida = 0;
    size_t i, j;
    int resultado = 1;

    if (argc != 3) {
        fprintf(stderr, "uso: %s <BoIniciar.so> <saida.reloc>\n", argv[0]);
        return 2;
    }

    arquivo = fopen(argv[1], "rb");
    if (arquivo == NULL) {
        perror(argv[1]);
        return 1;
    }
    fseek(arquivo, 0, SEEK_END);
    tamanho = ftell(arquivo);
    fseek(arquivo, 0, SEEK_SET);
    dados = malloc((size_t)tamanho);
    if (dados == NULL || fread(dados, 1, (size_t)tamanho, arquivo) != (size_t)tamanho) {
        fprintf(stderr, "erro ao ler %s\n", argv[1]);
        fclose(arquivo);
        return 1;
    }
    fclose(arquivo);

    cabecalho = (Elf64_Ehdr *)dados;
    if (memcmp(cabecalho->e_ident, ELFMAG, SELFMAG) != 0 ||
        cabecalho->e_ident[EI_CLASS] != ELFCLASS64) {
        fprintf(stderr, "%s não é um ELF64\n", argv[1]);
        return 1;
    }

    secoes = (Elf64_Shdr *)(dados + cabecalho->e_shoff);

    for (i = 1; i < cabecalho->e_shnum; i++) {
        Elf64_Shdr *secao = &secoes[i];
        Elf64_Rela *relas;
        Elf64_Sym *simbolos;
        size_t quantidade;

        if (secao->sh_type != SHT_RELA)
            continue;

        relas = (Elf64_Rela *)(dados + secao->sh_offset);
        quantidade = secao->sh_size / sizeof(Elf64_Rela);
        simbolos = (Elf64_Sym *)(dados + secoes[secao->sh_link].sh_offset);

        for (j = 0; j < quantidade; j++) {
            unsigned tipo = (unsigned)ELF64_R_TYPE(relas[j].r_info);
            unsigned indice = (unsigned)ELF64_R_SYM(relas[j].r_info);
            uint64_t valor;

            switch (tipo) {
            case R_X86_64_RELATIVE:
                valor = (uint64_t)relas[j].r_addend;
                break;
            case R_X86_64_GLOB_DAT:
            case R_X86_64_JUMP_SLOT:
                valor = simbolos[indice].st_value + (uint64_t)relas[j].r_addend;
                break;
            case R_X86_64_64:
                valor = simbolos[indice].st_value + (uint64_t)relas[j].r_addend;
                break;
            case R_X86_64_NONE:
            case R_X86_64_PC32:
            case R_X86_64_PLT32:
            case R_X86_64_GOTPCREL:
            case R_X86_64_GOTPCRELX:
            case R_X86_64_REX_GOTPCRELX:
                continue; /* resolvidas na ligação */
            default:
                fprintf(stderr,
                        "relocação ELF tipo %u não suportada em 0x%llx\n",
                        tipo, (unsigned long long)relas[j].r_offset);
                goto fim;
            }

            if (n_correcoes == cap_correcoes) {
                cap_correcoes = cap_correcoes ? cap_correcoes * 2 : 64;
                correcoes = realloc(correcoes,
                                    cap_correcoes * sizeof *correcoes);
            }
            correcoes[n_correcoes].alvo = relas[j].r_offset;
            correcoes[n_correcoes].valor = valor;
            n_correcoes++;
        }
    }

    qsort(correcoes, n_correcoes, sizeof *correcoes, comparar_correcoes);

    /* 1. Preenche os alvos no próprio ELF. */
    for (i = 0; i < n_correcoes; i++) {
        size_t posicao = vma_para_arquivo(cabecalho, dados, correcoes[i].alvo);
        if (posicao == (size_t)-1) {
            fprintf(stderr, "alvo 0x%llx fora das seções carregadas\n",
                    (unsigned long long)correcoes[i].alvo);
            goto fim;
        }
        memcpy(dados + posicao, &correcoes[i].valor, 8);
    }

    arquivo = fopen(argv[1], "wb");
    if (arquivo == NULL) {
        perror(argv[1]);
        goto fim;
    }
    fwrite(dados, 1, (size_t)tamanho, arquivo);
    fclose(arquivo);

    /* 2. Gera a seção .reloc (blocos DIR64 por página). */
    saida = calloc(n_correcoes * 16 + 16, 1);
    if (saida == NULL)
        goto fim;

    i = 0;
    while (i < n_correcoes) {
        uint64_t pagina = correcoes[i].alvo & ~0xFFFULL;
        size_t inicio = n_saida;

        n_saida += 8; /* cabeçalho do bloco */
        while (i < n_correcoes && (correcoes[i].alvo & ~0xFFFULL) == pagina) {
            uint16_t entrada =
                (uint16_t)((10u << 12) | (correcoes[i].alvo & 0xFFF));
            memcpy(saida + n_saida, &entrada, sizeof entrada);
            n_saida += 2;
            i++;
        }

        if ((n_saida - inicio) % 4 != 0) {
            uint16_t zero = 0;
            memcpy(saida + n_saida, &zero, sizeof zero);
            n_saida += 2;
        }

        {
            uint32_t rva = (uint32_t)pagina;
            uint32_t bloco = (uint32_t)(n_saida - inicio);
            memcpy(saida + inicio, &rva, sizeof rva);
            memcpy(saida + inicio + 4, &bloco, sizeof bloco);
        }
    }

    if (n_correcoes == 0) {
        uint32_t vazio[3] = { 0, 12, 0 };
        memcpy(saida, vazio, sizeof vazio);
        n_saida = sizeof vazio;
    }

    arquivo = fopen(argv[2], "wb");
    if (arquivo == NULL) {
        perror(argv[2]);
        goto fim;
    }
    fwrite(saida, 1, n_saida, arquivo);
    fclose(arquivo);

    printf("reloc: %zu alvos, %zu bytes\n", n_correcoes, n_saida);
    resultado = 0;

fim:
    free(correcoes);
    free(saida);
    free(dados);
    return resultado;
}
