/* BoIniciar - analisador da configuração do menu.
 *
 * Formato simples, em estilo INI:
 *
 *   titulo = BoLinux
 *   tempo  = 3
 *   padrao = 1
 *   menu   = sim
 *
 *   [entrada]
 *   rotulo     = BoLinux v0.2 Build 0.19.2026
 *   desativada = sim
 *
 *   [entrada]
 *   rotulo = BoLinux
 *   oculta = sim
 *   kernel = /inicio/vmlinuz
 *   linha  = console=tty0 console=ttyS0,115200 quiet root=/dev/sda ...
 */
#include "boiniciar.h"
#include "configuracao.h"
#include "tela.h"

#define LINHA_BOOT_PADRAO \
    "console=tty0 console=ttyS0,115200 quiet root=/dev/sda " \
    "rootfstype=ultrafs ro rootwait=15 ip=dhcp init=/iniciar"

void configuracao_padrao(configuracao_menu *config)
{
    memset(config, 0, sizeof *config);
    strcpy(config->titulo, "BoLinux");
    config->tempo = 3;
    config->entrada_padrao = 0;
    config->mostrar_menu = 1;
    config->quantidade = 1;
    strcpy(config->entradas[0].rotulo, "BoLinux");
    strcpy(config->entradas[0].kernel, "/inicio/vmlinuz");
    strcpy(config->entradas[0].linha, LINHA_BOOT_PADRAO);
}

static char *pular_espacos(char *texto)
{
    while (*texto == ' ' || *texto == '\t')
        texto++;
    return texto;
}

static void remover_fim(char *texto)
{
    size_t n = strlen(texto);

    while (n > 0 && (texto[n - 1] == ' ' || texto[n - 1] == '\t' ||
                    texto[n - 1] == '\r' || texto[n - 1] == '\n'))
        texto[--n] = '\0';
}

static int valor_booleano(const char *valor)
{
    return strcmp(valor, "sim") == 0 || strcmp(valor, "1") == 0 ||
           strcmp(valor, "true") == 0 || strcmp(valor, "yes") == 0;
}

void configuracao_aplicar_raiz(entrada_menu *entrada, const char *raiz)
{
    char *posicao;
    char *fim;
    char novo[MENU_TAM_TEXTO * 2];
    size_t antes, depois, n = 0;
    size_t tamanho_raiz, tamanho_linha, restante;

    if (raiz == NULL || raiz[0] == '\0')
        return;

    posicao = strstr(entrada->linha, "root=");
    if (posicao == NULL)
        return;

    /* Já foi escolhido um PARTUUID: respeita a configuração explícita. */
    if (strncmp(posicao + 5, "PARTUUID=", 9) == 0)
        return;

    fim = posicao + 5;
    while (*fim != '\0' && *fim != ' ' && *fim != '\t')
        fim++;

    antes = (size_t)(posicao - entrada->linha);
    depois = (size_t)(fim - entrada->linha);
    tamanho_raiz = strlen(raiz);
    tamanho_linha = strlen(entrada->linha);
    restante = tamanho_linha - depois;

    if (antes + 14 + tamanho_raiz + restante + 1 > sizeof novo)
        return;

    memcpy(novo + n, entrada->linha, antes);
    n += antes;
    memcpy(novo + n, "root=PARTUUID=", 14);
    n += 14;
    memcpy(novo + n, raiz, tamanho_raiz);
    n += tamanho_raiz;
    memcpy(novo + n, entrada->linha + depois, restante);
    n += restante;
    novo[n] = '\0';

    strcpy(entrada->linha, novo);
}

int configuracao_analisar(configuracao_menu *config, const char *texto)
{
    char copia[8192];
    char *linha;
    char *estado;
    entrada_menu *atual = NULL;

    configuracao_padrao(config);
    config->quantidade = 0;

    strncpy(copia, texto, sizeof copia - 1);
    copia[sizeof copia - 1] = '\0';

    for (linha = copia; linha != NULL; linha = estado) {
        char *chave, *valor, *igual;

        estado = strchr(linha, '\n');
        if (estado != NULL)
            *estado++ = '\0';
        remover_fim(linha);

        chave = pular_espacos(linha);
        if (*chave == '\0' || *chave == '#' || *chave == ';')
            continue;

        if (*chave == '[') {
            char *fim = strchr(chave, ']');
            if (fim != NULL)
                *fim = '\0';
            if (strcmp(chave + 1, "entrada") == 0 &&
                config->quantidade < MENU_MAX_ENTRADAS) {
                atual = &config->entradas[config->quantidade++];
                memset(atual, 0, sizeof *atual);
                strcpy(atual->kernel, "/inicio/vmlinuz");
                strcpy(atual->linha, LINHA_BOOT_PADRAO);
            }
            continue;
        }

        igual = strchr(chave, '=');
        if (igual == NULL)
            continue;
        *igual = '\0';
        valor = pular_espacos(igual + 1);
        remover_fim(chave);
        remover_fim(valor);

        if (strcmp(chave, "titulo") == 0) {
            strncpy(config->titulo, valor, sizeof config->titulo - 1);
        } else if (strcmp(chave, "tempo") == 0) {
            config->tempo = (int)strtol(valor, NULL, 10);
            if (config->tempo < 0)
                config->tempo = 0;
        } else if (strcmp(chave, "padrao") == 0) {
            config->entrada_padrao = (int)strtol(valor, NULL, 10);
        } else if (strcmp(chave, "menu") == 0) {
            config->mostrar_menu = valor_booleano(valor);
        } else if (strcmp(chave, "tela") == 0) {
            if (strcmp(valor, "texto") == 0)
                config->modo_tela = TELA_TEXTO;
            else if (strcmp(valor, "grafico") == 0)
                config->modo_tela = TELA_GRAFICO;
            else
                config->modo_tela = TELA_AUTO;
        } else if (atual != NULL) {
            if (strcmp(chave, "rotulo") == 0) {
                strncpy(atual->rotulo, valor, sizeof atual->rotulo - 1);
            } else if (strcmp(chave, "kernel") == 0) {
                strncpy(atual->kernel, valor, sizeof atual->kernel - 1);
            } else if (strcmp(chave, "linha") == 0) {
                strncpy(atual->linha, valor, sizeof atual->linha - 1);
            } else if (strcmp(chave, "oculta") == 0) {
                atual->oculta = valor_booleano(valor);
            } else if (strcmp(chave, "desativada") == 0) {
                atual->desativada = valor_booleano(valor);
            }
        }
    }

    /* Sem nenhuma entrada declarada: uma entrada comum com o kernel padrão. */
    if (config->quantidade == 0) {
        config->quantidade = 1;
        strcpy(config->entradas[0].rotulo, "BoLinux");
        strcpy(config->entradas[0].kernel, "/inicio/vmlinuz");
        strcpy(config->entradas[0].linha, LINHA_BOOT_PADRAO);
    }

    if (config->entrada_padrao < 0 ||
        config->entrada_padrao >= config->quantidade)
        config->entrada_padrao = 0;

    return 0;
}
