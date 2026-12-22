/* BoLinux - comando "bop": repositórios de pacotes.
 *
 * Os pacotes existem só na internet: o comando lê o catálogo em
 * /configuracoes/catalogo.bop, baixa o índice assinado do repositório
 * (HTTPS), confere a assinatura Ed25519 com a chave pública e lista ou
 * instala os pacotes.
 *
 *   bop listar           lista todos os pacotes
 *   bop instalar <n>     baixa e instala o pacote de número n
 *
 * A numeração é a mesma em todos os comandos (ordem do índice).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "comandos.h"
#include "pacote.h"
#include "rede.h"

#define CATALOGO "/configuracoes/catalogo.bop"
#define CACHE "/cache"
/* Mensagens de erro carregam caminhos de até ~600 bytes (catálogo, cache,
 * chave pública); 1024 comporta todos sem truncar. */
#define TAMANHO_ERRO 1024

typedef struct {
    char nome[64];
    char url[512];
    char chave[512];
} Repositorio;

typedef struct {
    char repositorio[64];
    PacoteResumo pacote;
} Item;

typedef struct {
    Item *itens;               /* cresce conforme o índice (sem limite fixo) */
    int total;
    int capacidade;
    int sem_memoria;
    const char *repositorio;
} Coleta;

/* ------------------------------ Utilidades ------------------------------ */

static char *aparar(char *texto)
{
    while (*texto == ' ' || *texto == '\t' || *texto == '\r' || *texto == '\n')
        texto++;

    size_t tamanho = strlen(texto);
    while (tamanho > 0 && (texto[tamanho - 1] == ' ' || texto[tamanho - 1] == '\t' ||
                          texto[tamanho - 1] == '\r' || texto[tamanho - 1] == '\n'))
        texto[--tamanho] = '\0';

    return texto;
}

static char *ler_arquivo(const char *caminho, size_t *tamanho)
{
    FILE *arquivo = fopen(caminho, "rb");
    if (arquivo == NULL)
        return NULL;

    fseek(arquivo, 0, SEEK_END);
    long final = ftell(arquivo);
    rewind(arquivo);

    if (final < 0) {
        fclose(arquivo);
        return NULL;
    }

    char *conteudo = malloc((size_t)final + 1);
    if (conteudo == NULL) {
        fclose(arquivo);
        return NULL;
    }

    size_t lidos = fread(conteudo, 1, (size_t)final, arquivo);
    fclose(arquivo);

    if (lidos != (size_t)final) {
        free(conteudo);
        return NULL;
    }

    conteudo[lidos] = '\0';
    if (tamanho != NULL)
        *tamanho = lidos;
    return conteudo;
}

static int criar_diretorios(const char *caminho)
{
    char copia[1024];
    snprintf(copia, sizeof copia, "%s", caminho);

    for (char *p = copia + 1; *p != '\0'; p++) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(copia, 0755) != 0 && errno != EEXIST)
            return -1;
        *p = '/';
    }

    if (mkdir(copia, 0755) != 0 && errno != EEXIST)
        return -1;

    return 0;
}

typedef struct {
    unsigned char *dados;
    size_t total;
    size_t capacidade;
} Memoria;

static size_t destino_memoria(void *contexto, const void *dados, size_t tamanho)
{
    Memoria *memoria = contexto;

    if (memoria->total + tamanho > memoria->capacidade) {
        size_t nova = memoria->capacidade > 0 ? memoria->capacidade : 256;
        while (nova < memoria->total + tamanho)
            nova *= 2;
        unsigned char *ampliado = realloc(memoria->dados, nova);
        if (ampliado == NULL)
            return 0;
        memoria->dados = ampliado;
        memoria->capacidade = nova;
    }

    memcpy(memoria->dados + memoria->total, dados, tamanho);
    memoria->total += tamanho;
    return tamanho;
}

/* Monta "<base>/<relativo>" (a base é sempre um diretório). */
static void juntar_url(const char *base, const char *relativo, char *saida, size_t tamanho)
{
    size_t comprimento = strlen(base);
    snprintf(saida, tamanho, "%s%s%s", base,
             comprimento > 0 && base[comprimento - 1] == '/' ? "" : "/",
             relativo);
}

/* -------------------------------- Catálogo ------------------------------ */

