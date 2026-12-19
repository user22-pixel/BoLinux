/* BoLinux - comando "sergra": inicia o servidor gráfico.
 *
 * O servidor gráfico é um programa separado do shell, em /programas/sergra.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "comandos.h"

#define SERGRA "/programas/sergra"

int cmd_sergra(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    pid_t pid = fork();
    if (pid < 0) {
        printf("sergra: não foi possível iniciar: %s\n", strerror(errno));
        return 1;
    }

    if (pid == 0) {
        execl(SERGRA, "sergra", (char *)NULL);
        fprintf(stderr, "sergra: não foi possível executar %s: %s\n",
                SERGRA, strerror(errno));
        _exit(127);
    }

    int estado = 0;
    if (waitpid(pid, &estado, 0) < 0)
        return 1;

    return WIFEXITED(estado) ? WEXITSTATUS(estado) : 1;
}
