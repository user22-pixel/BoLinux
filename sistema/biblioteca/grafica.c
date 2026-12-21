/* BoLinux - gráfica: tela gráfica do sergra (libgrafica.bib).
 *
 * Usa o framebuffer que o firmware UEFI deixa pronto (/dev/fb0, efifb):
 * a resolução é a do firmware e o formato de pixel vem do driver do
 * kernel (32 ou 16 bits, com os campos de cor informados). Nada de
 * VGA/BIOS: o console e a tela do BoLinux são 100% UEFI.
 *
 * O sergra toma a tela em KD_GRAPHICS enquanto desenha e o terminal
 * volta a KD_TEXT ao sair: o console se redesenha sozinho do próprio
 * buffer, então nada precisa ser salvo.
 *
 * Biblioteca do sistema, instalada em /bib/libgrafica.bib dentro do
 * BoLinux.img. A parte de teclado fica no sergra.
 *
 * Documentação: wiki/interface-grafica.md e wiki/estrutura.md
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <linux/fb.h>

#include "grafica.h"

#define DISPOSITIVO_FB "/dis/fb0"

/* Dados da tela gráfica em uso. */
static struct {
    unsigned int linha;        /* bytes por linha */
    unsigned int largura;      /* largura visível em pixels */
    unsigned int altura;       /* altura visível em pixels */
} tela;

/* Formato de pixel do framebuffer (obtido do driver fb). */
static struct {
    int bpp;
    unsigned int r_desloc, r_bits;
    unsigned int g_desloc, g_bits;
    unsigned int b_desloc, b_bits;
    int direto;                /* XRGB 8888, a mesma ordem das cores */
} formato;

/* Área visível mapeada para desenho (aberta por grafica_pintar_preto e
 * liberada por grafica_fechar_tela). */
static struct {
    unsigned char *memoria;
    size_t tamanho;
    int fd;
} mapa = { NULL, 0, -1 };

/* Sombra do framebuffer em RAM comum: todo o desenho acontece aqui e só
 * grafica_apresentar copia o que mudou para o framebuffer. Em hardware
 * real o framebuffer da UEFI é memória não cacheada - ler (para blit,
 * cursor, etc.) ou escrever pixel a pixel direto nele é lentíssimo, o que
 * não acontece no QEMU. Desenhar na sombra iguala o comportamento. */
static unsigned char *sombra;

/* Retângulo sujo acumulado desde a última apresentação (x1/y1 exclusivos;
 * vazio quando x1 <= x0). */
static struct {
    int x0, y0, x1, y1;
} sujo = { INT_MAX, INT_MAX, -1, -1 };

static void esquecer_sujo(void)
{
    sujo.x0 = INT_MAX;
    sujo.y0 = INT_MAX;
    sujo.x1 = -1;
    sujo.y1 = -1;
}

static void marcar_sujo(int x, int y)
{
    if (x < sujo.x0)
        sujo.x0 = x;
    if (y < sujo.y0)
        sujo.y0 = y;
    if (x + 1 > sujo.x1)
        sujo.x1 = x + 1;
    if (y + 1 > sujo.y1)
        sujo.y1 = y + 1;
}

static void marcar_regiao(int x, int y, int largura, int altura)
{
    if (largura <= 0 || altura <= 0)
        return;
    if (x < sujo.x0)
        sujo.x0 = x;
    if (y < sujo.y0)
        sujo.y0 = y;
    if (x + largura > sujo.x1)
        sujo.x1 = x + largura;
    if (y + altura > sujo.y1)
        sujo.y1 = y + altura;
}

/* Prepara a tela pelo framebuffer que o firmware UEFI deixou pronto.
 * Retorna 0 em sucesso (e -1 quando não há framebuffer utilizável). */
