/* BoLinux - arquivos: gerenciador de arquivos do BoLinux.
 *
 * Janela gráfica do sergra com três áreas, todas diretórios reais:
 *
 *   Sistema      - a raiz do BoLinux, protegida: nenhum arquivo desta
 *                  área é aberto nem alterado. A navegação usa apenas
 *                  opendir/lstat (listar e entrar em pastas).
 *   Usuário      - /usuario (0700), independente do sistema. Não faz
 *                  parte de nenhum pacote, então as atualizações do bop
 *                  nunca o substituem ou apagam.
 *   Atualizações - /cache, onde o bop guarda os pacotes baixados. Só aqui
 *                  existe exclusão, e apenas de arquivos comuns presos a
 *                  /cache (validado por realpath + unlinkat num descritor
 *                  de diretório): nunca apaga diretórios nem toca nos
 *                  programas instalados.
 *
 * O desenho é feito numa grade de células 8x16 dentro da janela; o
 * sergra entrega teclado e mouse e compõe a tela.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "arquivos.h"
#include "fonte.h"
#include "grafica.h"
#include "janela.h"

#define AREA_SISTEMA      0
#define AREA_USUARIO      1
#define AREA_ATUALIZACOES 2
#define TOTAL_AREAS       3

#define RAIZ_SISTEMA      "/"
#define RAIZ_USUARIO      "/usuario"
#define RAIZ_ATUALIZACOES "/cache"

#define MAX_ENTRADAS      512
#define MAX_NOME          256

/* Cores da identidade do BoLinux (0xRRGGBB). */
#define COR_FUNDO       0x0E1318u
#define COR_PAINEL      0x141C26u
#define COR_BARRA       0x224488u
#define COR_DESTAQUE    0x3355AAu
#define COR_SELECAO     0x2A3E63u
#define COR_TEXTO       0xDDDDDDu
#define COR_TEXTO_FRACO 0x8899AAu
#define COR_PERIGO      0xCC3333u
#define COR_OK          0x33AA55u
#define COR_SEPARADOR   0x1E2733u

/* Geometria da interface, em células de texto. */
#define CORPO_TOPO        0
#define DETALHES_ALTURA   5   /* separador + 4 linhas */
#define RODAPE_ALTURA     1
#define ALTURA_ITEM       2   /* linhas de texto por item da lista */

/* Linhas da barra lateral: as três áreas e, abaixo, as flechas. */
#define SIDEBAR_AREAS    1
#define SIDEBAR_VOLTAR   7
#define SIDEBAR_AVANCAR  9

typedef struct {
    char nome[MAX_NOME];
    int eh_dir;
    int regular;
    long long tamanho;
    long long mtime;
} Entrada;

/* Um lugar visitado (área + caminho), para os botões de flecha. */
typedef struct {
    int area;
    char caminho[PATH_MAX];
} Lugar;

#define MAX_HISTORICO 32

struct Arquivos {
    Janela janela;

    int area;
    char caminho[PATH_MAX];

    Entrada entradas[MAX_ENTRADAS];
    int total;
    int selecionado;
    int topo;

    char mensagem[256];
    int alterou;
    int fechar_pedido;

    /* Histórico de navegação: os botões ← (voltar) e → (avançar). */
    Lugar voltar[MAX_HISTORICO];
    int total_voltar;
    Lugar avancar[MAX_HISTORICO];
    int total_avancar;

    /* Confirmação de exclusão (só na área Atualizações). */
    int confirmando;
    char excluir_nome[MAX_NOME];
};

/* -------------------------------------------------------------------------
 * Utilidades
 * ------------------------------------------------------------------------- */

static const char *area_raiz(int area)
{
    switch (area) {
    case AREA_USUARIO:      return RAIZ_USUARIO;
    case AREA_ATUALIZACOES: return RAIZ_ATUALIZACOES;
    default:                return RAIZ_SISTEMA;
    }
}

/* Junta base e nome em saida, sempre terminando a string. Se o caminho não
 * couber, trunca o nome (nunca deixa de ser um caminho válido). */
