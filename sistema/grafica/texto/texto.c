/* BoLinux - texto: organização, medida e desenho de texto (libtexto.bib).
 *
 * Documentação: sistema/grafica/texto/README.md
 */
#include <string.h>

#include "texto.h"

uint32_t texto_decodificar(const unsigned char **p)
{
    const unsigned char *inicio = *p;
    const unsigned char *s = inicio;
    unsigned char primeiro = *s++;
    uint32_t c = primeiro;
    int extras = 0;

    if (primeiro >= 0xF0) {
        extras = 3;
        c = primeiro & 0x07;
    } else if (primeiro >= 0xE0) {
        extras = 2;
        c = primeiro & 0x0F;
    } else if (primeiro >= 0xC0) {
        extras = 1;
        c = primeiro & 0x1F;
    }

    int lidos = 0;
    while (lidos < extras && (*s & 0xC0) == 0x80) {
        c = (c << 6) | (*s++ & 0x3F);
        lidos++;
    }

    /* Sequência truncada: o byte inicial vale como Latin-1 e só ele é
     * consumido (os bytes seguintes ficam para a próxima leitura). */
    if (lidos < extras) {
        *p = inicio + 1;
        return primeiro;
    }

    *p = s;
    return c;
}

int texto_caracteres(const char *utf8)
{
    int total = 0;
    const unsigned char *p = (const unsigned char *)utf8;

    while (*p != '\0') {
        texto_decodificar(&p);
        total++;
    }
    return total;
}

int texto_medir(const Fonte *f, const char *utf8)
{
    return texto_caracteres(utf8) * fonte_largura(f);
}

int texto_medir_limitado(const Fonte *f, const char *utf8, int limite)
{
    int largura = fonte_largura(f);
    if (largura <= 0 || limite <= 0)
        return 0;

    int colunas = limite / largura;
    int total = texto_caracteres(utf8);
    return (total < colunas ? total : colunas) * largura;
}

/* Desenha um glifo em (x, y), apenas os pontos acesos. */
static void desenhar_glifo(Render *r, const Fonte *f, int x, int y,
                           int glifo, uint32_t cor)
{
    const unsigned char *desenho = fonte_desenho(f, glifo);
    int passo = (fonte_largura(f) + 7) / 8;

    if (desenho == NULL)
        return;

    for (int linha = 0; linha < fonte_altura(f); linha++) {
        for (int byte = 0; byte < passo; byte++) {
            unsigned char bits = desenho[linha * passo + byte];
            if (bits == 0)
                continue;
            for (int bit = 0; bit < 8; bit++)
                if (bits & (0x80 >> bit))
                    render_ponto(r, x + byte * 8 + bit, y + linha, cor);
        }
    }
}

void texto_desenhar_glifo(Render *r, const Fonte *f, int x, int y,
                         int glifo, uint32_t cor)
{
    desenhar_glifo(r, f, x, y, glifo, cor);
}

/* Desenha uma linha, devolvendo o x final. */
static int desenhar_linha(Render *r, const Fonte *f, int x, int y,
                         const char *utf8, uint32_t cor, int limite)
{
    const unsigned char *p = (const unsigned char *)utf8;
    int largura = fonte_largura(f);

    while (*p != '\0' && *p != '\n') {
        uint32_t c = texto_decodificar(&p);
        if (limite > 0 && x + largura > limite)
            break;
        int glifo = fonte_indice(f, c);
        if (glifo >= 0)
            desenhar_glifo(r, f, x, y, glifo, cor);
        x += largura;
    }
    return x;
}

void texto_desenhar(Render *r, const Fonte *f, int x, int y,
                    const char *utf8, uint32_t cor)
{
    desenhar_linha(r, f, x, y, utf8, cor, 0);
}

void texto_desenhar_limitado(Render *r, const Fonte *f, int x, int y,
                             const char *utf8, uint32_t cor, int limite)
{
    desenhar_linha(r, f, x, y, utf8, cor, limite);
}

int texto_desenhar_multilinha(Render *r, const Fonte *f, int x, int y,
                             const char *utf8, uint32_t cor, int limite)
{
    int altura_linha = fonte_altura_linha(f);
    int linha = 0;
    const char *inicio = utf8;

    for (const char *p = utf8;; p++) {
        if (*p == '\n' || *p == '\0') {
            char trecho[1024];
            size_t tamanho = (size_t)(p - inicio);
            if (tamanho >= sizeof trecho)
                tamanho = sizeof trecho - 1;
            memcpy(trecho, inicio, tamanho);
            trecho[tamanho] = '\0';

            desenhar_linha(r, f, x, y + linha * altura_linha, trecho, cor, limite);
            linha++;
            inicio = p + 1;
            if (*p == '\0')
                break;
        }
    }
    return linha * altura_linha;
}

int texto_desenhar_quebrado(Render *r, const Fonte *f, int x, int y,
                           const char *utf8, uint32_t cor,
                           int largura_maxima, int limite_vertical)
{
    int altura_linha = fonte_altura_linha(f);
    int colunas = fonte_largura(f) > 0 ? largura_maxima / fonte_largura(f) : 0;
    int linha = 0;
    const unsigned char *p = (const unsigned char *)utf8;

    if (colunas <= 0)
        return 0;

    while (*p != '\0') {
        if (limite_vertical > 0 && (linha + 1) * altura_linha > limite_vertical)
            break;

        /* Espaços no começo da linha não ocupam coluna. */
        while (*p == ' ')
            p++;
        if (*p == '\0')
            break;

        const unsigned char *inicio = p;
        const unsigned char *ultimo_espaco = NULL;
        int coluna = 0;

        while (*p != '\0' && *p != '\n' && coluna < colunas) {
            if (*p == ' ')
                ultimo_espaco = p;
            texto_decodificar(&p);
            coluna++;
        }

        /* Não coube: quebra no último espaço (que o próximo laço pula)
         * ou corta a palavra quando ela sozinha já passa da largura. */
        if (*p != '\0' && *p != '\n' && ultimo_espaco != NULL &&
            ultimo_espaco > inicio)
            p = ultimo_espaco;

        char trecho[1024];
        size_t tamanho = (size_t)(p - inicio);
        while (tamanho > 0 && (inicio[tamanho - 1] == '\n' || inicio[tamanho - 1] == ' '))
            tamanho--;
        if (tamanho >= sizeof trecho)
            tamanho = sizeof trecho - 1;
        memcpy(trecho, inicio, tamanho);
        trecho[tamanho] = '\0';

        desenhar_linha(r, f, x, y + linha * altura_linha, trecho, cor, 0);
        linha++;
        if (*p == '\n')
            p++;
    }

    return linha * altura_linha;
}

void texto_desenhar_centralizado(Render *r, const Fonte *f, int x, int y,
                                int largura, int altura, const char *utf8,
                                uint32_t cor)
{
    int texto_largura = texto_medir(f, utf8);
    int texto_altura = fonte_altura(f);

    int px = x + (largura - texto_largura) / 2;
    int py = y + (altura - texto_altura) / 2;

    desenhar_linha(r, f, px, py, utf8, cor, 0);
}
