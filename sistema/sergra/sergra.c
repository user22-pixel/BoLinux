/* BoLinux - sergra: servidor gráfico com janelas.
 *
 * Sai do modo texto do console, liga o modo gráfico pela biblioteca do
 * sistema (libgrafica.bib) e desenha uma janela com um terminal de texto
 * dentro. Na janela roda o bolsh, iniciado num pseudo-terminal (pty):
 *
 *   sergra -bolsh
 *
 * A janela (módulo janela.c, comum a futuros programas gráficos) pode ser
 * movida (arrastando a barra de título), redimensionada (arrastando o
 * canto inferior direito) e fechada pelo botão X - no bolsh, fechar a
 * janela encerra o servidor gráfico e volta ao texto. O teclado digita no
 * bolsh da janela e o mouse move o ponteiro. Alt Gr também encerra.
 *
 * O comando "sergra" do bolsh só aceita -bolsh e fica bloqueado dentro
 * da própria janela (variável SERGRA_ATIVO), sem recursão.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <linux/kd.h>

#include "emulador.h"
#include "fonte.h"
#include "grafica.h"
#include "janela.h"
#include "terminal.h"

#define TERMINAL "/dis/tty1"
#define MOUSE    "/dis/input/mice"
#define PTMX     "/dis/ptmx"
#define BOLSH    "/programas/bolsh"

/* Códigos de tecla no modo K_MEDIUMRAW: o kernel entrega os keycodes do
 * subsistema de entrada (KEY_*) com o bit 0x80 no soltar. Para letras os
 * keycodes coincidem com os scancodes AT, mas as teclas especiais (setas,
 * Alt Gr...) têm valores próprios. Os scancodes E0 xx do protocolo AT
 * também são aceitos, por segurança. */
#define SCANCODE_PREFIXO 0xE0
#define SCANCODE_ALT_GR  0x38

#define KEYCODE_ALT_GR   100 /* KEY_RIGHTALT */
#define KEYCODE_CIMA     103 /* KEY_UP */
#define KEYCODE_BAIXO    108 /* KEY_DOWN */
#define KEYCODE_ESQUERDA 105 /* KEY_LEFT */
#define KEYCODE_DIREITA  106 /* KEY_RIGHT */
#define KEYCODE_HOME     102
#define KEYCODE_PAGEUP   104 /* KEY_PAGEUP */
#define KEYCODE_END      107
#define KEYCODE_PAGEDOWN 109 /* KEY_PAGEDOWN */
#define KEYCODE_DELETE   111

/* Cor do texto no terminal da janela (0xRRGGBB). */
#define COR_TEXTO 0xDDDDDDu

/* Barra de rolagem: largura e cores do trilho e da alça. */
#define LARGURA_BARRA 4
#define COR_TRILHO    0x222222u
#define COR_BARRA     0x999999u

/* Raio do ponteiro do mouse, em pixels (o branco; a sombra é 1 maior). */
#define RAIO_BOLINHA 4
#define RAIO_SOMBRA  (RAIO_BOLINHA + 1)

/* Mouse: descritor, posição na tela, botões e pacote em montagem. */
struct Mouse {
    int fd;
    int x;
    int y;
    int botoes;
    int rodinha;              /* 1 = pacotes de 4 bytes (roda habilitada) */
    unsigned char pacote[4];
    int posicao;
};

/* Bolsh da janela: processo em um pseudo-terminal (pty). */
struct Bolsh {
    pid_t pid;
    int master;
    int encerrado;
};

static struct Mouse mouse = { -1, 0, 0, 0, 0, { 0, 0, 0, 0 }, 0 };
static struct Bolsh bolsh = { -1, -1, 0 };
/* -------------------------------------------------------------------------
 * Janela principal e diálogo de confirmação
 * ------------------------------------------------------------------------- */

static Janela janela;
static Emulador emu;

/* Pedido de saída por sinal, pelo X confirmado ou por Alt Gr. */
static volatile sig_atomic_t saida_pedida;

/* Diálogo de confirmação de saída, desenhado com o módulo de janela
 * padrão do sistema, sobre a janela do bolsh. */
static struct {
    int ativo;
    Janela janela;
    int botoes_antes;
} dialogo;

/* Alguma coisa do diálogo mudou e a tela precisa ser redesenhada. */
static int dialogo_mudou;

/* Eventos de mouse acumulados até o próximo desenho. */
static int mudanca_pendente;

/* Última posição desenhada de cada janela: base do blit ao arrastar. */
static int janela_desenho_x = -1, janela_desenho_y = -1;
static int dialogo_desenho_x = -1, dialogo_desenho_y = -1;

/* Ponteiro do mouse: posição e o fundo salvo embaixo dele. */
static struct {
    int x;
    int y;
    unsigned int fundo[(2 * RAIO_SOMBRA + 1) * (2 * RAIO_SOMBRA + 1)];
} bolinha;

static int limitar(int valor, int minimo, int maximo)
{
    if (valor < minimo)
        return minimo;
    if (valor > maximo)
        return maximo;
    return valor;
}

/* -------------------------------------------------------------------------
 * Unicode: o console do BoLinux é UTF-8, então a janela guarda code
 * points e precisa da tabela unicode -> glifo da fonte, obtida do kernel
 * (GIO_UNIMAP) para desenhar exatamente o que o console desenharia.
 * ------------------------------------------------------------------------- */

