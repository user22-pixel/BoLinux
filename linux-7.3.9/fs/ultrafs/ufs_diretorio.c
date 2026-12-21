/* UltraFS - diretórios.
 *
 * O conteúdo de um diretório é um arquivo comum formado por blocos
 * ultrafs_dir_bloco. Cada bloco tem assinatura "UDIR", CRC32C, o inode dono
 * e uma lista de entradas de tamanho variável (múltiplo de 8). Entradas
 * apagadas viram buracos (ino = 0) reaproveitados por novas entradas.
 */
#include "ultrafs_nucleo.h"

static int ufs_dir_bloco_ler(ultrafs_volume *volume, ultrafs_inode *inode,
                             uint32_t logico, ultrafs_dir_bloco *bloco,
                             uint64_t *fisico)
{
    uint64_t endereco;
    int resultado = ufs_extent_mapear(volume, inode, logico, &endereco);

    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_bloco_ler(volume, endereco, bloco);
    if (resultado != UFS_OK)
        return resultado;

    if (memcmp(bloco->assinatura, ULTRAFS_ASSINATURA_DIR, 4) != 0)
        return UFS_ERRO_CORRUPTO;
    if (ufs_le64(bloco->ino) != ufs_le64(inode->numero))
        return UFS_ERRO_CORRUPTO;
    if (ufs_crc_dir(bloco) != ufs_le32(bloco->crc))
        return UFS_ERRO_CORRUPTO;

    if (fisico)
        *fisico = endereco;
    return UFS_OK;
}

static int ufs_dir_bloco_criar(ultrafs_volume *volume, ultrafs_inode *inode,
                               uint32_t logico, ultrafs_dir_bloco *bloco,
                               uint64_t *fisico)
{
    uint64_t endereco;
    int resultado = ufs_inode_bloco_obter(volume, inode, logico, &endereco);

    if (resultado != UFS_OK)
        return resultado;

    memset(bloco, 0, ULTRAFS_BLOCO);
    memcpy(bloco->assinatura, ULTRAFS_ASSINATURA_DIR, 4);
    bloco->ino = inode->numero;
    bloco->crc = ufs_le32(ufs_crc_dir(bloco));

    resultado = ufs_bloco_escrever(volume, endereco, bloco);
    if (resultado == UFS_OK && fisico)
        *fisico = endereco;
    return resultado;
}

static int ufs_dir_bloco_gravar(ultrafs_volume *volume, uint64_t fisico,
                                ultrafs_dir_bloco *bloco)
{
    bloco->crc = ufs_le32(ufs_crc_dir(bloco));
    return ufs_bloco_escrever(volume, fisico, bloco);
}

static uint32_t ufs_entrada_arredondar(uint32_t tamanho)
{
    return (tamanho + 7u) & ~7u;
}

static int ufs_dir_escrever_entrada(ultrafs_dir_bloco *bloco, uint32_t posicao,
                                    const char *nome, uint64_t ino,
                                    uint8_t tipo)
{
    ultrafs_entrada_dir *entrada =
        (ultrafs_entrada_dir *)(bloco->entradas + posicao);
    uint8_t tamanho_nome = (uint8_t)strlen(nome);
    uint32_t registro = ufs_entrada_arredondar(
        ULTRAFS_ENTRADA_CABECALHO + tamanho_nome);

    if (posicao + registro > ULTRAFS_BLOCO - 24)
        return UFS_ERRO_CHEIO;

    entrada->ino = ufs_le64(ino);
    entrada->tam_registro = ufs_le16((uint16_t)registro);
    entrada->tipo = tipo;
    entrada->tam_nome = tamanho_nome;
    memcpy((uint8_t *)entrada + ULTRAFS_ENTRADA_CABECALHO, nome, tamanho_nome);
    if (registro > ULTRAFS_ENTRADA_CABECALHO + tamanho_nome)
        memset((uint8_t *)entrada + ULTRAFS_ENTRADA_CABECALHO + tamanho_nome,
               0, registro - ULTRAFS_ENTRADA_CABECALHO - tamanho_nome);

    return (int)registro;
}

int ufs_diretorio_criar(ultrafs_volume *volume, uint64_t ino_pai,
                        uint64_t ino, uint32_t modo)
{
    ultrafs_inode inode;
    int resultado = ufs_inode_ler(volume, ino, &inode);

    if (resultado != UFS_OK)
        return resultado;

    inode.modo = ufs_le32((modo & ~UFS_S_IFMT) | UFS_S_IFDIR);
    inode.ligacoes = ufs_le32(2);
    resultado = ufs_inode_gravar(volume, &inode);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_diretorio_adicionar(volume, ino, ".", ino,
                                        ULTRAFS_TIPO_DIRETORIO);
    if (resultado != UFS_OK)
        return resultado;

    return ufs_diretorio_adicionar(volume, ino, "..", ino_pai,
                                   ULTRAFS_TIPO_DIRETORIO);
}

