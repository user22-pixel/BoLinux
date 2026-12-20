/* ultrafs - ferramenta multifunção do UltraFS.
 *
 * Uso: ultrafs <comando> [argumentos]
 *
 * Comandos:
 *   info    alvo                                  mostra os dados do volume
 *   ls      [-l] [-R] alvo [caminho]               lista um diretório
 *   cat     alvo caminho                          mostra o conteúdo
 *   stat    alvo caminho                          mostra o inode
 *   tree    alvo [caminho] [profundidade]          árvore de diretórios
 *   mkdir   [-p] alvo caminho                     cria diretório
 *   rm      [-r] alvo caminho                     remove arquivo/diretório
 *   chmod   alvo caminho modo_octal               permissões
 *   gravar  alvo arquivo_host destino             copia do host para a imagem
 *   extrair alvo caminho arquivo_host             copia da imagem para o host
 *   popular alvo diretório_host destino           copia árvore inteira
 *
 * Qualquer comando aceita "--deslocamento BYTES" antes do comando para
 * acessar o UltraFS que começa no meio de uma imagem (ex.: BoLinux.img).
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "comum.h"

static ultrafs_volume g_volume;
static ufs_host_arquivo g_arquivo;
static uint64_t g_deslocamento;

static int abrir(const char *alvo, int escrita)
{
    ultrafs_host host;
    int resultado = ufs_host_arquivo_abrir(&g_arquivo, &host, alvo, escrita, 0);

    if (resultado != UFS_OK)
        return resultado;

    g_arquivo.deslocamento = g_deslocamento;

    memset(&g_volume, 0, sizeof g_volume);
    return ufs_volume_abrir(&g_volume, &host, 0);
}

static void fechar(void)
{
    ufs_volume_fechar(&g_volume);
    ufs_host_arquivo_fechar(&g_arquivo);
}

/* -------------------------------------------------------------------------
 * listagem
 * ------------------------------------------------------------------------- */
typedef struct {
    int detalhado;
    int recursivo;
    const char *prefixo;
} ufs_contexto_ls;

static int ufs_ls_entrada(void *contexto, const char *nome, uint64_t ino,
                          uint8_t tipo);

static void ufs_ls_diretorio(const char *caminho, ufs_contexto_ls *opcoes)
{
    uint64_t ino;
    int resultado = ufs_caminho_resolver(&g_volume, caminho, &ino);

    if (resultado != UFS_OK) {
        ufs_falha("ultrafs ls", caminho, resultado);
        return;
    }

    printf("%s:\n", caminho);
    resultado = ufs_diretorio_iterar(&g_volume, ino, ufs_ls_entrada, opcoes);
    if (resultado != UFS_OK)
        ufs_falha("ultrafs ls", caminho, resultado);
}

static int ufs_ls_entrada(void *contexto, const char *nome, uint64_t ino,
                          uint8_t tipo)
{
    ufs_contexto_ls *opcoes = contexto;
    ultrafs_inode inode;

    (void)tipo;

    if (opcoes->detalhado) {
        if (ufs_inode_ler(&g_volume, ino, &inode) == UFS_OK) {
            char modo[11];
            printf("%s %3u %3u %3u %10llu %6llu %s\n",
                   ufs_modo_texto(ufs_le32(inode.modo), modo),
                   (unsigned)ufs_le32(inode.uid),
                   (unsigned)ufs_le32(inode.gid),
                   (unsigned)ufs_le32(inode.ligacoes),
                   (unsigned long long)ufs_le64(inode.tamanho),
                   (unsigned long long)ino, nome);
        } else {
            printf("? inode %llu %s\n", (unsigned long long)ino, nome);
        }
    } else {
        printf("  %s%s", nome, tipo == ULTRAFS_TIPO_DIRETORIO ? "/" : "");
        printf("\n");
    }

    if (opcoes->recursivo && tipo == ULTRAFS_TIPO_DIRETORIO &&
        strcmp(nome, ".") != 0 && strcmp(nome, "..") != 0) {
        char *filho = malloc(strlen(opcoes->prefixo) + strlen(nome) + 2);
        if (filho) {
            sprintf(filho, "%s%s%s", opcoes->prefixo,
                    opcoes->prefixo[0] && opcoes->prefixo[strlen(opcoes->prefixo) - 1] == '/' ? "" : "/",
                    nome);
            ufs_ls_diretorio(filho, opcoes);
            free(filho);
        }
    }

    return UFS_OK;
}