static struct unipair *mapa_unicode;
static int total_unicode;

static void carregar_mapa_unicode(int fd_console)
{
    struct unimapdesc descricao;
    memset(&descricao, 0, sizeof descricao);

    /* A primeira chamada sem espaço devolve a quantidade em entry_ct. */
    if (ioctl(fd_console, GIO_UNIMAP, &descricao) == 0 || descricao.entry_ct == 0)
        return;

    struct unipair *pares = calloc(descricao.entry_ct, sizeof *pares);
    if (pares == NULL)
        return;

    descricao.entries = pares;
    if (ioctl(fd_console, GIO_UNIMAP, &descricao) == 0) {
        mapa_unicode = pares;
        total_unicode = descricao.entry_ct;
    } else {
        free(pares);
    }
}

/* Glifo da fonte para um code point; -1 quando não há como desenhar. */
static int glifo_do_caractere(uint32_t c)
{
    for (int i = 0; i < total_unicode; i++)
        if (mapa_unicode[i].unicode == c)
            return mapa_unicode[i].fontpos;

    /* Sem tabela do console: usa o próprio código para Latin-1. */
    if (c < 256)
        return (int)c;
    return -1;
}

/* -------------------------------------------------------------------------
 * Ponteiro do mouse
 * ------------------------------------------------------------------------- */

static void bolinha_restaurar(void)
{
    int indice = 0;

    for (int dy = -RAIO_SOMBRA; dy <= RAIO_SOMBRA; dy++)
        for (int dx = -RAIO_SOMBRA; dx <= RAIO_SOMBRA; dx++)
            grafica_ponto(bolinha.x + dx, bolinha.y + dy,
                          bolinha.fundo[indice++]);
}

static void bolinha_desenhar(void)
{
    int indice = 0;

    for (int dy = -RAIO_SOMBRA; dy <= RAIO_SOMBRA; dy++)
        for (int dx = -RAIO_SOMBRA; dx <= RAIO_SOMBRA; dx++)
            bolinha.fundo[indice++] =
                grafica_obter_ponto(bolinha.x + dx, bolinha.y + dy);

    /* Sombra preta em volta: círculo maior preto com o branco por cima. */
    grafica_bolinha(bolinha.x, bolinha.y, RAIO_SOMBRA, GRAFICA_PRETO);
    grafica_bolinha(bolinha.x, bolinha.y, RAIO_BOLINHA, GRAFICA_BRANCO);
}

/* -------------------------------------------------------------------------
 * Conteúdo da janela: terminal de texto
 * ------------------------------------------------------------------------- */

/* Cache das células de texto já desenhadas: redesenhar só o que mudou
 * evita limpar a área inteira (o que pisca a tela) a cada tecla. */
static uint32_t celulas_desenhadas[EMU_LINHAS_MAX][EMU_COLUNAS_MAX];
static int cursor_desenhado_linha = -1;
static int cursor_desenhado_coluna = -1;

static void invalidar_texto(void)
{
    memset(celulas_desenhadas, 0xFF, sizeof celulas_desenhadas);
    cursor_desenhado_linha = -1;
    cursor_desenhado_coluna = -1;
}

/* Barra de rolagem da área de texto: aparece só quando o histórico passa
 * da área visível. Guarda o último desenho para redesenhar apenas quando
 * a geometria muda (o desenho da janela é incremental). */
static struct {
    int visivel;
    int x, y, altura, posicao, tamanho;
} barra;

static void desenhar_barra_rolagem(void)
{
    int linhas = janela_texto_linhas(&janela);
    int total = emu_total(&emu);
    int x = janela_texto_x(&janela) +
            janela_texto_colunas(&janela) * FONTE_LARGURA + 3;
    int y = janela_texto_y(&janela);
    int altura = linhas * FONTE_ALTURA;

    int visivel = total > linhas;
    int posicao = 0, tamanho = 0;

    if (visivel) {
        tamanho = altura * linhas / total;
        if (tamanho < 12)
            tamanho = 12;
        posicao = (altura - tamanho) * emu_topo(&emu) / (total - linhas);
    }

    if (barra.visivel &&
        (barra.x != x || barra.y != y || barra.altura != altura)) {
        /* A janela mudou de tamanho: apaga o desenho antigo. */
        grafica_retangulo(barra.x, barra.y, LARGURA_BARRA, barra.altura,
                          GRAFICA_PRETO);
        barra.visivel = 0;
    }

    if (!visivel) {
        if (barra.visivel) {
            grafica_retangulo(barra.x, barra.y, LARGURA_BARRA, barra.altura,
                              GRAFICA_PRETO);
            barra.visivel = 0;
        }
        return;
    }

    if (barra.visivel && barra.posicao == posicao && barra.tamanho == tamanho)
        return;

    grafica_retangulo(x, y, LARGURA_BARRA, altura, COR_TRILHO);
    grafica_retangulo(x, y + posicao, LARGURA_BARRA, tamanho, COR_BARRA);

    barra.visivel = 1;
    barra.x = x;
    barra.y = y;
    barra.altura = altura;
    barra.posicao = posicao;
    barra.tamanho = tamanho;
}

/* Desenha uma célula 8x16: apaga o bloco e escreve o glifo do code point. */
static void desenhar_celula(int x, int y, uint32_t c)
{
    grafica_retangulo(x, y, FONTE_LARGURA, FONTE_ALTURA, GRAFICA_PRETO);

    if (c == ' ')
        return;

    int glifo = glifo_do_caractere(c);
    if (glifo >= 0)
        fonte_desenhar_glifo(x, y, glifo, COR_TEXTO);
}

