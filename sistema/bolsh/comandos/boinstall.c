/* BoLinux - comando "boinstall": abre o instalador do sistema no disco.
 *
 * O instalador é um programa separado do shell, em /programas/boinstall,
 * e só pode ser usado no sistema ao vivo (BoLinux.img): com o BoLinux já
 * instalado no disco, o comando se recusa a abrir.
 */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "comandos.h"

#define BOINSTALL "/programas/boinstall"
#define MAXIMO_ARGUMENTOS 64

/* Verdadeiro quando a raiz do sistema está em uma partição (sistema
 * instalado no disco), e não no disco inteiro do BoLinux.img ao vivo. */
static int sistema_instalado(void)
{
    FILE *arquivo = fopen("/info/self/mountinfo", "r");
    if (arquivo == NULL)
        arquivo = fopen("/proc/self/mountinfo", "r");
    if (arquivo == NULL)
        return 0;

    char linha[1024];
    unsigned int maior_raiz = 0, menor_raiz = 0;
    int achou = 0;

    while (fgets(linha, sizeof linha, arquivo) != NULL) {
        unsigned int maior, menor;
        char ponto[512];

        if (sscanf(linha, "%*d %*d %u:%u %*s %511s", &maior, &menor, ponto) == 3 &&
            strcmp(ponto, "/") == 0) {
            maior_raiz = maior;
            menor_raiz = menor;
            achou = 1;
            break;
        }
    }
    fclose(arquivo);

    if (!achou)
        return 0;

    DIR *diretorio = opendir("/dis");
    if (diretorio == NULL)
        return 0;

    int instalado = 0;
    struct dirent *entrada;

    while ((entrada = readdir(diretorio)) != NULL) {
        char completo[64];
        struct stat info;

        snprintf(completo, sizeof completo, "/dis/%.20s", entrada->d_name);
        if (stat(completo, &info) != 0 || !S_ISBLK(info.st_mode))
            continue;
        if ((unsigned int)major(info.st_rdev) == maior_raiz &&
            (unsigned int)minor(info.st_rdev) == menor_raiz) {
            size_t comprimento = strlen(entrada->d_name);
            if (comprimento > 0 &&
                entrada->d_name[comprimento - 1] >= '0' &&
                entrada->d_name[comprimento - 1] <= '9')
                instalado = 1;
            break;
        }
    }
    closedir(diretorio);

    return instalado;
}

int cmd_boinstall(int argc, char **argv)
{
    if (sistema_instalado()) {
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

    return WIFEXITED(estado) ? WEXITSTATUS(estado) : 1;
}
