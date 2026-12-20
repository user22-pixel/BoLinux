/* UltraFS - caminhos e operações de alto nível.
 *
 * Cada operação que altera o sistema de arquivos abre uma transação do
 * journal, faz todas as mudanças de metadados dentro dela e confirma no fim.
 * Assim uma queda de energia no meio da operação nunca deixa metade gravada.
 */
#include "ultrafs_nucleo.h"

/* -------------------------------------------------------------------------
 * Utilidades de caminho
 * ------------------------------------------------------------------------- */
static int ufs_componente_seguinte(const char **ponteiro, char *nome)
{
    const char *s = *ponteiro;
    size_t n = 0;

    while (*s == '/')
        s++;
    if (*s == '\0') {
        *ponteiro = s;
        return 0;
    }

    while (*s != '\0' && *s != '/') {
        if (n < ULTRAFS_NOME_MAX)
            nome[n++] = *s;
        s++;
    }
    nome[n] = '\0';
    *ponteiro = s;
    return 1;
}

static int ufs_inode_eh_dir(ultrafs_volume *volume, uint64_t ino)
{
    ultrafs_inode inode;
    int resultado = ufs_inode_ler(volume, ino, &inode);

    if (resultado != UFS_OK)
        return resultado;
    return (ufs_le32(inode.modo) & UFS_S_IFMT) == UFS_S_IFDIR ? 1 : 0;
}

int ufs_caminho_resolver_pai(ultrafs_volume *volume, const char *caminho,
                             uint64_t *ino_pai, char nome[ULTRAFS_NOME_MAX + 1])
{
    uint64_t atual = ufs_le64(volume->sb.ino_raiz);
    const char *ponteiro = caminho;
    char componente[ULTRAFS_NOME_MAX + 1];
    char proximo[ULTRAFS_NOME_MAX + 1];
    int resultado;

    if (caminho == NULL || caminho[0] == '\0')
        return UFS_ERRO_INVALIDO;

    if (!ufs_componente_seguinte(&ponteiro, componente))
        return UFS_ERRO_INVALIDO;

    while (ufs_componente_seguinte(&ponteiro, proximo)) {
        uint64_t ino;
        int eh_dir;

        resultado = ufs_diretorio_procurar(volume, atual, componente, &ino, NULL);
        if (resultado != UFS_OK)
            return resultado;
        eh_dir = ufs_inode_eh_dir(volume, ino);
        if (eh_dir < 0)
            return eh_dir;
        if (!eh_dir)
            return UFS_ERRO_INVALIDO;

        atual = ino;
        memcpy(componente, proximo, sizeof componente);
    }

    if (!ufs_nome_valido(componente))
        return UFS_ERRO_INVALIDO;

    *ino_pai = atual;
    memcpy(nome, componente, ULTRAFS_NOME_MAX + 1);
    return UFS_OK;
}

int ufs_caminho_resolver(ultrafs_volume *volume, const char *caminho,
                         uint64_t *ino)
{
    uint64_t atual = ufs_le64(volume->sb.ino_raiz);
    const char *ponteiro = caminho;
    char componente[ULTRAFS_NOME_MAX + 1];
    int algum = 0;

    if (caminho == NULL || caminho[0] == '\0')
        return UFS_ERRO_INVALIDO;

    while (ufs_componente_seguinte(&ponteiro, componente)) {
        uint64_t seguinte;
        int resultado = ufs_diretorio_procurar(volume, atual, componente,
                                               &seguinte, NULL);

        if (resultado != UFS_OK)
            return resultado;
        atual = seguinte;
        algum = 1;
    }

    if (!algum) {
        *ino = ufs_le64(volume->sb.ino_raiz);
        return UFS_OK;
    }

    *ino = atual;
    return UFS_OK;
}

/* -------------------------------------------------------------------------
 * Blocos auxiliares
 * ------------------------------------------------------------------------- */

/* Grava uma entrada de diretório e devolve o inode criado. */
static int ufs_tx_criar_inode(ultrafs_transacao *t, uint64_t ino_pai,
                             const char *nome, uint32_t modo, uint8_t tipo,
                             uint64_t *ino_criado)
{
    ultrafs_volume *volume = t->volume;
    uint64_t existente;
    uint64_t ino;
    int resultado;

    resultado = ufs_diretorio_procurar(volume, ino_pai, nome, &existente, NULL);
    if (resultado == UFS_OK)
        return UFS_ERRO_EXISTE;
    if (resultado != UFS_ERRO_NAO_ACHADO)
        return resultado;

    resultado = ufs_inode_alocar(volume, modo, &ino);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_diretorio_adicionar(volume, ino_pai, nome, ino, tipo);
    if (resultado == UFS_OK && ino_criado)
        *ino_criado = ino;

    return resultado;
}