static int ler_catalogo(Repositorio *repo)
{
    FILE *arquivo = fopen(CATALOGO, "r");
    if (arquivo == NULL)
        return -1;

    memset(repo, 0, sizeof *repo);

    int dentro = 0;
    char linha[1024];

    while (fgets(linha, sizeof linha, arquivo) != NULL) {
        char *texto = aparar(linha);

        if (*texto == '\0' || *texto == '#')
            continue;

        if (*texto == '[') {
            dentro = strncmp(texto, "[repositorio]", 13) == 0;
            continue;
        }

        if (!dentro)
            continue;

        char *igual = strchr(texto, '=');
        if (igual == NULL)
            continue;

        *igual = '\0';
        char *chave = aparar(texto);
        char *valor = aparar(igual + 1);

        if (strcmp(chave, "nome") == 0)
            snprintf(repo->nome, sizeof repo->nome, "%s", valor);
        else if (strcmp(chave, "url") == 0)
            snprintf(repo->url, sizeof repo->url, "%s", valor);
        else if (strcmp(chave, "chave") == 0)
            snprintf(repo->chave, sizeof repo->chave, "%s", valor);
    }

    fclose(arquivo);

    return repo->url[0] != '\0' && repo->chave[0] != '\0' ? 0 : -1;
}

/* ------------------------------- Internet ------------------------------- */

/* Baixa o índice do repositório e valida a assinatura. Sem conexão, usa o
 * índice e a assinatura guardados no cache do disco. Devolve o caminho do
 * índice em cache. */
static int obter_indice(const Repositorio *repo, char *caminho_indice,
                        size_t tamanho, char *erro, size_t tamanho_erro)
{
    char diretorio[600];
    char caminho_assinatura[700];
    snprintf(diretorio, sizeof diretorio, "%s/%s", CACHE, repo->nome);

    if (criar_diretorios(diretorio) != 0) {
        snprintf(erro, tamanho_erro, "não foi possível criar %s", diretorio);
        return -1;
    }

    snprintf(caminho_indice, tamanho, "%s/indice.bop", diretorio);
    snprintf(caminho_assinatura, sizeof caminho_assinatura,
             "%s/indice.bop.assinatura", diretorio);

    char url[1024];
    juntar_url(repo->url, "indice.bop", url, sizeof url);

    /* Tenta o índice mais novo; se a rede falhar, aproveita o cache. */
    int do_cache = 0;
    if (rede_baixar_arquivo(url, caminho_indice, erro, tamanho_erro) != 0) {
        if (access(caminho_indice, R_OK) != 0 ||
            access(caminho_assinatura, R_OK) != 0)
            return -1;
        do_cache = 1;
        printf("bop: sem conexão com %s; usando o índice em cache.\n",
               repo->nome);
    }

    /* Assinatura: baixada (e guardada no cache) ou lida do próprio cache. */
    unsigned char *assinatura = NULL;
    size_t tamanho_assinatura = 0;

    if (do_cache) {
        assinatura = (unsigned char *)ler_arquivo(caminho_assinatura,
                                                  &tamanho_assinatura);
        if (assinatura == NULL) {
            snprintf(erro, tamanho_erro, "assinatura em cache ilegível em %s",
                     caminho_assinatura);
            return -1;
        }
    } else {
        char url_assinatura[1024];
        juntar_url(repo->url, "indice.bop.assinatura", url_assinatura,
                   sizeof url_assinatura);

        Memoria baixada = { 0 };
        char erro_rede[256] = "";
        int status = rede_http_obter(url_assinatura, destino_memoria, &baixada,
                                     erro_rede, sizeof erro_rede);

        if (status != 200 || baixada.total == 0) {
            snprintf(erro, tamanho_erro,
                     "assinatura não encontrada no repositório %s", repo->nome);
            free(baixada.dados);
            return -1;
        }

        FILE *arquivo = fopen(caminho_assinatura, "wb");
        if (arquivo != NULL) {
            fwrite(baixada.dados, 1, baixada.total, arquivo);
            fclose(arquivo);
        }

        assinatura = malloc(baixada.total);
        if (assinatura != NULL) {
            memcpy(assinatura, baixada.dados, baixada.total);
            tamanho_assinatura = baixada.total;
        }
        free(baixada.dados);
        if (assinatura == NULL) {
            snprintf(erro, tamanho_erro, "memória insuficiente");
            return -1;
        }
    }

    /* Chave pública e verificação. */
    size_t tamanho_indice = 0, tamanho_chave = 0;
    char *indice = ler_arquivo(caminho_indice, &tamanho_indice);
    char *chave = ler_arquivo(repo->chave, &tamanho_chave);

    if (indice == NULL || chave == NULL) {
        snprintf(erro, tamanho_erro, "não foi possível ler o índice ou a chave %s",
                 repo->chave);
        free(indice);
        free(chave);
        free(assinatura);
        return -1;
    }

    int valida = pacote_verificar_assinatura(indice, tamanho_indice,
                                             assinatura, tamanho_assinatura,
                                             chave);

    free(indice);
    free(chave);
    free(assinatura);

    if (valida != 0) {
        remove(caminho_indice);
        remove(caminho_assinatura);
        snprintf(erro, tamanho_erro,
                 "assinatura inválida para o índice de %s", repo->nome);
        return -1;
    }

    return 0;
}