int ufs_diretorio_adicionar(ultrafs_volume *volume, uint64_t ino_dir,
                            const char *nome, uint64_t ino, uint8_t tipo)
{
    ultrafs_inode inode;
    uint32_t registro;
    uint32_t total_blocos;
    uint32_t logico;
    int resultado = ufs_inode_ler(volume, ino_dir, &inode);

    if (resultado != UFS_OK)
        return resultado;
    if (!ufs_nome_valido(nome) && strcmp(nome, ".") != 0 &&
        strcmp(nome, "..") != 0)
        return UFS_ERRO_INVALIDO;

    registro = ufs_entrada_arredondar(ULTRAFS_ENTRADA_CABECALHO + strlen(nome));
    total_blocos = (uint32_t)((ufs_le64(inode.tamanho) + ULTRAFS_BLOCO - 1) /
                              ULTRAFS_BLOCO);

    for (logico = 0; logico < total_blocos; logico++) {
        ultrafs_dir_bloco *bloco = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
        uint64_t fisico;
        uint16_t usado;
        uint16_t posicao = 0;

        if (bloco == NULL)
            return UFS_ERRO_NOMEM;

        resultado = ufs_dir_bloco_ler(volume, &inode, logico, bloco, &fisico);
        if (resultado != UFS_OK) {
            ufs_host_liberar(&volume->host, bloco);
            return resultado;
        }

        usado = ufs_le16(bloco->usado);

        /* Reaproveita buraco de entrada apagada. */
        while (posicao < usado) {
            ultrafs_entrada_dir *entrada =
                (ultrafs_entrada_dir *)(bloco->entradas + posicao);
            uint16_t tam = ufs_le16(entrada->tam_registro);

            if (tam < ULTRAFS_ENTRADA_CABECALHO || posicao + tam > usado)
                break;

            if (ufs_le64(entrada->ino) == 0 && tam >= registro) {
                ufs_dir_escrever_entrada(bloco, posicao, nome, ino, tipo);
                bloco->n_entradas = ufs_le16(ufs_le16(bloco->n_entradas) + 1);
                resultado = ufs_dir_bloco_gravar(volume, fisico, bloco);
                ufs_host_liberar(&volume->host, bloco);
                return resultado;
            }
            posicao = (uint16_t)(posicao + tam);
        }

        /* Ou acrescenta no fim do bloco. */
        if (usado + registro <= ULTRAFS_BLOCO - 24) {
            ufs_dir_escrever_entrada(bloco, usado, nome, ino, tipo);
            bloco->usado = ufs_le16((uint16_t)(usado + registro));
            bloco->n_entradas = ufs_le16(ufs_le16(bloco->n_entradas) + 1);
            resultado = ufs_dir_bloco_gravar(volume, fisico, bloco);
            ufs_host_liberar(&volume->host, bloco);
            return resultado;
        }

        ufs_host_liberar(&volume->host, bloco);
    }

    /* Nenhum bloco com espaço: cria mais um. */
    {
        ultrafs_dir_bloco *bloco = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
        uint64_t fisico = 0;

        if (bloco == NULL)
            return UFS_ERRO_NOMEM;

        resultado = ufs_dir_bloco_criar(volume, &inode, total_blocos, bloco,
                                        &fisico);
        if (resultado == UFS_OK) {
            ufs_dir_escrever_entrada(bloco, 0, nome, ino, tipo);
            bloco->usado = ufs_le16((uint16_t)registro);
            bloco->n_entradas = ufs_le16(1);
            resultado = ufs_dir_bloco_gravar(volume, fisico, bloco);
        }
        ufs_host_liberar(&volume->host, bloco);

        if (resultado == UFS_OK) {
            inode.tamanho = ufs_le64(ufs_le64(inode.tamanho) + ULTRAFS_BLOCO);
            inode.mtime = ufs_le64(ufs_tempo_atual());
            inode.ctime = inode.mtime;
            resultado = ufs_inode_gravar(volume, &inode);
        }
        return resultado;
    }
}

