/* BoLinux - gráfica: tela gráfica do BoLinux (libgrafica.bib).
 *
 * Mecanismo principal: DRM/KMS. O kernel detecta a GPU, carrega o driver,
 * inicializa o controlador e configura a resolução do monitor; esta
 * biblioteca enumera os recursos, escolhe o monitor conectado e o modo
 * preferido, cria buffers com DRM_IOCTL_MODE_CREATE_DUMB e apresenta por
 * troca de página (DRM_IOCTL_MODE_PAGE_FLIP). Ao sair, restaura o modo
 * original - nenhuma tela preta ou modo perdido.
 *
 * Alternativa de compatibilidade: framebuffer /dev/fb0 (fbdev), o caminho
 * antigo, quando não há DRM.
 *
 * Todo o desenho acontece numa superfície sombra em RAM (ARGB8888) e só a
 * região alterada é enviada ao vídeo na apresentação.
 *
 * Documentação: wiki/interface-grafica.md e wiki/estrutura.md
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <linux/fb.h>

#include "../nucleo/drm-uapi.h"
#include "aceleracao.h"
#include "buffer.h"
#include "grafica.h"
#include "render.h"

#define CARTAO_DRM     "/dis/dri/card0"
#define CARTAO_DRM_ALT "/dev/dri/card0"
#define DISPOSITIVO_FB "/dis/fb0"
#define DISPOSITIVO_FB_ALT "/dev/fb0"

#define MAX_MONITORES 8

/* Um monitor (connector) detectado pelo KMS. */
typedef struct {
    uint32_t id;
    char nome[32];
    int largura, altura;   /* modo preferido/maior */
    int conectado;
} Monitor;

/* Um buffer de imagem do KMS (dumb buffer + framebuffer). */
typedef struct {
    uint32_t fb;
    uint32_t handle;
    uint32_t passo;       /* bytes por linha */
    uint64_t tamanho;
    void *mapa;
} DrmBuffer;

/* Estado geral do vídeo. */
static struct {
    int video;                        /* GRAFICA_VIDEO_* */
    int largura, altura;
    char driver[32];

    BufferSuperficie tela;            /* sombra da tela em ARGB8888 */
    BufferSuperficie *destino;        /* alvo atual do desenho */
    int desloc_x, desloc_y;            /* canto da superfície na tela */
    BufferRetangulo sujo;             /* região alterada desde a apresentação */

    Aceleracao aceleracao;

    Monitor monitores[MAX_MONITORES];
    int total_monitores;

    /* Caminho fbdev (compatibilidade). */
    int fb_fd;
    unsigned char *fb_memoria;
    size_t fb_tamanho;
    struct fb_var_screeninfo fb_var;
    struct fb_fix_screeninfo fb_fix;

    /* Caminho DRM/KMS. */
    int drm_fd;
    char drm_caminho[128];
    uint32_t drm_crtc;
    uint32_t drm_conector;
    struct drm_mode_modeinfo drm_modo;
    struct drm_mode_crtc drm_salvo;
    int drm_salvo_valido;
    DrmBuffer drm_buffers[2];
    int drm_frente, drm_tras;
    int drm_flip_pendente;
    /* Dano que cada buffer ainda não recebeu desde que foi exibido: ao
     * apresentar, o buffer de trás recebe a união disso com o dano atual
     * (nunca fica com o quadro de duas apresentações atrás). */
    BufferRetangulo drm_pendente[2];
} estado;

/* -------------------------------------------------------------------------
 * Utilidades
 * ------------------------------------------------------------------------- */

/* Cor da API (0xRRGGBB) -> ARGB opaco. */
static uint32_t cor_argb(unsigned int cor)
{
    return 0xFF000000u | (cor & 0xFFFFFFu);
}

static void esquecer_sujo(void)
{
    estado.sujo.x = 0;
    estado.sujo.y = 0;
    estado.sujo.largura = 0;
    estado.sujo.altura = 0;
}

/* Marca uma região da TELA como alterada (superfícies de janela não
 * contam: quem cuida delas é o compositor). */
static void marcar_dano(int x, int y, int largura, int altura)
{
    BufferRetangulo r;

    if (estado.destino != &estado.tela || largura <= 0 || altura <= 0)
        return;

    r.x = x;
    r.y = y;
    r.largura = largura;
    r.altura = altura;
    buffer_retangulo_juntar(&estado.sujo, &r);
    buffer_recortar(&estado.tela, &estado.sujo);
}