/* ------------------------------- Listagem ------------------------------- */

/* Largura do terminal em colunas (80 quando não dá para saber). */
static size_t largura_terminal(void)
{
    struct winsize tamanho;

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &tamanho) == 0 && tamanho.ws_col > 0)
        return tamanho.ws_col;

    return 80;
}

/* Imprime a descrição cortada para caber em "disponivel" colunas, sem
 * partir um caractere UTF-8 no meio (o console do BoLinux é UTF-8). */
static void imprimir_descricao(const char *texto, size_t disponivel)
{
    size_t tamanho = strlen(texto);

    if (tamanho <= disponivel) {
        printf("%s\n", texto);
        return;
    }

    if (disponivel == 0) {
        printf("\n");
        return;
    }

    size_t corte = disponivel - 1; /* reserva a coluna da reticência */
    while (corte > 0 && ((unsigned char)texto[corte] & 0xC0) == 0x80)
        corte--;

    printf("%.*s…\n", (int)corte, texto);
}

static void visitar(void *contexto, const PacoteResumo *pacote)
{
    Coleta *coleta = contexto;
    Item *item;

    if (coleta->total == coleta->capacidade) {
        int nova = coleta->capacidade > 0 ? coleta->capacidade * 2 : 16;
        Item *itens = realloc(coleta->itens, (size_t)nova * sizeof *itens);
        if (itens == NULL) {
            coleta->sem_memoria = 1;
            return;
        }
        coleta->itens = itens;
        coleta->capacidade = nova;
    }

    item = &coleta->itens[coleta->total++];
    snprintf(item->repositorio, sizeof item->repositorio, "%s", coleta->repositorio);
    item->pacote = *pacote;
}

static int coletar(const char *caminho_indice, const char *repositorio, Coleta *coleta)
{
    memset(coleta, 0, sizeof *coleta);
    coleta->repositorio = repositorio;

    if (pacote_indice_visitar(caminho_indice, visitar, coleta) < 0)
        return -1;
    if (coleta->sem_memoria)
        return -1;
    return 0;
}

/* Libera a lista de pacotes coletados. */
static void descartar(Coleta *coleta)
{
    free(coleta->itens);
    coleta->itens = NULL;
    coleta->total = 0;
    coleta->capacidade = 0;
}

/* Compara números pontuados ("0.18.2026"): > 0 se a for maior que b. */
static int comparar_numeros(const char *a, const char *b)
{
    for (;;) {
        char *fim_a;
        char *fim_b;
        unsigned long na = strtoul(a, &fim_a, 10);
        unsigned long nb = strtoul(b, &fim_b, 10);

        if (na != nb)
            return na < nb ? -1 : 1;

        while (*fim_a != '\0' && (*fim_a < '0' || *fim_a > '9'))
            fim_a++;
        while (*fim_b != '\0' && (*fim_b < '0' || *fim_b > '9'))
            fim_b++;
        if (*fim_a == '\0' || *fim_b == '\0')
            return *fim_a == '\0' && *fim_b == '\0' ? 0 : (*fim_a == '\0' ? -1 : 1);
        a = fim_a;
        b = fim_b;
    }
}

/* Ordem da listagem (e dos números do "bop instalar"): o mais novo é o 1. */
static int comparar_itens(const void *a, const void *b)
{
    const Item *ia = a;
    const Item *ib = b;
    int nome = strcmp(ia->pacote.nome, ib->pacote.nome);

    if (nome != 0)
        return nome;

    int versao = comparar_numeros(ib->pacote.versao, ia->pacote.versao);
    if (versao != 0)
        return versao;

    return comparar_numeros(ib->pacote.build, ia->pacote.build);
}

