/* BoLinux - comando "limpar": limpa a tela do terminal. */
#include <stdio.h>

#include "comandos.h"

int cmd_limpar(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    /* Sequência ANSI: posiciona o cursor no início e apaga a tela,
     * depois reexibe a identificação do BoLinux. */
    printf("\033[H\033[2J");
    exibir_identificacao();
    fflush(stdout);
    return 0;
}
