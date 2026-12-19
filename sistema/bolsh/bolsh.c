/* BoLinux - bolsh: shell interativo mínimo da distribuição.
 *
 * Programa de ESPAÇO DO USUÁRIO: não faz parte do kernel nem é embutido
 * nele. O init (PID 1) o inicia com a chamada de sistema execve; toda a
 * comunicação do bolsh com o kernel acontece por chamadas de sistema
 * (read, write, fork, execve, waitpid...).
 *
 * Lê uma linha, separa os argumentos por espaços e executa o comando
 * interno correspondente. Não há pipes nem redirecionamento nesta versão.
 */
#define _GNU_SOURCE
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "comandos.h"
#include "versao.h"

#define MAXIMO_ARGUMENTOS 64

void exibir_identificacao(void)
{
    printf("%s\n", bolinux_identidade());
    printf("Digite \"ajuda\" para ver os comandos disponíveis.\n\n");
}

static void exibir_boas_vindas(void)
{
    /* Limpa a tela antes de mostrar a identificação do BoLinux. */
    printf("\033[H\033[2J");
    exibir_identificacao();
}

static void exibir_prompt(void)
{
    char diretorio[PATH_MAX];

    if (getcwd(diretorio, sizeof diretorio) != NULL)
        printf("BoLinux:%s# ", diretorio);
    else
        printf("BoLinux# ");

    fflush(stdout);
}

static int executar_linha(char *linha)
{
    char *argumentos[MAXIMO_ARGUMENTOS];
    int argc = 0;

    char *parte = strtok(linha, " \t\r\n");
    while (parte != NULL && argc < MAXIMO_ARGUMENTOS - 1) {
        argumentos[argc++] = parte;
        parte = strtok(NULL, " \t\r\n");
    }
    argumentos[argc] = NULL;

    if (argc == 0)
        return 0;

    const Comando *comando = comando_buscar(argumentos[0]);
    if (comando == NULL) {
        printf("bolsh: comando não encontrado: %s\n", argumentos[0]);
        printf("Digite \"ajuda\" para ver os comandos disponíveis.\n");
        return 127;
    }

    return comando->funcao(argc, argumentos);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);

    exibir_boas_vindas();

    char *linha = NULL;
    size_t capacidade = 0;

    for (;;) {
        exibir_prompt();

        ssize_t lidos = getline(&linha, &capacidade, stdin);
        if (lidos < 0) {
            printf("\n");
            break;
        }

        executar_linha(linha);
    }

    free(linha);
    printf("Encerrando o terminal. Até logo!\n");
    return 0;
}
