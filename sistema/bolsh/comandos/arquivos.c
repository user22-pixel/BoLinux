/* BoLinux - comando "arquivos": abre o gerenciador de arquivos.
 *
 * Só existe dentro da janela gráfica do sergra (SERGRA_ATIVO): fora dela
 * o bolsh trata "arquivos" como comando inexistente, sem citá-lo na ajuda.
 * O programa nativo fica em /programas/arquivos e pede a janela ao sergra
 * pelo canal /memoria/sergra-comando.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "comandos.h"

#define ARQUIVOS "/programas/arquivos"

int cmd_arquivos(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    if (!dentro_do_sergra())
        return comando_invalido("arquivos");

    pid_t pid = fork();
    if (pid < 0) {
        printf("arquivos: não foi possível iniciar: %s\n", strerror(errno));
        return 1;
    }

    if (pid == 0) {
        execl(ARQUIVOS, "arquivos", (char *)NULL);
        fprintf(stderr, "arquivos: não foi possível executar %s: %s\n",
                ARQUIVOS, strerror(errno));
        _exit(127);
    }

    int estado = 0;
    if (waitpid(pid, &estado, 0) < 0)
        return 1;

    return WIFEXITED(estado) ? WEXITSTATUS(estado) : 1;
}
