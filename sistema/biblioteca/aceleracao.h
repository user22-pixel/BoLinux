/* BoLinux - aceleração: recursos gráficos do sistema (libaceleracao.bib).
 *
 * Descobre o que o hardware e os drivers oferecem (DRM/KMS presente, GPU
 * com nó de renderização, buffers simples, atomic modesetting) e escolhe o
 * caminho de apresentação: troca de página pelo KMS (o scanout da GPU) com
 * a renderização por software como alternativa permanente.
 *
 * A renderização 2D do BoLinux é própria e roda na CPU; a aceleração
 * aproveita o que a GPU sabe fazer sem driver de espaço de usuário: exibir
 * a imagem final (KMS). Aceleração 3D/compute exigiria um driver de GPU no
 * espaço de usuário, fora do escopo desta biblioteca - a API já reporta
 * essa capacidade separadamente.
 *
 * Documentação: sistema/grafica/aceleracao/README.md
 */
#ifndef BOLINUX_ACELERACAO_H
#define BOLINUX_ACELERACAO_H

#include <stdint.h>

#define ACELERACAO_DRIVER_MAX 32

/* Recursos gráficos detectados no sistema. */
typedef struct {
    int disponivel;   /* DRM presente (há /dev/dri/card0) */
    int gpu;          /* há nó de renderização (GPU com driver no kernel) */
    int dumb;         /* buffers simples do KMS */
    int flip;         /* troca de página (scanout da GPU) */
    int atomic;       /* atomic modesetting */
    int software;     /* renderização por software: sempre disponível */
    char driver[ACELERACAO_DRIVER_MAX]; /* "i915", "amdgpu", "bochs-drm"... */
} Aceleracao;

/* Detecta os recursos abrindo o cartão DRM em "card" e conferindo o nó de
 * renderização "render" (caminhos podem ser NULL: usa os padrões).
 * Retorna 0 em sucesso e -1 sem DRM (o software continua disponível). */
int aceleracao_detectar(Aceleracao *a, const char *card, const char *render);

/* Nome do driver detectado ("software" quando não há DRM). */
const char *aceleracao_driver(const Aceleracao *a);

/* Resumo legível em uma linha (para logs e identificação). */
const char *aceleracao_resumo(const Aceleracao *a);

/* Existe caminho de hardware para apresentar a imagem? */
int aceleracao_tem_scanout(const Aceleracao *a);

#endif /* BOLINUX_ACELERACAO_H */
