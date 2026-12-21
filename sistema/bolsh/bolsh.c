/* BoLinux - bolsh: shell interativo mínimo da distribuição.
 *
 * Programa de ESPAÇO DO USUÁRIO: não faz parte do kernel nem é embutido
 * nele. O init (PID 1) o inicia com a chamada de sistema execve; toda a
 * comunicação do bolsh com o kernel acontece por chamadas de sistema
 * (read, write, fork, execve, waitpid...).
 *
 * Lê uma linha com edição: histórico nas setas cima/baixo e cursor de
 * texto nas setas esquerda/direita (também Home/End, Delete e Backspace).
 * Separa os argumentos por espaços e executa o comando interno
 * correspondente. Não há pipes nem redirecionamento nesta versão.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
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

static void montar_prompt(char *saida, size_t tamanho)
{
    char diretorio[PATH_MAX];

    if (getcwd(diretorio, sizeof diretorio) != NULL)
        snprintf(saida, tamanho, "BoLinux:%s# ", diretorio);
    else
        snprintf(saida, tamanho, "BoLinux# ");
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
    if (comando == NULL)
        return comando_invalido(argumentos[0]);

    return comando->funcao(argc, argumentos);
}

/* -------------------------------------------------------------------------
 * Leitura de linha: histórico (cima/baixo) e cursor de texto (esquerda/
 * direita, Home/End, Delete, Backspace).
 * ------------------------------------------------------------------------- */

#define HISTORICO_MAXIMO 32
#define LINHA_INICIAL    128

static char *historico[HISTORICO_MAXIMO];
static int historico_total;
static int historico_posicao = -1;  /* -1 = linha nova (fora do histórico) */
static char *historico_rascunho;    /* linha em edição guardada ao subir */

static struct termios terminal_original;
static int terminal_original_valido;

/* Colunas ocupadas por um texto UTF-8 (bytes de continuação não contam). */
static int colunas_utf8(const char *texto)
{
    int colunas = 0;

    for (const unsigned char *p = (const unsigned char *)texto; *p != '\0'; p++)
        if ((*p & 0xC0) != 0x80)
            colunas++;

    return colunas;
}

static int largura_terminal(void)
{
    struct winsize tamanho;

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &tamanho) == 0 && tamanho.ws_col > 0)
        return tamanho.ws_col;

    return 80;
}

/* Liga (1) ou desliga (0) o modo de edição, preservando o restante da
 * configuração original do terminal. */
static void modo_edicao(int ativo)
{
    if (!terminal_original_valido)
        return;

    if (ativo) {
        struct termios novo = terminal_original;
        novo.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
        novo.c_cc[VMIN] = 1;
        novo.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &novo);
    } else {
        tcsetattr(STDIN_FILENO, TCSANOW, &terminal_original);
    }
}

static int ler_byte(void)
{
    unsigned char c;
    ssize_t lidos;

    do {
        lidos = read(STDIN_FILENO, &c, 1);
    } while (lidos < 0 && errno == EINTR);

    return lidos == 1 ? c : -1;
}

/* Lê um byte esperando até "milissegundos" (para completar sequências de
 * escape sem travar quando a tecla foi o ESC sozinho). */
static int ler_byte_espera(int milissegundos)
{
    struct pollfd espera = { .fd = STDIN_FILENO, .events = POLLIN };

    return poll(&espera, 1, milissegundos) > 0 ? ler_byte() : -1;
}

/* Lê a sequência CSI/SS3 depois de ESC [ ou ESC O. Como o terminal sempre
 * completa a sequência, a leitura é bloqueante: em hardware real os
 * bytes podem chegar separados e um tempo limite curto perdia parte
 * deles (o resto aparecia como texto na linha). Devolve o byte final e,
 * em *parametro, o primeiro número (ex.: 3 em ESC [ 3 ~; 0 quando não há
 * ou quando há mais de um parâmetro). */
static int ler_sequencia(int *parametro)
{
    int valor = 0;
    int numeros = 0;
    int tem_numero = 0;

    for (;;) {
        int c = ler_byte();

        if (c < 0)
            return -1;
        if (c >= '0' && c <= '9') {
            if (numeros == 0)
                valor = valor * 10 + (c - '0');
            tem_numero = 1;
            continue;
        }
        if (c == ';') {
            if (tem_numero)
                numeros++;
            tem_numero = 0;
            continue;
        }
        if (tem_numero)
            numeros++;
        *parametro = numeros == 1 ? valor : 0;
        return c;
    }
}

/* Garante espaço para "necessario" bytes na linha. */
static int linha_reservar(char **linha, int *capacidade, int necessario)
{
    if (necessario <= *capacidade)
        return 0;

    int nova = *capacidade;
    while (nova < necessario)
        nova *= 2;

    char *ampliada = realloc(*linha, (size_t)nova);
    if (ampliada == NULL)
        return -1;

    *linha = ampliada;
    *capacidade = nova;
    return 0;
}