static int carregar(Repositorio *repo, Coleta *coleta, char *erro, size_t tamanho_erro)
{
    if (ler_catalogo(repo) != 0) {
        snprintf(erro, tamanho_erro,
                 "catálogo de repositórios não encontrado em %s", CATALOGO);
        return -1;
    }

    char caminho[1024];
    if (obter_indice(repo, caminho, sizeof caminho, erro, tamanho_erro) != 0)
        return -1;

    if (coletar(caminho, repo->nome, coleta) != 0 || coleta->total == 0) {
        snprintf(erro, tamanho_erro, "nenhum pacote encontrado no índice");
        return -1;
    }

    /* Mesmo que o índice venha fora de ordem: o mais novo é sempre o 1. */
    qsort(coleta->itens, (size_t)coleta->total, sizeof(Item), comparar_itens);

    return 0;
}

/* -------------------------------- Comandos ------------------------------ */

static int listar(void)
{
    Repositorio repo;
    Coleta coleta;
    char erro[TAMANHO_ERRO] = "";

    printf("Consultando o repositório...\n\n");

    if (carregar(&repo, &coleta, erro, sizeof erro) != 0) {
        printf("bop: %s\n", erro);
        return 1;
    }

    printf("Pacotes disponíveis em %s:\n\n", repo.nome);

    size_t largura = largura_terminal();
    /* Deixa a última coluna livre: o console não quebra a linha sozinho. */
    if (largura > 1)
        largura--;

    for (int i = 0; i < coleta.total; i++) {
        const Item *item = &coleta.itens[i];

        /* Só o essencial na linha: número, nome, versão, build e descrição.
         * A build identifica o pacote gerado (ex.: 0.18.2026); arquitetura e
         * data aparecem na confirmação do "bop instalar". */
        char build[sizeof(item->pacote.build) + 8]; /* "build " + valor */
        if (item->pacote.build[0] != '\0')
            snprintf(build, sizeof build, "build %s", item->pacote.build);
        else
            snprintf(build, sizeof build, "build ?");

        char cabecalho[96];
        int escrito = snprintf(cabecalho, sizeof cabecalho,
                               "  %3d. %-16.16s %-8.8s %-16.16s ",
                               i + 1, item->pacote.nome, item->pacote.versao,
                               build);
        size_t ocupado = escrito > 0 ? (size_t)escrito : 0;

        printf("%s", cabecalho);
        imprimir_descricao(item->pacote.descricao,
                           largura > ocupado ? largura - ocupado : 0);
    }

    printf("\n%d pacote(s) encontrado(s).\n", coleta.total);
    descartar(&coleta);
    return 0;
}

static int confirmar(const char *pergunta)
{
    char resposta[32];

    printf("%s (s = sim, n = não): ", pergunta);
    fflush(stdout);

    if (fgets(resposta, sizeof resposta, stdin) == NULL)
        return 0;

    return resposta[0] == 's' || resposta[0] == 'S';
}

/* "2026-12-19T17:16:30Z" -> "19/12/2026 17:16" (padrão brasileiro). */
static void formatar_data(const char *iso, char *saida, size_t tamanho)
{
    int ano, mes, dia, hora = 0, minuto = 0;

    if (sscanf(iso, "%d-%d-%dT%d:%d", &ano, &mes, &dia, &hora, &minuto) >= 3)
        snprintf(saida, tamanho, "%02d/%02d/%d %02d:%02d",
                 dia, mes, ano, hora, minuto);
    else
        snprintf(saida, tamanho, "%s", iso);
}

