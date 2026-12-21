/* BoLinux - gráfica: tela gráfica do sergra (libgrafica.bib).
 *
 * Usa o framebuffer que o firmware UEFI deixa pronto (/dev/fb0, efifb).
 *
 * Biblioteca do sistema, instalada em /bib/libgrafica.bib dentro do
 * BoLinux.img. Usada pelo servidor gráfico sergra.
 */
#ifndef BOLINUX_GRAFICA_H
#define BOLINUX_GRAFICA_H

/* Cores no formato do framebuffer (0xRRGGBB). */
#define GRAFICA_BRANCO 0xFFFFFFu
#define GRAFICA_PRETO  0x000000u

/* Liga a tela gráfica pelo framebuffer da UEFI (/dev/fb0). Retorna 0 em
 * sucesso. */
int grafica_ligar(void);

/* Encerra a tela gráfica. O console se redesenha sozinho quando o sergra
 * volta o terminal a KD_TEXT. */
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

/* Copia um retângulo já desenhado para outra posição (blit no
 * framebuffer). A origem e o destino podem se sobrepor. Pontos fora da
 * tela são recortados. */
void grafica_copiar(int x_origem, int y_origem, int x_destino, int y_destino,
                    int largura, int altura);

/* Cor atual de um ponto da tela (0 se o ponto estiver fora da tela
 * ou se a tela não estiver preparada para desenho). */
unsigned int grafica_obter_ponto(int x, int y);

/* Envia ao framebuffer o retângulo desenhado desde a última chamada.
 * Todo o desenho é feito numa sombra em RAM; chamar depois de cada lote
 * de eventos mantém a tela atualizada sem tocar no framebuffer em cada
 * pixel (em hardware real ele é memória não cacheada). */
void grafica_apresentar(void);

#endif /* BOLINUX_GRAFICA_H */