/* -------------------------------------------------------------------------
 * árvore
 * ------------------------------------------------------------------------- */
typedef struct {
    int profundidade_max;
    char prefixo[512];
} ufs_contexto_arvore;

static int ufs_arvore_entrada(void *contexto, const char *nome, uint64_t ino,
                              uint8_t tipo);

static void ufs_arvore(const char *caminho, ufs_contexto_arvore *opcoes,
                       int profundidade)
{
    uint64_t ino;
    ultrafs_inode inode;
    int resultado = ufs_caminho_resolver(&g_volume, caminho, &ino);

    if (resultado != UFS_OK) {
        ufs_falha("ultrafs tree", caminho, resultado);
        return;
    }
    if (ufs_inode_ler(&g_volume, ino, &inode) != UFS_OK)
        return;

    if (!(ufs_le32(inode.modo) & UFS_S_IFDIR)) {
        printf("%s\n", caminho);
        return;
    }

    printf("%s/\n", caminho);
    if (profundidade < opcoes->profundidade_max)
        ufs_diretorio_iterar(&g_volume, ino, ufs_arvore_entrada, opcoes);
}

static int ufs_arvore_entrada(void *contexto, const char *nome, uint64_t ino,
                              uint8_t tipo)
{
    ufs_contexto_arvore *opcoes = contexto;
    char *filho;
    int profundidade = 0;
    const char *p;

    if (strcmp(nome, ".") == 0 || strcmp(nome, "..") == 0)
        return UFS_OK;

    for (p = opcoes->prefixo; *p; p++)
        if (*p == '/')
            profundidade++;

    printf("%*s%s%s\n", (profundidade + 1) * 2, "", nome,
           tipo == ULTRAFS_TIPO_DIRETORIO ? "/" : "");

    if (tipo != ULTRAFS_TIPO_DIRETORIO ||
        profundidade + 1 >= opcoes->profundidade_max)
        return UFS_OK;

    filho = malloc(strlen(opcoes->prefixo) + strlen(nome) + 2);
    if (filho == NULL)
        return UFS_ERRO_NOMEM;
    sprintf(filho, "%s/%s", opcoes->prefixo, nome);
    {
        char anterior[512];
        memcpy(anterior, opcoes->prefixo, sizeof anterior);
        snprintf(opcoes->prefixo, sizeof opcoes->prefixo, "%s", filho);
        ufs_arvore(filho, opcoes, profundidade + 1);
        memcpy(opcoes->prefixo, anterior, sizeof anterior);
    }
    free(filho);
    (void)ino;
    return UFS_OK;
}

/* -------------------------------------------------------------------------
 * mkdir -p
 * ------------------------------------------------------------------------- */
static int ufs_mkdir_p(const char *caminho)
{
    char copia[1024];
    char *p;
    size_t tamanho = strlen(caminho);
    int resultado = UFS_OK;

    if (tamanho >= sizeof copia)
        return UFS_ERRO_INVALIDO;
    memcpy(copia, caminho, tamanho + 1);

    for (p = copia + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (copia[0] != '\0' && strcmp(copia, "/") != 0) {
                resultado = ufs_mkdir(&g_volume, copia, 0755);
                if (resultado != UFS_OK && resultado != UFS_ERRO_EXISTE)
                    return resultado;
            }
            *p = '/';
        }
    }

    if (copia[0] == '\0' || strcmp(copia, "/") == 0)
        return UFS_OK;

    resultado = ufs_mkdir(&g_volume, copia, 0755);
    if (resultado == UFS_ERRO_EXISTE)
        return UFS_OK;
    return resultado;
}

