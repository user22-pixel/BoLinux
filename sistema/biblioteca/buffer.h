/* BoLinux - buffer: superfícies de imagem (libbuffer.bib).
 *
 * Uma superfície é um retângulo de pixels ARGB8888 (0xAARRGGBB) em memória,
 * com largura, altura e passo próprios. É a base de todas as outras
 * bibliotecas gráficas: o render desenha nelas, o compositor as combina, o
 * texto escreve nelas e o servidor gráfico entrega a final ao DRM/KMS.
 *
 * A biblioteca administra a memória das superfícies (criação, destruição,
 * recorte e cópia com ou sem transparência) sem depender de nenhuma
 * biblioteca externa.
 *
 * Documentação: sistema/grafica/buffer/README.md
 */
#ifndef BOLINUX_BUFFER_H
#define BOLINUX_BUFFER_H

#include <stddef.h>
#include <stdint.h>

/* Cor ARGB8888: 0xAARRGGBB. */
#define BUFFER_ALFA_OPACO 0xFFu
#define BUFFER_PRETO      0xFF000000u
#define BUFFER_BRANCO     0xFFFFFFFFu

/* Retângulo inteiro; vazio quando largura ou altura são <= 0. */
typedef struct {
    int x, y, largura, altura;
} BufferRetangulo;

/* Superfície de pixels ARGB8888, com passo em pixels (linhas podem ter
 * folga, o que permite desenhar direto num buffer do DRM/KMS). */
typedef struct {
    uint32_t *pixels;
    int largura;
    int altura;
    int passo;      /* distância entre o início de duas linhas, em pixels */
    int proprio;    /* 1 = a memória foi alocada por esta biblioteca */
} BufferSuperficie;

/* Cria uma superfície preta opaca de "largura" x "altura". Retorna 0 em
 * sucesso e -1 sem memória. */
int buffer_criar(BufferSuperficie *s, int largura, int altura);

/* Usa memória já existente (ex.: o mapa de um buffer do DRM) como
 * superfície. "passo" é em pixels. Retorna 0 em sucesso. */
int buffer_criar_de_memoria(BufferSuperficie *s, void *memoria, int largura,
                           int altura, int passo);

/* Libera a superfície (só a memória alocada por buffer_criar). */
void buffer_destruir(BufferSuperficie *s);

/* Preenche a superfície inteira com "cor". */
void buffer_preencher(BufferSuperficie *s, uint32_t cor);

/* Preenche o retângulo (recortado para a superfície). */
void buffer_preencher_retangulo(BufferSuperficie *s, int x, int y,
                               int largura, int altura, uint32_t cor);

/* Cor de um pixel (conta o passo); 0 fora da superfície. */
uint32_t buffer_obter_pixel(const BufferSuperficie *s, int x, int y);

/* Escreve um pixel; ignora pontos fora da superfície. */
void buffer_definir_pixel(BufferSuperficie *s, int x, int y, uint32_t cor);

/* Copia "largura" x "altura" pixels da origem para o destino (substituindo
 * os do destino). Origem e destino podem se sobrepor na mesma superfície.
 * O retângulo é recortado nas duas. */
void buffer_copiar(BufferSuperficie *destino, int x_destino, int y_destino,
                   const BufferSuperficie *origem, int x_origem, int y_origem,
                   int largura, int altura);

/* Como buffer_copiar, mas misturando pela transparência de cada pixel da
 * origem sobre o destino (alfa 0..255). */
void buffer_copiar_alfa(BufferSuperficie *destino, int x_destino, int y_destino,
                        const BufferSuperficie *origem, int x_origem, int y_origem,
                        int largura, int altura);

/* Mistura uma cor com transparência sobre a superfície inteira. */
void buffer_misturar(BufferSuperficie *s, uint32_t cor);

/* Recorta um retângulo à área da superfície; devolve 1 se sobrou algo. */
int buffer_recortar(const BufferSuperficie *s, BufferRetangulo *r);

/* Junta dois retângulos (caixa envolvente). */
void buffer_retangulo_juntar(BufferRetangulo *a, const BufferRetangulo *b);

#endif /* BOLINUX_BUFFER_H */
