/* BoLinux - disco: acesso aos discos e tabela de partições (libdisco.bib).
 *
 * Tudo é feito diretamente sobre os dispositivos de bloco em /dis
 * (devtmpfs): tamanho via ioctl, MBR lida/escrita no primeiro setor e
 * partições relidas pelo kernel com BLKRRPART.
 *
 * Biblioteca do sistema, instalada em /bib/libdisco.bib dentro do
 * BoLinux.img.
 *
 * Documentação: wiki/estrutura.md e wiki/arquitetura.md
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <linux/fs.h>

#include "disco.h"

/* Gerado pelo compilar.sh a partir do mbr.bin do SYSLINUX. */
#include "mbr_bin.h"

#define SETOR 512

const char *disco_nome_base(const char *caminho)
{
    const char *barra = strrchr(caminho, '/');
    return barra != NULL ? barra + 1 : caminho;
}

/* Nome de disco inteiro: sdX, vdX ou hdX (uma letra). */
static int nome_de_disco(const char *nome)
{
    if (nome == NULL || strlen(nome) != 3)
        return 0;
    if (nome[0] != 's' && nome[0] != 'v' && nome[0] != 'h')
        return 0;
    if (nome[1] != 'd')
        return 0;
    return nome[2] >= 'a' && nome[2] <= 'z';
}

static void ler_uint32(unsigned char *destino, unsigned int valor)
{
    destino[0] = (unsigned char)(valor & 0xFF);
    destino[1] = (unsigned char)((valor >> 8) & 0xFF);
    destino[2] = (unsigned char)((valor >> 16) & 0xFF);
    destino[3] = (unsigned char)((valor >> 24) & 0xFF);
}

static unsigned int para_uint32(const unsigned char *origem)
{
    return (unsigned int)origem[0] |
           ((unsigned int)origem[1] << 8) |
           ((unsigned int)origem[2] << 16) |
           ((unsigned int)origem[3] << 24);
}

/* Abre /info/self/mountinfo (com /proc como alternativa). */
static FILE *abrir_mountinfo(void)
{
    FILE *arquivo = fopen("/info/self/mountinfo", "r");
    if (arquivo == NULL)
        arquivo = fopen("/proc/self/mountinfo", "r");
    return arquivo;
}

/* Coleta os pares major:minor de todos os sistemas montados. */
static int montados_atuais(unsigned int *maiores, unsigned int *menores, int maximo)
{
    FILE *arquivo = abrir_mountinfo();
    if (arquivo == NULL)
        return 0;

    char linha[1024];
    int total = 0;

    while (total < maximo && fgets(linha, sizeof linha, arquivo) != NULL) {
        unsigned int maior, menor;
        if (sscanf(linha, "%*d %*d %u:%u", &maior, &menor) == 2) {
            maiores[total] = maior;
            menores[total] = menor;
            total++;
        }
    }

    fclose(arquivo);
    return total;
}

/* Procura em /dis o dispositivo de bloco com o par major:minor dado. */
static int dispositivo_em_dis(unsigned int maior, unsigned int menor,
                             char *caminho, size_t tamanho)
{
    DIR *diretorio = opendir("/dis");
    if (diretorio == NULL)
        return 0;

    char encontrado[32] = "";
    struct dirent *entrada;

    while ((entrada = readdir(diretorio)) != NULL) {
        char completo[64];
        struct stat info;

        snprintf(completo, sizeof completo, "/dis/%.20s", entrada->d_name);
        if (stat(completo, &info) != 0 || !S_ISBLK(info.st_mode))
            continue;
        if ((unsigned int)major(info.st_rdev) == maior &&
            (unsigned int)minor(info.st_rdev) == menor) {
            snprintf(encontrado, sizeof encontrado, "%.31s", entrada->d_name);
            break;
        }
    }
    closedir(diretorio);

    if (encontrado[0] == '\0')
        return 0;

    snprintf(caminho, tamanho, "/dis/%s", encontrado);
    return 1;
}