/* Contexto de desenho na superfície atual, com o deslocamento aplicado. */
static int preparar_render(Render *r)
{
    if (estado.destino == NULL || estado.destino->pixels == NULL)
        return -1;
    return render_iniciar(r, estado.destino);
}

/* -------------------------------------------------------------------------
 * DRM/KMS
 * ------------------------------------------------------------------------- */

static const char *nome_do_conector(uint32_t tipo)
{
    switch (tipo) {
    case 1:  return "VGA";
    case 2:  return "DVI-I";
    case 3:  return "DVI-D";
    case 4:  return "DVI-A";
    case 5:  return "Composite";
    case 6:  return "SVIDEO";
    case 7:  return "LVDS";
    case 8:  return "Componente";
    case 9:  return "DIN";
    case 10: return "DP";
    case 11: return "HDMI-A";
    case 12: return "HDMI-B";
    case 13: return "TV";
    case 14: return "eDP";
    case 15: return "Virtual";
    case 16: return "DSI";
    case 17: return "DPI";
    case 18: return "Writeback";
    case 19: return "SPI";
    case 20: return "USB";
    default: return "Monitor";
    }
}

/* Abre um cartão DRM e toma o controle (mestre) do KMS. */
static int drm_abrir_caminho(const char *caminho)
{
    int fd = open(caminho, O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return -1;

    /* Sem outro mestre (o console não é mestre do DRM). */
    if (ioctl(fd, DRM_IOCTL_SET_MASTER, 0) != 0 && errno != EINVAL) {
        /* Continua: alguns drivers dispensam o pedido. */
    }
    return fd;
}

/* Lê nome do driver por DRM_IOCTL_VERSION. */
static void drm_identidade(void)
{
    struct drm_version versao;
    char nome[32];

    memset(&versao, 0, sizeof versao);
    memset(nome, 0, sizeof nome);
    versao.name = nome;
    versao.name_len = sizeof nome - 1;

    if (ioctl(estado.drm_fd, DRM_IOCTL_VERSION, &versao) == 0 && versao.name_len > 0) {
        nome[versao.name_len] = '\0';
        snprintf(estado.driver, sizeof estado.driver, "%s", nome);
    } else {
        snprintf(estado.driver, sizeof estado.driver, "drm");
    }
}

/* Enumera conectores, registra os monitores e escolhe o primeiro
 * conectado com modos. Devolve 0 em sucesso. */
static int drm_escolher_monitor(void)
{
    struct drm_mode_card_res recursos;
    memset(&recursos, 0, sizeof recursos);

    if (ioctl(estado.drm_fd, DRM_IOCTL_MODE_GETRESOURCES, &recursos) != 0)
        return -1;

    uint32_t total_conectores = recursos.count_connectors;
    uint32_t total_crtcs = recursos.count_crtcs;
    if (total_conectores == 0 || total_crtcs == 0)
        return -1;

    uint32_t *ids_conectores = calloc(total_conectores, sizeof *ids_conectores);
    uint32_t *ids_crtcs = calloc(total_crtcs, sizeof *ids_crtcs);
    if (ids_conectores == NULL || ids_crtcs == NULL) {
        free(ids_conectores);
        free(ids_crtcs);
        return -1;
    }

    memset(&recursos, 0, sizeof recursos);
    recursos.connector_id_ptr = (uint64_t)(uintptr_t)ids_conectores;
    recursos.crtc_id_ptr = (uint64_t)(uintptr_t)ids_crtcs;
    recursos.count_connectors = total_conectores;
    recursos.count_crtcs = total_crtcs;

    if (ioctl(estado.drm_fd, DRM_IOCTL_MODE_GETRESOURCES, &recursos) != 0) {
        free(ids_conectores);
        free(ids_crtcs);
        return -1;
    }

    int escolhido = -1;
    for (uint32_t i = 0; i < recursos.count_connectors &&
                        estado.total_monitores < MAX_MONITORES; i++) {
        struct drm_mode_get_connector conector;
        memset(&conector, 0, sizeof conector);
        conector.connector_id = ids_conectores[i];

        if (ioctl(estado.drm_fd, DRM_IOCTL_MODE_GETCONNECTOR, &conector) != 0)
            continue;

        uint32_t total_modos = conector.count_modes;
        uint32_t total_codificadores = conector.count_encoders;
        struct drm_mode_modeinfo *modos = NULL;
        uint32_t *codificadores = NULL;

        if (total_modos > 0) {
            modos = calloc(total_modos, sizeof *modos);
            conector.modes_ptr = (uint64_t)(uintptr_t)modos;
            conector.count_modes = total_modos;
        }
        if (total_codificadores > 0) {
            codificadores = calloc(total_codificadores, sizeof *codificadores);
            conector.encoders_ptr = (uint64_t)(uintptr_t)codificadores;
            conector.count_encoders = total_codificadores;
        }

        /* Sem as propriedades do conector: os vetores não são usados. */
        conector.count_props = 0;
        conector.props_ptr = 0;
        conector.prop_values_ptr = 0;

        int lido = ioctl(estado.drm_fd, DRM_IOCTL_MODE_GETCONNECTOR, &conector) == 0;

        Monitor *m = &estado.monitores[estado.total_monitores];
        m->id = ids_conectores[i];
        snprintf(m->nome, sizeof m->nome, "%s-%u",
                 nome_do_conector(conector.connector_type),
                 conector.connector_type_id);
        m->conectado = lido && conector.connection == DRM_MODE_CONNECTED;

        /* Modo preferido (ou o maior) do monitor. */
        if (m->conectado && modos != NULL) {
            const struct drm_mode_modeinfo *melhor = &modos[0];
            for (uint32_t k = 0; k < total_modos; k++) {
                if (modos[k].type & DRM_MODE_TYPE_PREFERRED) {
                    melhor = &modos[k];
                    break;
                }
                if ((long)modos[k].hdisplay * modos[k].vdisplay >
                    (long)melhor->hdisplay * melhor->vdisplay)
                    melhor = &modos[k];
            }
            m->largura = melhor->hdisplay;
            m->altura = melhor->vdisplay;
        }
        estado.total_monitores++;

        if (escolhido < 0 && m->conectado && modos != NULL && total_modos > 0) {
            escolhido = i;
            estado.drm_conector = ids_conectores[i];
            estado.drm_modo = modos[0];
            for (uint32_t k = 0; k < total_modos; k++)
                if (modos[k].type & DRM_MODE_TYPE_PREFERRED) {
                    estado.drm_modo = modos[k];
                    break;
                }

            /* Codificador do conector -> CRTC (ou o primeiro possível). */
            struct drm_mode_get_encoder codificador;
            memset(&codificador, 0, sizeof codificador);
            codificador.encoder_id = conector.encoder_id;
            uint32_t crtc = 0;
            if (conector.encoder_id != 0 &&
                ioctl(estado.drm_fd, DRM_IOCTL_MODE_GETENCODER, &codificador) == 0) {
                crtc = codificador.crtc_id;
                if (crtc == 0) {
                    for (int bit = 0; bit < 32; bit++)
                        if (codificador.possible_crtcs & (1u << bit)) {
                            crtc = ids_crtcs[bit];
                            break;
                        }
                }
            }
            if (crtc == 0)
                crtc = ids_crtcs[0];
            estado.drm_crtc = crtc;
        }

        free(modos);
        free(codificadores);
    }

    free(ids_conectores);
    free(ids_crtcs);

    if (escolhido < 0)
        return -1;

    estado.largura = estado.drm_modo.hdisplay;
    estado.altura = estado.drm_modo.vdisplay;
    return 0;
}

/* Cria um dumb buffer com framebuffer associado. */
static int drm_criar_buffer(DrmBuffer *b, int largura, int altura)
{
    struct drm_mode_create_dumb criar;
    memset(&criar, 0, sizeof criar);
    criar.width = (uint32_t)largura;
    criar.height = (uint32_t)altura;
    criar.bpp = 32;

    if (ioctl(estado.drm_fd, DRM_IOCTL_MODE_CREATE_DUMB, &criar) != 0)
        return -1;

    b->handle = criar.handle;
    b->passo = criar.pitch;
    b->tamanho = criar.size;

    struct drm_mode_map_dumb mapear;
    memset(&mapear, 0, sizeof mapear);
    mapear.handle = criar.handle;
    if (ioctl(estado.drm_fd, DRM_IOCTL_MODE_MAP_DUMB, &mapear) != 0)
        return -1;

    b->mapa = mmap(NULL, criar.size, PROT_READ | PROT_WRITE, MAP_SHARED,
                   estado.drm_fd, (off_t)mapear.offset);
    if (b->mapa == MAP_FAILED) {
        b->mapa = NULL;
        return -1;
    }

    struct drm_mode_fb_cmd framebuffer;
    memset(&framebuffer, 0, sizeof framebuffer);
    framebuffer.width = (uint32_t)largura;
    framebuffer.height = (uint32_t)altura;
    framebuffer.pitch = criar.pitch;
    framebuffer.bpp = 32;
    framebuffer.depth = 24;
    framebuffer.handle = criar.handle;

    if (ioctl(estado.drm_fd, DRM_IOCTL_MODE_ADDFB, &framebuffer) != 0)
        return -1;
    b->fb = framebuffer.fb_id;

    memset(b->mapa, 0, criar.size);
    return 0;
}

static void drm_destruir_buffer(DrmBuffer *b)
{
    if (b->fb != 0)
        ioctl(estado.drm_fd, DRM_IOCTL_MODE_RMFB, &b->fb);
    if (b->mapa != NULL)
        munmap(b->mapa, b->tamanho);
    if (b->handle != 0) {
        struct drm_mode_destroy_dumb destruir = { .handle = b->handle };
        ioctl(estado.drm_fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destruir);
    }
    memset(b, 0, sizeof *b);
}

/* Aplica o modo escolhido no CRTC. */
static int drm_aplicar_modo(uint32_t fb)
{
    struct drm_mode_crtc crtc;
    memset(&crtc, 0, sizeof crtc);
    crtc.crtc_id = estado.drm_crtc;
    crtc.fb_id = fb;
    crtc.mode = estado.drm_modo;
    crtc.mode_valid = 1;
    crtc.count_connectors = 1;
    crtc.set_connectors_ptr = (uint64_t)(uintptr_t)&estado.drm_conector;

    return ioctl(estado.drm_fd, DRM_IOCTL_MODE_SETCRTC, &crtc) == 0 ? 0 : -1;
}

/* Liga o caminho DRM/KMS completo, procurando o cartão certo entre
 * /dis/dri/card* (o vkms virtual e placas sem monitor conectado ficam de
 * fora). Retorna 0 em sucesso. */
static int drm_ligar(void)
{
    static const char *pastas[] = { "/dis/dri", "/dev/dri" };

    for (size_t pasta = 0; pasta < sizeof pastas / sizeof pastas[0]; pasta++) {
        for (int numero = 0; numero < 8; numero++) {
            char caminho[128];
            snprintf(caminho, sizeof caminho, "%s/card%d", pastas[pasta], numero);

            estado.total_monitores = 0;
            estado.drm_fd = drm_abrir_caminho(caminho);
            if (estado.drm_fd < 0)
                break; /* não há mais cartões nesta pasta */
            snprintf(estado.drm_caminho, sizeof estado.drm_caminho, "%s", caminho);

            drm_identidade();

            /* O KMS virtual de testes não tem tela de verdade. */
            if (strcmp(estado.driver, "vkms") == 0) {
                close(estado.drm_fd);
                estado.drm_fd = -1;
                continue;
            }

            if (drm_escolher_monitor() != 0) {
                fprintf(stderr, "grafica: %s (%s) sem monitor conectado\n",
                        caminho, estado.driver);
                close(estado.drm_fd);
                estado.drm_fd = -1;
                continue;
            }

            /* Guarda o modo atual para restaurar ao sair. */
            struct drm_mode_crtc salvo;
            memset(&salvo, 0, sizeof salvo);
            salvo.crtc_id = estado.drm_crtc;
            if (ioctl(estado.drm_fd, DRM_IOCTL_MODE_GETCRTC, &salvo) == 0) {
                estado.drm_salvo = salvo;
                estado.drm_salvo_valido = 1;
            }

            if (drm_criar_buffer(&estado.drm_buffers[0],
                                 estado.largura, estado.altura) != 0) {
                fprintf(stderr, "grafica: %s (%s) sem buffers do KMS\n",
                        caminho, estado.driver);
                goto falha;
            }
            if (drm_criar_buffer(&estado.drm_buffers[1],
                                 estado.largura, estado.altura) != 0) {
                fprintf(stderr, "grafica: %s (%s) sem buffers do KMS\n",
                        caminho, estado.driver);
                goto falha;
            }

            if (drm_aplicar_modo(estado.drm_buffers[0].fb) != 0) {
                fprintf(stderr, "grafica: %s (%s): aplicar o modo falhou: %s\n",
                        caminho, estado.driver, strerror(errno));
                goto falha;
            }

            estado.drm_frente = 0;
            estado.drm_tras = 1;
            estado.drm_flip_pendente = 0;
            return 0;

        falha:
            drm_destruir_buffer(&estado.drm_buffers[0]);
            drm_destruir_buffer(&estado.drm_buffers[1]);
            close(estado.drm_fd);
            estado.drm_fd = -1;
        }
    }

    return -1;
}

/* Espera o fim da última troca de página. "bloqueante" decide se espera
 * para sempre ou só até 100 ms (fluxo normal não trava o servidor). */
static void drm_esperar_flip(int bloqueante)
{
    if (!estado.drm_flip_pendente)
        return;

    struct pollfd espera = { .fd = estado.drm_fd, .events = POLLIN };
    int limite = bloqueante ? -1 : 100;

    while (estado.drm_flip_pendente) {
        int pronto = poll(&espera, 1, limite);
        if (pronto <= 0)
            return;

        unsigned char eventos[512];
        ssize_t lidos = read(estado.drm_fd, eventos, sizeof eventos);
        if (lidos <= 0)
            return;

        ssize_t posicao = 0;
        while (posicao + (ssize_t)sizeof(struct drm_event) <= lidos) {
            const struct drm_event *ev = (const struct drm_event *)(eventos + posicao);
            if (ev->length < sizeof(struct drm_event) ||
                posicao + ev->length > lidos)
                break;
            if (ev->type == DRM_EVENT_FLIP_COMPLETE)
                estado.drm_flip_pendente = 0;
            posicao += ev->length;
        }
    }
}

/* Copia o retângulo da sombra para um buffer do KMS (XRGB8888). */
static void drm_copiar_retangulo(DrmBuffer *b, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y < y1; y++) {
        const uint32_t *origem = estado.tela.pixels +
            (size_t)y * estado.tela.passo + x0;
        uint32_t *destino = (uint32_t *)((unsigned char *)b->mapa +
            (size_t)y * b->passo + (size_t)x0 * 4);
        memcpy(destino, origem, (size_t)(x1 - x0) * 4);
    }
}

