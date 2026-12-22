/* BoLinux - janela: base comum das janelas gráficas do sergra.
 *
 * Implementa o desenho e a interação de uma janela: moldura, barra de
 * título com o botão X, mover (arrastando a barra), redimensionar
 * (arrastando a alça do canto inferior direito) e apagamento das sobras
 * da área antiga (sem piscar a tela).
 */
#include <string.h>

#include "fonte.h"
#include "grafica.h"
#include "janela.h"

#define COR_BORDA  0x3355AAu
#define COR_TITULO 0x224488u
#define COR_TITULO_INATIVA 0x3A4258u
#define COR_FECHAR 0xCC3333u
#define COR_ALCA   0x888888u

static int limitar(int valor, int minimo, int maximo)
{
    if (valor < minimo)
        return minimo;
    if (valor > maximo)
        return maximo;
    return valor;
}

static void centralizar(Janela *janela)
{
    if (janela->largura > grafica_largura() - 40)
        janela->largura = grafica_largura() - 40;
    if (janela->altura > grafica_altura() - 40)
        janela->altura = grafica_altura() - 40;

    janela->x = limitar((grafica_largura() - janela->largura) / 2, 6,
                        grafica_largura() - 60);
    janela->y = limitar((grafica_altura() - janela->altura) / 2, 6,
                        grafica_altura() - 30);
}

void janela_iniciar(Janela *janela, const char *titulo,
                    int largura, int altura,
                    JanelaDesenharConteudo desenhar_conteudo,
                    JanelaFechar fechar, void *dados)
{
    memset(janela, 0, sizeof *janela);
    janela->largura = largura;
    janela->altura = altura;
    janela->titulo = titulo;
    janela->desenhar_conteudo = desenhar_conteudo;
    janela->fechar = fechar;
    janela->dados = dados;
    janela->arrasto = 0;
    centralizar(janela);
}

int janela_texto_x(const Janela *janela)
{
    return janela->x + JANELA_MARGEM;
}

int janela_texto_y(const Janela *janela)
{
    return janela->y + JANELA_TITULO + JANELA_MARGEM;
}

int janela_texto_colunas(const Janela *janela)
{
    int colunas = (janela->largura - 2 * JANELA_MARGEM) / FONTE_LARGURA;
    return colunas < 1 ? 1 : colunas;
}

int janela_texto_linhas(const Janela *janela)
{
    int linhas =
        (janela->altura - JANELA_TITULO - 2 * JANELA_MARGEM) / FONTE_ALTURA;
    return linhas < 1 ? 1 : linhas;
}

static int botao_fechar_x(const Janela *janela)
{
    return janela->x + janela->largura - JANELA_FECHAR - 5;
}

static int botao_fechar_y(const Janela *janela)
{
    return janela->y + (JANELA_TITULO - JANELA_FECHAR) / 2;
}

static void desenhar_botao_fechar(const Janela *janela)
{
    int x = botao_fechar_x(janela);
    int y = botao_fechar_y(janela);

    grafica_retangulo(x, y, JANELA_FECHAR, JANELA_FECHAR, COR_FECHAR);

    for (int i = 0; i < JANELA_FECHAR - 6; i++) {
        grafica_ponto(x + 3 + i, y + 3 + i, GRAFICA_BRANCO);
        grafica_ponto(x + JANELA_FECHAR - 4 - i, y + 3 + i, GRAFICA_BRANCO);
    }
}

/* Limpa apenas as margens em volta da grade de texto. A grade em si é
 * coberta célula a célula pelo conteúdo (cada célula é opaca), então não
 * é preciso apagar a área interna inteira - isso piscava a tela. */
