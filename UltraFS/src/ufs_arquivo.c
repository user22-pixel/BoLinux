/* UltraFS - conteúdo de arquivos.
 *
 * Modo de escrita ordenado: os blocos de dados vão direto para o disco e só
 * depois a transação que marca os blocos no bitmap e atualiza o inode é
 * confirmada. Uma queda no meio perde no máximo dados ainda não confirmados,
 * nunca deixa metadados apontando para lixo.
 */
#include "ultrafs_nucleo.h"

int ufs_arquivo_ler(ultrafs_volume *volume, uint64_t ino, uint64_t posicao,
                    void *buffer, size_t tamanho, size_t *lidos)
{
    ultrafs_inode inode;
    uint8_t *saida = buffer;
    uint64_t tamanho_arquivo;
    size_t feito = 0;
    int resultado = ufs_inode_ler(volume, ino, &inode);

    *lidos = 0;
    if (resultado != UFS_OK)
        return resultado;
    if ((ufs_le32(inode.modo) & UFS_S_IFMT) == UFS_S_IFDIR)
        return UFS_ERRO_INVALIDO;

    tamanho_arquivo = ufs_le64(inode.tamanho);
    if (posicao >= tamanho_arquivo)
        return UFS_OK;
    if (tamanho > tamanho_arquivo - posicao)
        tamanho = (size_t)(tamanho_arquivo - posicao);

    /* Symlink curto: o alvo mora no próprio inode. */
    if (ufs_le32(inode.flags) & UFS_FLAG_SYMLINK_INLINE) {
        memcpy(saida, inode.reservado2 + posicao, tamanho);
        *lidos = tamanho;
        return UFS_OK;
    }

    {
        uint8_t *bloco = NULL;

        while (feito < tamanho && resultado == UFS_OK) {
            uint64_t absoluto = posicao + feito;
            uint32_t logico = (uint32_t)(absoluto / ULTRAFS_BLOCO);
            size_t deslocamento = (size_t)(absoluto % ULTRAFS_BLOCO);
            size_t pedaco = ULTRAFS_BLOCO - deslocamento;
            uint64_t fisico;

            if (pedaco > tamanho - feito)
                pedaco = tamanho - feito;

            resultado = ufs_extent_mapear(volume, &inode, logico, &fisico);
            if (resultado == UFS_ERRO_NAO_ACHADO) {
                /* Buraco (arquivo esparso): devolve zeros. */
                memset(saida + feito, 0, pedaco);
                resultado = UFS_OK;
            } else if (resultado == UFS_OK) {
                if (bloco == NULL) {
                    bloco = ufs_temporario_alocar(volume);
                    if (bloco == NULL) {
                        resultado = UFS_ERRO_NOMEM;
                        break;
                    }
                }
                resultado = ufs_bloco_ler(volume, fisico, bloco);
                if (resultado == UFS_OK)
                    memcpy(saida + feito, bloco + deslocamento, pedaco);
            }

            feito += pedaco;
        }

        ufs_temporario_liberar(volume, bloco);
        if (resultado != UFS_OK)
            return resultado;
    }

    *lidos = feito;
    return UFS_OK;
}

/* Escreve um bloco de dados direto no meio físico (fora do journal). */
static int ufs_escrever_bloco_dados(ultrafs_volume *volume, uint64_t fisico,
                                    const uint8_t *dados,
                                    size_t deslocamento, size_t tamanho)
{
    uint8_t *bloco = ufs_temporario_alocar(volume);
    int resultado;

    if (bloco == NULL)
        return UFS_ERRO_NOMEM;

    if (deslocamento == 0 && tamanho == ULTRAFS_BLOCO) {
        memcpy(bloco, dados, ULTRAFS_BLOCO);
    } else {
        resultado = ufs_host_ler(&volume->host, fisico, bloco);
        if (resultado != UFS_OK) {
            ufs_temporario_liberar(volume, bloco);
            return resultado;
        }
        memcpy(bloco + deslocamento, dados, tamanho);
    }

    resultado = ufs_host_escrever(&volume->host, fisico, bloco);
    ufs_temporario_liberar(volume, bloco);
    return resultado;
}

