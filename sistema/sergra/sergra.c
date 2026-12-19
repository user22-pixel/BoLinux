/* BoLinux - sergra: servidor gráfico mínimo.
 *
 * Sai do modo texto do console, liga o modo gráfico pela biblioteca do
 * sistema (libgrafica.bib), pinta a tela de preto e desenha uma bolinha
 * branca que segue o mouse (PS/2, entregue pelo kernel em /dis/input/mice).
 * Volta ao texto quando a tecla Alt Gr é pressionada.
 *
 * É um programa de espaço de usuário separado do shell: o comando
 * "sergra" do bolsh o executa. A parte gráfica fica em /bib/libgrafica.bib
 * e o tratamento do terminal em /bib/libterminal.bib.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#include <linux/kd.h>

#include "grafica.h"
#include "terminal.h"

#define TERMINAL "/dis/tty1"
#define MOUSE    "/dis/input/mice"

/* Código da tecla Alt Gr: no modo bruto do teclado o console entrega os
 * códigos das teclas com o teclado em K_MEDIUMRAW; o Alt Gr (Alt direito)
 * também chega como a sequência de scancodes E0 38. */
#define TECLA_ALT_GR     100
#define SCANCODE_PREFIXO 0xE0
#define SCANCODE_ALT_GR  0x38

/* Raio da bolinha do mouse, em pixels. */
#define RAIO_BOLINHA 5

/* Estado do mouse: descritor, posição na tela e pacote em montagem. */
struct Mouse {
    int fd;
    int x;
    int y;
    unsigned char pacote[3];
    int posicao;
};

/* Lê o teclado. Retorna 1 quando Alt Gr foi pressionada (hora de sair). */
static int ler_teclado(int fd_terminal)
{
    static unsigned char anterior;
    unsigned char tecla;

    ssize_t lidos = read(fd_terminal, &tecla, 1);
    if (lidos < 0 && errno == EINTR)
        return 0;
    if (lidos != 1)
        return 1;

    if (tecla == TECLA_ALT_GR ||
        (anterior == SCANCODE_PREFIXO && tecla == SCANCODE_ALT_GR))
        return 1;

    anterior = tecla;
    return 0;
}

/* Move a bolinha: apaga na posição antiga e desenha na nova. */
static void mover_bolinha(struct Mouse *mouse, int dx, int dy)
{
    int x = mouse->x + dx;
    int y = mouse->y - dy; /* no mouse PS/2, y positivo é para cima */

    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (x >= grafica_largura())
        x = grafica_largura() - 1;
    if (y >= grafica_altura())
        y = grafica_altura() - 1;

    grafica_bolinha(mouse->x, mouse->y, RAIO_BOLINHA, 0);
    grafica_bolinha(x, y, RAIO_BOLINHA, GRAFICA_BRANCO);
    mouse->x = x;
    mouse->y = y;
}

/* Lê os bytes do mouse e monta os pacotes de 3 bytes do protocolo:
 * byte 0 = botões e sinais, byte 1 = deslocamento x, byte 2 = y. */
static void ler_mouse(struct Mouse *mouse)
{
    unsigned char dados[16];
    ssize_t lidos = read(mouse->fd, dados, sizeof dados);

    if (lidos <= 0)
        return;

    for (ssize_t i = 0; i < lidos; i++) {
        /* O primeiro byte do pacote sempre tem o bit 3 ligado. */
        if (mouse->posicao == 0 && !(dados[i] & 0x08))
            continue;

        mouse->pacote[mouse->posicao++] = dados[i];
        if (mouse->posicao < 3)
            continue;

        mouse->posicao = 0;
        int dx = (signed char)mouse->pacote[1];
        int dy = (signed char)mouse->pacote[2];
        if (dx != 0 || dy != 0)
            mover_bolinha(mouse, dx, dy);
    }
}

/* Laço principal do modo gráfico: atende o teclado e o mouse até Alt Gr. */
static void laco_grafico(int fd_terminal, struct Mouse *mouse)
{
    for (;;) {
        fd_set conjunto;
        FD_ZERO(&conjunto);
        FD_SET(fd_terminal, &conjunto);
        int maior = fd_terminal;

        if (mouse->fd >= 0) {
            FD_SET(mouse->fd, &conjunto);
            if (mouse->fd > maior)
                maior = mouse->fd;
        }

        if (select(maior + 1, &conjunto, NULL, NULL, NULL) < 0) {
            if (errno == EINTR)
                continue;
            return;
        }

        if (FD_ISSET(fd_terminal, &conjunto) && ler_teclado(fd_terminal))
            return;
        if (mouse->fd >= 0 && FD_ISSET(mouse->fd, &conjunto))
            ler_mouse(mouse);
    }
}

int main(void)
{
    int fd_terminal = open(TERMINAL, O_RDWR | O_NOCTTY);
    if (fd_terminal < 0) {
        printf("sergra: não foi possível abrir %s: %s\n",
               TERMINAL, strerror(errno));
        return 1;
    }

    /* Guarda o estado do teclado e do terminal, e passa a receber os
     * códigos brutos das teclas (necessário para detectar Alt Gr). */
    int modo_teclado = K_XLATE;
    ioctl(fd_terminal, KDGKBMODE, &modo_teclado);
    ioctl(fd_terminal, KDSKBMODE, K_MEDIUMRAW);

    int bruto = terminal_modo_bruto(fd_terminal) == 0;

    if (grafica_ligar() != 0) {
        printf("sergra: modo gráfico não disponível neste vídeo.\n");
    } else {
        struct Mouse mouse = { -1, 0, 0, { 0, 0, 0 }, 0 };
        mouse.x = grafica_largura() / 2;
        mouse.y = grafica_altura() / 2;

        grafica_pintar_preto();

        mouse.fd = open(MOUSE, O_RDONLY | O_NONBLOCK);
        if (mouse.fd < 0)
            printf("sergra: mouse indisponível em %s: %s\n",
                   MOUSE, strerror(errno));
        else
            grafica_bolinha(mouse.x, mouse.y, RAIO_BOLINHA, GRAFICA_BRANCO);

        laco_grafico(fd_terminal, &mouse);

        if (mouse.fd >= 0)
            close(mouse.fd);
        grafica_fechar_tela();
        grafica_desligar();
    }

    tcflush(fd_terminal, TCIFLUSH);
    if (bruto)
        terminal_modo_normal(fd_terminal);
    ioctl(fd_terminal, KDSKBMODE, modo_teclado);

    close(fd_terminal);
    return 0;
}