/* Executa "trabalho" dentro de uma transação nova. */
static int ufs_com_transacao(ultrafs_volume *volume,
                             int (*trabalho)(ultrafs_transacao *, void *),
                             void *contexto)
{
    ultrafs_transacao t;
    int resultado = ufs_transacao_iniciar(volume, &t);

    if (resultado != UFS_OK)
        return resultado;

    resultado = trabalho(&t, contexto);
    if (resultado != UFS_OK) {
        ufs_transacao_abortar(&t);
        return resultado;
    }

    return ufs_transacao_confirmar(&t);
}

/* -------------------------------------------------------------------------
 * Criar arquivo
 * ------------------------------------------------------------------------- */
int ufs_criar_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome,
                 uint32_t modo, uint64_t *ino_criado)
{
    ultrafs_transacao t;
    int resultado;

    if (!ufs_nome_valido(nome))
        return UFS_ERRO_INVALIDO;

    resultado = ufs_transacao_iniciar(volume, &t);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_tx_criar_inode(&t, ino_pai, nome,
                                  (modo & 07777u) | UFS_S_IFREG,
                                  ULTRAFS_TIPO_ARQUIVO, ino_criado);

    if (resultado != UFS_OK) {
        ufs_transacao_abortar(&t);
        return resultado;
    }
    return ufs_transacao_confirmar(&t);
}

int ufs_mknod_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome,
                 uint32_t modo, uint32_t rdev, uint64_t *ino_criado)
{
    ultrafs_transacao t;
    ultrafs_inode inode;
    uint64_t ino = 0;
    uint8_t tipo;
    int resultado;

    if (!ufs_nome_valido(nome))
        return UFS_ERRO_INVALIDO;
    if ((modo & UFS_S_IFMT) == 0)
        modo |= UFS_S_IFREG;
    tipo = ufs_tipo_de_modo(modo);

    resultado = ufs_transacao_iniciar(volume, &t);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_tx_criar_inode(&t, ino_pai, nome, modo, tipo, &ino);
    if (resultado == UFS_OK && rdev != 0) {
        resultado = ufs_inode_ler(volume, ino, &inode);
        if (resultado == UFS_OK) {
            inode.rdev = ufs_le32(rdev);
            resultado = ufs_inode_gravar(volume, &inode);
        }
    }

    if (resultado != UFS_OK) {
        ufs_transacao_abortar(&t);
        return resultado;
    }

    if (ino_criado)
        *ino_criado = ino;
    return ufs_transacao_confirmar(&t);
}

/* -------------------------------------------------------------------------
 * Criar diretório
 * ------------------------------------------------------------------------- */
int ufs_mkdir_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome,
                 uint32_t modo, uint64_t *ino_criado)
{
    ultrafs_transacao t;
    ultrafs_inode pai;
    uint64_t ino;
    int resultado;

    if (!ufs_nome_valido(nome))
        return UFS_ERRO_INVALIDO;

    resultado = ufs_transacao_iniciar(volume, &t);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_diretorio_procurar(volume, ino_pai, nome, NULL, NULL);
    if (resultado == UFS_OK) {
        ufs_transacao_abortar(&t);
        return UFS_ERRO_EXISTE;
    }
    if (resultado != UFS_ERRO_NAO_ACHADO) {
        ufs_transacao_abortar(&t);
        return resultado;
    }

    resultado = ufs_inode_alocar(volume, (modo & 07777u) | UFS_S_IFDIR, &ino);
    if (resultado == UFS_OK)
        resultado = ufs_diretorio_criar(volume, ino_pai, ino, modo);
    if (resultado == UFS_OK)
        resultado = ufs_diretorio_adicionar(volume, ino_pai, nome, ino,
                                            ULTRAFS_TIPO_DIRETORIO);
    if (resultado == UFS_OK) {
        resultado = ufs_inode_ler(volume, ino_pai, &pai);
        if (resultado == UFS_OK) {
            pai.ligacoes = ufs_le32(ufs_le32(pai.ligacoes) + 1);
            pai.mtime = ufs_le64(ufs_tempo_atual());
            resultado = ufs_inode_gravar(volume, &pai);
        }
    }

    if (resultado != UFS_OK) {
        ufs_transacao_abortar(&t);
        return resultado;
    }

    if (ino_criado)
        *ino_criado = ino;
    return ufs_transacao_confirmar(&t);
}

