/* BoLinux - fonte: caracteres 8x16 desenhados na janela do sergra.
 *
 * Obtém a fonte 8x16 do console de texto do kernel por KDFONTOP. Se o
 * console não responder, lê a fonte direto do plano 2 da memória VGA
 * (onde o console de texto a mantém). Sem nenhuma das duas, desenha um
 * quadrado vazado no lugar de cada caractere, para a janela continuar
 * utilizável.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <string.h>
#include <sys/io.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <linux/kd.h>

#include "fonte.h"
#include "grafica.h"

#define TOTAL_CARACTERES 256
#define BYTES_POR_CARACTERE 32

/* Memória de texto do VGA: no plano 2 ficam os desenhos da fonte. */
#define MEMORIA_VGA "/dis/mem"
#define BASE_TEXTO  0xA0000
#define PORTA_SEQUENCIADOR      0x3C4
#define PORTA_SEQUENCIADOR_DADO 0x3C5
#define REGISTRO_MAPA_MEMORIA  4
#define MAPA_PLANO_2           0x08 /* bits 2-3 = 10: plano 2 */

static unsigned char tabela[TOTAL_CARACTERES][FONTE_ALTURA];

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

/* Reserva: lê a fonte direto do plano 2 da memória VGA. */
static int obter_da_memoria_vga(void)
{
    if (ioperm(PORTA_SEQUENCIADOR, 2, 1) != 0)
        return -1;

    outb(REGISTRO_MAPA_MEMORIA, PORTA_SEQUENCIADOR);
    unsigned char anterior = inb(PORTA_SEQUENCIADOR_DADO);
    outb((anterior & ~0x0C) | MAPA_PLANO_2, PORTA_SEQUENCIADOR_DADO);

    unsigned char dados[TOTAL_CARACTERES * BYTES_POR_CARACTERE];
    int fd = open(MEMORIA_VGA, O_RDONLY);
    ssize_t lidos = -1;
    if (fd >= 0) {
        lidos = pread(fd, dados, sizeof dados, BASE_TEXTO);
        close(fd);
    }

    outb(REGISTRO_MAPA_MEMORIA, PORTA_SEQUENCIADOR);
    outb(anterior, PORTA_SEQUENCIADOR_DADO);

    if (lidos != (ssize_t)sizeof dados)
        return -1;

    for (int c = 0; c < TOTAL_CARACTERES; c++)
        memcpy(tabela[c], dados + c * BYTES_POR_CARACTERE, FONTE_ALTURA);

    return 0;
}

int fonte_carregar(int fd_console)
{
    if (obter_do_console(fd_console) == 0)
        return 0;
    if (obter_da_memoria_vga() == 0)
        return 0;

    usar_fonte_reserva();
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
