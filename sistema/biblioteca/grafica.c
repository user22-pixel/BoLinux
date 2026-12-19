/* BoLinux - gráfica: modo gráfico VGA com Bochs VBE (libgrafica.bib).
 *
 * Sai do modo texto do console, configura o modo gráfico (Bochs VBE,
 * presente no QEMU) em 1366x768, pinta a tela de preto e restaura o
 * console de texto na saída.
 *
 * Biblioteca do sistema, instalada em /bib/libgrafica.bib dentro do
 * BoLinux.img. A parte de teclado fica no sergra.
 *
 * Documentação: wiki/estrutura.md e wiki/arquitetura.md
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/io.h>
#include <sys/mman.h>
#include <unistd.h>

#include "grafica.h"

#define DISPOSITIVO_MEM "/dis/mem"

#define LARGURA 1366
#define ALTURA  768
#define BITS    32

/* A área gráfica começa depois da memória VGA legada (256 KB), onde
 * ficam o texto e as fontes do console: assim ela nunca é apagada. */
#define DESLOCAMENTO_VGA 0x40000u

/* Portas do Bochs VBE e do controlador VGA. */
#define PORTA_INDICE 0x1CE
#define PORTA_DADOS  0x1CF

#define REG_ID              0
#define REG_LARGURA         1
#define REG_ALTURA          2
#define REG_BITS            3
#define REG_HABILITAR       4
#define REG_LARGURA_VIRTUAL 6
#define REG_ALTURA_VIRTUAL  7
#define REG_Y_OFFSET        9

#define ID_BOCHS_VBE         0xB0C0
#define HABILITAR_ATIVO      0x01
#define HABILITAR_LFB        0x40
#define HABILITAR_SEM_LIMPAR 0x80

/* Acesso à configuração PCI (para achar o endereço do framebuffer). */
#define PORTA_PCI_CONFIG 0xCF8
#define DISPOSITIVO_VGA  0x02 /* função 0, dispositivo 2, barramento 0 */

/* Registradores do controlador VGA: salvos antes de entrar no modo
 * gráfico e restaurados na saída, para o console voltar idêntico. */
struct EstadoVga {
    unsigned char misc;
    unsigned char sequenciador[5];
    unsigned char crtc[25];
    unsigned char grafico[9];
    unsigned char atributo[21];
};

static void salvar_vga(struct EstadoVga *estado)
{
    estado->misc = inb(0x3CC);

    for (int i = 0; i < 5; i++) {
        outb(i, 0x3C4);
        estado->sequenciador[i] = inb(0x3C5);
    }
    for (int i = 0; i < 25; i++) {
        outb(i, 0x3D4);
        estado->crtc[i] = inb(0x3D5);
    }
    for (int i = 0; i < 9; i++) {
        outb(i, 0x3CE);
        estado->grafico[i] = inb(0x3CF);
    }
    for (int i = 0; i < 21; i++) {
        inb(0x3DA);
        outb(i, 0x3C0);
        estado->atributo[i] = inb(0x3C1);
    }
    inb(0x3DA);
    outb(0x20, 0x3C0);
}

static void restaurar_vga(const struct EstadoVga *estado)
{
    outb(estado->misc, 0x3C2);

    /* Desliga o vídeo e o sequenciador enquanto restaura. */
    outb(0x01, 0x3C4);
    outb(estado->sequenciador[1] | 0x20, 0x3C5);

    for (int i = 2; i < 5; i++) {
        outb(i, 0x3C4);
        outb(estado->sequenciador[i], 0x3C5);
    }

    outb(0x11, 0x3D4);
    outb(estado->crtc[17] & 0x7F, 0x3D5); /* desprotege os registradores */
    for (int i = 0; i < 25; i++) {
        outb(i, 0x3D4);
        outb(estado->crtc[i], 0x3D5);
    }
    for (int i = 0; i < 9; i++) {
        outb(i, 0x3CE);
        outb(estado->grafico[i], 0x3CF);
    }
    for (int i = 0; i < 21; i++) {
        inb(0x3DA);
        outb(i, 0x3C0);
        outb(estado->atributo[i], 0x3C0);
    }

    /* Religa o sequenciador e o vídeo. */
    outb(0x03, 0x3C4);
    outb(estado->sequenciador[1] & ~0x20, 0x3C5);
    inb(0x3DA);
    outb(0x20, 0x3C0);
}

static unsigned short ler_registro(unsigned short indice)
{
    outw(indice, PORTA_INDICE);
    return inw(PORTA_DADOS);
}

static void escrever_registro(unsigned short indice, unsigned short valor)
{
    outw(indice, PORTA_INDICE);
    outw(valor, PORTA_DADOS);
}

static unsigned int ler_pci(unsigned char registro)
{
    outl(0x80000000u | (DISPOSITIVO_VGA << 11) | (registro & 0xFC),
         PORTA_PCI_CONFIG);
    return inl(PORTA_PCI_CONFIG + 4);
}

/* Dados da tela gráfica em uso. */
static struct {
    unsigned int barra;        /* endereço físico do framebuffer */
    unsigned int inicio;       /* deslocamento da área visível */
    unsigned int linha;        /* bytes por linha */
    unsigned short largura;    /* largura efetiva (múltipla de 8) */
} tela;