/* -------------------------------------------------------------------------
 * Remover arquivo
 * ------------------------------------------------------------------------- */
int ufs_remover_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome)
{
    ultrafs_transacao t;
    ultrafs_inode inode;
    uint64_t ino;
    int resultado;

    resultado = ufs_transacao_iniciar(volume, &t);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_diretorio_procurar(volume, ino_pai, nome, &ino, NULL);
    if (resultado == UFS_OK)
        resultado = ufs_inode_ler(volume, ino, &inode);
    if (resultado == UFS_OK &&
        (ufs_le32(inode.modo) & UFS_S_IFMT) == UFS_S_IFDIR)
        resultado = UFS_ERRO_INVALIDO;
    if (resultado == UFS_OK)
        resultado = ufs_diretorio_remover(volume, ino_pai, nome, NULL);
    if (resultado == UFS_OK) {
        if (ufs_le32(inode.ligacoes) <= 1) {
            resultado = ufs_inode_liberar(volume, ino);
        } else {
            inode.ligacoes = ufs_le32(ufs_le32(inode.ligacoes) - 1);
            inode.ctime = ufs_le64(ufs_tempo_atual());
            resultado = ufs_inode_gravar(volume, &inode);
        }
    }

    if (resultado != UFS_OK) {
        ufs_transacao_abortar(&t);
        return resultado;
    }
    return ufs_transacao_confirmar(&t);
}

/* -------------------------------------------------------------------------
 * Remover diretório vazio
 * ------------------------------------------------------------------------- */
int ufs_remover_dir_em(ultrafs_volume *volume, uint64_t ino_pai,
                       const char *nome)
{
    ultrafs_transacao t;
    ultrafs_inode inode;
    ultrafs_inode pai;
    uint64_t ino;
    int vazio = 0;
    int resultado;

    resultado = ufs_transacao_iniciar(volume, &t);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_diretorio_procurar(volume, ino_pai, nome, &ino, NULL);
    if (resultado == UFS_OK)
        resultado = ufs_inode_ler(volume, ino, &inode);
    if (resultado == UFS_OK &&
        (ufs_le32(inode.modo) & UFS_S_IFMT) != UFS_S_IFDIR)
        resultado = UFS_ERRO_INVALIDO;
    if (resultado == UFS_OK)
        resultado = ufs_diretorio_vazio(volume, ino, &vazio);
    if (resultado == UFS_OK && !vazio)
        resultado = UFS_ERRO_NAO_VAZIO;

    if (resultado == UFS_OK)
        resultado = ufs_diretorio_remover(volume, ino_pai, nome, NULL);
    if (resultado == UFS_OK) {
        resultado = ufs_inode_truncar(volume, &inode);
        if (resultado == UFS_OK) {
            ufs_inode_zerar(&inode);
            inode.numero = ufs_le64(ino);
            resultado = ufs_inode_gravar(volume, &inode);
        }
    }
    if (resultado == UFS_OK) {
        resultado = ufs_inode_ler(volume, ino_pai, &pai);
        if (resultado == UFS_OK) {
            pai.ligacoes = ufs_le32(ufs_le32(pai.ligacoes) - 1);
            pai.mtime = ufs_le64(ufs_tempo_atual());
            resultado = ufs_inode_gravar(volume, &pai);
        }
    }

    if (resultado != UFS_OK) {
        ufs_transacao_abortar(&t);
        return resultado;
    }
    return ufs_transacao_confirmar(&t);
}

/* -------------------------------------------------------------------------
 * Symlink
 * ------------------------------------------------------------------------- */
int ufs_symlink_em(ultrafs_volume *volume, uint64_t ino_pai, const char *nome,
                    const char *alvo, uint64_t *ino_criado)
{
    ultrafs_transacao t;
    ultrafs_inode inode;
    uint64_t ino;
    size_t tamanho = strlen(alvo);
    int resultado;

    if (!ufs_nome_valido(nome) || alvo[0] == '\0')
        return UFS_ERRO_INVALIDO;

    resultado = ufs_transacao_iniciar(volume, &t);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_tx_criar_inode(&t, ino_pai, nome, UFS_S_IFLNK | 0777u,
                                   ULTRAFS_TIPO_SYMLINK, &ino);
    if (resultado == UFS_OK)
        resultado = ufs_inode_ler(volume, ino, &inode);

    if (resultado == UFS_OK && tamanho < sizeof inode.reservado2) {
        memcpy(inode.reservado2, alvo, tamanho);
        inode.flags = ufs_le32(UFS_FLAG_SYMLINK_INLINE);
        inode.tamanho = ufs_le64(tamanho);
        resultado = ufs_inode_gravar(volume, &inode);
    } else if (resultado == UFS_OK) {
        size_t escritos = 0;
        inode.tamanho = 0;
        resultado = ufs_inode_gravar(volume, &inode);
        if (resultado == UFS_OK)
            resultado = ufs_arquivo_escrever(volume, ino, 0, alvo, tamanho,
                                             &escritos);
        if (resultado == UFS_OK && escritos != tamanho)
            resultado = UFS_ERRO_IO;
    }

    if (resultado != UFS_OK) {
        ufs_transacao_abortar(&t);
        return resultado;
    }

    if (ino_criado)
        *ino_criado = ino;
    return ufs_transacao_confirmar(&t);
}

