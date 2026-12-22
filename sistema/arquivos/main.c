/* BoLinux - arquivos: pede ao sergra a janela do gerenciador de arquivos.
 *
 * É o programa nativo /programas/arquivos, iniciado pelo comando
 * "arquivos" do bolsh. A interface do gerenciador roda no sergra (o
 * servidor gráfico é dono da tela); este programa só envia o pedido pelo
 * canal /memoria/sergra-comando. Só funciona dentro do sergra.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CANAL "/memoria/sergra-comando"

int main(void)
{
    if (getenv("SERGRA_ATIVO") == NULL) {
        /* Fora do sergra o comando nem aparece na ajuda do bolsh. */
        return 127;
    }

    int fd = open(CANAL, O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        fprintf(stderr, "arquivos: servidor gráfico indisponível: %s\n",
                strerror(errno));
        return 1;
    }

    if (write(fd, "abrir\n", 6) != 6) {
        fprintf(stderr, "arquivos: não foi possível avisar o servidor gráfico\n");
        close(fd);
        return 1;
    }

    close(fd);
    return 0;
}
