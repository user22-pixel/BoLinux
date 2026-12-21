/* BoLinux - disco: acesso aos discos e tabela de partições (libdisco.bib).
 *
 * Tudo é feito diretamente sobre os dispositivos de bloco em /dis
 * (devtmpfs): tamanho via ioctl, tabela GPT gravada no disco e partições
 * relidas pelo kernel com BLKRRPART. Padrão UEFI: GPT (a MBR protetora é
 * parte da especificação GPT, mas não há mais tabela MBR própria).
 *
 * Biblioteca do sistema, instalada em /bib/libdisco.bib dentro do
 * BoLinux.img. Usada pelo instalador boinstall e pelo comando boinstall
 * do shell.
 *
 * Documentação: wiki/estrutura.md e wiki/arquitetura.md
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <linux/fs.h>

#include "disco.h"

#define SETOR 512
#define SETORES_GPT 34 /* cabeçalho + 128 entradas + cópia de reserva no fim */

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

/* ---------------------------------------------------------------------------
 * Tabela GPT
 * ------------------------------------------------------------------------- */

/* Cabeçalho e entrada da GPT, no formato da especificação UEFI
 * (inteiros little-endian; os GUIDs em ordem de disco). */
struct __attribute__((packed)) CabecalhoGpt {
    unsigned char assinatura[8];      /* "EFI PART" */
    unsigned int revisao;
    unsigned int tamanho;            /* do cabeçalho */
    unsigned int crc;                /* do cabeçalho, com este campo zerado */
    unsigned int reservado;
    unsigned long long lba_atual;
    unsigned long long lba_alternativa;
    unsigned long long primeira_usavel;
    unsigned long long ultima_usavel;
    unsigned char guid_disco[16];
    unsigned long long lba_entradas;
    unsigned int total_entradas;
    unsigned int tamanho_entrada;
    unsigned int crc_entradas;
};

struct __attribute__((packed)) EntradaGpt {
    unsigned char tipo[16];
    unsigned char unico[16];
    unsigned long long primeiro;
    unsigned long long ultimo;
    unsigned long long atributos;
    unsigned char nome[72];          /* UTF-16LE */
};

#define TOTAL_ENTRADAS_GPT 128
#define TAMANHO_ENTRADA_GPT 128

