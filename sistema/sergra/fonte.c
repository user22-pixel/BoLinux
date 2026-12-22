/* BoLinux - fonte: adaptador da fonte do console para as bibliotecas
 * gráficas do BoLinux (libfonte + libtexto + librender).
 *
 * O sergra continua usando a API histórica desta pasta (fonte_carregar,
 * fonte_glifo, fonte_desenhar_utf8...), mas a implementação agora é a das
 * bibliotecas próprias: a libfonte carrega e interpreta os glifos, a
 * libtexto organiza o texto UTF-8 e a librender desenha os pixels na
 * superfície atual do servidor gráfico.
 *
 * Observação: "fonte.h" (aspas) é o cabeçalho desta pasta, consumido pelo
 * sergra; o cabeçalho da libfonte é incluído pelo caminho completo.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "fonte.h"

#include "../biblioteca/fonte.h"
#include "../biblioteca/grafica.h"
#include "../biblioteca/render.h"
#include "../biblioteca/texto.h"

/* Fonte do console, compartilhada por todas as janelas do sergra. */
static Fonte fonte_consola;
static int carregada;

/* Contexto de desenho sobre a superfície atual do servidor gráfico. */
static int contexto(Render *r)
{
    BufferSuperficie *superficie = grafica_superficie();

    if (superficie == NULL || superficie->pixels == NULL)
        return -1;
    return render_iniciar(r, superficie);
}

int fonte_carregar(int fd_console)
{
    if (carregada)
        return 0;

    int resultado = fonte_carregar_console(&fonte_consola, fd_console);
    if (resultado != 0)
        printf("sergra: fonte do console indisponível (%s); usando a reserva.\n",
               strerror(errno));
    carregada = resultado == 0;
    return resultado;
}

void fonte_carregar_mapa(int fd_console)
{
    /* O mapa unicode do console já é lido junto com a fonte. */
    (void)fd_console;
}

int fonte_glifo(uint32_t c)
{
    return fonte_indice(&fonte_consola, c);
}

void fonte_desenhar_glifo(int x, int y, int glifo, unsigned int cor)
{
    Render r;

    if (glifo < 0 || contexto(&r) != 0)
        return;

    texto_desenhar_glifo(&r, &fonte_consola, x, y, glifo,
                         0xFF000000u | (cor & 0xFFFFFFu));
}

void fonte_desenhar_texto(int x, int y, const char *texto, int quantidade,
                          unsigned int cor)
{
    /* Bytes crus do console (não é UTF-8): desenha cada um como glifo. */
    for (int i = 0; i < quantidade; i++)
        fonte_desenhar_glifo(x + i * FONTE_LARGURA, y,
                             (unsigned char)texto[i], cor);
}

void fonte_desenhar_utf8(int x, int y, const char *texto, unsigned int cor,
                         int limite)
{
    Render r;

    if (contexto(&r) != 0)
        return;
    texto_desenhar_limitado(&r, &fonte_consola, x, y, texto,
                            0xFF000000u | (cor & 0xFFFFFFu), limite);
}

int fonte_colunas_utf8(const char *texto)
{
    return texto_caracteres(texto);
}
