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
    if (strncmp(comando->nome, "arquivos", 8) == 0)
        return !dentro_do_sergra();
    return 0;
}

int cmd_ajuda(int argc, char **argv)
{
    /* A ajuda é sempre a lista completa: não há "ajuda <comando>". */
    (void)argc;
    (void)argv;

    size_t total = 0;
    const Comando *lista = comandos_lista(&total);

    printf("Comandos disponíveis no BoLinux:\n\n");
    for (size_t i = 0; i < total; i++) {
        if (ocultar(&lista[i]))
            continue;
        /* O bop entra completo: bop listar e bop instalar. */
        if (strcmp(lista[i].nome, "bop") == 0) {
            bop_ajuda("bop ");
            continue;
        }
        printf("  %-14s %s\n", lista[i].nome, lista[i].descricao);
    }

    return 0;
}