/* -------------------------------------------------------------------------
 * rm -r
 * ------------------------------------------------------------------------- */
typedef struct {
    char **nomes;
    uint8_t *tipos;
    size_t total;
    size_t capacidade;
} ufs_lista_nomes;

static int ufs_coletar_entrada(void *contexto, const char *nome, uint64_t ino,
                               uint8_t tipo)
{
    ufs_lista_nomes *lista = contexto;

    if (strcmp(nome, ".") == 0 || strcmp(nome, "..") == 0)
        return UFS_OK;

    if (lista->total == lista->capacidade) {
        size_t nova = lista->capacidade ? lista->capacidade * 2 : 16;
        char **nomes = realloc(lista->nomes, nova * sizeof *nomes);
        uint8_t *tipos = realloc(lista->tipos, nova * sizeof *tipos);
        if (nomes == NULL || tipos == NULL)
            return UFS_ERRO_NOMEM;
        lista->nomes = nomes;
        lista->tipos = tipos;
        lista->capacidade = nova;
    }

    lista->nomes[lista->total] = strdup(nome);
    lista->tipos[lista->total] = tipo;
    lista->total++;
    (void)ino;
    return UFS_OK;
}

static void ufs_lista_liberar(ufs_lista_nomes *lista)
{
    size_t i;

    for (i = 0; i < lista->total; i++)
        free(lista->nomes[i]);
    free(lista->nomes);
    free(lista->tipos);
    memset(lista, 0, sizeof *lista);
}

static int ufs_remover_recursivo(const char *caminho, int recursivo)
{
    uint64_t ino;
    ultrafs_inode inode;
    int resultado = ufs_caminho_resolver(&g_volume, caminho, &ino);

    if (resultado != UFS_OK)
        return resultado;
    resultado = ufs_inode_ler(&g_volume, ino, &inode);
    if (resultado != UFS_OK)
        return resultado;

    if ((ufs_le32(inode.modo) & UFS_S_IFMT) == UFS_S_IFDIR) {
        ufs_lista_nomes lista;
        size_t i;
        int vazio = 0;

        resultado = ufs_diretorio_vazio(&g_volume, ino, &vazio);
        if (resultado != UFS_OK)
            return resultado;

        if (!vazio) {
            if (!recursivo)
                return UFS_ERRO_NAO_VAZIO;
            memset(&lista, 0, sizeof lista);
            resultado = ufs_diretorio_iterar(&g_volume, ino,
                                              ufs_coletar_entrada, &lista);
            for (i = 0; resultado == UFS_OK && i < lista.total; i++) {
                char *filho = malloc(strlen(caminho) + strlen(lista.nomes[i]) + 2);
                if (filho == NULL) {
                    resultado = UFS_ERRO_NOMEM;
                    break;
                }
                sprintf(filho, "%s/%s", caminho, lista.nomes[i]);
                resultado = ufs_remover_recursivo(filho, 1);
                free(filho);
            }
            ufs_lista_liberar(&lista);
            if (resultado != UFS_OK)
                return resultado;
        }

        return ufs_remover_dir(&g_volume, caminho);
    }

    return ufs_remover(&g_volume, caminho);
}

/* -------------------------------------------------------------------------
 * gravar / extrair / popular
 * ------------------------------------------------------------------------- */
