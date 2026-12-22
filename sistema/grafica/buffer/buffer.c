/* BoLinux - buffer: superfícies de imagem (libbuffer.bib).
 *
 * Implementação própria: alocação, recorte, cópia com e sem mistura de
 * transparência, tudo sobre pixels ARGB8888 com passo configurável.
 *
 * Documentação: sistema/grafica/buffer/README.md
 */
#include <stdlib.h>
#include <string.h>

#include "buffer.h"

int buffer_criar(BufferSuperficie *s, int largura, int altura)
{
    if (s == NULL || largura <= 0 || altura <= 0)
        return -1;

    uint32_t *pixels = malloc((size_t)largura * (size_t)altura * sizeof *pixels);
    if (pixels == NULL)
        return -1;

    s->pixels = pixels;
    s->largura = largura;
    s->altura = altura;
    s->passo = largura;
    s->proprio = 1;
    buffer_preencher(s, BUFFER_PRETO);
    return 0;
}

int buffer_criar_de_memoria(BufferSuperficie *s, void *memoria, int largura,
                           int altura, int passo)
{
    if (s == NULL || memoria == NULL || largura <= 0 || altura <= 0 ||
        passo < largura)
        return -1;

    s->pixels = memoria;
    s->largura = largura;
    s->altura = altura;
    s->passo = passo;
    s->proprio = 0;
    return 0;
}

void buffer_destruir(BufferSuperficie *s)
{
    if (s == NULL)
        return;
    if (s->proprio)
        free(s->pixels);
    s->pixels = NULL;
    s->largura = 0;
    s->altura = 0;
    s->passo = 0;
    s->proprio = 0;
}

void buffer_preencher(BufferSuperficie *s, uint32_t cor)
{
    if (s == NULL || s->pixels == NULL)
        return;

    for (int y = 0; y < s->altura; y++) {
        uint32_t *linha = s->pixels + (size_t)y * s->passo;
        for (int x = 0; x < s->largura; x++)
            linha[x] = cor;
    }
}

void buffer_preencher_retangulo(BufferSuperficie *s, int x, int y,
                               int largura, int altura, uint32_t cor)
{
    if (s == NULL || s->pixels == NULL || largura <= 0 || altura <= 0)
        return;

    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + largura > s->largura ? s->largura : x + largura;
    int y1 = y + altura > s->altura ? s->altura : y + altura;

    for (int linha = y0; linha < y1; linha++) {
        uint32_t *p = s->pixels + (size_t)linha * s->passo + x0;
        for (int coluna = x0; coluna < x1; coluna++)
            *p++ = cor;
    }
}

uint32_t buffer_obter_pixel(const BufferSuperficie *s, int x, int y)
{
    if (s == NULL || s->pixels == NULL || x < 0 || y < 0 ||
        x >= s->largura || y >= s->altura)
        return 0;
    return s->pixels[(size_t)y * s->passo + x];
}

void buffer_definir_pixel(BufferSuperficie *s, int x, int y, uint32_t cor)
{
    if (s == NULL || s->pixels == NULL || x < 0 || y < 0 ||
        x >= s->largura || y >= s->altura)
        return;
    s->pixels[(size_t)y * s->passo + x] = cor;
}

int buffer_recortar(const BufferSuperficie *s, BufferRetangulo *r)
{
    if (r->x < 0) {
        r->largura += r->x;
        r->x = 0;
    }
    if (r->y < 0) {
        r->altura += r->y;
        r->y = 0;
    }
    if (r->x + r->largura > s->largura)
        r->largura = s->largura - r->x;
    if (r->y + r->altura > s->altura)
        r->altura = s->altura - r->y;
    return r->largura > 0 && r->altura > 0;
}

void buffer_retangulo_juntar(BufferRetangulo *a, const BufferRetangulo *b)
{
    if (b->largura <= 0 || b->altura <= 0)
        return;
    if (a->largura <= 0 || a->altura <= 0) {
        *a = *b;
        return;
    }

    int x0 = a->x < b->x ? a->x : b->x;
    int y0 = a->y < b->y ? a->y : b->y;
    int x1 = (a->x + a->largura) > (b->x + b->largura)
                 ? a->x + a->largura : b->x + b->largura;
    int y1 = (a->y + a->altura) > (b->y + b->altura)
                 ? a->y + a->altura : b->y + b->altura;

    a->x = x0;
    a->y = y0;
    a->largura = x1 - x0;
    a->altura = y1 - y0;
}