/* -------------------------------------------------------------------------
 * Renomear (sem sobrescrever)
 * ------------------------------------------------------------------------- */
int ufs_renomear_em(ultrafs_volume *volume, uint64_t ino_pai_origem,
                    const char *nome_origem, uint64_t ino_pai_destino,
                    const char *nome_destino)
{
    ultrafs_transacao t;
    ultrafs_inode inode;
    uint64_t ino;
    uint8_t tipo;
    int resultado;

    if (!ufs_nome_valido(nome_origem) || !ufs_nome_valido(nome_destino))
        return UFS_ERRO_INVALIDO;

    resultado = ufs_transacao_iniciar(volume, &t);
    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_diretorio_procurar(volume, ino_pai_origem, nome_origem,
                                       &ino, &tipo);
    if (resultado == UFS_OK)
        resultado = ufs_inode_ler(volume, ino, &inode);
    if (resultado == UFS_OK) {
        uint64_t existente;
        int existe = ufs_diretorio_procurar(volume, ino_pai_destino,
                                            nome_destino, &existente, NULL);
        if (existe == UFS_OK) {
            /* Renomear por cima de um arquivo é permitido (como no POSIX):
             * o nome antigo do destino é removido e o inode liberado. */
            ultrafs_inode destino;
            resultado = ufs_inode_ler(volume, existente, &destino);
            if (resultado == UFS_OK &&
                ((ufs_le32(destino.modo) & UFS_S_IFMT) == UFS_S_IFDIR ||
                 (ufs_le32(inode.modo) & UFS_S_IFMT) == UFS_S_IFDIR))
                resultado = UFS_ERRO_INVALIDO; /* diretórios: sem troca */
            if (resultado == UFS_OK)
                resultado = ufs_diretorio_remover(volume, ino_pai_destino,
                                                  nome_destino, NULL);
            if (resultado == UFS_OK) {
                if (ufs_le32(destino.ligacoes) <= 1) {
                    resultado = ufs_inode_liberar(volume, existente);
                } else {
                    destino.ligacoes = ufs_le32(ufs_le32(destino.ligacoes) - 1);
                    destino.ctime = ufs_le64(ufs_tempo_atual());
                    resultado = ufs_inode_gravar(volume, &destino);
                }
            }
        } else if (existe != UFS_ERRO_NAO_ACHADO) {
            resultado = existe;
        }
    }
    if (resultado == UFS_OK)
        resultado = ufs_diretorio_remover(volume, ino_pai_origem, nome_origem,
                                          NULL);
    if (resultado == UFS_OK)
        resultado = ufs_diretorio_adicionar(volume, ino_pai_destino,
                                            nome_destino, ino, tipo);
    if (resultado == UFS_OK && tipo == ULTRAFS_TIPO_DIRETORIO &&
        ino_pai_origem != ino_pai_destino) {
        /* Corrige o ".." do diretório movido. */
        ultrafs_inode pai_antigo;
        ultrafs_inode pai_novo;
        resultado = ufs_diretorio_remover(volume, ino, "..", NULL);
        if (resultado == UFS_OK)
            resultado = ufs_diretorio_adicionar(volume, ino, "..",
                                                 ino_pai_destino,
                                                 ULTRAFS_TIPO_DIRETORIO);
        if (resultado == UFS_OK)
            resultado = ufs_inode_ler(volume, ino_pai_origem, &pai_antigo);
        if (resultado == UFS_OK) {
            pai_antigo.ligacoes = ufs_le32(ufs_le32(pai_antigo.ligacoes) - 1);
            resultado = ufs_inode_gravar(volume, &pai_antigo);
        }
        if (resultado == UFS_OK)
            resultado = ufs_inode_ler(volume, ino_pai_destino, &pai_novo);
        if (resultado == UFS_OK) {
            pai_novo.ligacoes = ufs_le32(ufs_le32(pai_novo.ligacoes) + 1);
            resultado = ufs_inode_gravar(volume, &pai_novo);
        }
    }

    if (resultado != UFS_OK) {
        ufs_transacao_abortar(&t);
        return resultado;
    }
    return ufs_transacao_confirmar(&t);
}