static int ufs_gravar_arquivo(const char *caminho_host, const char *destino,
                              uint32_t modo)
{
    uint64_t ino;
    int fd;
    int resultado;
    uint64_t posicao = 0;
    unsigned char buffer[64 * 1024];

    fd = open(caminho_host, O_RDONLY);
    if (fd < 0)
        return UFS_ERRO_IO;

    resultado = ufs_criar(&g_volume, destino, modo & 07777u, &ino);
    if (resultado != UFS_OK && resultado != UFS_ERRO_EXISTE) {
        close(fd);
        return resultado;
    }
    if (resultado == UFS_ERRO_EXISTE)
        resultado = ufs_caminho_resolver(&g_volume, destino, &ino);
    if (resultado != UFS_OK) {
        close(fd);
        return resultado;
    }

    for (;;) {
        ssize_t lidos = read(fd, buffer, sizeof buffer);
        size_t escritos = 0;

        if (lidos < 0) {
            if (errno == EINTR)
                continue;
            resultado = UFS_ERRO_IO;
            break;
        }
        if (lidos == 0)
            break;

        resultado = ufs_arquivo_escrever(&g_volume, ino, posicao, buffer,
                                         (size_t)lidos, &escritos);
        if (resultado != UFS_OK || escritos != (size_t)lidos)
            break;
        posicao += (uint64_t)lidos;
    }

    close(fd);
    return resultado;
}