static void juntar(char *saida, size_t tamanho, const char *base,
                   const char *nome)
{
    size_t pos = 0;
    size_t restante;
    size_t n;

    if (tamanho == 0)
        return;

    if (strcmp(base, "/") == 0) {
        saida[pos++] = '/';
    } else {
        size_t tamanho_base = strlen(base);

        if (tamanho_base > tamanho - 1)
            tamanho_base = tamanho - 1;
        memcpy(saida, base, tamanho_base);
        pos = tamanho_base;
        if (pos < tamanho - 1)
            saida[pos++] = '/';
    }

    restante = tamanho - 1 - pos;
    n = strlen(nome);
    if (n > restante)
        n = restante;
    memcpy(saida + pos, nome, n);
    saida[pos + n] = '\0';
}

/* Texto do erro do sistema, curto o bastante para caber nas mensagens da
 * janela (strerror pode devolver textos longos). */
static const char *erro_texto(int codigo)
{
    static char curto[64];

    snprintf(curto, sizeof curto, "%s", strerror(codigo));
    return curto;
}

static void mensagem(Arquivos *a, const char *texto)
{
    snprintf(a->mensagem, sizeof a->mensagem, "%s", texto);
    a->alterou = 1;
}

/* O caminho resolvido (realpath) está dentro da raiz da área atual?
 * A raiz "/" aceita tudo; /usuario e /cache nunca aceitam escapar por
 * links simbólicos. */
static int caminho_dentro(Arquivos *a, const char *caminho)
{
    char resolvido[PATH_MAX];
    char raiz[PATH_MAX];

    if (realpath(caminho, resolvido) == NULL)
        return 0;
    if (realpath(area_raiz(a->area), raiz) == NULL)
        return 0;

    if (strcmp(raiz, "/") == 0)
        return resolvido[0] == '/';

    size_t n = strlen(raiz);
    return strncmp(resolvido, raiz, n) == 0 &&
           (resolvido[n] == '/' || resolvido[n] == '\0');
}

static void formatar_tamanho(long long bytes, char *saida, size_t tamanho)
{
    if (bytes < 1024)
        snprintf(saida, tamanho, "%lld B", bytes);
    else if (bytes < 1024 * 1024)
        snprintf(saida, tamanho, "%.1f KiB", bytes / 1024.0);
    else
        snprintf(saida, tamanho, "%.1f MiB", bytes / (1024.0 * 1024.0));
}

static void formatar_data(long long mtime, char *saida, size_t tamanho)
{
    time_t quando = (time_t)mtime;
    struct tm partes;

    if (localtime_r(&quando, &partes) == NULL ||
        strftime(saida, tamanho, "%d/%m/%Y %H:%M", &partes) == 0)
        snprintf(saida, tamanho, "-");
}

/* Cria (se faltar) a área pessoal e a de pacotes. A área pessoal nasce
 * com permissão 0700: só o dono entra. */
static void garantir_diretorios(void)
{
    /* Se falhar, a listagem mostra o erro ao abrir a área. */
    if (mkdir(RAIZ_USUARIO, 0700) != 0 && errno != EEXIST) {
        /* sem ação aqui */
    }
    if (mkdir(RAIZ_ATUALIZACOES, 0755) != 0 && errno != EEXIST) {
        /* sem ação aqui */
    }
}

/* -------------------------------------------------------------------------
 * Listagem e navegação
 * ------------------------------------------------------------------------- */

static int comparar_entradas(const void *pa, const void *pb)
{
    const Entrada *a = pa;
    const Entrada *b = pb;

    if (a->eh_dir != b->eh_dir)
        return a->eh_dir ? -1 : 1;
    return strcasecmp(a->nome, b->nome);
}

static int corpo_base(const Janela *j)
{
    return janela_texto_linhas(j) - DETALHES_ALTURA - RODAPE_ALTURA;
}

static int linhas_lista(const Janela *j)
{
    int linhas = (corpo_base(j) - CORPO_TOPO) / ALTURA_ITEM;
    return linhas > 0 ? linhas : 1;
}

