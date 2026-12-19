/* BoLinux - tabela de comandos disponíveis no shell bolsh. */
#include <string.h>

#include "comandos.h"

static const Comando tabela[] = {
    { "ajuda",     "Mostra a lista de comandos ou detalhes de um comando", cmd_ajuda },
    { "limpar",    "Limpa a tela do terminal",                             cmd_limpar },
    { "desligar",  "Desliga o sistema",                                   cmd_desligar },
    { "reiniciar", "Reinicia o sistema",                                   cmd_reiniciar },
    { "sergra -bolsh", "Abre o bolsh em uma janela do servidor gráfico", cmd_sergra },
    { "sair",      "Sai da janela do sergra (só existe dentro dela)",     cmd_sair },
    { "boinstall", "Instalador do BoLinux no disco (menu de terminal)",    cmd_boinstall },
    { "bop",       "Busca e lista pacotes nos repositórios",               cmd_bop },
};

static const size_t total = sizeof(tabela) / sizeof(tabela[0]);

const Comando *comandos_lista(size_t *quantidade)
{
    if (quantidade != NULL)
        *quantidade = total;
    return tabela;
}

const Comando *comando_buscar(const char *nome)
{
    if (nome == NULL)
        return NULL;

    for (size_t i = 0; i < total; i++) {
        /* O nome exibido pode ter argumentos ("sergra -bolsh"); a busca
         * usa apenas a primeira palavra. */
        size_t tamanho = strcspn(tabela[i].nome, " ");
        if (strlen(nome) == tamanho &&
            strncmp(tabela[i].nome, nome, tamanho) == 0)
            return &tabela[i];
    }

    return NULL;
}