int grafica_ligar(void)
{
    int fd = open(DISPOSITIVO_FB, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;

    struct fb_fix_screeninfo fixo;
    struct fb_var_screeninfo variavel;
    memset(&fixo, 0, sizeof fixo);
    memset(&variavel, 0, sizeof variavel);

    if (ioctl(fd, FBIOGET_FSCREENINFO, &fixo) != 0 ||
        ioctl(fd, FBIOGET_VSCREENINFO, &variavel) != 0) {
        close(fd);
        return -1;
    }
    close(fd);

    /* Só os formatos que o desenho entende: 16 (RGB565 e afins) e 32 bits. */
    if (variavel.bits_per_pixel != 16 && variavel.bits_per_pixel != 32)
        return -1;
    if (fixo.line_length == 0 || variavel.xres == 0 || variavel.yres == 0)
        return -1;

    formato.bpp = variavel.bits_per_pixel;
    formato.r_desloc = variavel.red.offset;
    formato.r_bits = variavel.red.length;
    formato.g_desloc = variavel.green.offset;
    formato.g_bits = variavel.green.length;
    formato.b_desloc = variavel.blue.offset;
    formato.b_bits = variavel.blue.length;

    if (formato.r_bits == 0 || formato.g_bits == 0 || formato.b_bits == 0)
        return -1;

    /* O caso comum (XRGB 8888) escreve a cor direto, sem conversão. */
    formato.direto = formato.bpp == 32 &&
                     formato.r_bits == 8 && formato.g_bits == 8 &&
                     formato.b_bits == 8 &&
                     formato.r_desloc == 16 && formato.g_desloc == 8 &&
                     formato.b_desloc == 0;

    tela.linha = fixo.line_length;
    tela.largura = variavel.xres;
    tela.altura = variavel.yres;

    return 0;
}

void grafica_desligar(void)
{
    /* Nada a restaurar: o sergra devolve o terminal a KD_TEXT e o
     * console redesenha a própria tela do buffer de texto. */
}

/* 8 bits de cor -> campo do pixel (ex.: 5 bits no RGB565). */
static unsigned int reduzir(unsigned int cor, unsigned int bits)
{
    return cor >> (8 - bits);
}

/* Campo do pixel -> 8 bits, preservando a ida e volta exata (5 -> 8 -> 5). */
static unsigned int ampliar(unsigned int valor, unsigned int bits)
{
    if (bits == 8)
        return valor;
    if (bits == 5)
        return (valor << 3) | (valor >> 2);
    if (bits == 6)
        return (valor << 2) | (valor >> 4);
    return (valor * 255) / ((1u << bits) - 1);
}

/* Cor 0xRRGGBB -> valor do pixel no formato do framebuffer. */
static unsigned int cor_para_pixel(unsigned int cor)
{
    if (formato.direto)
        return cor;

    return (reduzir((cor >> 16) & 0xFF, formato.r_bits) << formato.r_desloc) |
           (reduzir((cor >> 8) & 0xFF, formato.g_bits) << formato.g_desloc) |
           (reduzir(cor & 0xFF, formato.b_bits) << formato.b_desloc);
}

/* Valor do pixel -> cor 0xRRGGBB (para salvar/restaurar o fundo). */
static unsigned int pixel_para_cor(unsigned int valor)
{
    unsigned int r = (valor >> formato.r_desloc) &
                     ((1u << formato.r_bits) - 1);
    unsigned int g = (valor >> formato.g_desloc) &
                     ((1u << formato.g_bits) - 1);
    unsigned int b = (valor >> formato.b_desloc) &
                     ((1u << formato.b_bits) - 1);

    return (ampliar(r, formato.r_bits) << 16) |
           (ampliar(g, formato.g_bits) << 8) |
           ampliar(b, formato.b_bits);
}

static void escrever_pixel(unsigned char *p, unsigned int cor)
{
    if (formato.bpp == 32)
        *(unsigned int *)p = cor_para_pixel(cor);
    else
        *(unsigned short *)p = (unsigned short)cor_para_pixel(cor);
}

static unsigned int ler_pixel(const unsigned char *p)
{
    if (formato.bpp == 32)
        return pixel_para_cor(*(const unsigned int *)p);
    return pixel_para_cor(*(const unsigned short *)p);
}

int grafica_pintar_preto(void)
{
    if (mapa.memoria == NULL) {
        int fd = open(DISPOSITIVO_FB, O_RDWR | O_CLOEXEC);
        if (fd < 0) {
            printf("grafica: não foi possível abrir %s\n", DISPOSITIVO_FB);
            return -1;
        }

        size_t tamanho = (size_t)tela.linha * tela.altura;
        unsigned char *memoria = mmap(NULL, tamanho, PROT_READ | PROT_WRITE,
                                      MAP_SHARED, fd, 0);
        if (memoria == MAP_FAILED) {
            printf("grafica: não foi possível mapear o framebuffer da UEFI\n");
            close(fd);
            return -1;
        }

        sombra = malloc(tamanho);
        if (sombra == NULL) {
            printf("grafica: sem memória para a sombra da tela\n");
            munmap(memoria, tamanho);
            close(fd);
            return -1;
        }

        mapa.memoria = memoria;
        mapa.tamanho = tamanho;
        mapa.fd = fd;
    }

    memset(sombra, 0, mapa.tamanho);
    memset(mapa.memoria, 0, mapa.tamanho);
    esquecer_sujo();
    return 0;
}

void grafica_fechar_tela(void)
{
    if (mapa.memoria == NULL)
        return;

    munmap(mapa.memoria, mapa.tamanho);
    close(mapa.fd);
    free(sombra);
    sombra = NULL;
    mapa.memoria = NULL;
    mapa.fd = -1;
    esquecer_sujo();
}

int grafica_largura(void)
{
    return (int)tela.largura;
}

int grafica_altura(void)
{
    return (int)tela.altura;
}

/* Escreve um pixel na cor informada (0xRRGGBB), se estiver na tela. */
static void grafica_pixel(int x, int y, unsigned int cor)
{
    if (sombra == NULL || x < 0 || y < 0 ||
        x >= (int)tela.largura || y >= (int)tela.altura)
        return;

    unsigned char *p = sombra + (size_t)y * tela.linha +
                       (size_t)x * (formato.bpp / 8);
    escrever_pixel(p, cor);
    marcar_sujo(x, y);
}

void grafica_ponto(int x, int y, unsigned int cor)
{
    grafica_pixel(x, y, cor);
}

unsigned int grafica_obter_ponto(int x, int y)
{
    if (sombra == NULL || x < 0 || y < 0 ||
        x >= (int)tela.largura || y >= (int)tela.altura)
        return 0;

    const unsigned char *p = sombra + (size_t)y * tela.linha +
                             (size_t)x * (formato.bpp / 8);
    return ler_pixel(p);
}

void grafica_retangulo(int x, int y, int largura, int altura, unsigned int cor)
{
    int x0 = x, y0 = y, x1 = x + largura, y1 = y + altura;
    int bpp = formato.bpp / 8;
    unsigned int valor;

    if (sombra == NULL || bpp == 0)
        return;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > (int)tela.largura)
        x1 = (int)tela.largura;
    if (y1 > (int)tela.altura)
        y1 = (int)tela.altura;
    if (x1 <= x0 || y1 <= y0)
        return;

    valor = cor_para_pixel(cor);
    for (int linha = y0; linha < y1; linha++) {
        unsigned char *p = sombra + (size_t)linha * tela.linha +
                           (size_t)x0 * bpp;
        for (int coluna = x0; coluna < x1; coluna++) {
            if (formato.bpp == 32)
                *(unsigned int *)p = valor;
            else
                *(unsigned short *)p = (unsigned short)valor;
            p += bpp;
        }
    }
    marcar_regiao(x0, y0, x1 - x0, y1 - y0);
}