/* Apresenta a região danificada no vídeo DRM. */
static void drm_apresentar(void)
{
    BufferRetangulo copiar = estado.sujo;
    buffer_retangulo_juntar(&copiar, &estado.drm_pendente[estado.drm_tras]);
    buffer_recortar(&estado.tela, &copiar);

    int x0 = copiar.x, y0 = copiar.y;
    int x1 = x0 + copiar.largura, y1 = y0 + copiar.altura;

    if (x1 <= x0 || y1 <= y0)
        return;

    drm_copiar_retangulo(&estado.drm_buffers[estado.drm_tras], x0, y0, x1, y1);
    estado.drm_pendente[estado.drm_tras].largura = 0;
    estado.drm_pendente[estado.drm_tras].altura = 0;

    struct drm_mode_crtc_page_flip flip;
    memset(&flip, 0, sizeof flip);
    flip.crtc_id = estado.drm_crtc;
    flip.fb_id = estado.drm_buffers[estado.drm_tras].fb;
    flip.flags = DRM_MODE_PAGE_FLIP_EVENT;

    if (ioctl(estado.drm_fd, DRM_IOCTL_MODE_PAGE_FLIP, &flip) != 0) {
        if (errno == EBUSY) {
            /* A troca anterior ainda não terminou: espera e tenta de novo. */
            drm_esperar_flip(1);
            if (ioctl(estado.drm_fd, DRM_IOCTL_MODE_PAGE_FLIP, &flip) != 0) {
                /* Último recurso: desenha no buffer visível e marca sujo. */
                drm_copiar_retangulo(&estado.drm_buffers[estado.drm_frente],
                                     x0, y0, x1, y1);
                struct drm_clip_rect recorte = { x0, y0, x1, y1 };
                struct drm_mode_fb_dirty_cmd sujo;
                memset(&sujo, 0, sizeof sujo);
                sujo.fb_id = estado.drm_buffers[estado.drm_frente].fb;
                sujo.num_clips = 1;
                sujo.clips_ptr = (uint64_t)(uintptr_t)&recorte;
                ioctl(estado.drm_fd, DRM_IOCTL_MODE_DIRTYFB, &sujo);
                /* O buffer de trás não recebeu nada: mantém o pendente. */
                estado.drm_pendente[estado.drm_tras] = copiar;
                return;
            }
        } else {
            /* Driver sem troca de página: copia para o buffer visível. */
            drm_copiar_retangulo(&estado.drm_buffers[estado.drm_frente],
                                 x0, y0, x1, y1);
            struct drm_clip_rect recorte = { x0, y0, x1, y1 };
            struct drm_mode_fb_dirty_cmd sujo;
            memset(&sujo, 0, sizeof sujo);
            sujo.fb_id = estado.drm_buffers[estado.drm_frente].fb;
            sujo.num_clips = 1;
            sujo.clips_ptr = (uint64_t)(uintptr_t)&recorte;
            ioctl(estado.drm_fd, DRM_IOCTL_MODE_DIRTYFB, &sujo);
            /* O buffer de trás não recebeu nada: mantém o pendente. */
            estado.drm_pendente[estado.drm_tras] = copiar;
            return;
        }
    }

    estado.drm_flip_pendente = 1;
    drm_esperar_flip(0);
    int troca = estado.drm_frente;
    estado.drm_frente = estado.drm_tras;
    estado.drm_tras = troca;
    /* O buffer que saiu da tela só voltará a ser exibido depois de receber
     * tudo o que mudou neste quadro. */
    estado.drm_pendente[estado.drm_tras] = estado.sujo;
}

