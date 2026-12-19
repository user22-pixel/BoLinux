/* BoLinux - boinstall: interface de terminal (menus e telas). */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#include "menu.h"

#define LARGURA_ESQUERDA 34
#define LARGURA_DIREITA  43
#define MAXIMO_LINHAS    64
#define TAMANHO_LINHA    128

enum {
    TECLA_DESCONHECIDA = 0,
    TECLA_CIMA,
    TECLA_BAIXO,
    TECLA_ENTER,
    TECLA_SAIR,
    TECLA_ESC
};

static struct termios terminal_original;
static int terminal_bruto = 0;

void tela_iniciar(void)
{
    if (terminal_bruto)
        return;

    if (tcgetattr(STDIN_FILENO, &terminal_original) != 0)
        return;

    struct termios bruto = terminal_original;
    bruto.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG);
    bruto.c_iflag &= ~(tcflag_t)(IXON | ICRNL);
    bruto.c_cc[VMIN] = 1;
    bruto.c_cc[VTIME] = 0;

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &bruto) == 0)
        terminal_bruto = 1;
}

void tela_encerrar(void)
{
    if (!terminal_bruto)
        return;

    tcsetattr(STDIN_FILENO, TCSAFLUSH, &terminal_original);
    terminal_bruto = 0;
}

void tela_limpar(void)
{
    printf("\033[H\033[2J");
    fflush(stdout);
}

/* Largura em colunas de um texto UTF-8 (bytes de continuação não contam). */
static int largura_texto(const char *texto)
{
    int largura = 0;

    for (const unsigned char *p = (const unsigned char *)texto; *p != '\0'; p++) {
        if ((*p & 0xC0) != 0x80)
            largura++;
    }

    return largura;
}

static void imprimir_ajustado(const char *texto, int largura)
{
    printf("%s", texto);

    int usada = largura_texto(texto);
    for (int i = usada; i < largura; i++)
        putchar(' ');
}

/* Lê um byte com um pequeno tempo limite (para completar sequências ESC). */
static int ler_com_limite(unsigned char *c)
{
    fd_set conjunto;
    FD_ZERO(&conjunto);
    FD_SET(STDIN_FILENO, &conjunto);

    struct timeval limite = { 0, 50000 }; /* 50 ms */

    if (select(STDIN_FILENO + 1, &conjunto, NULL, NULL, &limite) <= 0)
        return 0;

    return read(STDIN_FILENO, c, 1) == 1;
}

static int ler_tecla(void)
{
    unsigned char c;

    if (read(STDIN_FILENO, &c, 1) != 1)
        return TECLA_SAIR;

    switch (c) {
    case '\r':
    case '\n':
        return TECLA_ENTER;
    case 's':
    case 'S':
    case 3: /* Ctrl+C */
        return TECLA_SAIR;
    case 27: { /* ESC: pode ser uma seta (ESC [ A/B) */
        unsigned char resto[2];
        if (!ler_com_limite(&resto[0]))
            return TECLA_ESC;
        if (resto[0] != '[')
            return TECLA_ESC;
        if (!ler_com_limite(&resto[1]))
            return TECLA_ESC;
        if (resto[1] == 'A')
            return TECLA_CIMA;
        if (resto[1] == 'B')
            return TECLA_BAIXO;
        return TECLA_DESCONHECIDA;
    }
    default:
        return TECLA_DESCONHECIDA;
    }
}

void tela_cabecalho(const char *trilha, const char *titulo)
{
    printf("==================================================\n");
    printf("   BoLinux boinstall - Instalador\n");
    printf("==================================================\n\n");

    if (trilha != NULL && trilha[0] != '\0')
        printf("  %s > %s\n\n", trilha, titulo);
    else
        printf("  %s\n\n", titulo);
}

static void desenhar_itens(const ItemMenu *itens, int total, int selecionado)
{
    for (int i = 0; i < total; i++) {
        printf("  %c %s", i == selecionado ? '>' : ' ', itens[i].rotulo);

        if (itens[i].detalhe != NULL)
            printf("   %s", itens[i].detalhe);

        printf("\n");
    }

    printf("\n  Setas navegar   Enter selecionar   s voltar\n");
    fflush(stdout);
}

int menu_escolher(const char *trilha, const char *titulo,
                  const ItemMenu *itens, int total)
{
    int selecionado = 0;

    if (total <= 0)
        return -1;

    for (;;) {
        tela_limpar();
        tela_cabecalho(trilha, titulo);
        desenhar_itens(itens, total, selecionado);

        switch (ler_tecla()) {
        case TECLA_CIMA:
            selecionado = (selecionado + total - 1) % total;
            break;
        case TECLA_BAIXO:
            selecionado = (selecionado + 1) % total;
            break;
        case TECLA_ENTER:
            return selecionado;
        case TECLA_SAIR:
        case TECLA_ESC:
            return -1;
        default:
            break;
        }
    }
}

