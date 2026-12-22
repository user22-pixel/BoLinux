/* BoLinux - fonte: caracteres 8x16 desenhados na janela do sergra.
 *
 * A fonte é a mesma do console do kernel, obtida pelo ioctl KDFONTOP.
 * O mapa unicode do console (GIO_UNIMAP) diz qual glifo corresponde a cada
 * code point; sem ele, code points abaixo de 256 usam o próprio valor.
 * O desenho usa as primitivas da libgrafica.
 */
#ifndef BOLINUX_FONTE_H
#define BOLINUX_FONTE_H

#include <stdint.h>

#define FONTE_LARGURA 8
#define FONTE_ALTURA  16

/* Obtém a fonte do console. Retorna 0 em sucesso. */
int fonte_carregar(int fd_console);

/* Obtém do console a tabela unicode -> glifo (GIO_UNIMAP). Sem ela, a
 * fonte continua funcionando para Latin-1. */
void fonte_carregar_mapa(int fd_console);

/* Glifo da fonte para um code point; -1 quando não há como desenhar. */
int fonte_glifo(uint32_t c);

/* Desenha "quantidade" caracteres de "texto" a partir de (x, y),
 * apenas os pontos acesos, na cor informada. */
void fonte_desenhar_texto(int x, int y, const char *texto, int quantidade,
                          unsigned int cor);

/* Desenha o glifo de índice "glifo" (0..255) da fonte. */
void fonte_desenhar_glifo(int x, int y, int glifo, unsigned int cor);

/* Desenha texto UTF-8 a partir de (x, y) sem passar de "limite" pixels
 * (limite exclusivo). Code points sem glifo são pulados, mantendo a
 * coluna reservada. */
void fonte_desenhar_utf8(int x, int y, const char *texto, unsigned int cor,
                         int limite);

/* Colunas ocupadas por um texto UTF-8 (bytes de continuação não contam). */
int fonte_colunas_utf8(const char *texto);

#endif /* BOLINUX_FONTE_H */