void grafica_bolinha(int x, int y, int raio, unsigned int cor)
{
    for (int dy = -raio; dy <= raio; dy++)
        for (int dx = -raio; dx <= raio; dx++)
            if (dx * dx + dy * dy <= raio * raio)
                grafica_pixel(x + dx, y + dy, cor);
}

void grafica_copiar(int x_origem, int y_origem, int x_destino, int y_destino,
                    int largura, int altura)
{
    int bpp = formato.bpp / 8;

    if (sombra == NULL || bpp == 0 || largura <= 0 || altura <= 0)
        return;

    /* Recorta o retângulo para caber na tela, na origem e no destino. */
    if (x_origem < 0) {
        x_destino -= x_origem;
        largura += x_origem;
        x_origem = 0;
    }
    if (y_origem < 0) {
        y_destino -= y_origem;
        altura += y_origem;
        y_origem = 0;
    }
    if (x_destino < 0) {
        x_origem -= x_destino;
        largura += x_destino;
        x_destino = 0;
    }
    if (y_destino < 0) {
        y_origem -= y_destino;
        altura += y_destino;
        y_destino = 0;
    }
    if (x_origem + largura > (int)tela.largura)
        largura = (int)tela.largura - x_origem;
    if (y_origem + altura > (int)tela.altura)
        altura = (int)tela.altura - y_origem;
    if (x_destino + largura > (int)tela.largura)
        largura = (int)tela.largura - x_destino;
    if (y_destino + altura > (int)tela.altura)
        altura = (int)tela.altura - y_destino;
    if (largura <= 0 || altura <= 0)
        return;

    size_t bytes = (size_t)largura * (size_t)bpp;
    int para_baixo = y_destino > y_origem;

    /* As linhas são copiadas na ordem que nunca sobrescreve a origem
     * antes de ela ser lida (a cópia pode se sobrepor); dentro da linha,
     * o memmove cuida da sobreposição horizontal. */
    for (int i = 0; i < altura; i++) {
        int linha = para_baixo ? altura - 1 - i : i;
        unsigned char *origem = sombra +
            (size_t)(y_origem + linha) * tela.linha + (size_t)x_origem * bpp;
        unsigned char *destino = sombra +
            (size_t)(y_destino + linha) * tela.linha + (size_t)x_destino * bpp;

        memmove(destino, origem, bytes);
    }

    /* A origem também ficou suja: quem copia normalmente apaga as sobras
     * da área antiga logo depois. */
    marcar_regiao(x_destino, y_destino, largura, altura);
    marcar_regiao(x_origem, y_origem, largura, altura);
}

void grafica_apresentar(void)
{
    int x0, y0, x1, y1;
    size_t bpp, bytes;

    if (mapa.memoria == NULL || sombra == NULL)
        return;
    if (sujo.x1 <= sujo.x0 || sujo.y1 <= sujo.y0)
        return;

    x0 = sujo.x0 < 0 ? 0 : sujo.x0;
    y0 = sujo.y0 < 0 ? 0 : sujo.y0;
    x1 = sujo.x1 > (int)tela.largura ? (int)tela.largura : sujo.x1;
    y1 = sujo.y1 > (int)tela.altura ? (int)tela.altura : sujo.y1;
    esquecer_sujo();

    if (x1 <= x0 || y1 <= y0)
        return;

    /* Cópia sequencial por linha: no framebuffer (memória não cacheada em
     * hardware real) só há escrita, nunca leitura. */
    bpp = (size_t)(formato.bpp / 8);
    bytes = (size_t)(x1 - x0) * bpp;
    for (int linha = y0; linha < y1; linha++) {
        size_t inicio = (size_t)linha * tela.linha + (size_t)x0 * bpp;

        memcpy(mapa.memoria + inicio, sombra + inicio, bytes);
    }
}
