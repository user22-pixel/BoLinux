/* UltraFS - journal próprio (write-ahead log).
 *
 * Modelo: journaling de metadados no modo "ordenado". Antes de sobrescrever
 * qualquer bloco de metadados, uma cópia completa dele (e do bloco que o
 * substituirá) é gravada na área circular do journal, seguida de um bloco de
 * confirmação com CRC32C. Só depois as cópias são aplicadas nos destinos
 * originais (checkpoint) e o superbloco registra a última transação aplicada.
 *
 * Recuperação após queda de energia: ao abrir o volume, todas as transações
 * confirmadas com número de sequência maior que o do superbloco são
 * reaplicadas, em ordem. A aplicação é idempotente: reaplicar uma transação
 * já aplicada produz o mesmo resultado.
 */
#include "ultrafs_nucleo.h"

#ifndef ULTRAFS_KERNEL
#include <stdio.h>
#endif

typedef struct {
    uint64_t posicao; /* bloco relativo dentro do journal */
    uint64_t seq;
    uint64_t n_blocos;
} ufs_journal_transacao_achada;

static uint32_t ufs_crc_journal(const void *bloco)
{
    const uint8_t *dados = bloco;
    uint32_t zero = 0;
    /* O campo crc (4 bytes após a assinatura) conta como zero. */
    uint32_t crc = ufs_crc32c(0, dados, 4);

    crc = ufs_crc32c(crc, &zero, 4);
    return ufs_crc32c(crc, dados + 8, ULTRAFS_BLOCO - 8);
}

/* Lê o cabeçalho em "posicao" e valida; devolve a transação encontrada. */
static int ufs_journal_ler_transacao(ultrafs_volume *volume, uint64_t posicao,
                                     ufs_journal_transacao_achada *achada)
{
    uint64_t blocos_journal = ufs_le64(volume->sb.blocos_journal);
    uint64_t inicio = ufs_le64(volume->sb.bloco_journal);
    ultrafs_journal_cabecalho *cabecalho;
    ultrafs_journal_commit *commit;
    uint64_t n;
    int resultado;

    if (posicao >= blocos_journal)
        return UFS_ERRO_INVALIDO;

    cabecalho = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
    if (cabecalho == NULL)
        return UFS_ERRO_NOMEM;

    resultado = ufs_bloco_ler(volume, inicio + posicao, cabecalho);
    if (resultado != UFS_OK)
        goto sair;

    if (memcmp(cabecalho->assinatura, ULTRAFS_ASSINATURA_JORNAL, 4) != 0 ||
        ufs_crc_journal(cabecalho) != ufs_le32(cabecalho->crc)) {
        resultado = UFS_ERRO_NAO_ACHADO;
        goto sair;
    }

    n = ufs_le64(cabecalho->n_blocos);
    if (n == 0 || n > ULTRAFS_JOURNAL_ALVOS_MAX ||
        posicao + n + 2 > blocos_journal) {
        resultado = UFS_ERRO_INVALIDO;
        goto sair;
    }

    commit = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
    if (commit == NULL) {
        resultado = UFS_ERRO_NOMEM;
        goto sair;
    }

    resultado = ufs_bloco_ler(volume, inicio + posicao + 1 + n, commit);
    if (resultado == UFS_OK) {
        if (memcmp(commit->assinatura, ULTRAFS_ASSINATURA_COMMIT, 4) != 0 ||
            ufs_crc_journal(commit) != ufs_le32(commit->crc) ||
            ufs_le64(commit->seq) != ufs_le64(cabecalho->seq) ||
            ufs_le64(commit->n_blocos) != n ||
            ufs_le32(commit->estado) != ULTRAFS_JOURNAL_ESTADO_CONFIRMADO)
            resultado = UFS_ERRO_INVALIDO;
    }

    ufs_host_liberar(&volume->host, commit);

    if (resultado == UFS_OK) {
        achada->posicao = posicao;
        achada->seq = ufs_le64(cabecalho->seq);
        achada->n_blocos = n;
    }

sair:
    ufs_host_liberar(&volume->host, cabecalho);
    return resultado;
}

