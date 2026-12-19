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
#define KEYCODE_END      107
#define KEYCODE_DELETE   111

/* Cor do texto no terminal da janela (0xRRGGBB). */
#define COR_TEXTO 0xDDDDDDu

/* Raio do ponteiro do mouse, em pixels. */
#define RAIO_BOLINHA 4

/* Mouse: descritor, posição na tela, botões e pacote em montagem. */
struct Mouse {
    int fd;
    int x;
    int y;
    int botoes;
    unsigned char pacote[3];
    int posicao;
};

/* Bolsh da janela: processo em um pseudo-terminal (pty). */
struct Bolsh {
    pid_t pid;
    int master;
    int encerrado;
};

static struct Mouse mouse = { -1, 0, 0, 0, { 0, 0, 0 }, 0 };
static struct Bolsh bolsh = { -1, -1, 0 };
static Janela janela;
static Emulador emu;

/* Eventos de mouse acumulados até o próximo desenho. */
static int mudanca_pendente;

/* Ponteiro do mouse: posição e o fundo salvo embaixo dele. */
static struct {
    int x;
    int y;
    unsigned int fundo[(2 * RAIO_BOLINHA + 1) * (2 * RAIO_BOLINHA + 1)];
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

    for (int dy = -RAIO_BOLINHA; dy <= RAIO_BOLINHA; dy++)
        for (int dx = -RAIO_BOLINHA; dx <= RAIO_BOLINHA; dx++)
            grafica_ponto(bolinha.x + dx, bolinha.y + dy,
                          bolinha.fundo[indice++]);
}

static void bolinha_desenhar(void)
{
    int indice = 0;

    for (int dy = -RAIO_BOLINHA; dy <= RAIO_BOLINHA; dy++)
        for (int dx = -RAIO_BOLINHA; dx <= RAIO_BOLINHA; dx++)
            bolinha.fundo[indice++] =
                grafica_obter_ponto(bolinha.x + dx, bolinha.y + dy);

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

/* Chamado pelo módulo janela para desenhar a área de conteúdo. */
static void conteudo_desenhar(Janela *propria)
{
    (void)propria;
    desenhar_area_texto();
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
            case 0x4F: sequencia = "\033[F"; break;  /* end */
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
        case KEYCODE_END:      sequencia = "\033[F"; break;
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

static void processar_mouse(int botoes, int dx, int dy)
{
    bolinha_restaurar();

    mouse.x = limitar(mouse.x + dx, 0, grafica_largura() - 1);
    mouse.y = limitar(mouse.y - dy, 0, grafica_altura() - 1); /* y inverte */
    mouse.botoes = botoes;

    int eventos = janela_mouse(&janela, mouse.x, mouse.y, botoes);

    if (eventos & JANELA_EVENTO_REDIMENSIONADA) {
        int colunas = janela_texto_colunas(&janela);
        int linhas = janela_texto_linhas(&janela);
        emu_redimensionar(&emu, colunas, linhas);
        bolsh_tamanho(colunas, linhas);
        invalidar_texto();
    } else if (eventos & JANELA_EVENTO_MOVIDA) {
        invalidar_texto();
    }

    mudanca_pendente |= eventos &
        (JANELA_EVENTO_MOVIDA | JANELA_EVENTO_REDIMENSIONADA);

    bolinha.x = mouse.x;
    bolinha.y = mouse.y;
}

/* Desenha uma única vez o que mudou desde o último lote de pacotes do
 * mouse (redesenhar a cada pacote deixava o arrasto lento e piscando). */
static void finalizar_mouse(void)
{
    if (mudanca_pendente != 0)
        janela_desenhar(&janela);
    mudanca_pendente = JANELA_EVENTO_NENHUM;

    bolinha_desenhar();
}

/* Lê os bytes do mouse e monta os pacotes de 3 bytes do protocolo:
 * byte 0 = botões, byte 1 = deslocamento x, byte 2 = y. */
static void ler_mouse(void)
{
    unsigned char dados[16];
    ssize_t lidos = read(mouse.fd, dados, sizeof dados);

    if (lidos <= 0)
        return;

    for (ssize_t i = 0; i < lidos; i++) {
        /* O primeiro byte do pacote sempre tem o bit 3 ligado. */
        if (mouse.posicao == 0 && !(dados[i] & 0x08))
            continue;

        mouse.pacote[mouse.posicao++] = dados[i];
        if (mouse.posicao < 3)
            continue;

        mouse.posicao = 0;
        int botoes = mouse.pacote[0] & 0x07;
        int dx = (signed char)mouse.pacote[1];
        int dy = (signed char)mouse.pacote[2];
        processar_mouse(botoes, dx, dy);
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

/* Pedido de saída por sinal ou pelo botão X: a janela encerra pelo
 * caminho normal, restaurando o console de texto. */
static volatile sig_atomic_t saida_pedida;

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

/* Botão X da janela: no bolsh, fecha o servidor gráfico. */
static void janela_fechar(Janela *propria)
{
    (void)propria;
    saida_pedida = 1;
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
        bolinha_desenhar();

        mouse.fd = open(MOUSE, O_RDONLY | O_NONBLOCK);

        laco(fd_terminal);

        if (mouse.fd >= 0)
            close(mouse.fd);
        bolsh_encerrar();
        grafica_fechar_tela();
        grafica_desligar();
    }

    tcflush(fd_terminal, TCIFLUSH);
    if (bruto)
        terminal_modo_normal(fd_terminal);
    ioctl(fd_terminal, KDSKBMODE, modo_teclado);

    close(fd_terminal);
    return 0;
}