/* Área comum entre um retângulo pedido e uma superfície, nas coordenadas
 * da superfície. Devolve 1 se algo sobrou. */
static int recortar_em(const BufferSuperficie *s, int *x, int *y,
                       int *largura, int *altura)
{
    if (*x < 0) {
        *largura += *x;
        *x = 0;
    }
    if (*y < 0) {
        *altura += *y;
        *y = 0;
    }
    if (*x + *largura > s->largura)
        *largura = s->largura - *x;
    if (*y + *altura > s->altura)
        *altura = s->altura - *y;
    return *largura > 0 && *altura > 0;
}

void buffer_copiar(BufferSuperficie *destino, int x_destino, int y_destino,
                   const BufferSuperficie *origem, int x_origem, int y_origem,
                   int largura, int altura)
{
    if (destino == NULL || origem == NULL || destino->pixels == NULL ||
        origem->pixels == NULL || largura <= 0 || altura <= 0)
        return;

    /* Recorta na origem e no destino, ajustando o outro lado junto. */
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
    if (!recortar_em(destino, &x_destino, &y_destino, &largura, &altura) ||
        !recortar_em(origem, &x_origem, &y_origem, &largura, &altura))
        return;

    /* Sobreposição na mesma superfície: as linhas são copiadas na ordem
     * que nunca sobrescreve a origem antes de ela ser lida. */
    int para_baixo = destino == origem && y_destino > y_origem;
    size_t bytes = (size_t)largura * sizeof(uint32_t);

    for (int i = 0; i < altura; i++) {
        int linha = para_baixo ? altura - 1 - i : i;
        uint32_t *origem_linha = origem->pixels +
            (size_t)(y_origem + linha) * origem->passo + x_origem;
        uint32_t *destino_linha = destino->pixels +
            (size_t)(y_destino + linha) * destino->passo + x_destino;

        if (destino == origem)
            memmove(destino_linha, origem_linha, bytes);
        else
            memcpy(destino_linha, origem_linha, bytes);
    }
}

/* Mistura "frente" sobre "fundo" com alfa 0..255 (aritmética inteira). */
static uint32_t misturar(uint32_t fundo, uint32_t frente, unsigned int alfa)
{
    if (alfa == 0)
        return fundo;
    if (alfa == 255)
        return frente;

    unsigned int inverso = 255 - alfa;
    unsigned int r = (((frente >> 16) & 0xFF) * alfa +
                      ((fundo >> 16) & 0xFF) * inverso) / 255;
    unsigned int g = (((frente >> 8) & 0xFF) * alfa +
                      ((fundo >> 8) & 0xFF) * inverso) / 255;
    unsigned int b = ((frente & 0xFF) * alfa +
                      (fundo & 0xFF) * inverso) / 255;

    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

void buffer_copiar_alfa(BufferSuperficie *destino, int x_destino, int y_destino,
                        const BufferSuperficie *origem, int x_origem, int y_origem,
                        int largura, int altura)
{
    if (destino == NULL || origem == NULL || destino->pixels == NULL ||
        origem->pixels == NULL || largura <= 0 || altura <= 0)
        return;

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
    if (!recortar_em(destino, &x_destino, &y_destino, &largura, &altura) ||
        !recortar_em(origem, &x_origem, &y_origem, &largura, &altura))
        return;

    for (int i = 0; i < altura; i++) {
        const uint32_t *fonte = origem->pixels +
            (size_t)(y_origem + i) * origem->passo + x_origem;
        uint32_t *alvo = destino->pixels +
            (size_t)(y_destino + i) * destino->passo + x_destino;

        for (int x = 0; x < largura; x++) {
            unsigned int alfa = fonte[x] >> 24;
            if (alfa != 0)
                alvo[x] = misturar(alvo[x], fonte[x], alfa);
        }
    }
}

void buffer_misturar(BufferSuperficie *s, uint32_t cor)
{
    if (s == NULL || s->pixels == NULL)
        return;

    unsigned int alfa = cor >> 24;
    for (int y = 0; y < s->altura; y++) {
        uint32_t *linha = s->pixels + (size_t)y * s->passo;
        for (int x = 0; x < s->largura; x++)
            linha[x] = misturar(linha[x], cor, alfa);
    }
}
