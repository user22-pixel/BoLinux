/* BoLinux - gráfica: modo gráfico VGA com Bochs VBE (libgrafica.bib).
 *
 * Biblioteca do sistema, instalada em /bib/libgrafica.bib dentro do
 * BoLinux.img. Usada pelo servidor gráfico sergra.
 */
#ifndef BOLINUX_GRAFICA_H
#define BOLINUX_GRAFICA_H

/* Cor branca no formato do framebuffer (0xRRGGBB). */
#define GRAFICA_BRANCO 0xFFFFFFu

/* Liga o modo gráfico (1366x768x32) pelo Bochs VBE. Retorna 0 em sucesso. */
int grafica_ligar(void);

/* Volta ao modo texto do console, restaurando os registradores do VGA. */
void grafica_desligar(void);

/* Prepara a área visível para desenho, mapeando o framebuffer, e pinta
 * tudo de preto. O mapa permanece aberto até grafica_fechar_tela.
 * Retorna 0 em sucesso. */
int grafica_pintar_preto(void);

/* Libera o mapa da tela aberto por grafica_pintar_preto. */
void grafica_fechar_tela(void);

/* Largura e altura visíveis, em pixels (largura é 0 antes de grafica_ligar). */
int grafica_largura(void);
int grafica_altura(void);

/* Desenha um círculo preenchido de raio "raio" centrado em (x, y),
 * na cor informada (0xRRGGBB). Pontos fora da tela são ignorados. */
void grafica_bolinha(int x, int y, int raio, unsigned int cor);

#endif /* BOLINUX_GRAFICA_H */
