/* BoLinux - fonte: caracteres 8x16 desenhados na janela do sergra.
 *
 * A fonte é a mesma do console de texto do kernel, obtida pelo ioctl
 * KDFONTOP; se o console não a fornecer, é lida direto da memória de
 * vídeo VGA. O desenho usa as primitivas da libgrafica.
 */
#ifndef BOLINUX_FONTE_H
#define BOLINUX_FONTE_H

#define FONTE_LARGURA 8
#define FONTE_ALTURA  16

/* Obtém a fonte do console. Retorna 0 em sucesso. */
int fonte_carregar(int fd_console);

/* Desenha "quantidade" caracteres de "texto" a partir de (x, y),
 * apenas os pontos acesos, na cor informada. */
void fonte_desenhar_texto(int x, int y, const char *texto, int quantidade,
                          unsigned int cor);

/* Desenha o glifo de índice "glifo" (0..255) da fonte. */
void fonte_desenhar_glifo(int x, int y, int glifo, unsigned int cor);

#endif /* BOLINUX_FONTE_H */
