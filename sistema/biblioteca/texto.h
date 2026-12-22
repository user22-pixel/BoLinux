/* BoLinux - texto: organização, medida e desenho de texto (libtexto.bib).
 *
 * Trabalha junto com a libfonte (glifos) e a librender (pixels):
 * decodifica UTF-8, mede a largura de uma linha, desenha texto com recorte,
 * conta colunas e quebra linhas em uma largura máxima.
 *
 * Documentação: sistema/grafica/texto/README.md
 */
#ifndef BOLINUX_TEXTO_H
#define BOLINUX_TEXTO_H

#include <stdint.h>

#include "fonte.h"
#include "render.h"

/* Próximo code point de um texto UTF-8, avançando o ponteiro. Bytes
 * inválidos viram o próprio byte (Latin-1), sem consumir os vizinhos. */
uint32_t texto_decodificar(const unsigned char **p);

/* Quantidade de code points (caracteres) de um texto UTF-8. */
int texto_caracteres(const char *utf8);

/* Largura em pixels de uma linha de texto (fonte de largura fixa). */
int texto_medir(const Fonte *f, const char *utf8);

/* Largura em pixels sem passar de "limite" (útil para recortes). */
int texto_medir_limitado(const Fonte *f, const char *utf8, int limite);

/* Desenha um único glifo (índice da fonte) em (x, y). */
void texto_desenhar_glifo(Render *r, const Fonte *f, int x, int y,
                         int glifo, uint32_t cor);

/* Desenha o texto a partir de (x, y) (canto superior esquerdo do primeiro
 * glifo), em uma linha, sem passar do recorte do contexto. */
void texto_desenhar(Render *r, const Fonte *f, int x, int y,
                    const char *utf8, uint32_t cor);

/* Como texto_desenhar, mas para no limite horizontal (exclusivo). */
void texto_desenhar_limitado(Render *r, const Fonte *f, int x, int y,
                             const char *utf8, uint32_t cor, int limite);

/* Desenha texto com várias linhas ('\n'): devolve a altura ocupada. */
int texto_desenhar_multilinha(Render *r, const Fonte *f, int x, int y,
                             const char *utf8, uint32_t cor, int limite);

/* Quebra o texto em linhas de até "largura_maxima" pixels, desenhando cada
 * uma (quebra em espaços quando possível). Devolve a altura ocupada. */
int texto_desenhar_quebrado(Render *r, const Fonte *f, int x, int y,
                           const char *utf8, uint32_t cor,
                           int largura_maxima, int limite_vertical);

/* Desenha o texto centralizado no retângulo (x, y, largura, altura). */
void texto_desenhar_centralizado(Render *r, const Fonte *f, int x, int y,
                                int largura, int altura, const char *utf8,
                                uint32_t cor);

#endif /* BOLINUX_TEXTO_H */
