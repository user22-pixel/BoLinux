/* UltraFS - bitmap de alocação de blocos.
 *
 * Cada bit representa um bloco: 1 = usado, 0 = livre. O bitmap fica em uma
 * região contígua do volume, logo depois da tabela de inodes, e é carregado
 * inteiro para a memória ao montar. Blocos fora do volume (bits de
 * preenchimento do último bloco) contam sempre como usados.
 *
 * Quando há uma transação aberta, as alterações do bitmap também passam pelo
 * journal: o bloco correspondente do bitmap é reescrito dentro da transação.
 */
#include "ultrafs_nucleo.h"

#define UFS_BITS_POR_BLOCO (ULTRAFS_BLOCO * 8u)

static inline int ufs_bit_teste(const uint8_t *mapa, uint64_t indice)
{
    return (mapa[indice >> 3] >> (indice & 7u)) & 1u;
}

static inline void ufs_bit_definir(uint8_t *mapa, uint64_t indice, int valor)
{
    if (valor)
        mapa[indice >> 3] |= (uint8_t)(1u << (indice & 7u));
    else
        mapa[indice >> 3] &= (uint8_t)~(1u << (indice & 7u));
}

/* Dentro de uma transação, a alteração do bitmap também precisa ser
 * journalada: atualiza o bloco do bitmap no disco (na verdade, no journal). */
static int ufs_bitmap_sincronizar_bloco(ultrafs_volume *volume, uint64_t indice)
{
    uint64_t indice_bloco = indice / UFS_BITS_POR_BLOCO;
    uint64_t bloco_disco;
    uint8_t *bloco;
    size_t deslocamento;
    size_t copiar;
    int resultado;

    if (volume->transacao_atual == NULL)
        return UFS_OK; /* modo direto: quem chamou grava o bitmap no fim */

    bloco = ufs_temporario_alocar(volume);
    if (bloco == NULL)
        return UFS_ERRO_NOMEM;

    bloco_disco = ufs_le64(volume->sb.bloco_bitmap) + indice_bloco;
    deslocamento = (size_t)(indice_bloco * ULTRAFS_BLOCO);

    memset(bloco, 0, ULTRAFS_BLOCO);
    if (deslocamento < volume->bitmap_bytes) {
        copiar = volume->bitmap_bytes - deslocamento;
        if (copiar > ULTRAFS_BLOCO)
            copiar = ULTRAFS_BLOCO;
        memcpy(bloco, volume->bitmap + deslocamento, copiar);
    }

    resultado = ufs_bloco_escrever(volume, bloco_disco, bloco);
    ufs_temporario_liberar(volume, bloco);
    return resultado;
}

/* Marca um bloco como usado/livre, mantendo memória, contador e journal. */
static int ufs_bloco_marcar(ultrafs_volume *volume, uint64_t bloco, int usado)
{
    uint64_t livres = ufs_le64(volume->sb.blocos_livres);
    int resultado;

    ufs_bit_definir(volume->bitmap, bloco, usado);
    volume->sb.blocos_livres = ufs_le64(usado ? livres - 1 : livres + 1);

    resultado = ufs_bitmap_sincronizar_bloco(volume, bloco);
    if (resultado != UFS_OK) {
        ufs_bit_definir(volume->bitmap, bloco, !usado);
        volume->sb.blocos_livres = ufs_le64(livres);
    }
    return resultado;
}

int ufs_bitmap_carregar(ultrafs_volume *volume)
{
    uint64_t total = ufs_le64(volume->sb.blocos_total);
    uint64_t inicio = ufs_le64(volume->sb.bloco_bitmap);
    uint64_t quantidade = ufs_le64(volume->sb.blocos_bitmap);
    size_t bytes = (size_t)((total + 7u) / 8u);
    uint64_t i;
    int resultado;

    ufs_host_liberar(&volume->host, volume->bitmap);
    volume->bitmap = ufs_host_alocar(&volume->host, bytes);
    if (volume->bitmap == NULL)
        return UFS_ERRO_NOMEM;
    memset(volume->bitmap, 0, bytes);
    volume->bitmap_bytes = bytes;

    {
        uint8_t *bloco = ufs_temporario_alocar(volume);
        if (bloco == NULL)
            return UFS_ERRO_NOMEM;

        for (i = 0; i < quantidade; i++) {
            size_t deslocamento = (size_t)(i * ULTRAFS_BLOCO);
            size_t copiar = bytes - deslocamento;

            resultado = ufs_host_ler(&volume->host, inicio + i, bloco);
            if (resultado != UFS_OK)
                break;

            if (copiar > ULTRAFS_BLOCO)
                copiar = ULTRAFS_BLOCO;
            memcpy(volume->bitmap + deslocamento, bloco, copiar);
        }

        ufs_temporario_liberar(volume, bloco);
        if (resultado != UFS_OK)
            return resultado;
    }

    /* Bits além do fim do volume são sempre "usados". */
    for (i = total; i < (uint64_t)bytes * 8u; i++)
        ufs_bit_definir(volume->bitmap, i, 1);

    volume->sugestao_livre = ufs_le64(volume->sb.bloco_dados);
    return UFS_OK;
}