/* Restaura o modo original e libera o DRM. */
static void drm_desligar(void)
{
    if (estado.drm_fd < 0)
        return;

    drm_esperar_flip(1);

    if (estado.drm_salvo_valido) {
        struct drm_mode_crtc original = estado.drm_salvo;

        if (original.fb_id != 0 && original.mode_valid) {
            struct drm_mode_crtc crtc;
            memset(&crtc, 0, sizeof crtc);
            crtc.crtc_id = estado.drm_crtc;
            crtc.fb_id = original.fb_id;
            crtc.mode = original.mode;
            crtc.mode_valid = 1;
            crtc.count_connectors = 1;
            crtc.set_connectors_ptr = (uint64_t)(uintptr_t)&estado.drm_conector;
            ioctl(estado.drm_fd, DRM_IOCTL_MODE_SETCRTC, &crtc);
        } else {
            struct drm_mode_crtc crtc;
            memset(&crtc, 0, sizeof crtc);
            crtc.crtc_id = estado.drm_crtc;
            ioctl(estado.drm_fd, DRM_IOCTL_MODE_SETCRTC, &crtc);
        }
    }

    drm_destruir_buffer(&estado.drm_buffers[0]);
    drm_destruir_buffer(&estado.drm_buffers[1]);

    ioctl(estado.drm_fd, DRM_IOCTL_DROP_MASTER, 0);
    close(estado.drm_fd);
    estado.drm_fd = -1;
}