int disco_raiz(char *caminho, size_t tamanho)
{
    FILE *arquivo = abrir_mountinfo();
    if (arquivo == NULL)
        return 0;

    /* A raiz "/" é a montagem principal. No modo ao vivo a raiz é a
     * memória RAM (tmpfs) e a imagem do BoLinux.img fica montada em
     * /imagem: nesse caso o disco em uso é o da imagem. */
    static const char *pontos[] = { "/", "/imagem" };

    for (size_t ponto = 0; ponto < sizeof pontos / sizeof pontos[0]; ponto++) {
        unsigned int maior = 0, menor = 0;
        int achou = 0;

        rewind(arquivo);
        char linha[1024];

        while (fgets(linha, sizeof linha, arquivo) != NULL) {
            unsigned int m, n;
            char alvo[512];

            if (sscanf(linha, "%*d %*d %u:%u %*s %511s", &m, &n, alvo) == 3 &&
                strcmp(alvo, pontos[ponto]) == 0) {
                maior = m;
                menor = n;
                achou = 1;
                break;
            }
        }

        if (achou && dispositivo_em_dis(maior, menor, caminho, tamanho)) {
            fclose(arquivo);
            return 1;
        }
    }

    fclose(arquivo);
    return 0;
}

int disco_ativo(char *caminho, size_t tamanho)
{
    char raiz[64];
    if (!disco_raiz(raiz, sizeof raiz))
        return 0;

    /* Se a raiz está em uma partição (sda1), o disco é o pai (sda). */
    char base[32];
    snprintf(base, sizeof base, "%.31s", disco_nome_base(raiz));

    size_t comprimento = strlen(base);
    while (comprimento > 0 &&
           base[comprimento - 1] >= '0' && base[comprimento - 1] <= '9')
        comprimento--;
    base[comprimento] = '\0';

    snprintf(caminho, tamanho, "/dis/%s", base);
    return 1;
}

unsigned long long disco_tamanho(const char *caminho)
{
    int descritor = open(caminho, O_RDONLY);
    if (descritor < 0)
        return 0;

    unsigned long long bytes = 0;
    if (ioctl(descritor, BLKGETSIZE64, &bytes) != 0)
        bytes = 0;

    close(descritor);
    return bytes;
}

static int comparar_discos(const void *a, const void *b)
{
    return strcmp(((const Disco *)a)->nome, ((const Disco *)b)->nome);
}

int discos_listar(Disco *lista, int maximo)
{
    char ativo[64] = "";
    disco_ativo(ativo, sizeof ativo);

    DIR *diretorio = opendir("/dis");
    if (diretorio == NULL)
        return 0;

    int total = 0;
    struct dirent *entrada;

    while (total < maximo && (entrada = readdir(diretorio)) != NULL) {
        if (!nome_de_disco(entrada->d_name))
            continue;

        char completo[64];
        snprintf(completo, sizeof completo, "/dis/%s", entrada->d_name);

        if (ativo[0] != '\0' && strcmp(completo, ativo) == 0)
            continue;

        unsigned long long tamanho = disco_tamanho(completo);
        if (tamanho == 0)
            continue;

        snprintf(lista[total].nome, sizeof lista[total].nome, "%s", entrada->d_name);
        snprintf(lista[total].caminho, sizeof lista[total].caminho, "%s", completo);
        lista[total].tamanho = tamanho;
        total++;
    }
    closedir(diretorio);

    qsort(lista, (size_t)total, sizeof(Disco), comparar_discos);
    return total;
}

int disco_ler_particoes(const char *caminho, Particao *particoes, int maximo)
{
    unsigned char mbr[SETOR];
    int descritor = open(caminho, O_RDONLY);

    if (descritor < 0)
        return -1;

    ssize_t lidos = pread(descritor, mbr, sizeof mbr, 0);
    close(descritor);

    if (lidos != (ssize_t)sizeof mbr)
        return -1;
    if (mbr[510] != 0x55 || mbr[511] != 0xAA)
        return 0;

    int total = 0;
    for (int i = 0; i < 4 && total < maximo; i++) {
        const unsigned char *entrada = mbr + 446 + i * 16;
        unsigned int inicio = para_uint32(entrada + 8);
        unsigned int setores = para_uint32(entrada + 12);

        if (entrada[4] == 0 || setores == 0)
            continue;

        particoes[total].indice = i + 1;
        particoes[total].status = entrada[0];
        particoes[total].tipo = entrada[4];
        particoes[total].inicio = inicio;
        particoes[total].setores = setores;
        total++;
    }

    return total;
}

