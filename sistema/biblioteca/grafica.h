/* BoLinux - gráfica: tela gráfica do BoLinux (libgrafica.bib).
 *
 * Mecanismo principal: DRM/KMS (/dev/dri/card0) - o kernel detecta a GPU,
 * carrega o driver, inicializa o controlador gráfico e configura a
 * resolução do monitor. O desenho é feito numa superfície sombra em RAM
 * (ARGB8888) e apresentado por troca de página (page flip) do KMS.
 *
 * Alternativa de compatibilidade: framebuffer (/dev/fb0, fbdev) quando não
 * há DRM - o mesmo caminho do BoLinux anterior.
 *
 * Biblioteca do sistema, instalada em /bib/libgrafica.bib dentro do
 * BoLinux.img. Usada pelo servidor gráfico sergra.
 *
 * Documentação: wiki/interface-grafica.md e wiki/estrutura.md
 */
#ifndef BOLINUX_GRAFICA_H
#define BOLINUX_GRAFICA_H

#include "buffer.h"

/* Cores no formato da API (0xRRGGBB; o alfa é sempre opaco). */
#define GRAFICA_BRANCO 0xFFFFFFu
#define GRAFICA_PRETO  0x000000u

/* Mecanismo de vídeo em uso. */
enum {
    GRAFICA_VIDEO_NENHUM = 0,
    GRAFICA_VIDEO_DRM,
    GRAFICA_VIDEO_FBDEV
};

/* Liga a tela gráfica: DRM/KMS primeiro, framebuffer de compatibilidade
 * depois. Retorna 0 em sucesso. */
int grafica_ligar(void);

/* Encerra a tela gráfica, restaurando o modo de vídeo original. */
void grafica_desligar(void);

/* Prepara a área visível para desenho (sombra em RAM) e pinta tudo de
 * preto. O mapa permanece aberto até grafica_fechar_tela. Retorna 0 em
 * sucesso. */
int grafica_pintar_preto(void);

/* Libera a tela aberta por grafica_pintar_preto. */
void grafica_fechar_tela(void);

/* Largura e altura visíveis, em pixels (0 antes de grafica_ligar). */
int grafica_largura(void);
int grafica_altura(void);

/* Desenha um círculo preenchido de raio "raio" centrado em (x, y),
 * na cor informada (0xRRGGBB). Pontos fora da tela são ignorados. */
void grafica_bolinha(int x, int y, int raio, unsigned int cor);

/* Desenha um retângulo preenchido. Pontos fora da tela são ignorados. */
void grafica_retangulo(int x, int y, int largura, int altura, unsigned int cor);

/* Desenha um único ponto na cor informada (0xRRGGBB). */
void grafica_ponto(int x, int y, unsigned int cor);

/* Copia um retângulo já desenhado para outra posição (blit na superfície
 * atual). A origem e o destino podem se sobrepor. Pontos fora da tela são
 * recortados. */
void grafica_copiar(int x_origem, int y_origem, int x_destino, int y_destino,
                    int largura, int altura);

/* Cor atual de um ponto da tela (0 se o ponto estiver fora da tela
 * ou se a tela não estiver preparada para desenho). */
unsigned int grafica_obter_ponto(int x, int y);

/* Envia ao vídeo o retângulo desenhado desde a última chamada (troca de
 * página no KMS; cópia no framebuffer de compatibilidade). */
void grafica_apresentar(void);

/* Marca um retângulo como alterado na tela: usado por quem escreve na
 * superfície da tela por fora das primitivas desta biblioteca (o
 * compositor, por exemplo). */
void grafica_marcar_dano(int x, int y, int largura, int altura);

/* --- Superfícies e monitores ------------------------------------------- */

/* Mecanismo em uso (GRAFICA_VIDEO_*). */
int grafica_video(void);

/* Nome do driver de vídeo ("bochs-drm", "i915", "amdgpu", "nouveau",
 * "efifb"...). */
const char *grafica_driver(void);

/* Monitores/connectors detectados pelo KMS. */
int grafica_total_monitores(void);
int grafica_monitor(int indice, const char **nome, int *largura, int *altura,
                    int *conectado);

/* Superfície de desenho atual (a tela, quando nenhum destino foi
 * definido). */
BufferSuperficie *grafica_superficie(void);

/* Redireciona o desenho para outra superfície. As coordenadas passam a ser
 * relativas ao canto (deslocamento_x, deslocamento_y) dela - útil para
 * desenhar uma janela em sua própria superfície. Com destino NULL volta a
 * desenhar na tela. Retorna 0 em sucesso. */
int grafica_definir_destino(BufferSuperficie *destino,
                           int deslocamento_x, int deslocamento_y);

#endif /* BOLINUX_GRAFICA_H */