/* Desenha o conteúdo visível do terminal na janela, apenas o que mudou
 * desde o último desenho. */
static void desenhar_area_texto(void)
{
    int colunas = janela_texto_colunas(&janela);
    int linhas = janela_texto_linhas(&janela);
    int x0 = janela_texto_x(&janela);
    int y0 = janela_texto_y(&janela);

    for (int linha = 0; linha < linhas; linha++) {
        for (int coluna = 0; coluna < colunas; coluna++) {
            uint32_t c = emu_caractere(&emu, linha, coluna);
            if (celulas_desenhadas[linha][coluna] == c)
                continue;
            celulas_desenhadas[linha][coluna] = c;
            desenhar_celula(x0 + coluna * FONTE_LARGURA,
                            y0 + linha * FONTE_ALTURA, c);
        }
    }

    desenhar_barra_rolagem();

    /* Cursor do terminal: um traço embaixo da posição atual, redesenhado
     * apenas quando muda de lugar. */
    int cursor_linha = emu_cursor_linha(&emu);
    int cursor_coluna = emu_cursor_coluna(&emu);

    if (cursor_linha == cursor_desenhado_linha &&
        cursor_coluna == cursor_desenhado_coluna)
        return;

    if (cursor_desenhado_linha >= 0)
        desenhar_celula(x0 + cursor_desenhado_coluna * FONTE_LARGURA,
                        y0 + cursor_desenhado_linha * FONTE_ALTURA,
                        emu_caractere(&emu, cursor_desenhado_linha,
                                      cursor_desenhado_coluna));

    if (cursor_linha >= 0 && cursor_coluna >= 0 && cursor_coluna < colunas) {
        grafica_retangulo(x0 + cursor_coluna * FONTE_LARGURA,
                          y0 + cursor_linha * FONTE_ALTURA + FONTE_ALTURA - 2,
                          FONTE_LARGURA, 2, COR_TEXTO);
        cursor_desenhado_linha = cursor_linha;
        cursor_desenhado_coluna = cursor_coluna;
    } else {
        cursor_desenhado_linha = -1;
        cursor_desenhado_coluna = -1;
    }
}

/* Rola o terminal (negativo = para cima) e redesenha a área de texto. */
static void rolar_tela(int linhas)
{
    if (!emu_rolar(&emu, linhas))
        return;

    invalidar_texto();
    desenhar_area_texto();
}

/* Chamado pelo módulo janela para desenhar a área de conteúdo. */
static void conteudo_desenhar(Janela *propria)
{
    (void)propria;
    desenhar_area_texto();
}

/* -------------------------------------------------------------------------
 * Diálogo de confirmação de saída
 *
 * Usa o mesmo módulo de janela do sistema (moldura, título, X) e desenha
 * uma caixa branca com a pergunta e os botões Sim/Não.
 * ------------------------------------------------------------------------- */

#define DIALOGO_LARGURA 380
#define DIALOGO_ALTURA  170
#define BOTAO_LARGURA   96
#define BOTAO_ALTURA    24
#define COR_BOTAO       0xCCCCCCu

/* Desenha texto UTF-8 (fonte 8x16) sem passar de "limite" pixels. */
static void desenhar_texto(int x, int y, const char *texto,
                           unsigned int cor, int limite)
{
    const unsigned char *p = (const unsigned char *)texto;

    while (*p != '\0' && x + FONTE_LARGURA <= limite) {
        uint32_t c = *p++;
        int extras = 0;

        if (c >= 0xF0) {
            extras = 3;
            c &= 0x07;
        } else if (c >= 0xE0) {
            extras = 2;
            c &= 0x0F;
        } else if (c >= 0xC0) {
            extras = 1;
            c &= 0x1F;
        }

        for (int i = 0; i < extras && (*p & 0xC0) == 0x80; i++)
            c = (c << 6) | (*p++ & 0x3F);

        int glifo = glifo_do_caractere(c);
        if (glifo >= 0)
            fonte_desenhar_glifo(x, y, glifo, cor);
        x += FONTE_LARGURA;
    }
}

/* Posição dos botões dentro do diálogo (muda quando a janela muda). */
static void botoes_geometria(const Janela *propria,
                             int *sim_x, int *sim_y,
                             int *nao_x, int *nao_y)
{
    int x0 = janela_texto_x(propria);
    int largura = janela_texto_colunas(propria) * FONTE_LARGURA;
    int altura = janela_texto_linhas(propria) * FONTE_ALTURA;

    *sim_y = janela_texto_y(propria) + altura - BOTAO_ALTURA - 12;
    *nao_y = *sim_y;
    *sim_x = x0 + largura / 2 - BOTAO_LARGURA - 8;
    *nao_x = x0 + largura / 2 + 8;
}

/* Colunas ocupadas por um texto UTF-8 (bytes de continuação não contam). */
static int colunas_texto(const char *texto)
{
    int colunas = 0;

    for (const unsigned char *p = (const unsigned char *)texto; *p != '\0'; p++)
        if ((*p & 0xC0) != 0x80)
            colunas++;

    return colunas;
}

