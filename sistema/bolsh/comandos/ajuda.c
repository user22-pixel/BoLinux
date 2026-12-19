/* BoLinux - comando "ajuda": lista os comandos ou detalha um deles.
 *
 * Dentro da janela do sergra o comando "sergra" não existe: ele não é
 * listado nem detalhado (evita abrir o servidor gráfico de dentro dele).
 */
#include <stdio.h>
#include <string.h>

#include "comandos.h"

/* Cada comando só aparece onde existe: o sergra some dentro da janela e
 * o sair só existe dentro dela. */
static int ocultar(const Comando *comando)
{
    if (strncmp(comando->nome, "sergra", 6) == 0)
        return dentro_do_sergra();
    if (strncmp(comando->nome, "sair", 4) == 0)
        return !dentro_do_sergra();
    return 0;
}

int cmd_ajuda(int argc, char **argv)
{
    if (argc > 1) {
        const Comando *comando = comando_buscar(argv[1]);

        if (comando == NULL || ocultar(comando)) {
            printf("ajuda: comando desconhecido: %s\n", argv[1]);
            return 1;
        }

        printf("%s - %s\n", comando->nome, comando->descricao);
        return 0;
    }

    size_t total = 0;
    const Comando *lista = comandos_lista(&total);

    printf("Comandos disponíveis no BoLinux:\n\n");
    for (size_t i = 0; i < total; i++) {
        if (ocultar(&lista[i]))
            continue;
        printf("  %-14s %s\n", lista[i].nome, lista[i].descricao);
    }

    printf("\nDica: use \"ajuda <comando>\" para saber mais sobre um comando.\n");
    return 0;
}