int ufs_arquivo_escrever(ultrafs_volume *volume, uint64_t ino, uint64_t posicao,
                        const void *buffer, size_t tamanho, size_t *escritos)
{
    const uint8_t *entrada = buffer;
    size_t feito = 0;
    int resultado = UFS_OK;

    *escritos = 0;

    while (feito < tamanho) {
        uint64_t absoluto = posicao + feito;
        uint32_t logico = (uint32_t)(absoluto / ULTRAFS_BLOCO);
        size_t deslocamento = (size_t)(absoluto % ULTRAFS_BLOCO);
        size_t pedaco = ULTRAFS_BLOCO - deslocamento;
        uint32_t lote;
        uint32_t k;
        ultrafs_inode inode;
        ultrafs_transacao t;

        if (pedaco > tamanho - feito)
            pedaco = tamanho - feito;

        lote = 1 + (uint32_t)((tamanho - feito - pedaco) / ULTRAFS_BLOCO);
        if (lote > 64)
            lote = 64;

        resultado = ufs_transacao_iniciar(volume, &t);
        if (resultado != UFS_OK)
            break;

        resultado = ufs_inode_ler(volume, ino, &inode);
        if (resultado != UFS_OK) {
            ufs_transacao_abortar(&t);
            break;
        }

        for (k = 0; k < lote && resultado == UFS_OK; k++) {
            uint64_t fisico;
            size_t parte = (k == 0) ? pedaco : ULTRAFS_BLOCO;
            uint64_t desloc = (k == 0) ? deslocamento : 0;

            if (k > 0 && feito + parte > tamanho)
                parte = tamanho - feito;

            resultado = ufs_inode_bloco_obter(volume, &inode, logico + k,
                                              &fisico);
            if (resultado != UFS_OK)
                break;

            resultado = ufs_escrever_bloco_dados(volume, fisico,
                                                 entrada + feito,
                                                 desloc, parte);
            feito += parte;
        }

        if (resultado == UFS_OK) {
            uint64_t fim = posicao + feito;
            if (fim > ufs_le64(inode.tamanho))
                inode.tamanho = ufs_le64(fim);
            inode.mtime = ufs_le64(ufs_tempo_atual());
            inode.ctime = inode.mtime;
            resultado = ufs_inode_gravar(volume, &inode);
        }

        if (resultado != UFS_OK) {
            ufs_transacao_abortar(&t);
            break;
        }

        resultado = ufs_transacao_confirmar(&t);
        if (resultado != UFS_OK)
            break;
    }

    *escritos = feito;
    return resultado;
}

/* -------------------------------------------------------------------------
 * Truncar
 *
 * Para reduzir: coleta todas as extensões, libera os blocos acima do novo
 * limite e reconstrói a lista de extensões do zero (diretores + índices).
 * ------------------------------------------------------------------------- */

typedef struct {
    ultrafs_extent *itens;
    uint32_t total;
    uint32_t capacidade;
} ufs_lista_extents;

static int ufs_lista_adicionar(ultrafs_volume *volume, ufs_lista_extents *lista,
                                const ultrafs_extent *ext)
{
    if (lista->total == lista->capacidade) {
        uint32_t nova = lista->capacidade ? lista->capacidade * 2 : 16;
        void *novo = ufs_host_alocar(&volume->host,
                                     (size_t)nova * sizeof *lista->itens);
        if (novo == NULL)
            return UFS_ERRO_NOMEM;
        if (lista->itens) {
            memcpy(novo, lista->itens,
                   (size_t)lista->total * sizeof *lista->itens);
            ufs_host_liberar(&volume->host, lista->itens);
        }
        lista->itens = novo;
        lista->capacidade = nova;
    }

    lista->itens[lista->total++] = *ext;
    return UFS_OK;
}

