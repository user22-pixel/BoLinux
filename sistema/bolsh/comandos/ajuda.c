/* BoLinux - comando "ajuda": lista os comandos ou detalha um deles. */
#include <stdio.h>

#include "comandos.h"

int cmd_ajuda(int argc, char **argv)
{
    if (argc > 1) {
        const Comando *comando = comando_buscar(argv[1]);

        if (comando == NULL) {
            printf("ajuda: comando desconhecido: %s\n", argv[1]);
            return 1;
        }

        printf("%s - %s\n", comando->nome, comando->descricao);
        return 0;
    }

    size_t total = 0;
    const Comando *lista = comandos_lista(&total);

    printf("Comandos disponíveis no BoLinux:\n\n");
    for (size_t i = 0; i < total; i++)
        printf("  %-10s %s\n", lista[i].nome, lista[i].descricao);

    printf("\nDica: use \"ajuda <comando>\" para saber mais sobre um comando.\n");
    return 0;
}