int ufs_diretorio_procurar(ultrafs_volume *volume, uint64_t ino_dir,
                           const char *nome, uint64_t *ino, uint8_t *tipo)
{
    ultrafs_inode inode;
    uint32_t total_blocos;
    uint32_t logico;
    int resultado = ufs_inode_ler(volume, ino_dir, &inode);

    if (resultado != UFS_OK)
        return resultado;
    if (!ufs_nome_valido(nome) && strcmp(nome, ".") != 0 && strcmp(nome, "..") != 0)
        return UFS_ERRO_INVALIDO;

    total_blocos = (uint32_t)((ufs_le64(inode.tamanho) + ULTRAFS_BLOCO - 1) /
                              ULTRAFS_BLOCO);

    for (logico = 0; logico < total_blocos; logico++) {
        ultrafs_dir_bloco *bloco = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
        uint16_t posicao = 0;
        uint16_t usado;

        if (bloco == NULL)
            return UFS_ERRO_NOMEM;

        resultado = ufs_dir_bloco_ler(volume, &inode, logico, bloco, NULL);
        if (resultado != UFS_OK) {
            ufs_host_liberar(&volume->host, bloco);
            return resultado;
        }

        usado = ufs_le16(bloco->usado);
        while (posicao < usado) {
            ultrafs_entrada_dir *entrada =
                (ultrafs_entrada_dir *)(bloco->entradas + posicao);
            uint16_t tam = ufs_le16(entrada->tam_registro);

            if (tam < ULTRAFS_ENTRADA_CABECALHO || posicao + tam > usado)
                break;

            if (ufs_le64(entrada->ino) != 0 &&
                entrada->tam_nome == strlen(nome) &&
                memcmp((uint8_t *)entrada + ULTRAFS_ENTRADA_CABECALHO,
                       nome, entrada->tam_nome) == 0) {
                if (ino)
                    *ino = ufs_le64(entrada->ino);
                if (tipo)
                    *tipo = entrada->tipo;
                ufs_host_liberar(&volume->host, bloco);
                return UFS_OK;
            }

            posicao = (uint16_t)(posicao + tam);
        }

        ufs_host_liberar(&volume->host, bloco);
    }

    return UFS_ERRO_NAO_ACHADO;
}

int ufs_diretorio_remover(ultrafs_volume *volume, uint64_t ino_dir,
                          const char *nome, uint64_t *ino_removido)
{
    ultrafs_inode inode;
    uint32_t total_blocos;
    uint32_t logico;
    int resultado = ufs_inode_ler(volume, ino_dir, &inode);

    if (resultado != UFS_OK)
        return resultado;

    total_blocos = (uint32_t)((ufs_le64(inode.tamanho) + ULTRAFS_BLOCO - 1) /
                              ULTRAFS_BLOCO);

    for (logico = 0; logico < total_blocos; logico++) {
        ultrafs_dir_bloco *bloco = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
        uint64_t fisico;
        uint16_t posicao = 0;
        uint16_t usado;

        if (bloco == NULL)
            return UFS_ERRO_NOMEM;

        resultado = ufs_dir_bloco_ler(volume, &inode, logico, bloco, &fisico);
        if (resultado != UFS_OK) {
            ufs_host_liberar(&volume->host, bloco);
            return resultado;
        }

        usado = ufs_le16(bloco->usado);
        while (posicao < usado) {
            ultrafs_entrada_dir *entrada =
                (ultrafs_entrada_dir *)(bloco->entradas + posicao);
            uint16_t tam = ufs_le16(entrada->tam_registro);

            if (tam < ULTRAFS_ENTRADA_CABECALHO || posicao + tam > usado)
                break;

            if (ufs_le64(entrada->ino) != 0 &&
                entrada->tam_nome == strlen(nome) &&
                memcmp((uint8_t *)entrada + ULTRAFS_ENTRADA_CABECALHO,
                       nome, entrada->tam_nome) == 0) {
                if (ino_removido)
                    *ino_removido = ufs_le64(entrada->ino);
                entrada->ino = 0;
                bloco->n_entradas = ufs_le16(ufs_le16(bloco->n_entradas) - 1);
                /* Se era a última entrada, devolve o espaço ao bloco. */
                if ((uint32_t)posicao + tam == usado)
                    bloco->usado = ufs_le16(posicao);
                inode.mtime = ufs_le64(ufs_tempo_atual());
                inode.ctime = inode.mtime;
                resultado = ufs_dir_bloco_gravar(volume, fisico, bloco);
                if (resultado == UFS_OK)
                    resultado = ufs_inode_gravar(volume, &inode);
                ufs_host_liberar(&volume->host, bloco);
                return resultado;
            }

            posicao = (uint16_t)(posicao + tam);
        }

        ufs_host_liberar(&volume->host, bloco);
    }

    return UFS_ERRO_NAO_ACHADO;
}