int ufs_arquivo_truncar(ultrafs_volume *volume, uint64_t ino, uint64_t tamanho)
{
    ultrafs_transacao t;
    ultrafs_inode inode;
    ufs_lista_extents lista = {0};
    uint64_t limite_blocos;
    uint64_t bloco_indice;
    uint32_t i;
    int resultado;

    resultado = ufs_transacao_iniciar(volume, &t);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_inode_ler(volume, ino, &inode);
    if (resultado != UFS_OK)
        goto falha;

    if (tamanho >= ufs_le64(inode.tamanho)) {
        inode.tamanho = ufs_le64(tamanho);
        inode.mtime = ufs_le64(ufs_tempo_atual());
        inode.ctime = inode.mtime;
        resultado = ufs_inode_gravar(volume, &inode);
        goto fim;
    }

    limite_blocos = (tamanho + ULTRAFS_BLOCO - 1) / ULTRAFS_BLOCO;

    /* Coleta as extensões atuais. */
    for (i = 0; i < ufs_le32(inode.n_extents) && i < ULTRAFS_EXTENSOES_DIRETAS; i++)
        ufs_lista_adicionar(volume, &lista, &inode.direto[i]);

    bloco_indice = ufs_le64(inode.bloco_indice);
    while (bloco_indice != 0) {
        ultrafs_indice *indice = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);

        if (indice == NULL) {
            resultado = UFS_ERRO_NOMEM;
            goto falha;
        }

        resultado = ufs_bloco_ler(volume, bloco_indice, indice);
        if (resultado != UFS_OK) {
            ufs_host_liberar(&volume->host, indice);
            goto falha;
        }

        for (i = 0; i < ufs_le32(indice->n_entradas) &&
                    i < ULTRAFS_INDICES_POR_BLOCO; i++)
            ufs_lista_adicionar(volume, &lista, &indice->entradas[i]);

        bloco_indice = ufs_le32(indice->proximo);
        ufs_host_liberar(&volume->host, indice);
    }

    /* Libera os blocos acima do limite e encolhe as extensões restantes. */
    for (i = 0; i < lista.total; i++) {
        ultrafs_extent *ext = &lista.itens[i];
        uint64_t inicio = ufs_le64(ext->inicio);
        uint32_t logico = ufs_le32(ext->logico);
        uint32_t blocos = ufs_le32(ext->blocos);
        uint32_t k;

        for (k = 0; k < blocos; k++) {
            if ((uint64_t)logico + k >= limite_blocos) {
                resultado = ufs_bloco_liberar(volume, inicio + k);
                if (resultado != UFS_OK && resultado != UFS_ERRO_INVALIDO)
                    goto falha;
            }
        }

        if (logico >= limite_blocos)
            ext->blocos = 0;
        else if ((uint64_t)logico + blocos > limite_blocos)
            ext->blocos = ufs_le32((uint32_t)(limite_blocos - logico));
    }

    /* Reconstrói: libera os blocos de índice antigos. */
    bloco_indice = ufs_le64(inode.bloco_indice);
    while (bloco_indice != 0) {
        ultrafs_indice *indice = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
        uint64_t proximo;

        if (indice == NULL) {
            resultado = UFS_ERRO_NOMEM;
            goto falha;
        }
        resultado = ufs_bloco_ler(volume, bloco_indice, indice);
        if (resultado != UFS_OK) {
            ufs_host_liberar(&volume->host, indice);
            goto falha;
        }
        proximo = ufs_le32(indice->proximo);
        ufs_host_liberar(&volume->host, indice);

        resultado = ufs_bloco_liberar(volume, bloco_indice);
        if (resultado != UFS_OK && resultado != UFS_ERRO_INVALIDO)
            goto falha;
        bloco_indice = proximo;
    }

    inode.n_extents = 0;
    inode.n_indices = 0;
    inode.bloco_indice = 0;
    memset(inode.direto, 0, sizeof inode.direto);

    {
        uint64_t mantidos = 0;
        for (i = 0; i < lista.total; i++) {
            if (ufs_le32(lista.itens[i].blocos) == 0)
                continue;
            resultado = ufs_extent_acrescentar(volume, &inode,
                                               ufs_le32(lista.itens[i].logico),
                                               ufs_le64(lista.itens[i].inicio),
                                               ufs_le32(lista.itens[i].blocos));
            if (resultado != UFS_OK)
                goto falha;
            mantidos += ufs_le32(lista.itens[i].blocos);
        }
        inode.blocos_usados = ufs_le64(mantidos);
    }

    inode.tamanho = ufs_le64(tamanho);
    inode.mtime = ufs_le64(ufs_tempo_atual());
    inode.ctime = inode.mtime;
    resultado = ufs_inode_gravar(volume, &inode);

fim:
    ufs_host_liberar(&volume->host, lista.itens);
    if (resultado != UFS_OK) {
        ufs_transacao_abortar(&t);
        return resultado;
    }
    return ufs_transacao_confirmar(&t);

falha:
    ufs_host_liberar(&volume->host, lista.itens);
    ufs_transacao_abortar(&t);
    return resultado;
}
