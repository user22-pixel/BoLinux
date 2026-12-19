/* BoLinux - comando "reiniciar": reinicia o sistema. */
#define _GNU_SOURCE
#include <stdio.h>
#include <sys/reboot.h>
#include <unistd.h>

#include "comandos.h"

int cmd_reiniciar(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("Reiniciando o BoLinux...\n");
    fflush(stdout);
    sync();

    if (reboot(RB_AUTOBOOT) != 0) {
        printf("reiniciar: não foi possível reiniciar o sistema.\n");
        return 1;
    }

    return 0;
}