/* CRC32 da especificação (IEEE, refletido) - usado pelo cabeçalho GPT. */
static unsigned int crc32(const unsigned char *dados, size_t tamanho)
{
    unsigned int crc = 0xFFFFFFFFu;

    for (size_t i = 0; i < tamanho; i++) {
        crc ^= dados[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }

    return ~crc;
}

/* GUID de tipo das partições, na ordem em que aparecem no disco. */
static const unsigned char TIPO_ESP[16] = {
    0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11,
    0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b,
};
static const unsigned char TIPO_LINUX[16] = {
    0xaf, 0x3d, 0xc6, 0x0f, 0x83, 0x84, 0x72, 0x47,
    0x8e, 0x79, 0x3d, 0x69, 0xd8, 0x47, 0x7d, 0xe4,
};

/* GUID aleatório (versão 4), lido de /dis/urandom. */
static int gerar_guid(unsigned char guid[16])
{
    int fd = open("/dis/urandom", O_RDONLY);
    if (fd < 0)
        return -1;

    ssize_t lidos = read(fd, guid, 16);
    close(fd);

    if (lidos != 16)
        return -1;

    guid[7] = (unsigned char)((guid[7] & 0x0F) | 0x40); /* versão 4 */
    guid[8] = (unsigned char)((guid[8] & 0x3F) | 0x80); /* variante RFC 4122 */
    return 0;
}

/* Nome da partição em UTF-16LE (como a GPT guarda). */
static void nome_da_particao(unsigned char destino[72], const char *nome)
{
    memset(destino, 0, 72);

    for (int i = 0; nome[i] != '\0' && i < 35; i++)
        destino[i * 2] = (unsigned char)nome[i];
}

static void gravar_uint32(unsigned char *destino, unsigned int valor)
{
    destino[0] = (unsigned char)(valor & 0xFF);
    destino[1] = (unsigned char)((valor >> 8) & 0xFF);
    destino[2] = (unsigned char)((valor >> 16) & 0xFF);
    destino[3] = (unsigned char)((valor >> 24) & 0xFF);
}

static int gravar_setor(int descritor, const void *dados, size_t tamanho,
                        unsigned long long setor)
{
    const unsigned char *bytes = dados;
    size_t feito = 0;

    while (feito < tamanho) {
        ssize_t escritos = pwrite(descritor, bytes + feito, tamanho - feito,
                                 (off_t)(setor * SETOR + feito));
        if (escritos <= 0)
            return -1;
        feito += (size_t)escritos;
    }

    return 0;
}

int disco_gravar_gpt_esp(const char *caminho,
                         unsigned int esp_inicio,
                         unsigned int esp_setores,
                         unsigned int sistema_inicio,
                         unsigned int sistema_setores)
{
    int descritor = open(caminho, O_RDWR);
    if (descritor < 0)
        return -1;

    unsigned long long bytes = 0;
    if (ioctl(descritor, BLKGETSIZE64, &bytes) != 0 || bytes < 1024 * 1024) {
        close(descritor);
        return -1;
    }

    unsigned long long setores_disco = bytes / SETOR;
    if (setores_disco < 2 * SETORES_GPT + 2 ||
        (unsigned long long)sistema_inicio + sistema_setores + SETORES_GPT >
            setores_disco) {
        close(descritor);
        return -1;
    }

    int resultado = -1;
    unsigned char *mbr = calloc(1, SETOR);
    unsigned char *entradas = calloc(TOTAL_ENTRADAS_GPT, TAMANHO_ENTRADA_GPT);
    struct CabecalhoGpt cabecalho;
    unsigned char guid_disco[16];

    if (mbr == NULL || entradas == NULL || gerar_guid(guid_disco) != 0)
        goto fim;

    /* MBR protetora: uma única partição 0xEE cobrindo o disco (exigida
     * pela especificação GPT; nenhum código de boot). */
    {
        unsigned char *entrada = mbr + 446;

        entrada[0] = 0x00;
        entrada[1] = 0x00; /* CHS inicial: 0/0/2 */
        entrada[2] = 0x02;
        entrada[3] = 0x00;
        entrada[4] = 0xEE; /* GPT protetora */
        entrada[5] = 0xFF; /* CHS final: 1023/254/63 */
        entrada[6] = 0xFF;
        entrada[7] = 0xFF;
        gravar_uint32(entrada + 8, 1);
        unsigned long long cobertos = setores_disco - 1;
        if (cobertos > 0xFFFFFFFFull)
            cobertos = 0xFFFFFFFFull;
        gravar_uint32(entrada + 12, (unsigned int)cobertos);
        mbr[510] = 0x55;
        mbr[511] = 0xAA;
    }

    /* Entradas: 1 = ESP (FAT, bootloader UEFI), 2 = sistema (UltraFS). */
    {
        struct EntradaGpt *esp = (struct EntradaGpt *)entradas;
        struct EntradaGpt *sistema =
            (struct EntradaGpt *)(entradas + TAMANHO_ENTRADA_GPT);

        memcpy(esp->tipo, TIPO_ESP, 16);
        if (gerar_guid(esp->unico) != 0)
            goto fim;
        esp->primeiro = esp_inicio;
        esp->ultimo = (unsigned long long)esp_inicio + esp_setores - 1;
        nome_da_particao(esp->nome, "ESP");

        memcpy(sistema->tipo, TIPO_LINUX, 16);
        if (gerar_guid(sistema->unico) != 0)
            goto fim;
        sistema->primeiro = sistema_inicio;
        sistema->ultimo = (unsigned long long)sistema_inicio + sistema_setores - 1;
        nome_da_particao(sistema->nome, "BoLinux");
    }

    memset(&cabecalho, 0, sizeof cabecalho);
    memcpy(cabecalho.assinatura, "EFI PART", 8);
    cabecalho.revisao = 0x00010000;
    cabecalho.tamanho = sizeof cabecalho;
    cabecalho.lba_atual = 1;
    cabecalho.lba_alternativa = setores_disco - 1;
    cabecalho.primeira_usavel = 2 + (unsigned long long)
        (TOTAL_ENTRADAS_GPT * TAMANHO_ENTRADA_GPT / SETOR);
    cabecalho.ultima_usavel = setores_disco - SETORES_GPT;
    memcpy(cabecalho.guid_disco, guid_disco, 16);
    cabecalho.lba_entradas = 2;
    cabecalho.total_entradas = TOTAL_ENTRADAS_GPT;
    cabecalho.tamanho_entrada = TAMANHO_ENTRADA_GPT;
    cabecalho.crc_entradas =
        crc32(entradas, TOTAL_ENTRADAS_GPT * TAMANHO_ENTRADA_GPT);
    cabecalho.crc = 0;
    cabecalho.crc = crc32((const unsigned char *)&cabecalho, sizeof cabecalho);

    /* Tabela principal (setores 0..33) e cópia de reserva no fim do disco. */
    if (gravar_setor(descritor, mbr, SETOR, 0) != 0)
        goto fim;
    if (gravar_setor(descritor, &cabecalho, sizeof cabecalho, 1) != 0)
        goto fim;
    if (gravar_setor(descritor, entradas,
                     TOTAL_ENTRADAS_GPT * TAMANHO_ENTRADA_GPT, 2) != 0)
        goto fim;

    struct CabecalhoGpt copia = cabecalho;
    copia.lba_atual = setores_disco - 1;
    copia.lba_alternativa = 1;
    copia.lba_entradas = setores_disco - SETORES_GPT + 1;
    copia.crc = 0;
    copia.crc = crc32((const unsigned char *)&copia, sizeof copia);

    if (gravar_setor(descritor, entradas,
                     TOTAL_ENTRADAS_GPT * TAMANHO_ENTRADA_GPT,
                     setores_disco - SETORES_GPT + 1) != 0)
        goto fim;
    if (gravar_setor(descritor, &copia, sizeof copia, setores_disco - 1) != 0)
        goto fim;

    if (fsync(descritor) == 0)
        resultado = 0;

fim:
    free(mbr);
    free(entradas);
    close(descritor);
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

int disco_sistema_ao_vivo(void)
{
    return access("/inicio/ao-vivo", F_OK) == 0;
}

int disco_caminho_particao(const char *disco, int numero,
                           char *saida, size_t tamanho)
{
    const char *nome = disco_nome_base(disco);
    size_t comprimento = strlen(nome);

    if (comprimento == 0)
        return -1;

    int termina_em_digito = nome[comprimento - 1] >= '0' &&
                           nome[comprimento - 1] <= '9';

    snprintf(saida, tamanho, "/dis/%s%s%d", nome,
             termina_em_digito ? "p" : "", numero);

    return 0;
}