/* Redesenha o prompt e a linha inteiros, reposicionando o cursor de
 * edição. "posicao_tela" guarda as colunas escritas antes do cursor na
 * tela (para subir a linha certa quando o texto ocupa várias). */
static void linha_redesenhar(const char *prompt, const char *linha,
                             int cursor, int *posicao_tela)
{
    int largura = largura_terminal();
    int colunas_prompt = colunas_utf8(prompt);
    int colunas_linha = colunas_utf8(linha);
    int antes = 0;

    for (int i = 0; i < cursor; i++)
        if (((unsigned char)linha[i] & 0xC0) != 0x80)
            antes++;

    /* Sobe até a linha do prompt (a linha pode ocupar várias). O -1 trata
     * a última coluna: o terminal só quebra ao escrever o próximo
     * caractere. */
    int linha_atual = *posicao_tela == 0 ? 0 : (*posicao_tela - 1) / largura;

    printf("\r");
    if (linha_atual > 0)
        printf("\033[%dA", linha_atual);
    printf("\033[J%s%s", prompt, linha);

    /* Reposiciona reimprimindo o prefixo até o cursor: as sequências de
     * movimento não atravessam linhas no terminal, e assim o cursor cai
     * na coluna certa mesmo com quebra de linha. */
    int fim = colunas_prompt + colunas_linha;
    int linha_fim = fim == 0 ? 0 : (fim - 1) / largura;

    printf("\r");
    if (linha_fim > 0)
        printf("\033[%dA", linha_fim);
    printf("%s%.*s", prompt, cursor, linha);

    *posicao_tela = colunas_prompt + antes;
    fflush(stdout);
}

/* Próxima posição à esquerda/direita respeitando os limites de um
 * caractere UTF-8. */
static int posicao_esquerda(const char *linha, int posicao)
{
    if (posicao <= 0)
        return 0;

    posicao--;
    while (posicao > 0 && ((unsigned char)linha[posicao] & 0xC0) == 0x80)
        posicao--;

    return posicao;
}

static int posicao_direita(const char *linha, int tamanho, int posicao)
{
    if (posicao >= tamanho)
        return tamanho;

    posicao++;
    while (posicao < tamanho && ((unsigned char)linha[posicao] & 0xC0) == 0x80)
        posicao++;

    return posicao;
}

static void historico_adicionar(const char *linha)
{
    if (linha[0] == '\0')
        return;
    if (historico_total > 0 &&
        strcmp(historico[historico_total - 1], linha) == 0)
        return;

    if (historico_total == HISTORICO_MAXIMO) {
        free(historico[0]);
        memmove(historico, historico + 1,
                sizeof historico[0] * (HISTORICO_MAXIMO - 1));
        historico_total--;
    }

    historico[historico_total] = strdup(linha);
    if (historico[historico_total] != NULL)
        historico_total++;
}

static void historico_liberar(void)
{
    for (int i = 0; i < historico_total; i++)
        free(historico[i]);
    historico_total = 0;
    free(historico_rascunho);
    historico_rascunho = NULL;
    historico_posicao = -1;
}

/* Lê uma linha com edição. Devolve o texto (libere com free) ou NULL no
 * fim da entrada (Ctrl+D ou terminal fechado). */