static int largura_sidebar(const Janela *j)
{
    int colunas = janela_texto_colunas(j) / 4;

    if (colunas > 26)
        colunas = 26;
    if (colunas < 16)
        colunas = 16;
    return colunas;
}

static int coluna_lista(const Janela *j)
{
    return largura_sidebar(j) + 2;
}

static void ajustar_topo(Arquivos *a)
{
    int visiveis = linhas_lista(&a->janela);

    if (a->selecionado < a->topo)
        a->topo = a->selecionado;
    if (a->selecionado >= a->topo + visiveis)
        a->topo = a->selecionado - visiveis + 1;
    if (a->topo < 0)
        a->topo = 0;
}

static void listar(Arquivos *a)
{
    DIR *diretorio;
    struct dirent *item;

    a->total = 0;
    a->mensagem[0] = '\0';

    diretorio = opendir(a->caminho);
    if (diretorio == NULL) {
        snprintf(a->mensagem, sizeof a->mensagem,
                 "Não foi possível abrir %.160s: %s", a->caminho,
                 erro_texto(errno));
        a->alterou = 1;
        return;
    }

    while ((item = readdir(diretorio)) != NULL && a->total < MAX_ENTRADAS) {
        /* "." e ".." não entram na lista: subir de pasta é papel das
         * flechas ← (voltar) e → (avançar). */
        if (strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0)
            continue;

        char completo[PATH_MAX];
        struct stat info;

        juntar(completo, sizeof completo, a->caminho, item->d_name);
        if (lstat(completo, &info) != 0)
            continue;

        Entrada *destino = &a->entradas[a->total++];
        memset(destino, 0, sizeof *destino);
        snprintf(destino->nome, sizeof destino->nome, "%s", item->d_name);
        destino->eh_dir = S_ISDIR(info.st_mode) != 0;
        destino->regular = S_ISREG(info.st_mode) != 0;
        destino->tamanho = (long long)info.st_size;
        destino->mtime = (long long)info.st_mtime;
    }

    closedir(diretorio);

    qsort(a->entradas, (size_t)a->total, sizeof a->entradas[0],
          comparar_entradas);

    if (a->selecionado >= a->total)
        a->selecionado = a->total > 0 ? a->total - 1 : 0;
    if (a->selecionado < 0)
        a->selecionado = 0;

    ajustar_topo(a);

    if (a->total == MAX_ENTRADAS)
        snprintf(a->mensagem, sizeof a->mensagem,
                 "Lista limitada a %d itens.", MAX_ENTRADAS);

    a->alterou = 1;
}

/* Vai para um lugar sem mexer no histórico (usado pelo próprio
 * histórico). */
static void ir_para(Arquivos *a, int area, const char *caminho)
{
    a->area = area;
    snprintf(a->caminho, sizeof a->caminho, "%s", caminho);
    a->selecionado = 0;
    a->topo = 0;
    a->confirmando = 0;
    listar(a);
}

/* Navegação normal: guarda o lugar atual no histórico de voltar e
 * descarta o de avançar (como um navegador). Ir para onde já se está não
 * entra no histórico (senão a flecha ← não mudaria nada na tela). */
static void navegar(Arquivos *a, int area, const char *caminho)
{
    if (area == a->area && strcmp(caminho, a->caminho) == 0) {
        listar(a);
        return;
    }

    if (a->total_voltar == MAX_HISTORICO) {
        memmove(&a->voltar[0], &a->voltar[1],
                (MAX_HISTORICO - 1) * sizeof a->voltar[0]);
        a->total_voltar--;
    }

    Lugar *atual = &a->voltar[a->total_voltar++];
    atual->area = a->area;
    snprintf(atual->caminho, sizeof atual->caminho, "%s", a->caminho);
    a->total_avancar = 0;

    ir_para(a, area, caminho);
}

static void trocar_area(Arquivos *a, int area)
{
    navegar(a, area, area_raiz(area));
}