/* -------------------------------------------------------------------------
 * Permissões
 * ------------------------------------------------------------------------- */
typedef struct {
    const char *caminho;
    uint32_t modo;
    uint32_t uid;
    uint32_t gid;
    int      usar_modo;
    int      usar_dono;
} ufs_contexto_permissao;

static int ufs_trabalho_permissao(ultrafs_transacao *t, void *contexto)
{
    ufs_contexto_permissao *c = contexto;
    ultrafs_volume *volume = t->volume;
    ultrafs_inode inode;
    uint64_t ino;
    int resultado = ufs_caminho_resolver(volume, c->caminho, &ino);

    if (resultado != UFS_OK)
        return resultado;

    resultado = ufs_inode_ler(volume, ino, &inode);
    if (resultado != UFS_OK)
        return resultado;

    if (c->usar_modo)
        inode.modo = ufs_le32((ufs_le32(inode.modo) & UFS_S_IFMT) | (c->modo & 07777u));
    if (c->usar_dono) {
        inode.uid = ufs_le32(c->uid);
        inode.gid = ufs_le32(c->gid);
    }
    inode.ctime = ufs_le64(ufs_tempo_atual());

    return ufs_inode_gravar(volume, &inode);
}

/* -------------------------------------------------------------------------
 * Embrulhos por caminho
 * ------------------------------------------------------------------------- */
int ufs_criar(ultrafs_volume *volume, const char *caminho, uint32_t modo,
              uint64_t *ino_criado)
{
    uint64_t pai;
    char nome[ULTRAFS_NOME_MAX + 1];
    int resultado = ufs_caminho_resolver_pai(volume, caminho, &pai, nome);

    if (resultado != UFS_OK)
        return resultado;
    return ufs_criar_em(volume, pai, nome, modo, ino_criado);
}

int ufs_mkdir(ultrafs_volume *volume, const char *caminho, uint32_t modo)
{
    uint64_t pai;
    char nome[ULTRAFS_NOME_MAX + 1];
    int resultado = ufs_caminho_resolver_pai(volume, caminho, &pai, nome);

    if (resultado != UFS_OK)
        return resultado;
    return ufs_mkdir_em(volume, pai, nome, modo, NULL);
}

int ufs_remover(ultrafs_volume *volume, const char *caminho)
{
    uint64_t pai;
    char nome[ULTRAFS_NOME_MAX + 1];
    int resultado = ufs_caminho_resolver_pai(volume, caminho, &pai, nome);

    if (resultado != UFS_OK)
        return resultado;
    return ufs_remover_em(volume, pai, nome);
}

int ufs_remover_dir(ultrafs_volume *volume, const char *caminho)
{
    uint64_t pai;
    char nome[ULTRAFS_NOME_MAX + 1];
    int resultado = ufs_caminho_resolver_pai(volume, caminho, &pai, nome);

    if (resultado != UFS_OK)
        return resultado;
    return ufs_remover_dir_em(volume, pai, nome);
}

int ufs_symlink(ultrafs_volume *volume, const char *caminho, const char *alvo,
                uint64_t *ino_criado)
{
    uint64_t pai;
    char nome[ULTRAFS_NOME_MAX + 1];
    int resultado = ufs_caminho_resolver_pai(volume, caminho, &pai, nome);

    if (resultado != UFS_OK)
        return resultado;
    return ufs_symlink_em(volume, pai, nome, alvo, ino_criado);
}

int ufs_chmod(ultrafs_volume *volume, const char *caminho, uint32_t modo)
{
    ufs_contexto_permissao contexto;

    memset(&contexto, 0, sizeof contexto);
    contexto.caminho = caminho;
    contexto.modo = modo;
    contexto.usar_modo = 1;

    return ufs_com_transacao(volume, ufs_trabalho_permissao, &contexto);
}

int ufs_chown(ultrafs_volume *volume, const char *caminho, uint32_t uid,
              uint32_t gid)
{
    ufs_contexto_permissao contexto;

    memset(&contexto, 0, sizeof contexto);
    contexto.caminho = caminho;
    contexto.uid = uid;
    contexto.gid = gid;
    contexto.usar_dono = 1;

    return ufs_com_transacao(volume, ufs_trabalho_permissao, &contexto);
}