static void limpar_margens(const Janela *janela)
{
    int x0 = janela_texto_x(janela);
    int y0 = janela_texto_y(janela);
    int x1 = x0 + janela_texto_colunas(janela) * FONTE_LARGURA;
    int y1 = y0 + janela_texto_linhas(janela) * FONTE_ALTURA;
    /* Cobre a janela inteira (inclusive a linha logo abaixo do título e a
     * coluna da borda esquerda): sem frestas, mover/redimensionar nunca
     * deixa sobras do quadro anterior. */
    int esq = janela->x;
    int dir = janela->x + janela->largura - 1;
    int topo = janela->y + JANELA_TITULO;
    int base = janela->y + janela->altura - 1;

    grafica_retangulo(esq, topo, dir - esq, y0 - topo, GRAFICA_PRETO);
    grafica_retangulo(esq, y1, dir - esq, base - y1 + 1, GRAFICA_PRETO);
    grafica_retangulo(esq, y0, x0 - esq, y1 - y0, GRAFICA_PRETO);
    grafica_retangulo(x1, y0, dir - x1 + 1, y1 - y0, GRAFICA_PRETO);
}

void janela_desenhar(Janela *janela)
{
    /* Moldura externa: só as bordas. Pintar a área inteira de azul e
     * cobri-la depois fazia a janela piscar azul a cada movimento. */
    int borda_x = janela->x - 2;
    int borda_y = janela->y - 2;
    int borda_largura = janela->largura + 4;
    int borda_altura = janela->altura + 4;

    grafica_retangulo(borda_x, borda_y, borda_largura, 2, COR_BORDA);
    grafica_retangulo(borda_x, borda_y + borda_altura - 2, borda_largura, 2,
                      COR_BORDA);
    grafica_retangulo(borda_x, borda_y, 2, borda_altura, COR_BORDA);
    grafica_retangulo(borda_x + borda_largura - 2, borda_y, 2, borda_altura,
                      COR_BORDA);

    /* Barra de título com o nome e o botão de fechar. */
    grafica_retangulo(janela->x, janela->y, janela->largura,
                      JANELA_TITULO, janela->foco ? COR_TITULO
                                                 : COR_TITULO_INATIVA);
    fonte_desenhar_texto(janela->x + 8,
                         janela->y + (JANELA_TITULO - FONTE_ALTURA) / 2,
                         janela->titulo, (int)strlen(janela->titulo),
                         GRAFICA_BRANCO);
    desenhar_botao_fechar(janela);

    /* Conteúdo e, por cima, as margens em volta da grade de texto. */
    if (janela->desenhar_conteudo != NULL)
        janela->desenhar_conteudo(janela);
    limpar_margens(janela);

    /* Alça de redimensionamento no canto inferior direito. */
    grafica_retangulo(janela->x + janela->largura - JANELA_ALCA + 4,
                      janela->y + janela->altura - JANELA_ALCA + 4,
                      JANELA_ALCA - 6, JANELA_ALCA - 6, COR_ALCA);
}

/* Apaga apenas a parte da área antiga que não será coberta pela nova:
 * apagar a janela inteira antes de redesenhá-la pisca a tela. */
static void apagar_diferenca(int xa, int ya, int la, int aa,
                             int xn, int yn, int ln, int an)
{
    int esq_a = xa - 2, topo_a = ya - 2;
    int dir_a = xa + la + 1, base_a = ya + aa + 1;
    int esq_n = xn - 2, topo_n = yn - 2;
    int dir_n = xn + ln + 1, base_n = yn + an + 1;

    if (topo_a < topo_n)
        grafica_retangulo(esq_a, topo_a, dir_a - esq_a + 1,
                          topo_n - topo_a, GRAFICA_PRETO);
    if (base_a > base_n)
        grafica_retangulo(esq_a, base_n + 1, dir_a - esq_a + 1,
                          base_a - base_n, GRAFICA_PRETO);

    int inicio = topo_a > topo_n ? topo_a : topo_n;
    int fim = base_a < base_n ? base_a : base_n;
    if (fim <= inicio)
        return;

    if (esq_a < esq_n)
        grafica_retangulo(esq_a, inicio, esq_n - esq_a,
                          fim - inicio + 1, GRAFICA_PRETO);
    if (dir_a > dir_n)
        grafica_retangulo(dir_n + 1, inicio, dir_a - dir_n,
                          fim - inicio + 1, GRAFICA_PRETO);
}