static int ufs_extrair_arquivo(const char *caminho_img, const char *caminho_host)
{
    uint64_t ino;
    int fd;
    int resultado = ufs_caminho_resolver(&g_volume, caminho_img, &ino);
    uint64_t posicao = 0;
    unsigned char buffer[64 * 1024];

    if (resultado != UFS_OK)
        return resultado;

    fd = open(caminho_host, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return UFS_ERRO_IO;

    for (;;) {
        size_t lidos = 0;
        size_t feito = 0;

        resultado = ufs_arquivo_ler(&g_volume, ino, posicao, buffer,
                                    sizeof buffer, &lidos);
        if (resultado != UFS_OK)
            break;
        if (lidos == 0)
            break;

        while (feito < lidos) {
            ssize_t escritos = write(fd, buffer + feito, lidos - feito);
            if (escritos < 0) {
                if (errno == EINTR)
                    continue;
                resultado = UFS_ERRO_IO;
                break;
            }
            feito += (size_t)escritos;
        }
        if (resultado != UFS_OK)
            break;
        posicao += lidos;
    }

    close(fd);
    return resultado;
}

static int ufs_popular(const char *origem_host, const char *destino_img)
{
    struct stat info;
    int resultado;

    if (lstat(origem_host, &info) != 0)
        return UFS_ERRO_IO;

    if (S_ISDIR(info.st_mode)) {
        DIR *dir;
        struct dirent *entrada;

        resultado = ufs_mkdir_p(destino_img);
        if (resultado != UFS_OK)
            return resultado;
        ufs_chmod(&g_volume, destino_img, (uint32_t)(info.st_mode & 07777));

        dir = opendir(origem_host);
        if (dir == NULL)
            return UFS_ERRO_IO;
        while ((entrada = readdir(dir)) != NULL) {
            char *filho_host;
            char *filho_img;

            if (strcmp(entrada->d_name, ".") == 0 ||
                strcmp(entrada->d_name, "..") == 0)
                continue;

            if (asprintf(&filho_host, "%s/%s", origem_host, entrada->d_name) < 0)
                continue;
            if (asprintf(&filho_img, "%s/%s", destino_img, entrada->d_name) < 0) {
                free(filho_host);
                continue;
            }
            resultado = ufs_popular(filho_host, filho_img);
            free(filho_host);
            free(filho_img);
            if (resultado != UFS_OK) {
                closedir(dir);
                return resultado;
            }
        }
        closedir(dir);
        return UFS_OK;
    }

    if (S_ISLNK(info.st_mode)) {
        char alvo[4096];
        ssize_t tamanho = readlink(origem_host, alvo, sizeof alvo - 1);
        if (tamanho < 0)
            return UFS_ERRO_IO;
        alvo[tamanho] = '\0';
        return ufs_symlink(&g_volume, destino_img, alvo, NULL);
    }

    if (S_ISREG(info.st_mode)) {
        resultado = ufs_gravar_arquivo(origem_host, destino_img,
                                       (uint32_t)(info.st_mode & 07777));
        if (resultado != UFS_OK)
            return resultado;
        return ufs_chmod(&g_volume, destino_img, (uint32_t)(info.st_mode & 07777));
    }

    /* Outros tipos (fifo, dispositivo): cria arquivo vazio representando. */
    {
        uint64_t ino;
        return ufs_criar(&g_volume, destino_img, 0644, &ino);
    }
}

/* -------------------------------------------------------------------------
 * Comandos
 * ------------------------------------------------------------------------- */
static int comando_info(const char *alvo)
{
    int resultado = abrir(alvo, 0);

    if (resultado != UFS_OK) {
        ufs_falha("ultrafs info", alvo, resultado);
        return 1;
    }

    printf("UltraFS volume: %s\n", alvo);
    printf("  formato:          %u\n", ufs_le32(g_volume.sb.formato));
    printf("  rótulo:           %.64s\n", g_volume.sb.rotulo);
    printf("  blocos:           %llu (%llu KiB)\n",
           (unsigned long long)ufs_le64(g_volume.sb.blocos_total),
           (unsigned long long)(ufs_le64(g_volume.sb.blocos_total) * ULTRAFS_BLOCO / 1024));
    printf("  blocos livres:    %llu\n", (unsigned long long)ufs_le64(g_volume.sb.blocos_livres));
    printf("  journal:          %llu blocos no bloco %llu\n",
           (unsigned long long)ufs_le64(g_volume.sb.blocos_journal),
           (unsigned long long)ufs_le64(g_volume.sb.bloco_journal));
    printf("  tabela de inodes: %llu blocos no bloco %llu (%llu inodes)\n",
           (unsigned long long)ufs_le64(g_volume.sb.blocos_tabela_inodes),
           (unsigned long long)ufs_le64(g_volume.sb.bloco_tabela_inodes),
           (unsigned long long)ufs_le64(g_volume.sb.total_inodes));
    printf("  bitmap:           %llu blocos no bloco %llu\n",
           (unsigned long long)ufs_le64(g_volume.sb.blocos_bitmap),
           (unsigned long long)ufs_le64(g_volume.sb.bloco_bitmap));
    printf("  dados:            a partir do bloco %llu\n",
           (unsigned long long)ufs_le64(g_volume.sb.bloco_dados));
    printf("  transação:        %llu\n", (unsigned long long)ufs_le64(g_volume.sb.seq_journal));

    fechar();
    return 0;
}

static int comando_ls(int argc, char **argv)
{
    ufs_contexto_ls opcoes;
    const char *alvo;
    const char *caminho;
    int i;
    int resultado;

    memset(&opcoes, 0, sizeof opcoes);
    for (i = 1; i < argc && argv[i][0] == '-'; i++) {
        if (strcmp(argv[i], "-l") == 0)
            opcoes.detalhado = 1;
        else if (strcmp(argv[i], "-R") == 0)
            opcoes.recursivo = 1;
    }
    if (i >= argc)
        return 2;
    alvo = argv[i++];
    caminho = i < argc ? argv[i] : "/";
    opcoes.prefixo = caminho;

    resultado = abrir(alvo, 0);
    if (resultado != UFS_OK) {
        ufs_falha("ultrafs ls", alvo, resultado);
        return 1;
    }

    ufs_ls_diretorio(caminho, &opcoes);
    fechar();
    return 0;
}

static int comando_cat(const char *alvo, const char *caminho)
{
    uint64_t ino;
    uint64_t posicao = 0;
    int resultado = abrir(alvo, 0);

    if (resultado != UFS_OK) {
        ufs_falha("ultrafs cat", alvo, resultado);
        return 1;
    }

    resultado = ufs_caminho_resolver(&g_volume, caminho, &ino);
    while (resultado == UFS_OK) {
        unsigned char buffer[64 * 1024];
        size_t lidos = 0;

        resultado = ufs_arquivo_ler(&g_volume, ino, posicao, buffer,
                                    sizeof buffer, &lidos);
        if (resultado != UFS_OK || lidos == 0)
            break;
        fwrite(buffer, 1, lidos, stdout);
        posicao += lidos;
    }

    if (resultado != UFS_OK)
        ufs_falha("ultrafs cat", caminho, resultado);

    fechar();
    return resultado == UFS_OK ? 0 : 1;
}

static int comando_stat(const char *alvo, const char *caminho)
{
    uint64_t ino;
    ultrafs_inode inode;
    char modo[11];
    int resultado = abrir(alvo, 0);

    if (resultado != UFS_OK) {
        ufs_falha("ultrafs stat", alvo, resultado);
        return 1;
    }

    resultado = ufs_caminho_resolver(&g_volume, caminho, &ino);
    if (resultado == UFS_OK)
        resultado = ufs_inode_ler(&g_volume, ino, &inode);

    if (resultado != UFS_OK) {
        ufs_falha("ultrafs stat", caminho, resultado);
        fechar();
        return 1;
    }

    printf("caminho:  %s\n", caminho);
    printf("inode:    %llu\n", (unsigned long long)ino);
    printf("modo:     %s (%04o)\n", ufs_modo_texto(ufs_le32(inode.modo), modo),
           ufs_le32(inode.modo) & 07777u);
    printf("uid/gid:  %u/%u\n", (unsigned)ufs_le32(inode.uid),
           (unsigned)ufs_le32(inode.gid));
    printf("ligações: %u\n", (unsigned)ufs_le32(inode.ligacoes));
    printf("tamanho:  %llu\n", (unsigned long long)ufs_le64(inode.tamanho));
    printf("blocos:   %llu\n", (unsigned long long)ufs_le64(inode.blocos_usados));
    printf("extensões:%u (+%u em índices)\n", (unsigned)ufs_le32(inode.n_extents),
           (unsigned)ufs_le32(inode.n_indices));
    printf("mtime:    %llu\n", (unsigned long long)ufs_le64(inode.mtime));

    fechar();
    return 0;
}

int main(int argc, char **argv)
{
    const char *comando;
    int resultado;
    int i = 1;

    /* --deslocamento BYTES: início do UltraFS dentro da unidade. */
    while (i + 1 < argc && strcmp(argv[i], "--deslocamento") == 0) {
        g_deslocamento = strtoull(argv[i + 1], NULL, 0);
        i += 2;
    }
    if (i > 1) {
        /* Elimina as opções consumidas: [prog, op, valor, comando...] vira
         * [prog, comando...]. */
        memmove(argv + 1, argv + i, (size_t)(argc - i) * sizeof *argv);
        argc -= i - 1;
    }

    if (argc < 2) {
        fprintf(stderr, "Uso: %s <comando> [argumentos] (veja o cabeçalho do fonte)\n",
                argv[0]);
        return 2;
    }

    comando = argv[1];

    if (strcmp(comando, "info") == 0 && argc == 3)
        return comando_info(argv[2]);

    if (strcmp(comando, "ls") == 0)
        return comando_ls(argc - 1, argv + 1);

    if (strcmp(comando, "cat") == 0 && argc == 4)
        return comando_cat(argv[2], argv[3]);

    if (strcmp(comando, "stat") == 0 && argc == 4)
        return comando_stat(argv[2], argv[3]);

    if (strcmp(comando, "tree") == 0 && argc >= 3) {
        ufs_contexto_arvore opcoes;

        memset(&opcoes, 0, sizeof opcoes);
        opcoes.profundidade_max = argc >= 5 ? atoi(argv[4]) : 64;
        snprintf(opcoes.prefixo, sizeof opcoes.prefixo, "%s",
                 argc >= 4 ? argv[3] : "/");

        resultado = abrir(argv[2], 0);
        if (resultado != UFS_OK) {
            ufs_falha("ultrafs tree", argv[2], resultado);
            return 1;
        }
        ufs_arvore(opcoes.prefixo, &opcoes, 0);
        fechar();
        return 0;
    }

    if (strcmp(comando, "mkdir") == 0 && argc >= 4) {
        int p = strcmp(argv[2], "-p") == 0;
        const char *alvo = p ? argv[3] : argv[2];
        const char *caminho = p ? argv[4] : argv[3];

        if (argc < (p ? 5 : 4))
            return 2;

        resultado = abrir(alvo, 1);
        if (resultado != UFS_OK) {
            ufs_falha("ultrafs mkdir", alvo, resultado);
            return 1;
        }
        resultado = p ? ufs_mkdir_p(caminho) : ufs_mkdir(&g_volume, caminho, 0755);
        if (resultado != UFS_OK)
            ufs_falha("ultrafs mkdir", caminho, resultado);
        fechar();
        return resultado == UFS_OK ? 0 : 1;
    }

    if (strcmp(comando, "rm") == 0 && argc >= 4) {
        int r = strcmp(argv[2], "-r") == 0;
        const char *alvo = r ? argv[3] : argv[2];
        const char *caminho = r ? argv[4] : argv[3];

        if (argc < (r ? 5 : 4))
            return 2;

        resultado = abrir(alvo, 1);
        if (resultado != UFS_OK) {
            ufs_falha("ultrafs rm", alvo, resultado);
            return 1;
        }
        resultado = ufs_remover_recursivo(caminho, r);
        if (resultado != UFS_OK)
            ufs_falha("ultrafs rm", caminho, resultado);
        fechar();
        return resultado == UFS_OK ? 0 : 1;
    }

    if (strcmp(comando, "chmod") == 0 && argc == 5) {
        unsigned modo = (unsigned)strtoul(argv[4], NULL, 8);

        resultado = abrir(argv[2], 1);
        if (resultado != UFS_OK) {
            ufs_falha("ultrafs chmod", argv[2], resultado);
            return 1;
        }
        resultado = ufs_chmod(&g_volume, argv[3], modo);
        if (resultado != UFS_OK)
            ufs_falha("ultrafs chmod", argv[3], resultado);
        fechar();
        return resultado == UFS_OK ? 0 : 1;
    }

    if (strcmp(comando, "gravar") == 0 && argc == 5) {
        struct stat info;
        resultado = abrir(argv[2], 1);
        if (resultado != UFS_OK) {
            ufs_falha("ultrafs gravar", argv[2], resultado);
            return 1;
        }
        if (stat(argv[3], &info) != 0)
            resultado = UFS_ERRO_IO;
        else
            resultado = ufs_gravar_arquivo(argv[3], argv[4],
                                           (uint32_t)(info.st_mode & 07777));
        if (resultado != UFS_OK)
            ufs_falha("ultrafs gravar", argv[3], resultado);
        fechar();
        return resultado == UFS_OK ? 0 : 1;
    }

    if (strcmp(comando, "extrair") == 0 && argc == 5) {
        resultado = abrir(argv[2], 0);
        if (resultado != UFS_OK) {
            ufs_falha("ultrafs extrair", argv[2], resultado);
            return 1;
        }
        resultado = ufs_extrair_arquivo(argv[3], argv[4]);
        if (resultado != UFS_OK)
            ufs_falha("ultrafs extrair", argv[3], resultado);
        fechar();
        return resultado == UFS_OK ? 0 : 1;
    }

    if (strcmp(comando, "popular") == 0 && argc == 5) {
        resultado = abrir(argv[2], 1);
        if (resultado != UFS_OK) {
            ufs_falha("ultrafs popular", argv[2], resultado);
            return 1;
        }
        resultado = ufs_popular(argv[3], argv[4]);
        if (resultado != UFS_OK)
            ufs_falha("ultrafs popular", argv[3], resultado);
        fechar();
        return resultado == UFS_OK ? 0 : 1;
    }

    fprintf(stderr, "%s: comando inválido ou argumentos faltando\n", argv[0]);
    return 2;
}
