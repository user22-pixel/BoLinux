/* BoIniciar - teste do analisador de configuração do menu. */
#include <stdio.h>
#include <string.h>

#include "configuracao.h"

static int falhas;

#define VERIFICAR(condicao, descricao)                                   \
    do {                                                                \
        if (condicao) {                                                 \
            printf("  [ OK ] %s\n", descricao);                          \
        } else {                                                        \
            printf("  [FALHA] %s\n", descricao);                         \
            falhas++;                                                   \
        }                                                               \
    } while (0)

int main(void)
{
    const char *texto =
        "# comentário\n"
        "titulo = BoLinux\n"
        "tempo = 5\n"
        "padrao = 1\n"
        "menu = sim\n"
        "\n"
        "[entrada]\n"
        "rotulo = BoLinux v0.1 Build 0.10.2026\n"
        "desativada = sim\n"
        "\n"
        "[entrada]\n"
        "rotulo = BoLinux\n"
        "oculta = sim\n"
        "kernel = /inicio/vmlinuz\n"
        "linha = root=/dev/sda init=/iniciar\n";
    configuracao_menu config;

    configuracao_analisar(&config, texto);

    printf("Configuração do menu:\n");
    VERIFICAR(strcmp(config.titulo, "BoLinux") == 0, "título");
    VERIFICAR(config.tempo == 5, "tempo");
    VERIFICAR(config.entrada_padrao == 1, "entrada padrão");
    VERIFICAR(config.mostrar_menu == 1, "menu visível");
    VERIFICAR(config.quantidade == 2, "duas entradas");
    VERIFICAR(strcmp(config.entradas[0].rotulo,
                     "BoLinux v0.1 Build 0.10.2026") == 0,
              "rótulo da primeira entrada");
    VERIFICAR(config.entradas[0].desativada == 1, "primeira desativada");
    VERIFICAR(config.entradas[1].oculta == 1, "segunda oculta");
    VERIFICAR(strcmp(config.entradas[1].kernel, "/inicio/vmlinuz") == 0,
              "kernel da segunda entrada");
    VERIFICAR(strcmp(config.entradas[1].linha,
                     "root=/dev/sda init=/iniciar") == 0,
              "linha de comando da segunda entrada");

    {
        configuracao_menu padrao;
        configuracao_padrao(&padrao);
        printf("Configuração padrão:\n");
        VERIFICAR(padrao.quantidade == 1, "uma entrada");
        VERIFICAR(padrao.tempo == 3, "tempo de 3 segundos");
        VERIFICAR(strcmp(padrao.entradas[0].kernel, "/inicio/vmlinuz") == 0,
                  "kernel padrão");
    }

    {
        configuracao_menu vazia;
        configuracao_analisar(&vazia, "");
        printf("Configuração vazia:\n");
        VERIFICAR(vazia.quantidade == 1, "entrada de segurança");
        VERIFICAR(vazia.entrada_padrao == 0, "padrão válido");
    }

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n"
                       : "%d TESTE(S) FALHARAM\n", falhas);
    return falhas == 0 ? 0 : 1;
}
