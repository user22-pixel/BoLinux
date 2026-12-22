/* BoLinux - testes da libfonte: PSF2 e PSF1 em memória, mapa unicode. */
#include <stdio.h>
#include <string.h>

#include "fonte.h"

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

/* Monta uma PSF2 de 2 glifos 8x16: glifo 0 = 'A', glifo 1 = 'é'. */
static size_t montar_psf2(unsigned char *destino)
{
    size_t posicao = 32;
    uint32_t cabecalho[8] = { 0x72b54a86u, 0, 32, 1, 2, 16, 16, 8 };
    memcpy(destino, cabecalho, sizeof cabecalho);

    /* Glifos: 16 bytes cada. */
    memset(destino + posicao, 0, 16);
    destino[posicao] = 0x18; /* glifo 0 com um desenho reconhecível */
    posicao += 16;
    memset(destino + posicao, 0, 16);
    destino[posicao + 1] = 0x3C;
    posicao += 16;

    /* Tabela unicode: "A" 0xFF "é" (C3 A9) 0xFF. */
    destino[posicao++] = 'A';
    destino[posicao++] = 0xFF;
    destino[posicao++] = 0xC3;
    destino[posicao++] = 0xA9;
    destino[posicao++] = 0xFF;

    return posicao;
}

int main(void)
{
    Fonte f;
    unsigned char dados[128];

    printf("PSF2 com tabela unicode:\n");
    size_t tamanho = montar_psf2(dados);
    VERIFICAR(fonte_carregar_psf2(&f, dados, tamanho) == 0);
    VERIFICAR(fonte_largura(&f) == 8);
    VERIFICAR(fonte_altura(&f) == 16);
    VERIFICAR(fonte_indice(&f, 'A') == 0);
    VERIFICAR(fonte_indice(&f, 0xE9) == 1);
    VERIFICAR(fonte_indice(&f, 'Z') == -1);
    const unsigned char *desenho = fonte_desenho(&f, 0);
    VERIFICAR(desenho != NULL && desenho[0] == 0x18);
    VERIFICAR(fonte_desenho(&f, 1) != NULL && fonte_desenho(&f, 1)[1] == 0x3C);
    VERIFICAR(fonte_desenho(&f, 2) == NULL);
    fonte_destruir(&f);

    printf("PSF2 inválida:\n");
    dados[0] = 0;
    VERIFICAR(fonte_carregar_psf2(&f, dados, tamanho) == -1);
    VERIFICAR(fonte_carregar_psf2(&f, dados, 4) == -1);

    printf("PSF1 sem tabela unicode:\n");
    unsigned char psf1[4 + 256 * 16];
    psf1[0] = 0x36;
    psf1[1] = 0x04;
    psf1[2] = 0;   /* 256 glifos */
    psf1[3] = 16;  /* altura */
    memset(psf1 + 4, 0, sizeof psf1 - 4);
    psf1[4 + 5 * 16] = 0xAA; /* glifo 5 */
    VERIFICAR(fonte_carregar_psf1(&f, psf1, sizeof psf1) == 0);
    VERIFICAR(fonte_altura(&f) == 16);
    /* Sem mapa unicode: Latin-1 usa o próprio código. */
    VERIFICAR(fonte_indice(&f, 5) == 5);
    VERIFICAR(fonte_desenho(&f, 5)[0] == 0xAA);
    VERIFICAR(fonte_indice(&f, 300) == -1);
    fonte_destruir(&f);

    printf("PSF1 inválida:\n");
    psf1[0] = 0;
    VERIFICAR(fonte_carregar_psf1(&f, psf1, sizeof psf1) == -1);

    printf("Arquivo inexistente:\n");
    VERIFICAR(fonte_carregar_arquivo(&f, "/nao/existe.psf2") == -1);

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n" : "FALHAS: %d\n", falhas);
    return falhas != 0;
}