/* -------------------------------------------------------------------------
 * Framebuffer (alternativa de compatibilidade)
 * ------------------------------------------------------------------------- */

/* Formato de pixel do framebuffer. */
static struct {
    int bpp;
    unsigned int r_desloc, r_bits;
    unsigned int g_desloc, g_bits;
    unsigned int b_desloc, b_bits;
    int direto;
} formato;

static int fbdev_ligar(void)
{
    int fd = open(DISPOSITIVO_FB, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        fd = open(DISPOSITIVO_FB_ALT, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;

    struct fb_fix_screeninfo fixo;
    struct fb_var_screeninfo variavel;
    memset(&fixo, 0, sizeof fixo);
    memset(&variavel, 0, sizeof variavel);

    if (ioctl(fd, FBIOGET_FSCREENINFO, &fixo) != 0 ||
        ioctl(fd, FBIOGET_VSCREENINFO, &variavel) != 0) {
        close(fd);
        return -1;
    }
    close(fd);

    if (variavel.bits_per_pixel != 16 && variavel.bits_per_pixel != 32)
        return -1;
    if (fixo.line_length == 0 || variavel.xres == 0 || variavel.yres == 0)
        return -1;

    formato.bpp = variavel.bits_per_pixel;
    formato.r_desloc = variavel.red.offset;
    formato.r_bits = variavel.red.length;
    formato.g_desloc = variavel.green.offset;
    formato.g_bits = variavel.green.length;
    formato.b_desloc = variavel.blue.offset;
    formato.b_bits = variavel.blue.length;

    if (formato.r_bits == 0 || formato.g_bits == 0 || formato.b_bits == 0)
        return -1;

    formato.direto = formato.bpp == 32 &&
                     formato.r_bits == 8 && formato.g_bits == 8 &&
                     formato.b_bits == 8 &&
                     formato.r_desloc == 16 && formato.g_desloc == 8 &&
                     formato.b_desloc == 0;

    estado.largura = variavel.xres;
    estado.altura = variavel.yres;
    estado.fb_fd = -1;
    estado.fb_memoria = NULL;
    estado.fb_tamanho = (size_t)fixo.line_length * variavel.yres;

    snprintf(estado.driver, sizeof estado.driver, "fbdev");
    return 0;
}

/* 8 bits de cor -> campo do pixel (ex.: 5 bits no RGB565). */
static unsigned int reduzir(unsigned int cor, unsigned int bits)
{
    return cor >> (8 - bits);
}

/* Cor ARGB -> valor do pixel no formato do framebuffer. */
static unsigned int fb_pixel(uint32_t argb)
{
    if (formato.direto)
        return argb;

    return (reduzir((argb >> 16) & 0xFF, formato.r_bits) << formato.r_desloc) |
           (reduzir((argb >> 8) & 0xFF, formato.g_bits) << formato.g_desloc) |
           (reduzir(argb & 0xFF, formato.b_bits) << formato.b_desloc);
}

/* Copia o retângulo da sombra para o framebuffer nativo. */
static void fbdev_copiar_retangulo(int x0, int y0, int x1, int y1)
{
    int bytes = formato.bpp / 8;

    for (int y = y0; y < y1; y++) {
        const uint32_t *origem = estado.tela.pixels + (size_t)y * estado.tela.passo + x0;
        unsigned char *destino = estado.fb_memoria +
            (size_t)y * estado.fb_fix.line_length + (size_t)x0 * bytes;

        for (int x = x0; x < x1; x++) {
            unsigned int valor = fb_pixel(*origem++);
            if (bytes == 4)
                *(unsigned int *)destino = valor;
            else
                *(unsigned short *)destino = (unsigned short)valor;
            destino += bytes;
        }
    }
}

/* -------------------------------------------------------------------------
 * API pública
 * ------------------------------------------------------------------------- */

int grafica_ligar(void)
{
    memset(&estado, 0, sizeof estado);
    estado.drm_fd = -1;
    estado.fb_fd = -1;

    if (drm_ligar() == 0) {
        estado.video = GRAFICA_VIDEO_DRM;
        aceleracao_detectar(&estado.aceleracao, estado.drm_caminho, NULL);
        return 0;
    }

    if (fbdev_ligar() == 0) {
        estado.video = GRAFICA_VIDEO_FBDEV;
        return 0;
    }

    estado.video = GRAFICA_VIDEO_NENHUM;
    return -1;
}

void grafica_desligar(void)
{
    if (estado.video == GRAFICA_VIDEO_DRM)
        drm_desligar();
    estado.video = GRAFICA_VIDEO_NENHUM;
}

int grafica_pintar_preto(void)
{
    if (estado.video == GRAFICA_VIDEO_NENHUM)
        return -1;

    if (estado.tela.pixels == NULL) {
        if (buffer_criar(&estado.tela, estado.largura, estado.altura) != 0)
            return -1;
    }

    buffer_preencher(&estado.tela, BUFFER_PRETO);
    estado.destino = &estado.tela;
    estado.desloc_x = 0;
    estado.desloc_y = 0;
    esquecer_sujo();

    if (estado.video == GRAFICA_VIDEO_FBDEV) {
        if (estado.fb_memoria == NULL) {
            int fd = open(DISPOSITIVO_FB, O_RDWR | O_CLOEXEC);
            if (fd < 0)
                fd = open(DISPOSITIVO_FB_ALT, O_RDWR | O_CLOEXEC);
            if (fd < 0)
                return -1;

            if (ioctl(fd, FBIOGET_FSCREENINFO, &estado.fb_fix) != 0 ||
                ioctl(fd, FBIOGET_VSCREENINFO, &estado.fb_var) != 0) {
                close(fd);
                return -1;
            }

            estado.fb_tamanho = (size_t)estado.fb_fix.line_length * estado.fb_var.yres;
            void *memoria = mmap(NULL, estado.fb_tamanho, PROT_READ | PROT_WRITE,
                                 MAP_SHARED, fd, 0);
            if (memoria == MAP_FAILED) {
                close(fd);
                return -1;
            }

            estado.fb_fd = fd;
            estado.fb_memoria = memoria;
        }
        memset(estado.fb_memoria, 0, estado.fb_tamanho);
    } else {
        for (int i = 0; i < 2; i++)
            if (estado.drm_buffers[i].mapa != NULL)
                memset(estado.drm_buffers[i].mapa, 0, estado.drm_buffers[i].tamanho);
    }

    return 0;
}

void grafica_fechar_tela(void)
{
    estado.destino = NULL;
    buffer_destruir(&estado.tela);

    if (estado.fb_memoria != NULL) {
        munmap(estado.fb_memoria, estado.fb_tamanho);
        estado.fb_memoria = NULL;
    }
    if (estado.fb_fd >= 0) {
        close(estado.fb_fd);
        estado.fb_fd = -1;
    }
    esquecer_sujo();
}

int grafica_largura(void)
{
    return estado.largura;
}

int grafica_altura(void)
{
    return estado.altura;
}

void grafica_ponto(int x, int y, unsigned int cor)
{
    Render r;

    if (preparar_render(&r) != 0)
        return;
    render_ponto(&r, x - estado.desloc_x, y - estado.desloc_y, cor_argb(cor));
    marcar_dano(x, y, 1, 1);
}

void grafica_retangulo(int x, int y, int largura, int altura, unsigned int cor)
{
    Render r;

    if (preparar_render(&r) != 0)
        return;
    render_retangulo(&r, x - estado.desloc_x, y - estado.desloc_y,
                     largura, altura, cor_argb(cor));
    marcar_dano(x, y, largura, altura);
}

void grafica_bolinha(int x, int y, int raio, unsigned int cor)
{
    Render r;

    if (preparar_render(&r) != 0)
        return;
    render_circulo(&r, x - estado.desloc_x, y - estado.desloc_y, raio,
                   cor_argb(cor));
    marcar_dano(x - raio, y - raio, raio * 2 + 1, raio * 2 + 1);
}

void grafica_copiar(int x_origem, int y_origem, int x_destino, int y_destino,
                    int largura, int altura)
{
    if (estado.destino == NULL || estado.destino->pixels == NULL ||
        largura <= 0 || altura <= 0)
        return;

    buffer_copiar(estado.destino,
                  x_destino - estado.desloc_x, y_destino - estado.desloc_y,
                  estado.destino,
                  x_origem - estado.desloc_x, y_origem - estado.desloc_y,
                  largura, altura);
    marcar_dano(x_destino, y_destino, largura, altura);
    marcar_dano(x_origem, y_origem, largura, altura);
}

unsigned int grafica_obter_ponto(int x, int y)
{
    if (estado.destino == NULL || estado.destino->pixels == NULL)
        return 0;
    return buffer_obter_pixel(estado.destino,
                              x - estado.desloc_x, y - estado.desloc_y) & 0xFFFFFFu;
}

void grafica_marcar_dano(int x, int y, int largura, int altura)
{
    marcar_dano(x, y, largura, altura);
}

void grafica_apresentar(void)
{
    if (estado.video == GRAFICA_VIDEO_NENHUM || estado.destino == NULL)
        return;

    if (estado.sujo.largura > 0 && estado.sujo.altura > 0) {
        int x0 = estado.sujo.x, y0 = estado.sujo.y;
        int x1 = x0 + estado.sujo.largura, y1 = y0 + estado.sujo.altura;

        if (estado.video == GRAFICA_VIDEO_DRM)
            drm_apresentar();
        else if (estado.fb_memoria != NULL)
            fbdev_copiar_retangulo(x0, y0, x1, y1);
    }

    esquecer_sujo();
}

int grafica_video(void)
{
    return estado.video;
}

const char *grafica_driver(void)
{
    return estado.driver[0] != '\0' ? estado.driver : "nenhum";
}

int grafica_total_monitores(void)
{
    return estado.total_monitores;
}

int grafica_monitor(int indice, const char **nome, int *largura, int *altura,
                    int *conectado)
{
    if (indice < 0 || indice >= estado.total_monitores)
        return -1;

    const Monitor *m = &estado.monitores[indice];
    if (nome != NULL)
        *nome = m->nome;
    if (largura != NULL)
        *largura = m->largura;
    if (altura != NULL)
        *altura = m->altura;
    if (conectado != NULL)
        *conectado = m->conectado;
    return 0;
}

BufferSuperficie *grafica_superficie(void)
{
    return estado.destino;
}

int grafica_definir_destino(BufferSuperficie *destino,
                           int deslocamento_x, int deslocamento_y)
{
    if (destino == NULL) {
        if (estado.tela.pixels == NULL)
            return -1;
        estado.destino = &estado.tela;
        estado.desloc_x = 0;
        estado.desloc_y = 0;
        return 0;
    }

    if (destino->pixels == NULL)
        return -1;

    estado.destino = destino;
    estado.desloc_x = deslocamento_x;
    estado.desloc_y = deslocamento_y;
    return 0;
}