/* Área visível mapeada para desenho (aberta por grafica_pintar_preto e
 * liberada por grafica_fechar_tela). */
static struct {
    unsigned char *memoria;
    size_t tamanho;
    size_t desvio;             /* início da área visível dentro do mapa */
    int fd;
} mapa = { NULL, 0, 0, -1 };

static struct EstadoVga estado_vga;

int grafica_ligar(void)
{
    /* 4 portas: o acesso de 16 bits ao dado (0x1CF) alcança também 0x1D0. */
    if (ioperm(PORTA_INDICE, 4, 1) != 0)
        return -1;
    if (ioperm(PORTA_PCI_CONFIG, 8, 1) != 0)
        return -1;
    /* Registradores do controlador VGA (0x3C0-0x3DF). */
    if (ioperm(0x3C0, 0x20, 1) != 0)
        return -1;

    if ((ler_registro(REG_ID) & 0xFFF0) != ID_BOCHS_VBE)
        return -1;

    tela.barra = ler_pci(0x10) & ~0xFu;
    if (tela.barra == 0 || (ler_pci(0x10) & 0x1))
        return -1;

    salvar_vga(&estado_vga);

    escrever_registro(REG_HABILITAR, 0);
    escrever_registro(REG_LARGURA, LARGURA);
    escrever_registro(REG_ALTURA, ALTURA);
    escrever_registro(REG_BITS, BITS);
    escrever_registro(REG_HABILITAR,
                      HABILITAR_ATIVO | HABILITAR_LFB | HABILITAR_SEM_LIMPAR);

    /* O QEMU alinha a largura em múltiplos de 8: usa a largura efetiva. */
    tela.largura = ler_registro(REG_LARGURA);
    tela.linha = (unsigned int)tela.largura * (BITS / 8);

    /* A área visível fica depois da memória VGA legada. */
    unsigned int y_offset =
        (DESLOCAMENTO_VGA + tela.linha - 1) / tela.linha;
    escrever_registro(REG_LARGURA_VIRTUAL, tela.largura);
    escrever_registro(REG_Y_OFFSET, y_offset);
    tela.inicio = y_offset * tela.linha;

    return 0;
}

void grafica_desligar(void)
{
    escrever_registro(REG_HABILITAR, 0);
    restaurar_vga(&estado_vga);
}

int grafica_pintar_preto(void)
{
    if (mapa.memoria == NULL) {
        int fd_mem = open(DISPOSITIVO_MEM, O_RDWR | O_SYNC);
        if (fd_mem < 0) {
            printf("grafica: não foi possível abrir %s\n", DISPOSITIVO_MEM);
            return -1;
        }

        unsigned int base = tela.barra + (tela.inicio & ~0xFFFu);
        size_t desvio = tela.inicio - (tela.inicio & ~0xFFFu);
        size_t tamanho = desvio + (size_t)tela.largura * ALTURA * (BITS / 8);

        unsigned char *memoria = mmap(NULL, tamanho, PROT_READ | PROT_WRITE,
                                      MAP_SHARED, fd_mem, base);
        if (memoria == MAP_FAILED) {
            printf("grafica: não foi possível mapear a memória de vídeo\n");
            close(fd_mem);
            return -1;
        }

        mapa.memoria = memoria;
        mapa.tamanho = tamanho;
        mapa.desvio = desvio;
        mapa.fd = fd_mem;
    }

    memset(mapa.memoria, 0, mapa.tamanho);
    return 0;
}

void grafica_fechar_tela(void)
{
    if (mapa.memoria == NULL)
        return;

    munmap(mapa.memoria, mapa.tamanho);
    close(mapa.fd);
    mapa.memoria = NULL;
    mapa.fd = -1;
}

int grafica_largura(void)
{
    return tela.largura;
}

int grafica_altura(void)
{
    return ALTURA;
}

/* Escreve um pixel na cor informada (0xRRGGBB), se estiver na tela. */
static void grafica_pixel(int x, int y, unsigned int cor)
{
    if (mapa.memoria == NULL || x < 0 || y < 0 ||
        x >= (int)tela.largura || y >= ALTURA)
        return;

    unsigned int *p = (unsigned int *)(mapa.memoria + mapa.desvio +
                                       (size_t)y * tela.linha) + x;
    *p = cor;
}

void grafica_ponto(int x, int y, unsigned int cor)
{
    grafica_pixel(x, y, cor);
}

unsigned int grafica_obter_ponto(int x, int y)
{
    if (mapa.memoria == NULL || x < 0 || y < 0 ||
        x >= (int)tela.largura || y >= ALTURA)
        return 0;

    const unsigned int *p =
        (const unsigned int *)(mapa.memoria + mapa.desvio +
                               (size_t)y * tela.linha) + x;
    return *p;
}

void grafica_retangulo(int x, int y, int largura, int altura, unsigned int cor)
{
    for (int linha = 0; linha < altura; linha++)
        for (int coluna = 0; coluna < largura; coluna++)
            grafica_pixel(x + coluna, y + linha, cor);
}

void grafica_bolinha(int x, int y, int raio, unsigned int cor)
{
    for (int dy = -raio; dy <= raio; dy++)
        for (int dx = -raio; dx <= raio; dx++)
            if (dx * dx + dy * dy <= raio * raio)
                grafica_pixel(x + dx, y + dy, cor);
}