static void desenhar_botao(int x, int y, const char *rotulo)
{
    grafica_retangulo(x, y, BOTAO_LARGURA, BOTAO_ALTURA, GRAFICA_PRETO);
    grafica_retangulo(x + 2, y + 2, BOTAO_LARGURA - 4, BOTAO_ALTURA - 4,
                      COR_BOTAO);
    desenhar_texto(x + (BOTAO_LARGURA - colunas_texto(rotulo) * FONTE_LARGURA) / 2,
                   y + (BOTAO_ALTURA - FONTE_ALTURA) / 2,
                   rotulo, GRAFICA_PRETO, x + BOTAO_LARGURA);
}

/* Conteúdo da janela do diálogo: caixa branca, pergunta e botões. */
static void dialogo_conteudo(Janela *propria)
{
    int x0 = janela_texto_x(propria);
    int y0 = janela_texto_y(propria);
    int largura = janela_texto_colunas(propria) * FONTE_LARGURA;
    int altura = janela_texto_linhas(propria) * FONTE_ALTURA;

    /* A caixa branca do diálogo. */
    grafica_retangulo(x0, y0, largura, altura, GRAFICA_BRANCO);

    desenhar_texto(x0 + 16, y0 + 16,
                   "Deseja realmente sair do BoLinux?",
                   GRAFICA_PRETO, x0 + largura - 8);

    int sim_x, sim_y, nao_x, nao_y;
    botoes_geometria(propria, &sim_x, &sim_y, &nao_x, &nao_y);
    desenhar_botao(sim_x, sim_y, "Sim");
    desenhar_botao(nao_x, nao_y, "Não");
}

/* X do diálogo: cancela a saída. */
static void dialogo_fechar(Janela *propria)
{
    (void)propria;
    dialogo.ativo = 0;
    dialogo_mudou = 1;
}

static void dialogo_abrir(void)
{
    if (dialogo.ativo)
        return;

    janela_iniciar(&dialogo.janela, "Sair", DIALOGO_LARGURA, DIALOGO_ALTURA,
                   dialogo_conteudo, dialogo_fechar, NULL);
    dialogo.ativo = 1;
    /* O clique que abriu o diálogo não pode valer como clique num botão. */
    dialogo.botoes_antes = mouse.botoes;
    dialogo_mudou = 1;
}

/* Redesenha a tela inteira (janela e diálogo) e o ponteiro do mouse.
 * Usado quando a mudança veio do teclado, fora do fluxo do mouse. */
static void dialogo_redesenhar(void)
{
    bolinha_restaurar();
    invalidar_texto();
    janela_desenhar(&janela);
    if (dialogo.ativo)
        janela_desenhar(&dialogo.janela);
    bolinha_desenhar();
}

/* Teclado com o diálogo aberto: s = sim, n/ESC/Alt Gr = não.
 * Devolve sempre 0 (a tecla não vai para o bolsh). */
static int dialogo_tecla(int tecla, int solto)
{
    if (solto)
        return 0;

    if (tecla == 0x1F) {          /* s */
        saida_pedida = 1;
    } else if (tecla == 0x31 ||   /* n */
               tecla == 0x01 ||   /* ESC */
               tecla == KEYCODE_ALT_GR) {
        dialogo.ativo = 0;
        dialogo_redesenhar();
    }

    return 0;
}

/* Mouse com o diálogo aberto: só ele recebe os eventos. */
static void dialogo_processar_mouse(int botoes)
{
    int eventos = janela_mouse(&dialogo.janela, mouse.x, mouse.y, botoes);

    if (eventos & (JANELA_EVENTO_MOVIDA | JANELA_EVENTO_REDIMENSIONADA))
        dialogo_mudou = 1;

    int agora = (botoes & 0x01) != 0;
    int antes = (dialogo.botoes_antes & 0x01) != 0;
    dialogo.botoes_antes = botoes;

    if (!agora || antes)
        return;

    int sim_x, sim_y, nao_x, nao_y;
    botoes_geometria(&dialogo.janela, &sim_x, &sim_y, &nao_x, &nao_y);

    if (mouse.x >= sim_x && mouse.x < sim_x + BOTAO_LARGURA &&
        mouse.y >= sim_y && mouse.y < sim_y + BOTAO_ALTURA) {
        saida_pedida = 1;
    } else if (mouse.x >= nao_x && mouse.x < nao_x + BOTAO_LARGURA &&
               mouse.y >= nao_y && mouse.y < nao_y + BOTAO_ALTURA) {
        dialogo.ativo = 0;
        dialogo_mudou = 1;
    }
}

/* -------------------------------------------------------------------------
 * Bolsh da janela (pseudo-terminal)
 * ------------------------------------------------------------------------- */

static void bolsh_tamanho(int colunas, int linhas)
{
    if (bolsh.master < 0)
        return;

    struct winsize tamanho;
    memset(&tamanho, 0, sizeof tamanho);
    tamanho.ws_row = (unsigned short)linhas;
    tamanho.ws_col = (unsigned short)colunas;
    ioctl(bolsh.master, TIOCSWINSZ, &tamanho);
}

