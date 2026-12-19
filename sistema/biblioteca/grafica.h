/* BoLinux - gráfica: modo gráfico VGA com Bochs VBE (libgrafica.bib).
 *
 * Biblioteca do sistema, instalada em /bib/libgrafica.bib dentro do
 * BoLinux.img. Usada pelo servidor gráfico sergra.
 */
#ifndef BOLINUX_GRAFICA_H
#define BOLINUX_GRAFICA_H

/* Liga o modo gráfico (1366x768x32) pelo Bochs VBE. Retorna 0 em sucesso. */
int grafica_ligar(void);

/* Volta ao modo texto do console, restaurando os registradores do VGA. */
void grafica_desligar(void);

/* Pinta a área visível de preto no framebuffer. Retorna 0 em sucesso. */
int grafica_pintar_preto(void);

#endif /* BOLINUX_GRAFICA_H */
