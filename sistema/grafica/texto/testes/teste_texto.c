/* BoLinux - testes da libtexto: UTF-8, medida e desenho. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "buffer.h"
#include "fonte.h"
#include "render.h"
#include "texto.h"

static int falhas;

#define VERIFICAR(condicao) \
    do { \
        if (!(condicao)) { \
            printf("  [FALHOU] %s (linha %d)\n", #condicao, __LINE__); \
            falhas++; \
        } else { \
            printf("  [ OK ] %s\n", #condicao); \
        } \
    } while (0)

/* Fonte 8x8 mínima: cada glifo é um quadrado preenchido. */
static void montar_fonte(Fonte *f)
{
    memset(f, 0, sizeof *f);
    f->largura = 8;
    f->altura = 8;
    f->passo = 1;
    f->total_glifos = 256;
    f->altura_linha = 10;
    f->desenhos = malloc(256 * 8);
    for (int g = 0; g < 256; g++)
        for (int l = 0; l < 8; l++)
            f->desenhos[g * 8 + l] = 0xFF;
}

int main(void)
{
    printf("UTF-8:\n");
    const unsigned char *p;

    p = (const unsigned char *)"A";
    VERIFICAR(texto_decodificar(&p) == 'A' && *p == '\0');

    p = (const unsigned char *)"é";
    VERIFICAR(texto_decodificar(&p) == 0xE9);

    p = (const unsigned char *)"€";
    VERIFICAR(texto_decodificar(&p) == 0x20AC);

    p = (const unsigned char *)"😀";
    VERIFICAR(texto_decodificar(&p) == 0x1F600);

    p = (const unsigned char *)"\xC3"; /* sequência truncada */
    VERIFICAR(texto_decodificar(&p) == 0xC3 && *p == '\0');

    VERIFICAR(texto_caracteres("abc") == 3);
    VERIFICAR(texto_caracteres("ação") == 4);

    printf("Medida:\n");
    Fonte f;
    montar_fonte(&f);
    VERIFICAR(texto_medir(&f, "abc") == 24);
    VERIFICAR(texto_medir(&f, "") == 0);
    VERIFICAR(texto_medir_limitado(&f, "abcdef", 20) == 16);

    printf("Desenho:\n");
    BufferSuperficie s;
    Render r;
    buffer_criar(&s, 40, 12);
    render_iniciar(&r, &s);
    texto_desenhar(&r, &f, 0, 0, "AB", 0xFFFFFFFF);
    VERIFICAR(buffer_obter_pixel(&s, 0, 0) == 0xFFFFFFFF);
    VERIFICAR(buffer_obter_pixel(&s, 7, 7) == 0xFFFFFFFF);
    VERIFICAR(buffer_obter_pixel(&s, 8, 0) == 0xFFFFFFFF);
    VERIFICAR(buffer_obter_pixel(&s, 16, 0) == BUFFER_PRETO);

    buffer_preencher(&s, BUFFER_PRETO);
    texto_desenhar_limitado(&r, &f, 0, 0, "AAAA", 0xFFFFFFFF, 20);
    VERIFICAR(buffer_obter_pixel(&s, 8, 0) == 0xFFFFFFFF);
    VERIFICAR(buffer_obter_pixel(&s, 16, 0) == BUFFER_PRETO);

    printf("Multilinha e quebra:\n");
    buffer_preencher(&s, BUFFER_PRETO);
    int altura = texto_desenhar_multilinha(&r, &f, 0, 0, "A\nB", 0xFFFFFFFF, 40);
    VERIFICAR(altura == 20);
    VERIFICAR(buffer_obter_pixel(&s, 0, 10) == 0xFFFFFFFF);

    buffer_preencher(&s, BUFFER_PRETO);
    altura = texto_desenhar_quebrado(&r, &f, 0, 0, "AA AA AA", 0xFFFFFFFF, 16, 0);
    VERIFICAR(altura == 30);

    printf("Centralizado:\n");
    buffer_preencher(&s, BUFFER_PRETO);
    texto_desenhar_centralizado(&r, &f, 0, 0, 40, 12, "A", 0xFFFFFFFF);
    VERIFICAR(buffer_obter_pixel(&s, 16, 2) == 0xFFFFFFFF);
    VERIFICAR(buffer_obter_pixel(&s, 0, 0) == BUFFER_PRETO);

    buffer_destruir(&s);
    free(f.desenhos);

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n" : "FALHAS: %d\n", falhas);
    return falhas != 0;
}