static int bolsh_iniciar(int colunas, int linhas)
{
    bolsh.master = open(PTMX, O_RDWR | O_NOCTTY);
    if (bolsh.master < 0)
        return -1;

    /* grantpt pode falhar sem devpts montado; em kernels modernos a
     * escrava é aberta por TIOCGPTPEER e não depende disso. */
    grantpt(bolsh.master);
    if (unlockpt(bolsh.master) != 0) {
        close(bolsh.master);
        bolsh.master = -1;
        return -1;
    }

    int escravo = ioctl(bolsh.master, TIOCGPTPEER, O_RDWR | O_NOCTTY);
    if (escravo < 0) {
        char *nome = ptsname(bolsh.master);
        if (nome != NULL)
            escravo = open(nome, O_RDWR | O_NOCTTY);
    }
    if (escravo < 0) {
        close(bolsh.master);
        bolsh.master = -1;
        return -1;
    }

    bolsh_tamanho(colunas, linhas);

    pid_t pid = fork();
    if (pid < 0) {
        close(escravo);
        close(bolsh.master);
        bolsh.master = -1;
        return -1;
    }

    if (pid == 0) {
        /* Filho: a escrava do pty vira o terminal de controle do bolsh. */
        setsid();
        ioctl(escravo, TIOCSCTTY, 0);

        dup2(escravo, STDIN_FILENO);
        dup2(escravo, STDOUT_FILENO);
        dup2(escravo, STDERR_FILENO);
        if (escravo > STDERR_FILENO)
            close(escravo);
        close(bolsh.master);

        /* Marca a janela: o comando "sergra" não funciona aqui dentro. */
        setenv("SERGRA_ATIVO", "1", 1);

        execl(BOLSH, "bolsh", (char *)NULL);
        _exit(127);
    }

    close(escravo);
    bolsh.pid = pid;
    return 0;
}

static void bolsh_encerrar(void)
{
    if (bolsh.master >= 0) {
        close(bolsh.master);
        bolsh.master = -1;
    }

    if (bolsh.pid > 0) {
        kill(bolsh.pid, SIGHUP);
        waitpid(bolsh.pid, NULL, 0);
        bolsh.pid = -1;
    }
}

/* Escreve teclas no bolsh da janela. */
static void bolsh_digitar(const char *dados, int quantidade)
{
    if (bolsh.master < 0 || bolsh.encerrado)
        return;
    if (write(bolsh.master, dados, quantidade) < 0)
        return;
}

/* -------------------------------------------------------------------------
 * Teclado
 * ------------------------------------------------------------------------- */

