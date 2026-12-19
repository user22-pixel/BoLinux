/* BoLinux - sergra: servidor gráfico mínimo.
 *
 * Sai do modo texto do console, liga o modo gráfico pela biblioteca do
 * sistema (libgrafica.bib), pinta a tela de preto e volta ao texto quando
 * a tecla Alt Gr é pressionada.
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
#include <termios.h>
#include <unistd.h>

#include <linux/kd.h>

#include "grafica.h"
#include "terminal.h"

#define TERMINAL "/dis/tty1"

/* Código da tecla Alt Gr (Alt direito) no modo bruto do teclado. */
#define TECLA_ALT_GR 100

/* Aguarda a tecla Alt Gr no terminal, lendo os códigos brutos. */
static void esperar_alt_gr(int fd_terminal)
{
    unsigned char tecla;

    for (;;) {
        ssize_t lidos = read(fd_terminal, &tecla, 1);
        if (lidos < 0 && errno == EINTR)
            continue;
        if (lidos != 1 || tecla == TECLA_ALT_GR)
            return;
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
        grafica_pintar_preto();
        esperar_alt_gr(fd_terminal);
        grafica_desligar();
    }

    tcflush(fd_terminal, TCIFLUSH);
    if (bruto)
        terminal_modo_normal(fd_terminal);
    ioctl(fd_terminal, KDSKBMODE, modo_teclado);

    close(fd_terminal);
    return 0;
}
