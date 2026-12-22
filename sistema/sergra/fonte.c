/* BoLinux - fonte: caracteres 8x16 desenhados na janela do sergra.
 *
 * Obtém a fonte 8x16 do console do kernel por KDFONTOP e o mapa unicode
 * por GIO_UNIMAP. Sem a fonte, desenha um quadrado vazado no lugar de
 * cada caractere, para a janela continuar utilizável. Nada de memória
 * VGA: o console do BoLinux é 100% UEFI.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>

#include <linux/kd.h>

#include "fonte.h"
#include "grafica.h"

#define TOTAL_CARACTERES 256
#define BYTES_POR_CARACTERE 32

static unsigned char tabela[TOTAL_CARACTERES][FONTE_ALTURA];

/* Mapa unicode -> glifo do console (GIO_UNIMAP). */
static struct unipair *mapa_unicode;
static int total_unicode;

/* Reserva: um quadrado vazado, para a janela continuar legível. */
static void usar_fonte_reserva(void)
{
    for (int c = 0; c < TOTAL_CARACTERES; c++) {
        memset(tabela[c], 0, FONTE_ALTURA);
        tabela[c][1] = 0x7E;
        tabela[c][FONTE_ALTURA - 2] = 0x7E;
        for (int l = 2; l < FONTE_ALTURA - 2; l++) {
            tabela[c][l] = 0x42;
        }
    }
}

/* A fonte 8x16 do console: KDFONTOP devolve 32 bytes por caractere. */
static int obter_do_console(int fd_console)
{
    unsigned char dados[TOTAL_CARACTERES * BYTES_POR_CARACTERE];
    struct console_font_op operacao;

    memset(&operacao, 0, sizeof operacao);
    memset(dados, 0, sizeof dados);

    operacao.op = KD_FONT_OP_GET;
    operacao.width = FONTE_LARGURA;
    operacao.height = FONTE_ALTURA;
    operacao.charcount = TOTAL_CARACTERES;
    operacao.data = dados;

    if (ioctl(fd_console, KDFONTOP, &operacao) != 0)
        return -1;

    for (int c = 0; c < TOTAL_CARACTERES; c++) {
        const unsigned char *glifo = dados + c * BYTES_POR_CARACTERE;

        if (operacao.height == FONTE_ALTURA) {
            memcpy(tabela[c], glifo, FONTE_ALTURA);
        } else if (operacao.height == 8) {
            /* Fonte 8x8: cada linha é duplicada para ocupar 16. */
            for (int l = 0; l < 8; l++) {
                tabela[c][l * 2] = glifo[l];
                tabela[c][l * 2 + 1] = glifo[l];
            }
        } else {
            return -1;
        }
    }

    return 0;
}

int fonte_carregar(int fd_console)
{
    if (obter_do_console(fd_console) == 0)
        return 0;

    usar_fonte_reserva();
    return -1;
}

void fonte_carregar_mapa(int fd_console)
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

int fonte_glifo(uint32_t c)
{
    for (int i = 0; i < total_unicode; i++)
        if (mapa_unicode[i].unicode == c)
            return mapa_unicode[i].fontpos;

    /* Sem tabela do console: usa o próprio código para Latin-1. */
    if (c < 256)
        return (int)c;
    return -1;
}

void fonte_desenhar_glifo(int x, int y, int glifo, unsigned int cor)
{
    if (glifo < 0 || glifo >= TOTAL_CARACTERES)
        return;

    const unsigned char *desenho = tabela[glifo];

    for (int linha = 0; linha < FONTE_ALTURA; linha++) {
        unsigned char bits = desenho[linha];
        if (bits == 0)
            continue;

        for (int coluna = 0; coluna < FONTE_LARGURA; coluna++)
            if (bits & (0x80 >> coluna))
                grafica_ponto(x + coluna, y + linha, cor);
    }
}

void fonte_desenhar_texto(int x, int y, const char *texto, int quantidade,
                          unsigned int cor)
{
    for (int i = 0; i < quantidade; i++)
        fonte_desenhar_glifo(x + i * FONTE_LARGURA, y,
                             (unsigned char)texto[i], cor);
}

/* Próximo code point de um texto UTF-8, avançando o ponteiro. Bytes
 * inválidos viram o próprio byte (Latin-1), sem consumir os vizinhos. */
static uint32_t proximo_caractere(const unsigned char **p)
{
    const unsigned char *s = *p;
    uint32_t c = *s++;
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

    for (int i = 0; i < extras && (*s & 0xC0) == 0x80; i++)
        c = (c << 6) | (*s++ & 0x3F);

    *p = s;
    return c;
}

void fonte_desenhar_utf8(int x, int y, const char *texto, unsigned int cor,
                         int limite)
{
    const unsigned char *p = (const unsigned char *)texto;

    while (*p != '\0' && x + FONTE_LARGURA <= limite) {
        uint32_t c = proximo_caractere(&p);
        int glifo = fonte_glifo(c);

        if (glifo >= 0)
            fonte_desenhar_glifo(x, y, glifo, cor);
        x += FONTE_LARGURA;
    }
}

int fonte_colunas_utf8(const char *texto)
{
    int colunas = 0;

    for (const unsigned char *p = (const unsigned char *)texto; *p != '\0'; p++)
        if ((*p & 0xC0) != 0x80)
            colunas++;

    return colunas;
}
