/* BoLinux - render: desenho 2D em superfícies (librender.bib).
 *
 * Rasterização própria: Bresenham para linhas e círculos, algoritmo do
 * ponto médio para elipses, varredura por linhas para polígonos, interpolação
 * inteira para gradientes e mistura alfa pixel a pixel.
 *
 * Documentação: sistema/grafica/render/README.md
 */
#include <string.h>

#include "render.h"

/* Ponto dentro do recorte atual? */
static int dentro(const Render *r, int x, int y)
{
    return x >= r->recorte.x && y >= r->recorte.y &&
           x < r->recorte.x + r->recorte.largura &&
           y < r->recorte.y + r->recorte.altura;
}

/* Mistura "frente" sobre "fundo" com alfa 0..255. */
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

int render_iniciar(Render *r, BufferSuperficie *destino)
{
    if (r == NULL || destino == NULL || destino->pixels == NULL)
        return -1;

    r->destino = destino;
    r->recorte.x = 0;
    r->recorte.y = 0;
    r->recorte.largura = destino->largura;
    r->recorte.altura = destino->altura;
    r->cor = BUFFER_BRANCO;
    return 0;
}

void render_recortar(Render *r, int x, int y, int largura, int altura)
{
    BufferRetangulo novo = { x, y, largura, altura };

    if (!buffer_recortar(r->destino, &novo)) {
        r->recorte.largura = 0;
        r->recorte.altura = 0;
        return;
    }

    int x0 = r->recorte.x > novo.x ? r->recorte.x : novo.x;
    int y0 = r->recorte.y > novo.y ? r->recorte.y : novo.y;
    int x1 = r->recorte.x + r->recorte.largura < novo.x + novo.largura
                 ? r->recorte.x + r->recorte.largura : novo.x + novo.largura;
    int y1 = r->recorte.y + r->recorte.altura < novo.y + novo.altura
                 ? r->recorte.y + r->recorte.altura : novo.y + novo.altura;

    r->recorte.x = x0;
    r->recorte.y = y0;
    r->recorte.largura = x1 > x0 ? x1 - x0 : 0;
    r->recorte.altura = y1 > y0 ? y1 - y0 : 0;
}

void render_sem_recorte(Render *r)
{
    r->recorte.x = 0;
    r->recorte.y = 0;
    r->recorte.largura = r->destino->largura;
    r->recorte.altura = r->destino->altura;
}

void render_cor(Render *r, uint32_t cor)
{
    r->cor = cor;
}

void render_ponto(Render *r, int x, int y, uint32_t cor)
{
    if (!dentro(r, x, y))
        return;

    uint32_t *p = r->destino->pixels + (size_t)y * r->destino->passo + x;
    unsigned int alfa = cor >> 24;

    if (alfa == 255)
        *p = cor;
    else if (alfa != 0)
        *p = misturar(*p, cor, alfa);
}

void render_linha(Render *r, int x0, int y0, int x1, int y1, uint32_t cor)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int erro = dx - dy;

    for (;;) {
        render_ponto(r, x0, y0, cor);
        if (x0 == x1 && y0 == y1)
            break;
        int dobro = 2 * erro;
        if (dobro > -dy) {
            erro -= dy;
            x0 += sx;
        }
        if (dobro < dx) {
            erro += dx;
            y0 += sy;
        }
    }
}

void render_retangulo(Render *r, int x, int y, int largura, int altura,
                      uint32_t cor)
{
    if (largura <= 0 || altura <= 0)
        return;

    int x0 = x < r->recorte.x ? r->recorte.x : x;
    int y0 = y < r->recorte.y ? r->recorte.y : y;
    int x1 = x + largura;
    int y1 = y + altura;
    int limite_x = r->recorte.x + r->recorte.largura;
    int limite_y = r->recorte.y + r->recorte.altura;

    if (x1 > limite_x)
        x1 = limite_x;
    if (y1 > limite_y)
        y1 = limite_y;
    if (x1 <= x0 || y1 <= y0)
        return;

    unsigned int alfa = cor >> 24;

    for (int linha = y0; linha < y1; linha++) {
        uint32_t *p = r->destino->pixels + (size_t)linha * r->destino->passo + x0;

        if (alfa == 255) {
            for (int coluna = x0; coluna < x1; coluna++)
                *p++ = cor;
        } else if (alfa != 0) {
            for (int coluna = x0; coluna < x1; coluna++, p++)
                *p = misturar(*p, cor, alfa);
        }
    }
}

