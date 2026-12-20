/* UltraFS - CRC32C (Castagnoli), sem tabela.
 *
 * O polinômio refletido é 0x82F63B78 (0x1EDC6F41 na forma normal). A versão
 * bit a bit evita inicialização de tabela (e corridas no kernel na primeira
 * chamada) e é rápida o suficiente para blocos de 4096 bytes.
 */
#include "ultrafs.h"

uint32_t ufs_crc32c(uint32_t inicial, const void *dados, size_t tamanho)
{
    const uint8_t *bytes = (const uint8_t *)dados;
    uint32_t crc = ~inicial;

    while (tamanho-- > 0) {
        int bit;
        crc ^= *bytes++;
        for (bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0x82F63B78u & (0u - (crc & 1u)));
    }

    return ~crc;
}