static void subir_diretorio(Arquivos *a)
{
    if (strcmp(a->caminho, area_raiz(a->area)) == 0)
        return;

    char anterior[PATH_MAX];
    snprintf(anterior, sizeof anterior, "%s", a->caminho);

    char *ultima = strrchr(anterior, '/');
    if (ultima == NULL)
        return;

    if (ultima == anterior) {
        anterior[1] = '\0';  /* de "/x" para "/" */
    } else {
        *ultima = '\0';
    }

    navegar(a, a->area, anterior);
}

/* Botão ←: volta ao lugar anterior do histórico. */
static void voltar_navegacao(Arquivos *a)
{
    if (a->total_voltar == 0)
        return;

    Lugar *destino = &a->voltar[--a->total_voltar];
    Lugar *atual = &a->avancar[a->total_avancar++];
    atual->area = a->area;
    snprintf(atual->caminho, sizeof atual->caminho, "%s", a->caminho);

    ir_para(a, destino->area, destino->caminho);
}

/* Botão →: refaz a navegação desfeita pelo ←. */
static void avancar_navegacao(Arquivos *a)
{
    if (a->total_avancar == 0)
        return;

    Lugar *destino = &a->avancar[--a->total_avancar];
    Lugar *atual = &a->voltar[a->total_voltar++];
    atual->area = a->area;
    snprintf(atual->caminho, sizeof atual->caminho, "%s", a->caminho);

    ir_para(a, destino->area, destino->caminho);
}

static void entrar_selecionado(Arquivos *a)
{
    if (a->total <= 0)
        return;

    Entrada *entrada = &a->entradas[a->selecionado];

    if (entrada->eh_dir) {
        char novo[PATH_MAX];

        juntar(novo, sizeof novo, a->caminho, entrada->nome);
        if (!caminho_dentro(a, novo)) {
            mensagem(a, "Acesso restrito a esta área.");
            return;
        }

        navegar(a, a->area, novo);
    }
}

/* -------------------------------------------------------------------------
 * Exclusão (somente área Atualizações)
 * ------------------------------------------------------------------------- */

static void pedir_exclusao(Arquivos *a)
{
    if (a->area != AREA_ATUALIZACOES) {
        mensagem(a, "A exclusão só existe na área Atualizações.");
        return;
    }
    if (a->total <= 0)
        return;

    Entrada *entrada = &a->entradas[a->selecionado];
    if (!entrada->regular) {
        mensagem(a, "Selecione um arquivo de pacote para excluir.");
        return;
    }

    snprintf(a->excluir_nome, sizeof a->excluir_nome, "%s", entrada->nome);
    a->confirmando = 1;
    a->alterou = 1;
}