void render_retangulo_contorno(Render *r, int x, int y, int largura,
                              int altura, int espessura, uint32_t cor)
{
    if (espessura <= 0)
        return;

    render_retangulo(r, x, y, largura, espessura, cor);
    render_retangulo(r, x, y + altura - espessura, largura, espessura, cor);
    render_retangulo(r, x, y, espessura, altura, cor);
    render_retangulo(r, x + largura - espessura, y, espessura, altura, cor);
}

void render_retangulo_arredondado(Render *r, int x, int y, int largura,
                                 int altura, int raio, uint32_t cor)
{
    if (raio <= 0) {
        render_retangulo(r, x, y, largura, altura, cor);
        return;
    }
    if (raio * 2 > largura)
        raio = largura / 2;
    if (raio * 2 > altura)
        raio = altura / 2;

    render_retangulo(r, x + raio, y, largura - 2 * raio, altura, cor);
    render_retangulo(r, x, y + raio, raio, altura - 2 * raio, cor);
    render_retangulo(r, x + largura - raio, y + raio, raio, altura - 2 * raio, cor);

    for (int dy = -raio; dy <= raio; dy++) {
        for (int dx = -raio; dx <= raio; dx++) {
            if (dx * dx + dy * dy > raio * raio)
                continue;
            render_ponto(r, x + raio + dx, y + raio + dy, cor);
            render_ponto(r, x + largura - raio - 1 + dx, y + raio + dy, cor);
            render_ponto(r, x + raio + dx, y + altura - raio - 1 + dy, cor);
            render_ponto(r, x + largura - raio - 1 + dx,
                         y + altura - raio - 1 + dy, cor);
        }
    }
}

void render_circulo(Render *r, int cx, int cy, int raio, uint32_t cor)
{
    if (raio < 0)
        return;

    for (int dy = -raio; dy <= raio; dy++) {
        int meia = 0;
        /* Meia-largura da linha do círculo: maior dx com dx² + dy² <= raio². */
        int excesso = raio * raio - dy * dy;
        while ((meia + 1) * (meia + 1) <= excesso)
            meia++;
        render_retangulo(r, cx - meia, cy + dy, meia * 2 + 1, 1, cor);
    }
}

void render_circulo_contorno(Render *r, int cx, int cy, int raio,
                            int espessura, uint32_t cor)
{
    if (raio < 0 || espessura <= 0)
        return;

    int interno = raio - espessura;
    if (interno < 0)
        interno = 0;

    for (int dy = -raio; dy <= raio; dy++) {
        int externo = 0, dentro_linha = 0;
        int excesso = raio * raio - dy * dy;
        while ((externo + 1) * (externo + 1) <= excesso)
            externo++;
        int excesso_interno = interno * interno - dy * dy;
        if (excesso_interno > 0) {
            while ((dentro_linha + 1) * (dentro_linha + 1) <= excesso_interno)
                dentro_linha++;
        }

        if (dentro_linha > 0)
            render_retangulo(r, cx - externo, cy + dy,
                             externo - dentro_linha, 1, cor);
        else
            render_retangulo(r, cx - externo, cy + dy, externo * 2 + 1, 1, cor);
        if (dentro_linha > 0)
            render_retangulo(r, cx + dentro_linha + 1, cy + dy,
                             externo - dentro_linha, 1, cor);
    }
}

void render_elipse(Render *r, int cx, int cy, int raio_x, int raio_y,
                   uint32_t cor)
{
    if (raio_x < 0 || raio_y < 0)
        return;

    for (int dy = -raio_y; dy <= raio_y; dy++) {
        /* Meia-largura: rx * sqrt(1 - dy²/ry²), sem ponto flutuante. */
        long long numerador = (long long)raio_x * raio_x *
                              ((long long)raio_y * raio_y - (long long)dy * dy);
        long long denominador = (long long)raio_y * raio_y;
        if (denominador == 0)
            continue;
        int meia = 0;
        while ((long long)(meia + 1) * (meia + 1) * denominador <= numerador)
            meia++;
        render_retangulo(r, cx - meia, cy + dy, meia * 2 + 1, 1, cor);
    }
}