/* Reaplica uma transação confirmada nos blocos de destino. */
static int ufs_journal_aplicar(ultrafs_volume *volume, uint64_t posicao)
{
    uint64_t inicio = ufs_le64(volume->sb.bloco_journal);
    ultrafs_journal_cabecalho *cabecalho;
    uint64_t n;
    uint64_t i;
    int resultado = UFS_OK;

    cabecalho = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
    if (cabecalho == NULL)
        return UFS_ERRO_NOMEM;

    resultado = ufs_bloco_ler(volume, inicio + posicao, cabecalho);
    if (resultado != UFS_OK)
        goto sair;

    n = ufs_le64(cabecalho->n_blocos);
    for (i = 0; i < n && resultado == UFS_OK; i++) {
        uint64_t alvo = ufs_le64(cabecalho->alvos[i]);
        uint8_t *dados = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);

        if (dados == NULL) {
            resultado = UFS_ERRO_NOMEM;
            break;
        }
        resultado = ufs_bloco_ler(volume, inicio + posicao + 1 + i, dados);
        if (resultado == UFS_OK)
            resultado = ufs_host_escrever(&volume->host, alvo, dados);
        ufs_host_liberar(&volume->host, dados);
    }

sair:
    ufs_host_liberar(&volume->host, cabecalho);
    return resultado;
}

int ufs_journal_recuperar(ultrafs_volume *volume)
{
    uint64_t blocos_journal = ufs_le64(volume->sb.blocos_journal);
    uint64_t checkpoint = ufs_le64(volume->sb.seq_journal);
    ufs_journal_transacao_achada *achadas;
    uint64_t posicao;
    uint32_t total = 0;
    uint32_t i;
    int resultado = UFS_OK;

    achadas = ufs_host_alocar(&volume->host,
                              (size_t)blocos_journal * sizeof *achadas);
    if (achadas == NULL)
        return UFS_ERRO_NOMEM;

    /* Coleta todas as transações confirmadas da área do journal. */
    for (posicao = 0; posicao < blocos_journal; posicao++) {
        ufs_journal_transacao_achada achada;
        if (ufs_journal_ler_transacao(volume, posicao, &achada) == UFS_OK) {
            achadas[total++] = achada;
            posicao += achada.n_blocos + 1; /* pula cópias + commit */
        }
    }

    /* Ordena por número de sequência (ordem de confirmação). */
    for (i = 1; i < total; i++) {
        ufs_journal_transacao_achada chave = achadas[i];
        uint32_t j = i;
        while (j > 0 && achadas[j - 1].seq > chave.seq) {
            achadas[j] = achadas[j - 1];
            j--;
        }
        achadas[j] = chave;
    }

    for (i = 0; i < total; i++) {
        if (achadas[i].seq <= checkpoint)
            continue;
        resultado = ufs_journal_aplicar(volume, achadas[i].posicao);
        if (resultado != UFS_OK)
            break;
        checkpoint = achadas[i].seq;
    }

    if (resultado == UFS_OK) {
        /* Journal aplicado: volta ao começo. */
        volume->sb.seq_journal = ufs_le64(checkpoint);
        volume->sb.journal_inicio = 0;
        volume->sb.journal_fim = 0;
        ufs_host_sincronizar(&volume->host);
        resultado = ufs_superbloco_gravar(volume);
    }

    ufs_host_liberar(&volume->host, achadas);
    return resultado;
}

/* -------------------------------------------------------------------------
 * Transações
 * ------------------------------------------------------------------------- */

int ufs_transacao_iniciar(ultrafs_volume *volume, ultrafs_transacao *t)
{
    if (volume->transacao_atual != NULL)
        return UFS_ERRO;
    if (volume->somente_leitura)
        return UFS_ERRO_NAO_SUPORTADO;

    memset(t, 0, sizeof *t);
    t->volume = volume;
    t->aberta = 1;
    volume->transacao_atual = t;
    return UFS_OK;
}