int disco_montado(const char *caminho)
{
    unsigned int maiores[128], menores[128];
    int total = montados_atuais(maiores, menores, 128);
    const char *base = disco_nome_base(caminho);

    for (int numero = 1; numero <= 15; numero++) {
        char particao[64];
        struct stat info;

        snprintf(particao, sizeof particao, "/dis/%s%d", base, numero);
        if (stat(particao, &info) != 0 || !S_ISBLK(info.st_mode))
            continue;

        for (int i = 0; i < total; i++) {
            if ((unsigned int)major(info.st_rdev) == maiores[i] &&
                (unsigned int)minor(info.st_rdev) == menores[i])
                return 1;
        }
    }

    struct stat info;
    if (stat(caminho, &info) == 0 && S_ISBLK(info.st_mode)) {
        for (int i = 0; i < total; i++) {
            if ((unsigned int)major(info.st_rdev) == maiores[i] &&
                (unsigned int)minor(info.st_rdev) == menores[i])
                return 1;
        }
    }

    return 0;
}

/* Preenche os campos CHS (cilindro/cabeça/setor) de uma entrada da MBR. */
static void preencher_chs(unsigned int lba, unsigned char *saida)
{
    unsigned int cilindro = lba / (255u * 63u);
    unsigned int cabeca = (lba / 63u) % 255u;
    unsigned int setor = (lba % 63u) + 1u;

    if (cilindro > 1023) {
        cilindro = 1023;
        cabeca = 254;
        setor = 63;
    }

    saida[0] = (unsigned char)cabeca;
    saida[1] = (unsigned char)(setor | ((cilindro >> 2) & 0xC0));
    saida[2] = (unsigned char)(cilindro & 0xFF);
}

int disco_gravar_mbr(const char *caminho, unsigned int inicio, unsigned int setores)
{
    unsigned char mbr[SETOR];

    memset(mbr, 0, sizeof mbr);

    /* Código de boot do SYSLINUX (440 bytes) + tabela de partições. */
    size_t codigo = mbr_bin_len < 440 ? mbr_bin_len : 440;
    memcpy(mbr, mbr_bin, codigo);

    unsigned char *entrada = mbr + 446;
    entrada[0] = 0x80; /* ativa */
    preencher_chs(inicio, entrada + 1);
    entrada[4] = 0x0E; /* FAT16 LBA */
    preencher_chs(inicio + setores - 1, entrada + 5);
    ler_uint32(entrada + 8, inicio);
    ler_uint32(entrada + 12, setores);

    mbr[510] = 0x55;
    mbr[511] = 0xAA;

    int descritor = open(caminho, O_WRONLY);
    if (descritor < 0)
        return -1;

    ssize_t escritos = pwrite(descritor, mbr, sizeof mbr, 0);
    int resultado = fsync(descritor);
    close(descritor);

    if (escritos != (ssize_t)sizeof mbr)
        return -1;
    return resultado;
}

int disco_reler(const char *caminho)
{
    int descritor = open(caminho, O_RDONLY);
    if (descritor < 0)
        return -1;

    int resultado = ioctl(descritor, BLKRRPART);
    close(descritor);
    return resultado;
}

int disco_raiz_eh_particao(void)
{
    char raiz[64];

    if (!disco_raiz(raiz, sizeof raiz))
        return 0;

    const char *nome = disco_nome_base(raiz);
    size_t comprimento = strlen(nome);

    return comprimento > 0 &&
           nome[comprimento - 1] >= '0' && nome[comprimento - 1] <= '9';
}
