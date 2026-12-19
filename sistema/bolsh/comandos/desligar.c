/* BoLinux - comando "desligar": desliga o sistema. */
#define _GNU_SOURCE
#include <stdio.h>
#include <sys/reboot.h>
#include <unistd.h>

#include "comandos.h"

int cmd_desligar(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("Desligando o BoLinux...\n");
    fflush(stdout);
    sync();

    if (reboot(RB_POWER_OFF) != 0) {
        printf("desligar: não foi possível desligar o sistema.\n");
        printf("Se estiver no QEMU, encerre com Ctrl+A e depois X.\n");
        return 1;
    }

    return 0;
}
