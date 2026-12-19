/* BoLinux - gráfica: modo gráfico VGA com Bochs VBE (libgrafica.bib).
 *
 * Biblioteca do sistema, instalada em /bib/libgrafica.bib dentro do
 * BoLinux.img. Usada pelo servidor gráfico sergra.
 */
#ifndef BOLINUX_GRAFICA_H
#define BOLINUX_GRAFICA_H

/* Cores no formato do framebuffer (0xRRGGBB). */
#define GRAFICA_BRANCO 0xFFFFFFu
#define GRAFICA_PRETO  0x000000u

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

/* Desenha um retângulo preenchido. Pontos fora da tela são ignorados. */
void grafica_retangulo(int x, int y, int largura, int altura, unsigned int cor);

/* Desenha um único ponto na cor informada (0xRRGGBB). */
void grafica_ponto(int x, int y, unsigned int cor);

/* Cor atual de um ponto da tela (0 se o ponto estiver fora da tela
 * ou se a tela não estiver preparada para desenho). */
unsigned int grafica_obter_ponto(int x, int y);

#endif /* BOLINUX_GRAFICA_H */