/* Quebra o texto do painel direito em linhas de até LARGURA_DIREITA. */
static int quebrar_texto(const char *texto, char linhas[][TAMANHO_LINHA])
{
    int total = 0;

    if (texto == NULL)
        return 0;

    char copia[4096];
    snprintf(copia, sizeof copia, "%s", texto);

    char *salvar = NULL;
    for (char *paragrafo = strtok_r(copia, "\n", &salvar);
         paragrafo != NULL && total < MAXIMO_LINHAS;
         paragrafo = strtok_r(NULL, "\n", &salvar)) {

        char atual[TAMANHO_LINHA] = "";
        char *resto = paragrafo;

        while (*resto != '\0' && total < MAXIMO_LINHAS) {
            while (*resto == ' ')
                resto++;
            if (*resto == '\0')
                break;

            size_t comprimento = strcspn(resto, " ");
            if (comprimento > TAMANHO_LINHA - 1)
                comprimento = TAMANHO_LINHA - 1;

            char palavra[TAMANHO_LINHA];
            memcpy(palavra, resto, comprimento);
            palavra[comprimento] = '\0';

            if (atual[0] != '\0' &&
                largura_texto(atual) + 1 + largura_texto(palavra) > LARGURA_DIREITA) {
                snprintf(linhas[total], TAMANHO_LINHA, "%s", atual);
                total++;
                atual[0] = '\0';
            }

            size_t usada = strlen(atual);
            snprintf(atual + usada, sizeof atual - usada,
                     usada > 0 ? " %s" : "%s", palavra);

            resto += comprimento;
        }

        if (atual[0] != '\0' && total < MAXIMO_LINHAS) {
            snprintf(linhas[total], TAMANHO_LINHA, "%s", atual);
            total++;
        }
    }

    return total;
}

int menu_painel(const char *trilha, const char *titulo,
                const ItemMenu *itens, int total, int selecionado)
{
    if (total <= 0)
        return -1;
    if (selecionado < 0 || selecionado >= total)
        selecionado = 0;

    for (;;) {
        char direita[MAXIMO_LINHAS][TAMANHO_LINHA];
        int total_direita = quebrar_texto(itens[selecionado].detalhe, direita);

        tela_limpar();
        tela_cabecalho(trilha, titulo);

        imprimir_ajustado("  Opções", LARGURA_ESQUERDA);
        printf(" | Configuração\n");

        char separador[LARGURA_ESQUERDA + 1];
        memset(separador, '-', LARGURA_ESQUERDA);
        separador[LARGURA_ESQUERDA] = '\0';
        imprimir_ajustado(separador, LARGURA_ESQUERDA);
        printf(" | ");
        for (int i = 0; i < LARGURA_DIREITA; i++)
            putchar('-');
        printf("\n");

        int linhas = total > total_direita ? total : total_direita;
        for (int i = 0; i < linhas; i++) {
            char esquerda[TAMANHO_LINHA] = "";

            if (i < total)
                snprintf(esquerda, sizeof esquerda, "%c %s",
                         i == selecionado ? '>' : ' ', itens[i].rotulo);

            imprimir_ajustado(esquerda, LARGURA_ESQUERDA);
            printf(" | ");
            if (i < total_direita)
                printf("%s", direita[i]);
            printf("\n");
        }

        printf("\n  Setas navegar   Enter selecionar   s sair\n");
        fflush(stdout);

        switch (ler_tecla()) {
        case TECLA_CIMA:
            selecionado = (selecionado + total - 1) % total;
            break;
        case TECLA_BAIXO:
            selecionado = (selecionado + 1) % total;
            break;
        case TECLA_ENTER:
            return selecionado;
        case TECLA_SAIR:
        case TECLA_ESC:
            return -1;
        default:
            break;
        }
    }
}

void tela_aviso(const char *trilha, const char *titulo, const char *texto)
{
    tela_limpar();
    tela_cabecalho(trilha, titulo);
    printf("%s\n", texto);
    printf("\n  Pressione Enter para continuar.\n");
    fflush(stdout);

    for (;;) {
        int tecla = ler_tecla();
        if (tecla == TECLA_ENTER || tecla == TECLA_SAIR || tecla == TECLA_ESC)
            break;
    }
}

int tela_confirmar(const char *trilha, const char *titulo, const char *texto)
{
    static const ItemMenu itens[] = {
        { "Sim", NULL },
        { "Não", NULL },
    };
    int selecionado = 1; /* padrão seguro: não */

    for (;;) {
        tela_limpar();
        tela_cabecalho(trilha, titulo);
        printf("%s\n\n", texto);
        desenhar_itens(itens, 2, selecionado);

        switch (ler_tecla()) {
        case TECLA_CIMA:
        case TECLA_BAIXO:
            selecionado = 1 - selecionado;
            break;
        case TECLA_ENTER:
            return selecionado == 0;
        case TECLA_SAIR:
        case TECLA_ESC:
            return 0;
        default:
            break;
        }
    }
}

void barra_progresso(const char *rotulo,
                     unsigned long long atual,
                     unsigned long long total)
{
    enum { LARGURA = 40 };

    int cheio = total > 0 ? (int)((atual * LARGURA) / total) : LARGURA;
    int porcento = total > 0 ? (int)((atual * 100) / total) : 100;

    if (cheio > LARGURA)
        cheio = LARGURA;

    printf("\r  %s [", rotulo);
    for (int i = 0; i < LARGURA; i++)
        putchar(i < cheio ? '#' : '-');
    printf("] %3d%%", porcento);
    fflush(stdout);
}