/* Tabela scancode/keycode -> caractere, teclado US. */
static const char mapa_normal[128] = {
    [0x01] = 27,  [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4',
    [0x06] = '5', [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0A] = '9',
    [0x0B] = '0', [0x0C] = '-', [0x0D] = '=', [0x0E] = 127, [0x0F] = '\t',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't',
    [0x15] = 'y', [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p',
    [0x1A] = '[', [0x1B] = ']', [0x1C] = '\r',
    [0x1E] = 'a', [0x1F] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g',
    [0x23] = 'h', [0x24] = 'j', [0x25] = 'k', [0x26] = 'l', [0x27] = ';',
    [0x28] = '\'', [0x29] = '`', [0x2B] = '\\',
    [0x2C] = 'z', [0x2D] = 'x', [0x2E] = 'c', [0x2F] = 'v', [0x30] = 'b',
    [0x31] = 'n', [0x32] = 'm', [0x33] = ',', [0x34] = '.', [0x35] = '/',
    [0x39] = ' ',
};

static const char mapa_shift[128] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$', [0x06] = '%',
    [0x07] = '^', [0x08] = '&', [0x09] = '*', [0x0A] = '(', [0x0B] = ')',
    [0x0C] = '_', [0x0D] = '+', [0x1A] = '{', [0x1B] = '}', [0x27] = ':',
    [0x28] = '"', [0x29] = '~', [0x2B] = '|', [0x33] = '<', [0x34] = '>',
    [0x35] = '?',
};

static int tecla_shift;
static int tecla_ctrl;
static int tecla_caps;
static int tecla_prefixo;

/* Linhas por Page Up/Page Down: uma tela menos uma de sobreposição. */
static int tamanho_pagina(void)
{
    int linhas = janela_texto_linhas(&janela);
    return linhas > 1 ? linhas - 1 : 1;
}

/* Processa um código de tecla. Retorna 1 quando Alt Gr é pressionada
 * (hora de sair). */
static int teclado_processar(unsigned char codigo)
{
    if (codigo == SCANCODE_PREFIXO) {
        tecla_prefixo = 1;
        return 0;
    }

    int solto = codigo & 0x80;
    int tecla = codigo & 0x7F;

    /* Diálogo aberto: captura o teclado (s = sim, n/ESC/Alt Gr = não). */
    if (dialogo.ativo) {
        int prefixo = tecla_prefixo;
        tecla_prefixo = 0;

        if (prefixo)
            return tecla == SCANCODE_ALT_GR && !solto
                       ? dialogo_tecla(KEYCODE_ALT_GR, 0) : 0;

        return dialogo_tecla(tecla, solto);
    }

    if (tecla_prefixo) {
        tecla_prefixo = 0;

        if (!solto) {
            const char *sequencia = NULL;

            switch (tecla) {
            case 0x48: sequencia = "\033[A"; break;  /* cima */
            case 0x50: sequencia = "\033[B"; break;  /* baixo */
            case 0x4D: sequencia = "\033[C"; break;  /* direita */
            case 0x4B: sequencia = "\033[D"; break;  /* esquerda */
            case 0x47: sequencia = "\033[H"; break;  /* home */
            case 0x49: rolar_tela(-tamanho_pagina()); break; /* page up */
            case 0x4F: sequencia = "\033[F"; break;  /* end */
            case 0x51: rolar_tela(tamanho_pagina()); break;  /* page down */
            case 0x53: sequencia = "\033[3~"; break; /* delete */
            case SCANCODE_ALT_GR:
                return 1; /* Alt Gr encerra o sergra */
            }

            if (sequencia != NULL)
                bolsh_digitar(sequencia, (int)strlen(sequencia));
        }
        return 0;
    }

    switch (tecla) {
    case 0x2A: case 0x36: /* shift */
        tecla_shift = !solto;
        return 0;
    case 0x1D:           /* ctrl */
        tecla_ctrl = !solto;
        return 0;
    case 0x3A:           /* caps lock */
        if (!solto)
            tecla_caps = !tecla_caps;
        return 0;
    }

    if (solto)
        return 0;

    /* Teclas especiais pelos keycodes do modo K_MEDIUMRAW. */
    {
        const char *sequencia = NULL;

        switch (tecla) {
        case KEYCODE_CIMA:     sequencia = "\033[A"; break;
        case KEYCODE_BAIXO:    sequencia = "\033[B"; break;
        case KEYCODE_DIREITA:  sequencia = "\033[C"; break;
        case KEYCODE_ESQUERDA: sequencia = "\033[D"; break;
        case KEYCODE_HOME:     sequencia = "\033[H"; break;
        case KEYCODE_PAGEUP:   rolar_tela(-tamanho_pagina()); return 0;
        case KEYCODE_END:      sequencia = "\033[F"; break;
        case KEYCODE_PAGEDOWN: rolar_tela(tamanho_pagina()); return 0;
        case KEYCODE_DELETE:   sequencia = "\033[3~"; break;
        case KEYCODE_ALT_GR:
            return 1; /* Alt Gr encerra o sergra */
        }

        if (sequencia != NULL) {
            bolsh_digitar(sequencia, (int)strlen(sequencia));
            return 0;
        }
    }

    char c = tecla_shift ? mapa_shift[tecla] : mapa_normal[tecla];
    if (c == 0 && tecla < 128)
        c = mapa_normal[tecla];
    if (c == 0)
        return 0;

    if (c >= 'a' && c <= 'z' && (tecla_caps ^ tecla_shift))
        c -= 'a' - 'A';

    if (tecla_ctrl) {
        char base = mapa_normal[tecla];
        if (base >= 'a' && base <= 'z')
            c = (char)(base - 'a' + 1);
        else if (base == '[')
            c = 27;
        else if (base == '\\')
            c = 28;
        else if (base == ']')
            c = 29;
    }

    bolsh_digitar(&c, 1);
    return 0;
}

/* Lê o teclado. Retorna 1 quando Alt Gr foi pressionada (hora de sair). */
static int ler_teclado(int fd_terminal)
{
    unsigned char teclas[16];
    ssize_t lidos = read(fd_terminal, teclas, sizeof teclas);

    if (lidos < 0 && errno == EINTR)
        return 0;
    if (lidos <= 0)
        return 1;

    for (ssize_t i = 0; i < lidos; i++)
        if (teclado_processar(teclas[i]))
            return 1;

    return 0;
}

/* -------------------------------------------------------------------------
 * Mouse
 * ------------------------------------------------------------------------- */

/* Acelera o ponteiro: o touchpad entrega deslocamentos pequenos e, sem
 * isso, o cursor mal sai do lugar. Movimentos maiores ganham mais, para
 * atravessar a tela sem perder o ajuste fino. */
static int acelerar_mouse(int d)
{
    int magnitude = d < 0 ? -d : d;

    if (magnitude <= 1)
        return d * 2;
    if (magnitude <= 4)
        return d * 3;
    return d * 4;
}

static void processar_mouse(int botoes, int dx, int dy, int dz)
{
    dx = acelerar_mouse(dx);
    dy = acelerar_mouse(dy);

    /* Atualiza a posição antes de atender: clique e arrasto são testados
     * na posição atual, não na do pacote anterior. */
    mouse.x = limitar(mouse.x + dx, 0, grafica_largura() - 1);
    mouse.y = limitar(mouse.y - dy, 0, grafica_altura() - 1); /* y inverte */
    mouse.botoes = botoes;

    /* Roda do mouse: rola o histórico do terminal, uma linha por dente. */
    if (dz != 0 && !dialogo.ativo)
        rolar_tela(-dz);

    /* Com o diálogo aberto, só ele recebe o mouse. */
    if (dialogo.ativo) {
        dialogo_processar_mouse(botoes);
        bolinha.x = mouse.x;
        bolinha.y = mouse.y;
        return;
    }

    int eventos = janela_mouse(&janela, mouse.x, mouse.y, botoes);

    if (eventos & JANELA_EVENTO_REDIMENSIONADA) {
        int colunas = janela_texto_colunas(&janela);
        int linhas = janela_texto_linhas(&janela);
        emu_redimensionar(&emu, colunas, linhas);
        bolsh_tamanho(colunas, linhas);
        invalidar_texto();
    }
    /* Ao mover não invalida nada: o blit leva o texto junto e o cache de
     * células continua válido (ele guarda o que há em cada célula). */

    mudanca_pendente |= eventos &
        (JANELA_EVENTO_MOVIDA | JANELA_EVENTO_REDIMENSIONADA);

    bolinha.x = mouse.x;
    bolinha.y = mouse.y;
}

/* Desenha uma única vez o que mudou desde o último lote de pacotes do
 * mouse (redesenhar a cada pacote deixava o arrasto lento e piscando). */
static void finalizar_mouse(void)
{
    if (dialogo_mudou != 0) {
        /* Mudança no diálogo (abriu, fechou, moveu): apaga a moldura
         * antiga e redesenha tudo. */
        if (dialogo_desenho_x >= 0)
            janela_apagar_area(dialogo_desenho_x, dialogo_desenho_y,
                               dialogo.janela.largura, dialogo.janela.altura);
        invalidar_texto();
        janela_desenhar(&janela);
        janela_desenho_x = janela.x;
        janela_desenho_y = janela.y;
        if (dialogo.ativo) {
            janela_desenhar(&dialogo.janela);
            dialogo_desenho_x = dialogo.janela.x;
            dialogo_desenho_y = dialogo.janela.y;
        } else {
            dialogo_desenho_x = -1;
            dialogo_desenho_y = -1;
        }
    } else if ((mudanca_pendente & JANELA_EVENTO_REDIMENSIONADA) == 0 &&
               (mudanca_pendente & JANELA_EVENTO_MOVIDA) != 0) {
        /* Mover: desloca os pixels já desenhados e redesenha só a moldura
         * e o que ficou exposto - o texto acompanha o blit. */
        int dx = janela.x - janela_desenho_x;
        int dy = janela.y - janela_desenho_y;

        janela_mover_desenho(&janela, janela_desenho_x, janela_desenho_y);
        /* A barra de rolagem andou junto com o blit: só registra. */
        if (barra.visivel) {
            barra.x += dx;
            barra.y += dy;
        }
        janela_desenhar(&janela);
        janela_desenho_x = janela.x;
        janela_desenho_y = janela.y;
    } else if (mudanca_pendente != 0) {
        invalidar_texto();
        janela_desenhar(&janela);
        janela_desenho_x = janela.x;
        janela_desenho_y = janela.y;
    }

    mudanca_pendente = JANELA_EVENTO_NENHUM;
    dialogo_mudou = 0;

    bolinha_desenhar();
}

/* Liga o modo IMPS/2 do mousedev: pacotes de 4 bytes, com a roda no
 * último. A sequência é a padrão de mouse PS/2 (taxas 200, 100 e 80). */
static void habilitar_roda(void)
{
    static const unsigned char sequencia[] = { 0xF3, 200, 0xF3, 100, 0xF3, 80 };
    unsigned char resposta[32];

    if (write(mouse.fd, sequencia, sizeof sequencia) != (ssize_t)sizeof sequencia)
        return;

    /* O mousedev responde aos comandos PS/2; descarta as respostas para
     * não confundi-las com pacotes do mouse. */
    while (read(mouse.fd, resposta, sizeof resposta) > 0)
        ;

    mouse.rodinha = 1;
}

/* Lê os bytes do mouse e monta os pacotes do protocolo:
 * byte 0 = botões, byte 1 = deslocamento x, byte 2 = y e, no modo
 * IMPS/2, byte 3 = roda (positivo para cima). */
static void ler_mouse(void)
{
    unsigned char dados[16];
    ssize_t lidos;
    int tamanho = mouse.rodinha ? 4 : 3;
    int leituras = 0;

    /* Uma única restauração por lote: o ponteiro só é redesenhado no fim
     * (finalizar_mouse). Restaurar a cada pacote pintava o fundo salvo em
     * posições intermediárias, deixando o arrasto da janela tremido. */
    bolinha_restaurar();

    /* Drena a fila do mouse antes de desenhar: um redeseno por lote em
     * vez de um por leitura, e o ponteiro acompanha a posição final.
     * O limite evita ficar preso lendo se o dispositivo não parar. */
    while (leituras++ < 8 &&
           (lidos = read(mouse.fd, dados, sizeof dados)) > 0) {
        for (ssize_t i = 0; i < lidos; i++) {
            /* O primeiro byte do pacote sempre tem o bit 3 ligado. */
            if (mouse.posicao == 0 && !(dados[i] & 0x08))
                continue;

            mouse.pacote[mouse.posicao++] = dados[i];
            if (mouse.posicao < tamanho)
                continue;

            mouse.posicao = 0;
            int botoes = mouse.pacote[0] & 0x07;
            int dx = (signed char)mouse.pacote[1];
            int dy = (signed char)mouse.pacote[2];
            int dz = mouse.rodinha ? (signed char)mouse.pacote[3] : 0;
            processar_mouse(botoes, dx, dy, dz);
        }
    }

    finalizar_mouse();
}

/* -------------------------------------------------------------------------
 * Saída do bolsh
 * ------------------------------------------------------------------------- */

static void ler_saida_bolsh(void)
{
    char dados[256];
    ssize_t lidos = read(bolsh.master, dados, sizeof dados);

    if (lidos < 0) {
        if (errno == EINTR)
            return;
        lidos = 0;
    }

    bolinha_restaurar();

    if (lidos > 0) {
        emu_escrever(&emu, dados, (int)lidos);
    } else {
        static const char aviso[] =
            "\r\n[processo encerrado - Alt Gr para sair]\r\n";
        bolsh.encerrado = 1;
        emu_escrever(&emu, aviso, (int)strlen(aviso));
    }

    desenhar_area_texto();
    bolinha_desenhar();
}

/* -------------------------------------------------------------------------
 * Laço principal
 * ------------------------------------------------------------------------- */

static void pedir_saida(int sinal)
{
    (void)sinal;
    saida_pedida = 1;
}

static void preparar_saida_por_sinal(void)
{
    struct sigaction acao;

    memset(&acao, 0, sizeof acao);
    acao.sa_handler = pedir_saida;
    sigemptyset(&acao.sa_mask);

    sigaction(SIGTERM, &acao, NULL);
    sigaction(SIGHUP, &acao, NULL);
    sigaction(SIGINT, &acao, NULL);
}

/* Botão X da janela: pergunta antes de fechar o servidor gráfico. */
static void janela_fechar(Janela *propria)
{
    (void)propria;
    dialogo_abrir();
}

static void laco(int fd_terminal)
{
    for (;;) {
        if (saida_pedida)
            return;

        fd_set conjunto;
        FD_ZERO(&conjunto);
        FD_SET(fd_terminal, &conjunto);
        int maior = fd_terminal;

        if (mouse.fd >= 0) {
            FD_SET(mouse.fd, &conjunto);
            if (mouse.fd > maior)
                maior = mouse.fd;
        }

        if (bolsh.master >= 0 && !bolsh.encerrado) {
            FD_SET(bolsh.master, &conjunto);
            if (bolsh.master > maior)
                maior = bolsh.master;
        }

        if (select(maior + 1, &conjunto, NULL, NULL, NULL) < 0) {
            if (errno == EINTR)
                continue;
            return;
        }

        if (saida_pedida)
            return;

        if (FD_ISSET(fd_terminal, &conjunto) && ler_teclado(fd_terminal))
            return;
        if (mouse.fd >= 0 && FD_ISSET(mouse.fd, &conjunto))
            ler_mouse();
        if (bolsh.master >= 0 && !bolsh.encerrado &&
            FD_ISSET(bolsh.master, &conjunto))
            ler_saida_bolsh();

        /* Um único envio por lote de eventos: o desenho foi feito na
         * sombra em RAM; aqui só o que mudou vai para o framebuffer. */
        grafica_apresentar();
    }
}

int main(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "-bolsh") != 0) {
        printf("sergra: use \"sergra -bolsh\" para abrir a janela gráfica do bolsh.\n");
        return 1;
    }

    int fd_terminal = open(TERMINAL, O_RDWR | O_NOCTTY);
    if (fd_terminal < 0) {
        printf("sergra: não foi possível abrir %s: %s\n",
               TERMINAL, strerror(errno));
        return 1;
    }

    /* Guarda o estado do teclado e do terminal, e passa a receber os
     * códigos brutos das teclas (necessário para Alt Gr e para o teclado
     * da janela). */
    int modo_teclado = K_XLATE;
    ioctl(fd_terminal, KDGKBMODE, &modo_teclado);
    ioctl(fd_terminal, KDSKBMODE, K_MEDIUMRAW);

    int bruto = terminal_modo_bruto(fd_terminal) == 0;

    /* A fonte do console é obtida antes de trocar o modo de vídeo. */
    fonte_carregar(fd_terminal);
    carregar_mapa_unicode(fd_terminal);

    preparar_saida_por_sinal();

    if (grafica_ligar() != 0) {
        printf("sergra: modo gráfico não disponível neste vídeo.\n");
    } else {
        /* Assume a tela: em KD_GRAPHICS o console para de desenhar
         * (texto, cursor piscando) enquanto o sergra é dono da tela. Ao
         * sair, KD_TEXT faz o console se redesenhar do próprio buffer -
         * no framebuffer da UEFI nada precisa ser salvo. */
        ioctl(fd_terminal, KDSETMODE, KD_GRAPHICS);

        grafica_pintar_preto();

        mouse.x = grafica_largura() / 2;
        mouse.y = grafica_altura() / 2;
        bolinha.x = mouse.x;
        bolinha.y = mouse.y;

        janela_iniciar(&janela, "bolsh", 900, 560,
                       conteudo_desenhar, janela_fechar, &emu);
        emu_iniciar(&emu, janela_texto_colunas(&janela),
                    janela_texto_linhas(&janela));

        if (bolsh_iniciar(janela_texto_colunas(&janela),
                          janela_texto_linhas(&janela)) != 0) {
            static const char erro[] =
                "sergra: nao foi possivel iniciar o bolsh da janela.\r\n"
                "Alt Gr para sair.\r\n";
            emu_escrever(&emu, erro, (int)strlen(erro));
        }

        janela_desenhar(&janela);
        janela_desenho_x = janela.x;
        janela_desenho_y = janela.y;
        bolinha_desenhar();
        grafica_apresentar();

        /* Leitura e escrita: a escrita liga o modo IMPS/2 (roda) do mousedev. */
        mouse.fd = open(MOUSE, O_RDWR | O_NONBLOCK);
        if (mouse.fd >= 0)
            habilitar_roda();

        laco(fd_terminal);

        if (mouse.fd >= 0)
            close(mouse.fd);
        bolsh_encerrar();
        grafica_fechar_tela();
        grafica_desligar();
        ioctl(fd_terminal, KDSETMODE, KD_TEXT);
    }

    tcflush(fd_terminal, TCIFLUSH);
    if (bruto)
        terminal_modo_normal(fd_terminal);
    ioctl(fd_terminal, KDSKBMODE, modo_teclado);

    close(fd_terminal);
    return 0;
}
