/* BoLinux - comando "boinstall": abre o instalador do sistema no disco.
 *
 * O instalador é um programa separado do shell, em /programas/boinstall,
 * e só pode ser usado no sistema ao vivo (BoLinux.img): com o BoLinux já
 * instalado no disco, o comando se recusa a abrir.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "comandos.h"
#include "disco.h"

#define BOINSTALL "/programas/boinstall"
#define MAXIMO_ARGUMENTOS 64

int cmd_boinstall(int argc, char **argv)
{
    if (!disco_sistema_ao_vivo()) {
        printf("boinstall: este instalador só funciona no sistema ao vivo (BoLinux.img).\n");
        printf("O BoLinux já está instalado neste disco.\n");
        return 1;
    }

    pid_t pid = fork();

    if (pid < 0) {
        printf("boinstall: não foi possível iniciar: %s\n", strerror(errno));
        return 1;
    }

    if (pid == 0) {
        char *argumentos[MAXIMO_ARGUMENTOS + 1];
        int total = 0;

        argumentos[total++] = "boinstall";
        for (int i = 1; i < argc && total < MAXIMO_ARGUMENTOS; i++)
            argumentos[total++] = argv[i];
        argumentos[total] = NULL;

        execv(BOINSTALL, argumentos);
        fprintf(stderr, "boinstall: não foi possível executar %s: %s\n",
                BOINSTALL, strerror(errno));
        _exit(127);
    }

    int estado = 0;
    if (waitpid(pid, &estado, 0) < 0)
        return 1;

    /* O instalador devolve o terminal ao modo normal e limpa a tela; mostra
     * de novo a identificação do BoLinux para o prompt não ficar sozinho. */
    printf("\033[H\033[2J");
    exibir_identificacao();
    fflush(stdout);

    return WIFEXITED(estado) ? WEXITSTATUS(estado) : 1;
}