int ufs_diretorio_vazio(ultrafs_volume *volume, uint64_t ino_dir, int *vazio)
{
    ultrafs_inode inode;
    uint32_t total_blocos;
    uint32_t logico;
    int resultado = ufs_inode_ler(volume, ino_dir, &inode);

    if (resultado != UFS_OK)
        return resultado;
    if (!(ufs_le32(inode.modo) & UFS_S_IFDIR))
        return UFS_ERRO_INVALIDO;

    *vazio = 1;
    total_blocos = (uint32_t)((ufs_le64(inode.tamanho) + ULTRAFS_BLOCO - 1) /
                              ULTRAFS_BLOCO);

    for (logico = 0; logico < total_blocos; logico++) {
        ultrafs_dir_bloco *bloco = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
        uint16_t posicao = 0;
        uint16_t usado;

        if (bloco == NULL)
            return UFS_ERRO_NOMEM;

        resultado = ufs_dir_bloco_ler(volume, &inode, logico, bloco, NULL);
        if (resultado != UFS_OK) {
            ufs_host_liberar(&volume->host, bloco);
            return resultado;
        }

        usado = ufs_le16(bloco->usado);
        while (posicao < usado) {
            ultrafs_entrada_dir *entrada =
                (ultrafs_entrada_dir *)(bloco->entradas + posicao);
            uint16_t tam = ufs_le16(entrada->tam_registro);

            if (tam < ULTRAFS_ENTRADA_CABECALHO || posicao + tam > usado)
                break;

            if (ufs_le64(entrada->ino) != 0 &&
                !(entrada->tam_nome == 1 && bloco->entradas[posicao + ULTRAFS_ENTRADA_CABECALHO] == '.') &&
                !(entrada->tam_nome == 2 && bloco->entradas[posicao + ULTRAFS_ENTRADA_CABECALHO] == '.' &&
                  bloco->entradas[posicao + ULTRAFS_ENTRADA_CABECALHO + 1] == '.')) {
                *vazio = 0;
                ufs_host_liberar(&volume->host, bloco);
                return UFS_OK;
            }

            posicao = (uint16_t)(posicao + tam);
        }

        ufs_host_liberar(&volume->host, bloco);
    }

    return UFS_OK;
}

int ufs_diretorio_iterar(ultrafs_volume *volume, uint64_t ino_dir,
                         ufs_visitante_dir visitante, void *contexto)
{
    ultrafs_inode inode;
    uint32_t total_blocos;
    uint32_t logico;
    int resultado = ufs_inode_ler(volume, ino_dir, &inode);

    if (resultado != UFS_OK)
        return resultado;
    if (!(ufs_le32(inode.modo) & UFS_S_IFDIR))
        return UFS_ERRO_INVALIDO;

    total_blocos = (uint32_t)((ufs_le64(inode.tamanho) + ULTRAFS_BLOCO - 1) /
                              ULTRAFS_BLOCO);

    for (logico = 0; logico < total_blocos; logico++) {
        ultrafs_dir_bloco *bloco = ufs_host_alocar(&volume->host, ULTRAFS_BLOCO);
        uint16_t posicao = 0;
        uint16_t usado;

        if (bloco == NULL)
            return UFS_ERRO_NOMEM;

        resultado = ufs_dir_bloco_ler(volume, &inode, logico, bloco, NULL);
        if (resultado != UFS_OK) {
            ufs_host_liberar(&volume->host, bloco);
            return resultado;
        }

        usado = ufs_le16(bloco->usado);
        while (posicao < usado) {
            ultrafs_entrada_dir *entrada =
                (ultrafs_entrada_dir *)(bloco->entradas + posicao);
            uint16_t tam = ufs_le16(entrada->tam_registro);
            char nome[ULTRAFS_NOME_MAX + 1];

            if (tam < ULTRAFS_ENTRADA_CABECALHO || posicao + tam > usado)
                break;

            if (ufs_le64(entrada->ino) != 0) {
                memcpy(nome, (uint8_t *)entrada + ULTRAFS_ENTRADA_CABECALHO,
                       entrada->tam_nome);
                nome[entrada->tam_nome] = '\0';
                resultado = visitante(contexto, nome, ufs_le64(entrada->ino),
                                      entrada->tipo);
                if (resultado != UFS_OK && resultado != 1) {
                    ufs_host_liberar(&volume->host, bloco);
                    return resultado;
                }
                if (resultado == 1) { /* visitante pediu para parar */
                    ufs_host_liberar(&volume->host, bloco);
                    return UFS_OK;
                }
            }

            posicao = (uint16_t)(posicao + tam);
        }

        ufs_host_liberar(&volume->host, bloco);
    }

    return UFS_OK;
}