int ufs_bitmap_gravar(ultrafs_volume *volume, uint64_t *bloco_bitmap,
                      uint64_t *blocos_bitmap)
{
    uint64_t total = ufs_le64(volume->sb.blocos_total);
    uint64_t quantidade = (total + UFS_BITS_POR_BLOCO - 1) / UFS_BITS_POR_BLOCO;
    uint64_t inicio = ufs_le64(volume->sb.bloco_bitmap);
    uint64_t i;
    int resultado;

    if (bloco_bitmap)
        inicio = *bloco_bitmap;
    if (blocos_bitmap)
        quantidade = *blocos_bitmap;

    {
        uint8_t *bloco = ufs_temporario_alocar(volume);
        if (bloco == NULL)
            return UFS_ERRO_NOMEM;

        for (i = 0; i < quantidade; i++) {
            size_t deslocamento = (size_t)(i * ULTRAFS_BLOCO);
            size_t copiar = volume->bitmap_bytes - deslocamento;

            memset(bloco, 0, ULTRAFS_BLOCO);
            if (deslocamento < volume->bitmap_bytes) {
                if (copiar > ULTRAFS_BLOCO)
                    copiar = ULTRAFS_BLOCO;
                memcpy(bloco, volume->bitmap + deslocamento, copiar);
            }

            resultado = ufs_bloco_escrever(volume, inicio + i, bloco);
            if (resultado != UFS_OK)
                break;
        }

        ufs_temporario_liberar(volume, bloco);
        if (resultado != UFS_OK)
            return resultado;
    }

    return UFS_OK;
}

int ufs_bitmap_contar_livres(const ultrafs_volume *volume, uint64_t *livres)
{
    uint64_t total = ufs_le64(volume->sb.blocos_total);
    uint64_t i;
    uint64_t contagem = 0;

    for (i = 0; i < total; i++)
        if (!ufs_bit_teste(volume->bitmap, i))
            contagem++;

    *livres = contagem;
    return UFS_OK;
}

int ufs_bloco_alocar(ultrafs_volume *volume, uint64_t *bloco)
{
    uint64_t total = ufs_le64(volume->sb.blocos_total);
    uint64_t inicio = ufs_le64(volume->sb.bloco_dados);
    uint64_t i;
    int resultado;

    if (volume->somente_leitura)
        return UFS_ERRO_NAO_SUPORTADO;

    for (i = volume->sugestao_livre; i < total; i++) {
        if (!ufs_bit_teste(volume->bitmap, i)) {
            resultado = ufs_bloco_marcar(volume, i, 1);
            if (resultado != UFS_OK)
                return resultado;
            volume->sugestao_livre = i + 1;
            *bloco = i;
            return UFS_OK;
        }
    }

    /* Última tentativa desde o começo (buracos antes da sugestão). */
    for (i = inicio; i < volume->sugestao_livre; i++) {
        if (!ufs_bit_teste(volume->bitmap, i)) {
            resultado = ufs_bloco_marcar(volume, i, 1);
            if (resultado != UFS_OK)
                return resultado;
            volume->sugestao_livre = i + 1;
            *bloco = i;
            return UFS_OK;
        }
    }

    return UFS_ERRO_CHEIO;
}

int ufs_bloco_alocar_contiguo(ultrafs_volume *volume, uint32_t quantidade,
                             uint64_t *inicio)
{
    uint64_t total = ufs_le64(volume->sb.blocos_total);
    uint64_t i;

    if (quantidade == 0)
        return UFS_ERRO_INVALIDO;
    if (volume->somente_leitura)
        return UFS_ERRO_NAO_SUPORTADO;

    for (i = ufs_le64(volume->sb.bloco_dados); i + quantidade <= total; ) {
        uint32_t corrida = 0;

        while (corrida < quantidade &&
               !ufs_bit_teste(volume->bitmap, i + corrida))
            corrida++;

        if (corrida == quantidade) {
            uint32_t k;
            for (k = 0; k < quantidade; k++) {
                int resultado = ufs_bloco_marcar(volume, i + k, 1);
                if (resultado != UFS_OK) {
                    while (k-- > 0)
                        ufs_bloco_marcar(volume, i + k, 0);
                    return resultado;
                }
            }
            if (i == volume->sugestao_livre)
                volume->sugestao_livre = i + quantidade;
            *inicio = i;
            return UFS_OK;
        }

        i += corrida + 1;
    }

    return UFS_ERRO_CHEIO;
}

int ufs_bloco_liberar(ultrafs_volume *volume, uint64_t bloco)
{
    uint64_t total = ufs_le64(volume->sb.blocos_total);
    uint64_t dados = ufs_le64(volume->sb.bloco_dados);
    int resultado;

    if (volume->somente_leitura)
        return UFS_ERRO_NAO_SUPORTADO;
    if (bloco < dados || bloco >= total)
        return UFS_ERRO_INVALIDO;
    if (!ufs_bit_teste(volume->bitmap, bloco))
        return UFS_ERRO_INVALIDO;

    resultado = ufs_bloco_marcar(volume, bloco, 0);
    if (resultado != UFS_OK)
        return resultado;

    if (bloco < volume->sugestao_livre)
        volume->sugestao_livre = bloco;

    return UFS_OK;
}
