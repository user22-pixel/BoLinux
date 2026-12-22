/* BoLinux - render: desenho 2D em superfícies (librender.bib).
 *
 * Primitivas de rasterização próprias sobre BufferSuperficie (ARGB8888):
 * pontos, linhas, retângulos, cantos arredondados, círculos, elipses,
 * polígonos preenchidos, gradientes e imagens com transparência.
 *
 * Todo desenho passa por um contexto (Render) que carrega a superfície de
 * destino, a cor atual e o retângulo de recorte - desenhar fora do recorte
 * é simplesmente ignorado, sem casos especiais nas primitivas.
 *
 * Documentação: sistema/grafica/render/README.md
 */
#ifndef BOLINUX_RENDER_H
#define BOLINUX_RENDER_H

#include <stdint.h>

#include "buffer.h"

/* Contexto de desenho: destino, recorte e cor padrão. */
typedef struct {
    BufferSuperficie *destino;
    BufferRetangulo recorte;
    uint32_t cor;
} Render;

/* Prepara o contexto para desenhar na superfície inteira. Retorna 0 em
 * sucesso. */
int render_iniciar(Render *r, BufferSuperficie *destino);

/* Restringe o desenho ao retângulo (interseção com o recorte atual). */
void render_recortar(Render *r, int x, int y, int largura, int altura);

/* Remove o recorte: volta a desenhar na superfície inteira. */
void render_sem_recorte(Render *r);

/* Define a cor usada pelas primitivas que não recebem cor. */
void render_cor(Render *r, uint32_t cor);

/* Ponto com mistura alfa pela transparência da cor. */
void render_ponto(Render *r, int x, int y, uint32_t cor);

/* Linha de (x0, y0) a (x1, y1) (algoritmo de Bresenham). */
void render_linha(Render *r, int x0, int y0, int x1, int y1, uint32_t cor);

/* Retângulo preenchido. */
void render_retangulo(Render *r, int x, int y, int largura, int altura,
                      uint32_t cor);

/* Contorno de retângulo com "espessura" pixels. */
void render_retangulo_contorno(Render *r, int x, int y, int largura,
                              int altura, int espessura, uint32_t cor);

/* Retângulo com cantos arredondados de raio "raio". */
void render_retangulo_arredondado(Render *r, int x, int y, int largura,
                                 int altura, int raio, uint32_t cor);

/* Círculo preenchido de centro (cx, cy) e raio. */
void render_circulo(Render *r, int cx, int cy, int raio, uint32_t cor);

/* Contorno de círculo com espessura. */
void render_circulo_contorno(Render *r, int cx, int cy, int raio,
                            int espessura, uint32_t cor);

/* Elipse preenchida centrada em (cx, cy). */
void render_elipse(Render *r, int cx, int cy, int raio_x, int raio_y,
                   uint32_t cor);

/* Polígono preenchido com "total" vértices (x, y alternados), por linhas
 * de varredura. */
void render_poligono(Render *r, const int *pontos, int total, uint32_t cor);

/* Gradiente vertical de "cor_inicio" (topo) a "cor_fim" (base). */
void render_gradiente_vertical(Render *r, int x, int y, int largura,
                              int altura, uint32_t cor_inicio, uint32_t cor_fim);

/* Gradiente horizontal. */
void render_gradiente_horizontal(Render *r, int x, int y, int largura,
                                int altura, uint32_t cor_inicio, uint32_t cor_fim);

/* Desenha a imagem inteira (ou parte dela, "origem") em (x, y), honrando a
 * transparência pixel a pixel. */
void render_imagem(Render *r, const BufferSuperficie *imagem,
                   int x, int y, int x_origem, int y_origem,
                   int largura, int altura);

/* Escala uma imagem vizinho-mais-próximo em "escala" (texto/ícones de
 * tamanhos diferentes). */
void render_imagem_escalada(Render *r, const BufferSuperficie *imagem,
                           int x, int y, int escala);

#endif /* BOLINUX_RENDER_H */
