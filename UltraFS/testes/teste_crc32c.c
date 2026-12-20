/* UltraFS - teste do CRC32C contra o vetor de referência. */
#include <stdio.h>

#include "ultrafs.h"

static int falhas;

#define VERIFICAR(condicao, texto) \
    do { \
        if (!(condicao)) { \
            fprintf(stderr, "FALHOU: %s\n", texto); \
            falhas++; \
        } \
    } while (0)

int main(void)
{
    /* "123456789" em CRC32C é 0xE3069283 (vetor publicado). */
    VERIFICAR(ufs_crc32c(0, "123456789", 9) == 0xE3069283u,
              "vetor de referência 123456789");
    VERIFICAR(ufs_crc32c(0, "", 0) == 0,
              "entrada vazia");
    /* Encadeamento: crc(a + b) == crc(b, crc(a)) */
    {
        uint32_t primeiro = ufs_crc32c(0, "1234", 4);
        uint32_t total = ufs_crc32c(primeiro, "56789", 5);
        VERIFICAR(total == 0xE3069283u, "encadeamento do CRC");
    }
    /* Sensível a um único bit alterado. */
    {
        unsigned char a[16] = {0};
        unsigned char b[16] = {0};
        b[7] = 1;
        VERIFICAR(ufs_crc32c(0, a, sizeof a) != ufs_crc32c(0, b, sizeof b),
                  "detecta bit alterado");
    }

    if (falhas == 0)
        printf("teste-crc32c: OK\n");
    return falhas ? 1 : 0;
}
