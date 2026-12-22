/* BoLinux - janela: base comum das janelas gráficas do sergra.
 *
 * Qualquer programa gráfico do BoLinux (hoje o bolsh; no futuro outros)
 * usa a mesma Janela: moldura, barra de título com o botão de fechar (X),
 * arrasto pela barra de título para mover, alça no canto inferior direito
 * para redimensionar e uma área de conteúdo desenhada pelo dono da janela
 * pelos retornos de chamada (callbacks).
 */
#ifndef BOLINUX_JANELA_H
#define BOLINUX_JANELA_H

/* Geometria da janela, em pixels. */
#define JANELA_LARGURA_MINIMA 240
#define JANELA_ALTURA_MINIMA  140
#define JANELA_TITULO         24
#define JANELA_MARGEM          8
#define JANELA_ALCA           16
#define JANELA_FECHAR         14

/* Eventos devolvidos por janela_mouse. */
enum {
    JANELA_EVENTO_NENHUM        = 0,
    JANELA_EVENTO_MOVIDA        = 1,
    JANELA_EVENTO_REDIMENSIONADA = 2,
    JANELA_EVENTO_FECHADA      = 4
};

typedef struct Janela Janela;

/* Desenha o conteúdo da janela (área interna). */
typedef void (*JanelaDesenharConteudo)(Janela *janela);
/* Avisa que o botão de fechar (X) foi apertado. */
typedef void (*JanelaFechar)(Janela *janela);
/* Avisa um clique dentro da área de conteúdo (fora do título e da alça).
 * "botoes" é o estado atual; o clique é avisado na transição de pressão. */
typedef void (*JanelaConteudoMouse)(Janela *janela, int x, int y, int botoes);

struct Janela {
    int x;
    int y;
    int largura;
    int altura;

    const char *titulo;

    int foco;                 /* 1 = primeiro plano (título destacado) */
    int arrasto;              /* nenhum, mover ou redimensionar */
    int deslocamento_x;       /* distância do clique até a borda (mover) */
    int deslocamento_y;
    int botoes;               /* último estado dos botões do mouse */

    JanelaDesenharConteudo desenhar_conteudo;
    JanelaFechar fechar;
    JanelaConteudoMouse mouse_conteudo;

    void *dados;              /* estado do programa dono da janela */
};

/* Prepara a janela centralizada na tela, com título e callbacks. */
void janela_iniciar(Janela *janela, const char *titulo,
                    int largura, int altura,
                    JanelaDesenharConteudo desenhar_conteudo,
                    JanelaFechar fechar, void *dados);

/* Desenha a janela inteira (moldura, título, X, conteúdo e alça). */
void janela_desenhar(Janela *janela);

/* Processa um evento do mouse na posição (x, y) com os botões pressionados
 * (bit 0 = esquerdo). Devolve os eventos JANELA_EVENTO_*. Ao mover, as
 * sobras da área antiga são apagadas por janela_mover_desenho (o sergra
 * chama depois de deslocar os pixels); ao redimensionar, são apagadas aqui. */
int janela_mouse(Janela *janela, int x, int y, int botoes);

/* Move o desenho da janela da posição anterior (x_anterior, y_anterior)
 * para a atual: desloca os pixels já desenhados (blit) e só então apaga as
 * sobras da área antiga. Arrastar deixa de redesenhar o conteúdo inteiro. */
void janela_mover_desenho(Janela *janela, int x_anterior, int y_anterior);

/* Apaga a moldura inteira da janela (usado para limpar uma janela que
 * mudou antes de redesenhar). */
void janela_apagar_area(int x, int y, int largura, int altura);

/* Região de texto disponível dentro da janela. */
int janela_texto_x(const Janela *janela);
int janela_texto_y(const Janela *janela);
int janela_texto_colunas(const Janela *janela);
int janela_texto_linhas(const Janela *janela);

#endif /* BOLINUX_JANELA_H */