static char *linha_ler(const char *prompt)
{
    int capacidade = LINHA_INICIAL;
    char *linha = malloc((size_t)capacidade);

    if (linha == NULL)
        return NULL;
    linha[0] = '\0';

    int tamanho = 0;
    int cursor = 0;
    int posicao_tela = colunas_utf8(prompt);

    historico_posicao = -1;
    free(historico_rascunho);
    historico_rascunho = NULL;

    modo_edicao(1);
    printf("%s", prompt);
    fflush(stdout);

    for (;;) {
        int c = ler_byte();

        if (c < 0) {
            modo_edicao(0);
            free(linha);
            return NULL;
        }

        if (c == '\r' || c == '\n') {
            /* Mostra a linha inteira com o cursor no fim antes de descer. */
            cursor = tamanho;
            linha_redesenhar(prompt, linha, cursor, &posicao_tela);
            break;
        }

        if (c == 4) { /* Ctrl+D: fim da entrada quando a linha está vazia */
            if (tamanho == 0) {
                modo_edicao(0);
                free(linha);
                return NULL;
            }
            continue;
        }

        if (c == 127 || c == 8) { /* Backspace */
            if (cursor > 0) {
                int antes = posicao_esquerda(linha, cursor);
                int apagadas = colunas_utf8(linha + antes) -
                               colunas_utf8(linha + cursor);
                memmove(linha + antes, linha + cursor,
                        (size_t)(tamanho - cursor) + 1);
                tamanho -= cursor - antes;
                cursor = antes;

                /* Redesenho parcial: reescreve só o restante da linha em
                 * vez de apagar a tela abaixo do cursor (que piscava a
                 * linha inteira). Só vale quando a linha cabe em uma única
                 * linha do terminal; com quebra, redesenha inteira. */
                if (colunas_utf8(prompt) + colunas_utf8(linha) <
                    largura_terminal()) {
                    int atras = colunas_utf8(linha + cursor);
                    if (apagadas > 0)
                        printf("\033[%dD", apagadas);
                    printf("%s\033[K", linha + cursor);
                    if (atras > 0)
                        printf("\033[%dD", atras);
                    fflush(stdout);
                    posicao_tela -= apagadas;
                } else {
                    linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                }
            }
            continue;
        }

        if (c == 27) { /* sequência de escape */
            int c2 = ler_byte_espera(50);
            int parametro = 0;
            int c3;

            /* ESC sozinho (ou Alt+tecla): sem efeito. */
            if (c2 != '[' && c2 != 'O')
                continue;

            c3 = ler_sequencia(&parametro);
            if (c3 < 0)
                continue;

            switch (c3) {
            case 'A': /* cima: histórico anterior */
                if (historico_total == 0)
                    break;
                if (historico_posicao == -1) {
                    free(historico_rascunho);
                    historico_rascunho = strdup(linha);
                    historico_posicao = historico_total;
                }
                if (historico_posicao > 0)
                    historico_posicao--;
                if (linha_reservar(&linha, &capacidade,
                                   (int)strlen(historico[historico_posicao]) + 1) == 0) {
                    snprintf(linha, (size_t)capacidade, "%s",
                             historico[historico_posicao]);
                    tamanho = (int)strlen(linha);
                    cursor = tamanho;
                    linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                }
                break;
            case 'B': /* baixo: próximo do histórico (ou a linha nova) */
                if (historico_posicao == -1)
                    break;
                historico_posicao++;
                if (historico_posicao >= historico_total) {
                    historico_posicao = -1;
                    const char *texto = historico_rascunho != NULL
                                            ? historico_rascunho : "";
                    if (linha_reservar(&linha, &capacidade,
                                       (int)strlen(texto) + 1) == 0) {
                        snprintf(linha, (size_t)capacidade, "%s", texto);
                        tamanho = (int)strlen(linha);
                        cursor = tamanho;
                        linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                    }
                } else if (linha_reservar(&linha, &capacidade,
                                          (int)strlen(historico[historico_posicao]) + 1) == 0) {
                    snprintf(linha, (size_t)capacidade, "%s",
                             historico[historico_posicao]);
                    tamanho = (int)strlen(linha);
                    cursor = tamanho;
                    linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                }
                break;
            case 'C': /* direita: cursor de texto */
                if (cursor < tamanho) {
                    cursor = posicao_direita(linha, tamanho, cursor);
                    linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                }
                break;
            case 'D': /* esquerda: cursor de texto */
                if (cursor > 0) {
                    cursor = posicao_esquerda(linha, cursor);
                    linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                }
                break;
            case 'H': /* Home */
                cursor = 0;
                linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                break;
            case 'F': /* End */
                cursor = tamanho;
                linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                break;
            case '~':
                if (parametro == 1 || parametro == 7) { /* Home */
                    cursor = 0;
                    linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                } else if (parametro == 4 || parametro == 8) { /* End */
                    cursor = tamanho;
                    linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                } else if (parametro == 3) { /* Delete */
                    if (cursor < tamanho) {
                        int depois = posicao_direita(linha, tamanho, cursor);
                        memmove(linha + cursor, linha + depois,
                                (size_t)(tamanho - depois) + 1);
                        tamanho -= depois - cursor;
                        linha_redesenhar(prompt, linha, cursor, &posicao_tela);
                    }
                }
                break;
            default:
                break;
            }
            continue;
        }

        if (c < 32) /* Tab e demais teclas de controle: sem efeito */
            continue;

        /* Caractere comum: insere na posição do cursor. */
        if (linha_reservar(&linha, &capacidade, tamanho + 2) != 0)
            continue;
        int no_fim = cursor == tamanho;
        memmove(linha + cursor + 1, linha + cursor,
                (size_t)(tamanho - cursor) + 1);
        linha[cursor] = (char)c;
        tamanho++;
        cursor++;
        if (no_fim) {
            /* Digitando no fim da linha, o eco simples basta: redesenhar a
             * linha inteira a cada tecla pisca no vídeo de hardware real. */
            printf("%c", c);
            fflush(stdout);
            if (((unsigned char)c & 0xC0) != 0x80)
                posicao_tela++;
        } else {
            linha_redesenhar(prompt, linha, cursor, &posicao_tela);
        }
    }

    printf("\n");
    modo_edicao(0);
    historico_adicionar(linha);
    return linha;
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (tcgetattr(STDIN_FILENO, &terminal_original) == 0)
        terminal_original_valido = 1;

    exibir_boas_vindas();

    for (;;) {
        char prompt[PATH_MAX + 16];
        montar_prompt(prompt, sizeof prompt);

        char *linha = linha_ler(prompt);
        if (linha == NULL)
            break;

        executar_linha(linha);
        free(linha);
    }

    printf("Encerrando o terminal. Até logo!\n");
    historico_liberar();
    return 0;
}