static int instalar(int argc, char **argv)
{
    if (argc < 2) {
        printf("Uso: bop instalar <número>\n");
        printf("O número é o da listagem do \"bop listar\".\n");
        return 2;
    }

    int numero = atoi(argv[1]);

    Repositorio repo;
    Coleta coleta;
    char erro[TAMANHO_ERRO] = "";

    printf("Consultando o repositório...\n\n");

    if (carregar(&repo, &coleta, erro, sizeof erro) != 0) {
        printf("bop: %s\n", erro);
        return 1;
    }

    if (numero < 1 || numero > coleta.total) {
        printf("bop: número inválido: %d (use \"bop listar\": 1 a %d)\n",
               numero, coleta.total);
        descartar(&coleta);
        return 1;
    }

    const Item *item = &coleta.itens[numero - 1];

    char data[32];
    formatar_data(item->pacote.data, data, sizeof data);

    /* O nome mostrado é a build que vai ser instalada. */
    printf("Pacote:      %s\n", item->pacote.build[0] != '\0'
                                   ? item->pacote.build
                                   : item->pacote.nome);
    printf("Data:        %s\n\n", data);

    if (!confirmar("Confirma a instalação?")) {
        printf("Instalação cancelada.\n");
        descartar(&coleta);
        return 0;
    }

    /* Baixa o pacote do repositório. */
    char url[1024];
    juntar_url(repo.url, item->pacote.caminho, url, sizeof url);

    const char *nome_arquivo = strrchr(item->pacote.caminho, '/');
    nome_arquivo = nome_arquivo != NULL ? nome_arquivo + 1 : item->pacote.caminho;

    char diretorio[600], caminho[1024];
    snprintf(diretorio, sizeof diretorio, "%s/%s", CACHE, repo.nome);
    {
        int escrito = snprintf(caminho, sizeof caminho, "%s/%s", diretorio,
                               nome_arquivo);
        if (escrito < 0 || (size_t)escrito >= sizeof caminho) {
            printf("bop: caminho do pacote longo demais\n");
            descartar(&coleta);
            return 1;
        }
    }

    if (criar_diretorios(diretorio) != 0) {
        printf("bop: não foi possível criar %s\n", diretorio);
        return 1;
    }

    /* Já está no cache do disco com o hash certo? Usa sem baixar. */
    unsigned char hash[32];
    char hex[65];
    int pronto = 0;

    if (pacote_sha256_arquivo(caminho, hash) == 0) {
        pacote_sha256_hex(hash, hex);
        if (item->pacote.sha256[0] != '\0' &&
            strcmp(hex, item->pacote.sha256) == 0) {
            printf("Usando o pacote em cache: %s\n", caminho);
            pronto = 1;
        }
    }

    if (!pronto)
        printf("Baixando %s...\n", url);

    /* Baixa (retomando se preciso) e confere o hash contra o índice;
     * em hash errado, descarta e tenta de novo uma vez. */
    for (int tentativa = 0; tentativa < 2 && !pronto; tentativa++) {
        if (rede_baixar_arquivo(url, caminho, erro, sizeof erro) != 0) {
            printf("bop: %s\n", erro);
            descartar(&coleta);
            return 1;
        }

        if (pacote_sha256_arquivo(caminho, hash) != 0) {
            printf("bop: não foi possível ler %s\n", caminho);
            descartar(&coleta);
            return 1;
        }

        pacote_sha256_hex(hash, hex);
        if (item->pacote.sha256[0] == '\0' || strcmp(hex, item->pacote.sha256) == 0)
            pronto = 1;
        else
            remove(caminho);
    }

    if (!pronto) {
        printf("bop: o hash do pacote não confere com o índice\n");
        descartar(&coleta);
        return 1;
    }

    printf("Instalando %s %s...\n", item->pacote.nome, item->pacote.versao);

    {
        char erro_extracao[512] = "";
        if (pacote_extrair(caminho, "/", erro_extracao,
                           sizeof erro_extracao) != 0) {
            printf("bop: falha ao instalar o pacote: %s\n",
                   erro_extracao[0] != '\0' ? erro_extracao : "erro desconhecido");
            descartar(&coleta);
            return 1;
        }
    }

    printf("Pacote %s instalado.\n", item->pacote.nome);
    printf("As alterações só aparecem depois de reiniciar.\n\n");

    descartar(&coleta);

    if (confirmar("Deseja reiniciar agora?"))
        return cmd_reiniciar(0, NULL);

    return 0;
}

void bop_ajuda(const char *prefixo)
{
    printf("  %s%-18s %s\n", prefixo, "listar",       "Lista todos os pacotes.");
    printf("  %s%-18s %s\n", prefixo, "instalar <n>", "Baixa e instala o pacote de número n.");
}

int cmd_bop(int argc, char **argv)
{
    if (argc < 2)
        return comando_invalido("bop");

    if (strcmp(argv[1], "listar") == 0)
        return listar();

    if (strcmp(argv[1], "instalar") == 0)
        return instalar(argc - 1, argv + 1);

    char nome[256];
    snprintf(nome, sizeof nome, "bop %s", argv[1]);
    return comando_invalido(nome);
}
