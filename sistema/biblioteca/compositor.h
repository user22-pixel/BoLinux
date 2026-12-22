/* BoLinux - compositor: combinação de superfícies (libcompositor.bib).
 *
 * Mantém uma pilha de camadas (superfícies com posição, ordem e opacidade)
 * sobre um destino e compõe apenas a região danificada - a área que mudou
 * desde a última composição. É o coração do servidor gráfico: cada janela é
 * uma camada e a tela final é o destino.
 *
 * Documentação: sistema/grafica/compositor/README.md
 */
#ifndef BOLINUX_COMPOSITOR_H
#define BOLINUX_COMPOSITOR_H

#include <stdint.h>

#include "buffer.h"

#define COMPOSITOR_MAX_CAMADAS 32

/* Uma camada do compositor: superfície + posição + opacidade global. */
typedef struct {
    BufferSuperficie *superficie;
    int x, y;
    int opacidade;   /* 0..255, multiplicada pela transparência de cada pixel */
    int visivel;
} CompositorCamada;

/* O compositor: destino, camadas e região danificada pendente. */
typedef struct {
    BufferSuperficie *destino;
    CompositorCamada camadas[COMPOSITOR_MAX_CAMADAS];
    int total;
    BufferRetangulo dano;
    uint32_t fundo;  /* cor do fundo da tela */
} Compositor;

/* Prepara o compositor para compor no destino. Retorna 0 em sucesso. */
int compositor_iniciar(Compositor *c, BufferSuperficie *destino, uint32_t fundo);

/* Adiciona uma camada no topo. Devolve o índice (ou -1 sem espaço). */
int compositor_adicionar(Compositor *c, BufferSuperficie *s,
                         int x, int y, int opacidade);

/* Remove a camada (as acima descem uma posição). */
void compositor_remover(Compositor *c, int indice);

/* Move a camada e marca a área antiga e a nova como danificadas. */
void compositor_mover(Compositor *c, int indice, int x, int y);

/* Traz a camada para o topo da pilha. */
void compositor_elevar(Compositor *c, int indice);

/* Marca um retângulo como danificado (será recomposto). */
void compositor_danificar(Compositor *c, int x, int y, int largura, int altura);

/* Marca a tela inteira. */
void compositor_danificar_tudo(Compositor *c);

/* Compõe a região danificada: fundo + camadas de baixo para cima. */
void compositor_compor(Compositor *c);

#endif /* BOLINUX_COMPOSITOR_H */
