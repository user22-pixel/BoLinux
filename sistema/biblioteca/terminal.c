/* BoLinux - terminal: modo bruto e leitura de teclas (libterminal.bib).
 *
 * Biblioteca do sistema, instalada em /bib/libterminal.bib dentro do
 * BoLinux.img. Reúne o tratamento de terminal que antes era duplicado
 * entre o boinstall (menu.c) e o sergra.
 *
 * Documentação: wiki/estrutura.md e wiki/arquitetura.md
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#include "terminal.h"

static struct termios terminal_original;
static int terminal_guardado = 0;

int terminal_modo_bruto(int descritor)
{
    if (terminal_guardado)
        return 0;

    if (tcgetattr(descritor, &terminal_original) != 0)
        return -1;

    struct termios bruto = terminal_original;
    bruto.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG);
    bruto.c_iflag &= ~(tcflag_t)(IXON | ICRNL);
    bruto.c_cc[VMIN] = 1;
    bruto.c_cc[VTIME] = 0;

    if (tcsetattr(descritor, TCSAFLUSH, &bruto) != 0)
        return -1;

    terminal_guardado = 1;
    return 0;
}

void terminal_modo_normal(int descritor)
{
    if (!terminal_guardado)
        return;

    tcsetattr(descritor, TCSAFLUSH, &terminal_original);
    terminal_guardado = 0;
}

void terminal_limpar(void)
{
    printf("\033[H\033[2J");
    fflush(stdout);
}

/* Lê um byte com um pequeno tempo limite (para completar sequências ESC). */
static int ler_com_limite(int descritor, unsigned char *c)
{
    fd_set conjunto;
    FD_ZERO(&conjunto);
    FD_SET(descritor, &conjunto);

    struct timeval limite = { 0, 50000 }; /* 50 ms */

    if (select(descritor + 1, &conjunto, NULL, NULL, &limite) <= 0)
        return 0;

    return read(descritor, c, 1) == 1;
}

int terminal_ler_tecla(int descritor)
{
    unsigned char c;

    if (read(descritor, &c, 1) != 1)
        return TECLA_SAIR;

    switch (c) {
    case '\r':
    case '\n':
        return TECLA_ENTER;
    case 's':
    case 'S':
    case 3: /* Ctrl+C */
        return TECLA_SAIR;
    case 27: { /* ESC: pode ser uma seta (ESC [ A/B) */
        unsigned char resto[2];
        if (!ler_com_limite(descritor, &resto[0]))
            return TECLA_ESC;
        if (resto[0] != '[')
            return TECLA_ESC;
        if (!ler_com_limite(descritor, &resto[1]))
            return TECLA_ESC;
        if (resto[1] == 'A')
            return TECLA_CIMA;
        if (resto[1] == 'B')
            return TECLA_BAIXO;
        return TECLA_DESCONHECIDA;
    }
    default:
        return TECLA_DESCONHECIDA;
    }
}