static void excluir_confirmado(Arquivos *a)
{
    a->confirmando = 0;

    if (a->area != AREA_ATUALIZACOES) {
        mensagem(a, "A exclusão só existe na área Atualizações.");
        return;
    }
    if (a->excluir_nome[0] == '\0' || strchr(a->excluir_nome, '/') != NULL) {
        mensagem(a, "Nome de arquivo inválido.");
        return;
    }
    if (!caminho_dentro(a, a->caminho)) {
        mensagem(a, "Caminho fora da área de pacotes.");
        return;
    }

    char completo[PATH_MAX];
    struct stat info;

    juntar(completo, sizeof completo, a->caminho, a->excluir_nome);
    if (lstat(completo, &info) != 0 || !S_ISREG(info.st_mode)) {
        listar(a);
        mensagem(a, "Só arquivos de pacote podem ser excluídos.");
        return;
    }

    /* O descritor da pasta (sem seguir link) + o nome simples tornam
     * impossível apagar algo fora dela. */
    int pasta = open(a->caminho, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (pasta < 0) {
        snprintf(a->mensagem, sizeof a->mensagem, "Não foi possível abrir %.160s: %s",
                 a->caminho, erro_texto(errno));
        a->alterou = 1;
        return;
    }

    int falha = unlinkat(pasta, a->excluir_nome, 0) != 0 ? errno : 0;
    close(pasta);

    char excluido[MAX_NOME];
    snprintf(excluido, sizeof excluido, "%s", a->excluir_nome);
    a->excluir_nome[0] = '\0';

    /* Recarrega antes de escrever a mensagem (a listagem limpa a barra). */
    listar(a);

    if (falha != 0)
        snprintf(a->mensagem, sizeof a->mensagem, "Não foi possível excluir: %s",
                 erro_texto(falha));
    else
        snprintf(a->mensagem, sizeof a->mensagem, "Pacote excluído: %.200s",
                 excluido);
    a->alterou = 1;
}

/* -------------------------------------------------------------------------
 * Desenho
 * ------------------------------------------------------------------------- */

static void bloco(Janela *j, int coluna, int linha, int colunas, int linhas,
                  unsigned int cor)
{
    grafica_retangulo(janela_texto_x(j) + coluna * FONTE_LARGURA,
                      janela_texto_y(j) + linha * FONTE_ALTURA,
                      colunas * FONTE_LARGURA, linhas * FONTE_ALTURA, cor);
}

static void texto(Janela *j, int coluna, int linha, const char *conteudo,
                  unsigned int cor, int coluna_fim)
{
    int limite = janela_texto_x(j) + coluna_fim * FONTE_LARGURA;
    int limite_tela = janela_texto_x(j) +
                      janela_texto_colunas(j) * FONTE_LARGURA;

    if (limite > limite_tela)
        limite = limite_tela;

    fonte_desenhar_utf8(janela_texto_x(j) + coluna * FONTE_LARGURA,
                        janela_texto_y(j) + linha * FONTE_ALTURA,
                        conteudo, cor, limite);
}


static void desenhar_areas(Arquivos *a, Janela *j, int corpo_topo, int base,
                           int sidebar)
{
    static const char *nomes[TOTAL_AREAS] = { "Sistema", "Usuário",
                                              "Atualizações" };

    bloco(j, 0, corpo_topo, sidebar, base - corpo_topo, COR_PAINEL);
    bloco(j, sidebar, corpo_topo, 1, base - corpo_topo, COR_SEPARADOR);

    for (int i = 0; i < TOTAL_AREAS; i++) {
        int linha = corpo_topo + SIDEBAR_AREAS + i * 2;

        if (linha >= base)
            break;

        if (a->area == i)
            bloco(j, 0, linha, sidebar, 1, COR_DESTAQUE);

        texto(j, 2, linha, nomes[i],
              a->area == i ? COR_TEXTO : COR_TEXTO_FRACO, sidebar - 1);
    }

    /* Flechas de navegação: ← volta no histórico e → avança. Apagadas
     * quando não há para onde ir. */
    int linhas_flechas[2] = { SIDEBAR_VOLTAR, SIDEBAR_AVANCAR };
    int habilitadas[2] = { a->total_voltar > 0, a->total_avancar > 0 };
    const char *rotulos[2] = { "← Voltar", "→ Avançar" };

    for (int i = 0; i < 2; i++) {
        int linha = linhas_flechas[i];

        if (linha >= base)
            break;

        bloco(j, 1, linha, sidebar - 2, 1,
              habilitadas[i] ? COR_DESTAQUE : COR_PAINEL);
        texto(j, 2, linha, rotulos[i],
              habilitadas[i] ? COR_TEXTO : COR_TEXTO_FRACO, sidebar - 1);
    }
}

static void desenhar_lista(Arquivos *a, Janela *j, int corpo_topo, int base,
                           int coluna)
{
    (void)base;
    int colunas = janela_texto_colunas(j);
    int visiveis = linhas_lista(j);
    int largura_lista = colunas - coluna - 2;

    if (largura_lista < 10)
        largura_lista = 10;

    for (int i = 0; i < visiveis && a->topo + i < a->total; i++) {
        int indice = a->topo + i;
        Entrada *entrada = &a->entradas[indice];
        int linha = corpo_topo + i * ALTURA_ITEM;

        if (indice == a->selecionado)
            bloco(j, coluna, linha, colunas - coluna, 1, COR_SELECAO);

        char nome[MAX_NOME + 2];
        if (entrada->eh_dir)
            snprintf(nome, sizeof nome, "%s/", entrada->nome);
        else
            snprintf(nome, sizeof nome, "%s", entrada->nome);

        /* Nome centralizado na largura da lista. */
        int largura_nome = fonte_colunas_utf8(nome);
        int inicio = coluna + 1 + (largura_lista - largura_nome) / 2;
        if (inicio < coluna + 1)
            inicio = coluna + 1;

        texto(j, inicio, linha, nome,
              indice == a->selecionado ? COR_TEXTO : COR_TEXTO_FRACO,
              coluna + 1 + largura_lista);

        /* Separação entre os itens (linha fina na segunda linha do item). */
        bloco(j, coluna, linha + ALTURA_ITEM - 1, colunas - coluna, 1,
              COR_SEPARADOR);
    }

    if (a->total == 0) {
        int inicio = coluna + (colunas - coluna - 8) / 2;
        texto(j, inicio > coluna ? inicio : coluna, corpo_topo, "(vazio)",
              COR_TEXTO_FRACO, colunas - 1);
    }

    /* Barra de rolagem da lista. */
    if (a->total > visiveis && visiveis > 0) {
        int trilho = visiveis * ALTURA_ITEM;
        int altura = trilho * visiveis / a->total;
        if (altura < 1)
            altura = 1;
        int posicao = (trilho - altura) * a->topo / (a->total - visiveis);
        if (posicao < 0)
            posicao = 0;
        bloco(j, colunas - 1, corpo_topo, 1, trilho, COR_SEPARADOR);
        bloco(j, colunas - 1, corpo_topo + posicao, 1, altura, COR_DESTAQUE);
    }
}

static void desenhar_detalhes(Arquivos *a, Janela *j, int base, int colunas)
{
    bloco(j, 0, base, colunas, 1, COR_SEPARADOR);
    bloco(j, 0, base + 1, colunas, DETALHES_ALTURA - 1, COR_PAINEL);

    if (a->total <= 0)
        return;

    Entrada *entrada = &a->entradas[a->selecionado];

    texto(j, 1, base + 1, entrada->nome, COR_TEXTO, colunas - 1);

    char tipo[16];
    if (entrada->eh_dir)
        snprintf(tipo, sizeof tipo, "diretório");
    else if (entrada->regular)
        snprintf(tipo, sizeof tipo, "arquivo");
    else
        snprintf(tipo, sizeof tipo, "especial");

    char tamanho[24];
    formatar_tamanho(entrada->tamanho, tamanho, sizeof tamanho);

    char linha[256];
    snprintf(linha, sizeof linha, "%s   %s", tipo, tamanho);
    texto(j, 1, base + 2, linha, COR_TEXTO_FRACO, colunas - 1);

    char data[64];
    formatar_data(entrada->mtime, data, sizeof data);
    snprintf(linha, sizeof linha, "Modificado em %s", data);
    texto(j, 1, base + 3, linha, COR_TEXTO_FRACO, colunas - 1);

    if (a->area == AREA_ATUALIZACOES && entrada->regular) {
        bloco(j, 1, base + 4, 10, 1, COR_PERIGO);
        texto(j, 2, base + 4, "Excluir", COR_TEXTO, 10);
    } else if (entrada->regular) {
        const char *ponto = strrchr(entrada->nome, '.');

        if (ponto != NULL && ponto[1] != '\0') {
            char dica[64];
            snprintf(dica, sizeof dica, "Formato: %s", ponto);
            texto(j, 1, base + 4, dica, COR_TEXTO_FRACO, colunas - 1);
        }
    }
}

/* Posição dos botões Sim/Não da confirmação (colunas, no rodapé). */
static void botoes_confirmacao(int colunas, int *sim_col, int *nao_col)
{
    *nao_col = colunas - 10;
    *sim_col = colunas - 22;
}

static void desenhar_rodape(Arquivos *a, Janela *j, int linha, int colunas)
{
    if (a->confirmando) {
        bloco(j, 0, linha, colunas, 1, COR_PERIGO);

        char texto_confirmar[512];
        snprintf(texto_confirmar, sizeof texto_confirmar,
                 "Excluir %s?", a->excluir_nome);
        texto(j, 1, linha, texto_confirmar, COR_TEXTO, colunas - 24);

        int sim_col, nao_col;
        botoes_confirmacao(colunas, &sim_col, &nao_col);

        bloco(j, sim_col, linha, 8, 1, COR_BARRA);
        texto(j, sim_col + 2, linha, "Sim", COR_TEXTO, sim_col + 8);
        bloco(j, nao_col, linha, 8, 1, COR_BARRA);
        texto(j, nao_col + 2, linha, "Não", COR_TEXTO, nao_col + 8);
    } else if (a->mensagem[0] != '\0') {
        bloco(j, 0, linha, colunas, 1, COR_DESTAQUE);
        texto(j, 1, linha, a->mensagem, COR_TEXTO, colunas - 1);
    }
}

static void desenhar_conteudo(Janela *j)
{
    Arquivos *a = j->dados;
    int colunas = janela_texto_colunas(j);
    int linhas = janela_texto_linhas(j);

    bloco(j, 0, 0, colunas, linhas, COR_FUNDO);

    if (colunas < 48 || linhas < 16) {
        texto(j, 1, 1, "Janela pequena - aumente para ver o gerenciador.",
              COR_TEXTO, colunas - 1);
        return;
    }

    int base = corpo_base(j);

    desenhar_areas(a, j, CORPO_TOPO, base, largura_sidebar(j));
    desenhar_lista(a, j, CORPO_TOPO, base, coluna_lista(j));
    desenhar_detalhes(a, j, base, colunas);
    desenhar_rodape(a, j, linhas - 1, colunas);
}

/* -------------------------------------------------------------------------
 * Teclado e mouse
 * ------------------------------------------------------------------------- */

static void mover_selecao(Arquivos *a, int passos)
{
    a->selecionado += passos;
    if (a->selecionado < 0)
        a->selecionado = 0;
    if (a->selecionado >= a->total)
        a->selecionado = a->total > 0 ? a->total - 1 : 0;
    ajustar_topo(a);
    a->mensagem[0] = '\0';
    a->alterou = 1;
}

void arquivos_tecla(Arquivos *a, int tecla)
{
    if (a->confirmando) {
        if (tecla == ARQ_TECLA_ESCAPE) {
            a->confirmando = 0;
            mensagem(a, "Exclusão cancelada.");
        }
        return;
    }

    switch (tecla) {
    case ARQ_TECLA_CIMA:
        mover_selecao(a, -1);
        break;
    case ARQ_TECLA_BAIXO:
        mover_selecao(a, 1);
        break;
    case ARQ_TECLA_PAGEUP:
        mover_selecao(a, -linhas_lista(&a->janela));
        break;
    case ARQ_TECLA_PAGEDOWN:
        mover_selecao(a, linhas_lista(&a->janela));
        break;
    case ARQ_TECLA_HOME:
        a->selecionado = 0;
        ajustar_topo(a);
        a->alterou = 1;
        break;
    case ARQ_TECLA_END:
        a->selecionado = a->total > 0 ? a->total - 1 : 0;
        ajustar_topo(a);
        a->alterou = 1;
        break;
    case ARQ_TECLA_ENTER:
        entrar_selecionado(a);
        break;
    case ARQ_TECLA_BACKSPACE:
    case ARQ_TECLA_ESQUERDA:
        subir_diretorio(a);
        break;
    case ARQ_TECLA_TAB:
        trocar_area(a, (a->area + 1) % TOTAL_AREAS);
        break;
    default:
        break;
    }
}

void arquivos_caractere(Arquivos *a, char c)
{
    /* A exclusão é só pelos botões da tela (Excluir e Sim/Não). */
    if (a->confirmando)
        return;

    switch (c) {
    case 'q':
    case 'Q':
        a->fechar_pedido = 1;
        a->alterou = 1;
        break;
    case 'r':
    case 'R':
        listar(a);
        break;
    case '1':
        trocar_area(a, AREA_SISTEMA);
        break;
    case '2':
        trocar_area(a, AREA_USUARIO);
        break;
    case '3':
        trocar_area(a, AREA_ATUALIZACOES);
        break;
    default:
        break;
    }
}

int arquivos_rolar(Arquivos *a, int dentes)
{
    if (dentes == 0)
        return 0;

    mover_selecao(a, dentes * 3);
    return 1;
}

/* Clique na área de conteúdo da janela (o sergra já cuidou de foco,
 * título, alça e X). */
static void mouse_conteudo(Janela *j, int x, int y, int botoes)
{
    (void)botoes;
    Arquivos *a = j->dados;
    int coluna = (x - janela_texto_x(j)) / FONTE_LARGURA;
    int linha = (y - janela_texto_y(j)) / FONTE_ALTURA;

    if (a->confirmando) {
        int sim_col, nao_col;
        int rodape = janela_texto_linhas(j) - 1;

        botoes_confirmacao(janela_texto_colunas(j), &sim_col, &nao_col);

        if (linha == rodape) {
            if (coluna >= sim_col && coluna < sim_col + 8)
                excluir_confirmado(a);
            else if (coluna >= nao_col && coluna < nao_col + 8) {
                a->confirmando = 0;
                mensagem(a, "Exclusão cancelada.");
            }
        }
        return;
    }

    int base = corpo_base(j);
    int sidebar = largura_sidebar(j);

    /* Barra lateral: cada área ocupa uma linha a partir de 1, 3 e 5. */
    for (int i = 0; i < TOTAL_AREAS; i++) {
        int inicio = CORPO_TOPO + SIDEBAR_AREAS + i * 2;
        if (coluna < sidebar && linha == inicio) {
            trocar_area(a, i);
            return;
        }
    }

    /* Flechas de navegação. */
    if (coluna < sidebar) {
        if (linha == SIDEBAR_VOLTAR) {
            voltar_navegacao(a);
            return;
        }
        if (linha == SIDEBAR_AVANCAR) {
            avancar_navegacao(a);
            return;
        }
    }

    /* Lista de arquivos. */
    int coluna_arquivos = coluna_lista(j);
    if (coluna >= coluna_arquivos && linha >= CORPO_TOPO && linha < base) {
        int indice = a->topo + (linha - CORPO_TOPO) / ALTURA_ITEM;
        if (indice < a->total) {
            if (indice == a->selecionado)
                entrar_selecionado(a);
            else {
                a->selecionado = indice;
                a->mensagem[0] = '\0';
                a->alterou = 1;
            }
        }
        return;
    }

    /* Botão Excluir dos detalhes. */
    if (a->area == AREA_ATUALIZACOES && linha == base + 4 &&
        coluna >= 1 && coluna <= 10) {
        pedir_exclusao(a);
    }
}

/* -------------------------------------------------------------------------
 * Interface pública
 * ------------------------------------------------------------------------- */

static void janela_fechar(Janela *j)
{
    Arquivos *a = j->dados;
    a->fechar_pedido = 1;
    a->alterou = 1;
}

Arquivos *arquivos_criar(void)
{
    Arquivos *a = calloc(1, sizeof *a);

    if (a == NULL)
        return NULL;

    garantir_diretorios();

    janela_iniciar(&a->janela, "Arquivos", 800, 520, desenhar_conteudo,
                   janela_fechar, a);
    a->janela.mouse_conteudo = mouse_conteudo;

    a->area = AREA_USUARIO;
    snprintf(a->caminho, sizeof a->caminho, "%s", area_raiz(a->area));
    listar(a);
    a->alterou = 0;

    return a;
}

void arquivos_destruir(Arquivos *a)
{
    free(a);
}

Janela *arquivos_janela(Arquivos *a)
{
    return &a->janela;
}

int arquivos_alterou(Arquivos *a)
{
    int alterou = a->alterou;
    a->alterou = 0;
    return alterou;
}

int arquivos_deve_fechar(Arquivos *a)
{
    return a->fechar_pedido;
}

void arquivos_redimensionar(Arquivos *a)
{
    ajustar_topo(a);
    a->alterou = 1;
}