static int ufs_transacao_procurar(const ultrafs_transacao *t, uint64_t bloco)
{
    uint32_t i;

    for (i = 0; i < t->n_blocos; i++)
        if (t->blocos[i].alvo == bloco)
            return (int)i;
    return -1;
}

int ufs_transacao_adicionar(ultrafs_transacao *t, uint64_t bloco,
                            const void *dados)
{
    ultrafs_volume *volume = t->volume;
    uint64_t blocos_journal = ufs_le64(volume->sb.blocos_journal);
    uint64_t limite = blocos_journal - 2;
    int existente;

    if (!t->aberta)
        return UFS_ERRO_INVALIDO;
    if (bloco >= ufs_le64(volume->sb.blocos_total))
        return UFS_ERRO_INVALIDO;

    if (limite > ULTRAFS_JOURNAL_ALVOS_MAX)
        limite = ULTRAFS_JOURNAL_ALVOS_MAX;

    existente = ufs_transacao_procurar(t, bloco);
    if (existente >= 0) {
        memcpy(t->blocos[existente].dados, dados, ULTRAFS_BLOCO);
        return UFS_OK;
    }

    if (t->n_blocos >= limite)
        return UFS_ERRO_JOURNAL;

    if (t->n_blocos == t->capacidade) {
        uint32_t nova = t->capacidade ? t->capacidade * 2 : 8;
        void *novo;

        if (nova > limite)
            nova = (uint32_t)limite;
        novo = ufs_host_alocar(&volume->host,
                               (size_t)nova * sizeof *t->blocos);
        if (novo == NULL)
            return UFS_ERRO_NOMEM;
        if (t->blocos) {
            memcpy(novo, t->blocos,
                   (size_t)t->n_blocos * sizeof *t->blocos);
            ufs_host_liberar(&volume->host, t->blocos);
        }
        t->blocos = novo;
        t->capacidade = nova;
    }

    t->blocos[t->n_blocos].alvo = bloco;
    t->blocos[t->n_blocos].dados = ufs_host_alocar(&volume->host,
                                                   ULTRAFS_BLOCO);
    if (t->blocos[t->n_blocos].dados == NULL)
        return UFS_ERRO_NOMEM;
    memcpy(t->blocos[t->n_blocos].dados, dados, ULTRAFS_BLOCO);
    t->n_blocos++;
    return UFS_OK;
}