void render_poligono(Render *r, const int *pontos, int total, uint32_t cor)
{
    if (total < 3)
        return;

    int menor_y = pontos[1], maior_y = pontos[1];
    for (int i = 1; i < total; i++) {
        int y = pontos[i * 2 + 1];
        if (y < menor_y)
            menor_y = y;
        if (y > maior_y)
            maior_y = y;
    }

    if (menor_y < r->recorte.y)
        menor_y = r->recorte.y;
    if (maior_y >= r->recorte.y + r->recorte.altura)
        maior_y = r->recorte.y + r->recorte.altura - 1;

    for (int y = menor_y; y <= maior_y; y++) {
        int cruzamentos[64];
        int total_cruzamentos = 0;

        for (int i = 0; i < total; i++) {
            int x0 = pontos[i * 2], y0 = pontos[i * 2 + 1];
            int j = (i + 1) % total;
            int x1 = pontos[j * 2], y1 = pontos[j * 2 + 1];

            if ((y0 <= y && y1 > y) || (y1 <= y && y0 > y)) {
                int x = x0 + (int)((long long)(y - y0) * (x1 - x0) / (y1 - y0));
                if (total_cruzamentos < 64)
                    cruzamentos[total_cruzamentos++] = x;
            }
        }

        /* Ordena os cruzamentos e preenche os pares (regra par-ímpar). */
        for (int i = 1; i < total_cruzamentos; i++) {
            int valor = cruzamentos[i], j = i - 1;
            while (j >= 0 && cruzamentos[j] > valor) {
                cruzamentos[j + 1] = cruzamentos[j];
                j--;
            }
            cruzamentos[j + 1] = valor;
        }

        for (int i = 0; i + 1 < total_cruzamentos; i += 2) {
            int inicio = cruzamentos[i], fim = cruzamentos[i + 1];
            if (inicio < r->recorte.x)
                inicio = r->recorte.x;
            if (fim > r->recorte.x + r->recorte.largura)
                fim = r->recorte.x + r->recorte.largura;
            if (fim > inicio)
                render_retangulo(r, inicio, y, fim - inicio, 1, cor);
        }
    }
}

/* Canais de uma cor, para a interpolação dos gradientes. */
static uint32_t interpolar(uint32_t inicio, uint32_t fim, int passo, int total)
{
    if (total <= 1)
        return inicio;

    unsigned int a = (inicio >> 24) + (int)((long long)((fim >> 24) - (inicio >> 24)) * passo / (total - 1));
    unsigned int r = ((inicio >> 16) & 0xFF) + (int)((long long)(((fim >> 16) & 0xFF) - ((inicio >> 16) & 0xFF)) * passo / (total - 1));
    unsigned int g = ((inicio >> 8) & 0xFF) + (int)((long long)(((fim >> 8) & 0xFF) - ((inicio >> 8) & 0xFF)) * passo / (total - 1));
    unsigned int b = (inicio & 0xFF) + (int)((long long)((fim & 0xFF) - (inicio & 0xFF)) * passo / (total - 1));

    return (a << 24) | (r << 16) | (g << 8) | b;
}

void render_gradiente_vertical(Render *r, int x, int y, int largura,
                              int altura, uint32_t cor_inicio, uint32_t cor_fim)
{
    for (int i = 0; i < altura; i++)
        render_retangulo(r, x, y + i, largura, 1,
                         interpolar(cor_inicio, cor_fim, i, altura));
}

void render_gradiente_horizontal(Render *r, int x, int y, int largura,
                                int altura, uint32_t cor_inicio, uint32_t cor_fim)
{
    for (int i = 0; i < largura; i++)
        render_retangulo(r, x + i, y, 1, altura,
                         interpolar(cor_inicio, cor_fim, i, largura));
}

void render_imagem(Render *r, const BufferSuperficie *imagem,
                   int x, int y, int x_origem, int y_origem,
                   int largura, int altura)
{
    if (imagem == NULL || imagem->pixels == NULL)
        return;

    if (x_origem < 0) {
        x -= x_origem;
        largura += x_origem;
        x_origem = 0;
    }
    if (y_origem < 0) {
        y -= y_origem;
        altura += y_origem;
        y_origem = 0;
    }
    if (x_origem + largura > imagem->largura)
        largura = imagem->largura - x_origem;
    if (y_origem + altura > imagem->altura)
        altura = imagem->altura - y_origem;
    if (largura <= 0 || altura <= 0)
        return;

    for (int i = 0; i < altura; i++) {
        const uint32_t *linha = imagem->pixels +
            (size_t)(y_origem + i) * imagem->passo + x_origem;
        for (int j = 0; j < largura; j++)
            render_ponto(r, x + j, y + i, linha[j]);
    }
}

void render_imagem_escalada(Render *r, const BufferSuperficie *imagem,
                           int x, int y, int escala)
{
    if (escala <= 0)
        return;
    if (escala == 1) {
        render_imagem(r, imagem, x, y, 0, 0, imagem->largura, imagem->altura);
        return;
    }

    for (int i = 0; i < imagem->altura * escala; i++) {
        int origem_y = i / escala;
        const uint32_t *linha = imagem->pixels +
            (size_t)origem_y * imagem->passo;
        for (int j = 0; j < imagem->largura * escala; j++)
            render_ponto(r, x + j, y + i, linha[j / escala]);
    }
}
