/* UltraFS - expansão (e ajuste exato) de volumes.
 *
 * Expandir: cresce o volume para usar todo o espaço do dispositivo. Quando o
 * bitmap precisa de mais blocos, ele é gravado em uma nova região contígua e
 * o superbloco passa a apontar para ela (a região antiga é liberada).
 *
 * Ajuste exato (--exato): encolhe até o último bloco usado. É usado apenas na
 * criação da imagem BoLinux.img, para que ela tenha exatamente o tamanho dos
 * arquivos mais as estruturas internas, sem espaço vazio no fim.
 *
 * Operação offline: rode com o volume desmontado.
 */
#include "ultrafs_ferramentas.h"

static int ufs_bit_esta_usado(const uint8_t *mapa, uint64_t indice)
{
    return (mapa[indice >> 3] >> (indice & 7u)) & 1u;
}

static void ufs_bit_marcar(uint8_t *mapa, uint64_t indice, int usado)
{
    if (usado)
        mapa[indice >> 3] |= (uint8_t)(1u << (indice & 7u));
    else
        mapa[indice >> 3] &= (uint8_t)~(1u << (indice & 7u));
}

static uint64_t ufs_blocos_bitmap_para(uint64_t blocos)
{
    return (blocos + ULTRAFS_BLOCO * 8 - 1) / (ULTRAFS_BLOCO * 8);
}

/* Procura uma sequência livre de "quantidade" blocos no mapa em memória. */
static int ufs_procurar_livre(const uint8_t *mapa, uint64_t inicio,
                              uint64_t total, uint64_t quantidade,
                              uint64_t *achado)
{
    uint64_t i;

    for (i = inicio; i + quantidade <= total; ) {
        uint64_t corrida = 0;

        while (corrida < quantidade &&
               !ufs_bit_esta_usado(mapa, i + corrida))
            corrida++;

        if (corrida == quantidade) {
            *achado = i;
            return UFS_OK;
        }
        i += corrida + 1;
    }

    return UFS_ERRO_CHEIO;
}

int ufs_expandir(ultrafs_volume *volume, const ultrafs_opcoes_expandir *opcoes,
                 uint64_t *blocos_finais)
{
    uint64_t total_atual = ufs_le64(volume->sb.blocos_total);
    uint64_t bloco_dados = ufs_le64(volume->sb.bloco_dados);
    uint64_t bitmap_atual = ufs_le64(volume->sb.blocos_bitmap);
    uint64_t novo_total;
    uint64_t novo_bitmap;
    uint64_t novos_bytes;
    uint64_t i;
    uint8_t *novo;
    uint64_t livres = 0;
    int resultado;
    int relocado = 0;

    if (opcoes->ajustar_exato) {
        uint64_t ultimo = 0;

        for (i = total_atual; i > bloco_dados; i--) {
            if (ufs_bit_esta_usado(volume->bitmap, i - 1)) {
                ultimo = i;
                break;
            }
        }
        novo_total = ultimo > bloco_dados ? ultimo : bloco_dados;
        if (novo_total > total_atual)
            novo_total = total_atual;
    } else if (opcoes->blocos != 0) {
        novo_total = opcoes->blocos;
    } else {
        uint64_t bytes = 0;

        if (volume->host.tamanho == NULL)
            return UFS_ERRO_NAO_SUPORTADO;
        bytes = volume->host.tamanho(volume->host.contexto);
        if (bytes == 0)
            return UFS_ERRO_INVALIDO;
        novo_total = bytes / ULTRAFS_BLOCO;
    }

    if (novo_total < bloco_dados + 1)
        return UFS_ERRO_INVALIDO;

    if (novo_total < total_atual) {
        /* Encolher: só faz sentido recortar o fim (modo imagem). */
        novo_bitmap = ufs_blocos_bitmap_para(novo_total);
        if (novo_bitmap > bitmap_atual)
            return UFS_ERRO_INVALIDO;

        novos_bytes = (novo_total + 7) / 8;
        novo = ufs_host_alocar(&volume->host, (size_t)novos_bytes);
        if (novo == NULL)
            return UFS_ERRO_NOMEM;
        memset(novo, 0, (size_t)novos_bytes);
        memcpy(novo, volume->bitmap,
               volume->bitmap_bytes < novos_bytes ? volume->bitmap_bytes
                                                   : (size_t)novos_bytes);
        for (i = novo_total; i < novos_bytes * 8; i++)
            ufs_bit_marcar(novo, i, 1);

        ufs_host_liberar(&volume->host, volume->bitmap);
        volume->bitmap = novo;
        volume->bitmap_bytes = (size_t)novos_bytes;

        volume->sb.blocos_total = ufs_le64(novo_total);
        volume->sb.blocos_bitmap = ufs_le64(novo_bitmap);
    } else if (novo_total > total_atual) {
        novo_bitmap = ufs_blocos_bitmap_para(novo_total);
        novos_bytes = (novo_total + 7) / 8;
        novo = ufs_host_alocar(&volume->host, (size_t)novos_bytes);
        if (novo == NULL)
            return UFS_ERRO_NOMEM;
        memset(novo, 0, (size_t)novos_bytes);
        memcpy(novo, volume->bitmap, volume->bitmap_bytes);

        /* Os bits de preenchimento antigos viram blocos livres de verdade. */
        for (i = total_atual; i < novos_bytes * 8; i++)
            ufs_bit_marcar(novo, i, i >= novo_total ? 1 : 0);

        if (novo_bitmap > bitmap_atual) {
            uint64_t novo_inicio = 0;

            /* Reserva a nova região do bitmap (preferência: após o fim atual). */
            resultado = ufs_procurar_livre(novo, total_atual, novo_total,
                                            novo_bitmap, &novo_inicio);
            if (resultado != UFS_OK)
                resultado = ufs_procurar_livre(novo, bloco_dados, novo_total,
                                                novo_bitmap, &novo_inicio);
            if (resultado != UFS_OK) {
                ufs_host_liberar(&volume->host, novo);
                return resultado;
            }

            for (i = 0; i < novo_bitmap; i++)
                ufs_bit_marcar(novo, novo_inicio + i, 1);

            /* A região antiga do bitmap deixa de ser necessária. */
            for (i = 0; i < bitmap_atual; i++)
                ufs_bit_marcar(novo, ufs_le64(volume->sb.bloco_bitmap) + i, 0);

            volume->sb.bloco_bitmap = ufs_le64(novo_inicio);
            relocado = 1;
        }

        ufs_host_liberar(&volume->host, volume->bitmap);
        volume->bitmap = novo;
        volume->bitmap_bytes = (size_t)novos_bytes;

        volume->sb.blocos_total = ufs_le64(novo_total);
        volume->sb.blocos_bitmap = ufs_le64(novo_bitmap);
    }

    /* Recalcula o total livre e regrava bitmap + superbloco. */
    for (i = 0; i < novo_total; i++)
        if (!ufs_bit_esta_usado(volume->bitmap, i))
            livres++;

    volume->sb.blocos_livres = ufs_le64(livres);
    volume->sugestao_livre = bloco_dados;

    resultado = ufs_bitmap_gravar(volume, NULL, NULL);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_superbloco_gravar(volume);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_volume_sincronizar(volume);
    if (resultado != UFS_OK)
        return resultado;

    if (relocado || opcoes->verboso) {
        /* Sem printf no núcleo: quem chama mostra o resumo. */
    }

    if (blocos_finais)
        *blocos_finais = novo_total;
    return UFS_OK;
}
