/* BoLinux - compositor: combinação de superfícies (libcompositor.bib).
 *
 * Composição por região danificada: só o retângulo que mudou é redesenhado
 * (fundo + camadas em ordem), o que mantém a tela fluida mesmo em software.
 *
 * Documentação: sistema/grafica/compositor/README.md
 */
#include <string.h>

#include "compositor.h"

int compositor_iniciar(Compositor *c, BufferSuperficie *destino, uint32_t fundo)
{
    if (c == NULL || destino == NULL || destino->pixels == NULL)
        return -1;

    memset(c, 0, sizeof *c);
    c->destino = destino;
    c->fundo = fundo;
    return 0;
}

int compositor_adicionar(Compositor *c, BufferSuperficie *s,
                         int x, int y, int opacidade)
{
    if (c->total >= COMPOSITOR_MAX_CAMADAS || s == NULL)
        return -1;

    CompositorCamada *camada = &c->camadas[c->total];
    camada->superficie = s;
    camada->x = x;
    camada->y = y;
    camada->opacidade = opacidade < 0 ? 0 : (opacidade > 255 ? 255 : opacidade);
    camada->visivel = 1;

    compositor_danificar(c, x, y, s->largura, s->altura);
    return c->total++;
}

void compositor_remover(Compositor *c, int indice)
{
    if (indice < 0 || indice >= c->total)
        return;

    CompositorCamada *camada = &c->camadas[indice];
    compositor_danificar(c, camada->x, camada->y,
                         camada->superficie->largura, camada->superficie->altura);

    for (int i = indice; i + 1 < c->total; i++)
        c->camadas[i] = c->camadas[i + 1];
    c->total--;
}

void compositor_mover(Compositor *c, int indice, int x, int y)
{
    if (indice < 0 || indice >= c->total)
        return;

    CompositorCamada *camada = &c->camadas[indice];
    compositor_danificar(c, camada->x, camada->y,
                         camada->superficie->largura, camada->superficie->altura);
    camada->x = x;
    camada->y = y;
    compositor_danificar(c, x, y, camada->superficie->largura, camada->superficie->altura);
}

void compositor_elevar(Compositor *c, int indice)
{
    if (indice < 0 || indice >= c->total || indice == c->total - 1)
        return;

    CompositorCamada camada = c->camadas[indice];
    for (int i = indice; i + 1 < c->total; i++)
        c->camadas[i] = c->camadas[i + 1];
    c->camadas[c->total - 1] = camada;
}

void compositor_danificar(Compositor *c, int x, int y, int largura, int altura)
{
    BufferRetangulo r = { x, y, largura, altura };
    buffer_retangulo_juntar(&c->dano, &r);
    /* O dano nunca passa da tela. */
    buffer_recortar(c->destino, &c->dano);
}

void compositor_danificar_tudo(Compositor *c)
{
    c->dano.x = 0;
    c->dano.y = 0;
    c->dano.largura = c->destino->largura;
    c->dano.altura = c->destino->altura;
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

void compositor_compor(Compositor *c)
{
    BufferRetangulo dano = c->dano;

    if (dano.largura <= 0 || dano.altura <= 0)
        return;
    if (!buffer_recortar(c->destino, &dano))
        return;

    c->dano.largura = 0;
    c->dano.altura = 0;

    /* 1. Fundo. */
    buffer_preencher_retangulo(c->destino, dano.x, dano.y,
                              dano.largura, dano.altura, c->fundo);

    /* 2. Camadas de baixo para cima, cada uma recortada no dano. */
    for (int i = 0; i < c->total; i++) {
        const CompositorCamada *camada = &c->camadas[i];
        const BufferSuperficie *s = camada->superficie;

        if (!camada->visivel || s == NULL || camada->opacidade == 0)
            continue;

        BufferRetangulo area = { camada->x, camada->y,
                                 s->largura, s->altura };
        if (!buffer_recortar(c->destino, &area))
            continue;

        int x0 = area.x > dano.x ? area.x : dano.x;
        int y0 = area.y > dano.y ? area.y : dano.y;
        int x1 = area.x + area.largura < dano.x + dano.largura
                     ? area.x + area.largura : dano.x + dano.largura;
        int y1 = area.y + area.altura < dano.y + dano.altura
                     ? area.y + area.altura : dano.y + dano.altura;
        if (x1 <= x0 || y1 <= y0)
            continue;

        if (camada->opacidade == 255) {
            buffer_copiar_alfa(c->destino, x0, y0, s,
                               x0 - camada->x, y0 - camada->y,
                               x1 - x0, y1 - y0);
            continue;
        }

        for (int y = y0; y < y1; y++) {
            uint32_t *alvo = c->destino->pixels +
                (size_t)y * c->destino->passo + x0;
            const uint32_t *fonte = s->pixels +
                (size_t)(y - camada->y) * s->passo + (x0 - camada->x);
            for (int x = 0; x < x1 - x0; x++) {
                unsigned int alfa = (fonte[x] >> 24) * camada->opacidade / 255;
                if (alfa != 0)
                    alvo[x] = misturar(alvo[x], fonte[x], alfa);
            }
        }
    }
}
