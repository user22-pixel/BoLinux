/* BoLinux - comando "sair": encerra a janela do sergra -bolsh.
 *
 * Só existe dentro da janela: pede ao sergra (o processo pai) que saia e
 * aguarda o encerramento. Fora da janela não faz nada.
 */
#include <signal.h>
#include <stdio.h>
#include <unistd.h>

#include "comandos.h"

int cmd_sair(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    if (!dentro_do_sergra())
        return 0; /* fora da janela o comando não existe: nada a fazer */

    printf("Saindo do sergra...\n");
    fflush(stdout);

    /* O sergra trata SIGTERM e encerra a janela pelo caminho normal. */
    if (kill(getppid(), SIGTERM) != 0) {
        printf("sair: não foi possível encerrar o sergra.\n");
        return 1;
    }

    /* Aguarda o encerramento: o sergra fecha o pty e envia SIGHUP. */
    for (;;)
        pause();

    return 0;
}
