/* BoLinux - aceleração: recursos gráficos do sistema (libaceleracao.bib).
 *
 * Documentação: sistema/grafica/aceleracao/README.md
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "../nucleo/drm-uapi.h"
#include "aceleracao.h"

static int existe(const char *caminho)
{
    return access(caminho, F_OK) == 0;
}

const char *aceleracao_driver(const Aceleracao *a)
{
    return a->driver[0] != '\0' ? a->driver : "software";
}

const char *aceleracao_resumo(const Aceleracao *a)
{
    static char resumo[160];

    snprintf(resumo, sizeof resumo,
             "%s%s%s%s%s (renderização por software disponível)",
             a->driver[0] ? a->driver : "sem DRM",
             a->gpu ? ", GPU" : "",
             a->dumb ? ", buffers" : "",
             a->flip ? ", scanout" : "",
             a->atomic ? ", atomic" : "");
    return resumo;
}

int aceleracao_tem_scanout(const Aceleracao *a)
{
    return a->disponivel && a->flip;
}

int aceleracao_detectar(Aceleracao *a, const char *card, const char *render)
{
    memset(a, 0, sizeof *a);
    a->software = 1;

    const char *caminho_card = card != NULL ? card : "/dev/dri/card0";
    const char *caminho_render = render != NULL ? render : "/dev/dri/renderD128";

    int fd = open(caminho_card, O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return -1;

    struct drm_version versao;
    char nome[ACELERACAO_DRIVER_MAX];
    memset(&versao, 0, sizeof versao);
    memset(nome, 0, sizeof nome);
    versao.name = nome;
    versao.name_len = sizeof nome - 1;

    if (ioctl(fd, DRM_IOCTL_VERSION, &versao) == 0 && versao.name_len > 0) {
        nome[versao.name_len] = '\0';
        snprintf(a->driver, sizeof a->driver, "%s", nome);
    }

    struct drm_get_cap capacidade;
    memset(&capacidade, 0, sizeof capacidade);
    capacidade.capability = DRM_CAP_DUMB_BUFFER;
    if (ioctl(fd, DRM_IOCTL_GET_CAP, &capacidade) == 0)
        a->dumb = capacidade.value != 0;

    memset(&capacidade, 0, sizeof capacidade);
    capacidade.capability = DRM_CAP_ATOMIC;
    if (ioctl(fd, DRM_IOCTL_GET_CAP, &capacidade) == 0)
        a->atomic = capacidade.value != 0;

    close(fd);

    a->disponivel = 1;
    a->gpu = existe(caminho_render);
    /* A troca de página é parte do KMS básico: existe quando há buffers. */
    a->flip = a->dumb;
    return 0;
}