int janela_mouse(Janela *janela, int x, int y, int botoes)
{
    int eventos = JANELA_EVENTO_NENHUM;
    int antes = (janela->botoes & 0x01) != 0;
    int agora = (botoes & 0x01) != 0;

    janela->botoes = botoes;

    if (agora && !antes) {
        int no_fechar =
            x >= botao_fechar_x(janela) &&
            x < botao_fechar_x(janela) + JANELA_FECHAR &&
            y >= botao_fechar_y(janela) &&
            y < botao_fechar_y(janela) + JANELA_FECHAR;
        int na_alca =
            x >= janela->x + janela->largura - JANELA_ALCA &&
            y >= janela->y + janela->altura - JANELA_ALCA;
        int no_titulo =
            x >= janela->x && x < janela->x + janela->largura &&
            y >= janela->y && y < janela->y + JANELA_TITULO;

        if (no_fechar) {
            if (janela->fechar != NULL)
                janela->fechar(janela);
            return JANELA_EVENTO_FECHADA;
        }

        if (na_alca) {
            janela->arrasto = 2;
        } else if (no_titulo) {
            janela->arrasto = 1;
            janela->deslocamento_x = x - janela->x;
            janela->deslocamento_y = y - janela->y;
        } else if (janela->mouse_conteudo != NULL &&
                   x >= janela_texto_x(janela) &&
                   x < janela_texto_x(janela) +
                           janela_texto_colunas(janela) * FONTE_LARGURA &&
                   y >= janela_texto_y(janela) &&
                   y < janela_texto_y(janela) +
                           janela_texto_linhas(janela) * FONTE_ALTURA) {
            janela->mouse_conteudo(janela, x, y, botoes);
        }
    } else if (!agora && antes) {
        janela->arrasto = 0;
    }

    if (agora && janela->arrasto != 0) {
        int xa = janela->x, ya = janela->y;
        int la = janela->largura, aa = janela->altura;

        if (janela->arrasto == 1) {
            /* Mover: a janela (com a moldura de 2 px) nunca sai da tela. */
            int maximo_x = grafica_largura() - janela->largura - 2;
            int maximo_y = grafica_altura() - janela->altura - 2;

            if (maximo_x < 2)
                maximo_x = 2;
            if (maximo_y < 2)
                maximo_y = 2;

            janela->x = limitar(x - janela->deslocamento_x, 2, maximo_x);
            janela->y = limitar(y - janela->deslocamento_y, 2, maximo_y);
        } else {
            /* Redimensionar: o tamanho máximo termina na borda da tela. */
            janela->largura =
                limitar(x - janela->x, JANELA_LARGURA_MINIMA,
                        grafica_largura() - janela->x - 2);
            janela->altura =
                limitar(y - janela->y, JANELA_ALTURA_MINIMA,
                        grafica_altura() - janela->y - 2);
        }

        if (xa != janela->x || ya != janela->y) {
            /* Mover: as sobras são apagadas somente depois do blit
             * (janela_mover_desenho), senão a cópia pegaria a área já
             * apagada. */
            eventos |= JANELA_EVENTO_MOVIDA;
        }
        if (la != janela->largura || aa != janela->altura) {
            apagar_diferenca(xa, ya, la, aa,
                             janela->x, janela->y, janela->largura,
                             janela->altura);
            eventos |= JANELA_EVENTO_REDIMENSIONADA;
        }
    }

    return eventos;
}

void janela_mover_desenho(Janela *janela, int x_anterior, int y_anterior)
{
    if (janela->x == x_anterior && janela->y == y_anterior)
        return;

    /* Desloca os pixels já desenhados (com a moldura) e só depois apaga
     * as sobras da área antiga - apagar antes contaminaria a cópia. */
    grafica_copiar(x_anterior - 2, y_anterior - 2,
                   janela->x - 2, janela->y - 2,
                   janela->largura + 4, janela->altura + 4);
    apagar_diferenca(x_anterior, y_anterior, janela->largura, janela->altura,
                     janela->x, janela->y, janela->largura, janela->altura);
}

void janela_apagar_area(int x, int y, int largura, int altura)
{
    grafica_retangulo(x - 2, y - 2, largura + 4, altura + 4, GRAFICA_PRETO);
}