int ufs_transacao_confirmar(ultrafs_transacao *t)
{
    ultrafs_volume *volume = t->volume;
    uint64_t blocos_journal = ufs_le64(volume->sb.blocos_journal);
    uint64_t inicio = ufs_le64(volume->sb.bloco_journal);
    uint64_t necessario = (uint64_t)t->n_blocos + 2;
    uint64_t posicao = volume->journal_posicao;
    uint64_t seq;
    uint32_t i;
    ultrafs_journal_cabecalho *cabecalho = NULL;
    ultrafs_journal_commit *commit = NULL;
    int resultado;

    if (!t->aberta)
        return UFS_ERRO_INVALIDO;
    if (necessario > blocos_journal)
        return UFS_ERRO_JOURNAL;

    if (t->n_blocos == 0) {
        ufs_transacao_abortar(t);
        return UFS_OK;
    }

    if (posicao + necessario > blocos_journal)
        posicao = 0;

    seq = volume->geracao_transacao + 1;

    cabecalho = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
    commit = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
    if (cabecalho == NULL || commit == NULL) {
        resultado = UFS_ERRO_NOMEM;
        goto sair;
    }

    /* 1. Cabeçalho com a lista de destinos. */
    memset(cabecalho, 0, ULTRAFS_BLOCO);
    memcpy(cabecalho->assinatura, ULTRAFS_ASSINATURA_JORNAL, 4);
    cabecalho->seq = ufs_le64(seq);
    cabecalho->n_blocos = ufs_le64(t->n_blocos);
    for (i = 0; i < t->n_blocos; i++)
        cabecalho->alvos[i] = ufs_le64(t->blocos[i].alvo);
    cabecalho->crc = ufs_le32(ufs_crc_journal(cabecalho));

    resultado = ufs_host_escrever(&volume->host, inicio + posicao, cabecalho);
    if (resultado != UFS_OK)
        goto sair;

    /* 2. Cópias dos blocos. */
    for (i = 0; i < t->n_blocos; i++) {
        resultado = ufs_host_escrever(&volume->host, inicio + posicao + 1 + i,
                                      t->blocos[i].dados);
        if (resultado != UFS_OK)
            goto sair;
    }

    /* 3. Confirmação (só depois de todas as cópias). */
    memset(commit, 0, ULTRAFS_BLOCO);
    memcpy(commit->assinatura, ULTRAFS_ASSINATURA_COMMIT, 4);
    commit->seq = ufs_le64(seq);
    commit->n_blocos = ufs_le64(t->n_blocos);
    commit->estado = ufs_le32(ULTRAFS_JOURNAL_ESTADO_CONFIRMADO);
    commit->crc = ufs_le32(ufs_crc_journal(commit));

    resultado = ufs_host_escrever(&volume->host,
                                  inicio + posicao + 1 + t->n_blocos, commit);
    if (resultado != UFS_OK)
        goto sair;

    /* A transação precisa estar no meio físico antes do checkpoint. */
    resultado = ufs_host_sincronizar(&volume->host);
    if (resultado != UFS_OK)
        goto sair;

    /* 4. Checkpoint: aplica as cópias nos blocos originais. */
    for (i = 0; i < t->n_blocos; i++) {
        resultado = ufs_host_escrever(&volume->host, t->blocos[i].alvo,
                                      t->blocos[i].dados);
        if (resultado != UFS_OK)
            goto sair;
    }

    /* 5. Registra no superbloco até onde o journal foi aplicado. */
    volume->geracao_transacao = seq;
    volume->journal_posicao = posicao + necessario;
    if (volume->journal_posicao >= blocos_journal)
        volume->journal_posicao = 0;

    volume->sb.seq_journal = ufs_le64(seq);
    volume->sb.journal_inicio = 0;
    volume->sb.journal_fim = ufs_le64(volume->journal_posicao);
    resultado = ufs_superbloco_gravar(volume);
    if (resultado == UFS_OK)
        resultado = ufs_host_sincronizar(&volume->host);

sair:
    ufs_host_liberar(&volume->host, cabecalho);
    ufs_host_liberar(&volume->host, commit);
    if (resultado == UFS_OK) {
        /* Sucesso: só descarta os dados em memória da transação. */
        uint32_t k;
        for (k = 0; k < t->n_blocos; k++)
            ufs_host_liberar(&volume->host, t->blocos[k].dados);
        ufs_host_liberar(&volume->host, t->blocos);
        if (volume->transacao_atual == t)
            volume->transacao_atual = NULL;
        memset(t, 0, sizeof *t);
    } else {
        ufs_transacao_abortar(t);
    }
    return resultado;
}

void ufs_transacao_abortar(ultrafs_transacao *t)
{
    ultrafs_volume *volume = t->volume;
    uint32_t i;

    if (t->blocos) {
        for (i = 0; i < t->n_blocos; i++)
            ufs_host_liberar(&t->volume->host, t->blocos[i].dados);
        ufs_host_liberar(&t->volume->host, t->blocos);
    }
    if (volume && volume->transacao_atual == t)
        volume->transacao_atual = NULL;
    memset(t, 0, sizeof *t);

    /* A transação não chegou ao disco: recarrega o bitmap para desfazer as
     * mudanças que só existiam em memória. */
    if (volume) {
        uint64_t livres = 0;
        if (ufs_bitmap_carregar(volume) == UFS_OK) {
            ufs_bitmap_contar_livres(volume, &livres);
            volume->sb.blocos_livres = ufs_le64(livres);
        }
    }
}
