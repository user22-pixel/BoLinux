/* BoLinux - comando "sergra": inicia o servidor gráfico com janela.
 *
 * Uso: sergra -bolsh
 *
 * O servidor gráfico é um programa separado do shell, em /programas/sergra.
 * Dentro da própria janela do sergra o comando fica bloqueado (o sergra
 * define SERGRA_ATIVO no ambiente do bolsh da janela), sem recursão.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "comandos.h"

#define SERGRA "/programas/sergra"

int dentro_do_sergra(void)
{
    return getenv("SERGRA_ATIVO") != NULL;
}

int cmd_sergra(int argc, char **argv)
{
    if (dentro_do_sergra()) {
        printf("sergra: já está ativo nesta janela; não é possível abrir outro.\n");
        return 1;
    }

    if (argc < 2 || strcmp(argv[1], "-bolsh") != 0) {
        printf("sergra: use \"sergra -bolsh\" para abrir a janela gráfica do bolsh.\n");
        return 1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        printf("sergra: não foi possível iniciar: %s\n", strerror(errno));
        return 1;
    }

    if (pid == 0) {
        execl(SERGRA, "sergra", "-bolsh", (char *)NULL);
        fprintf(stderr, "sergra: não foi possível executar %s: %s\n",
                SERGRA, strerror(errno));
        _exit(127);
    }

    int estado = 0;
    if (waitpid(pid, &estado, 0) < 0)
        return 1;

    return WIFEXITED(estado) ? WEXITSTATUS(estado) : 1;
}
