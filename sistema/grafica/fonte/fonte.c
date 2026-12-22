/* BoLinux - fonte: carregamento e interpretação de fontes (libfonte.bib).
 *
 * PSF1/PSF2 são lidos diretamente do formato binário documentado; a fonte
 * do console vem do kernel por KDFONTOP/GIO_UNIMAP. O mapa unicode fica
 * ordenado por código para busca binária.
 *
 * Documentação: sistema/grafica/fonte/README.md
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <linux/kd.h>

#include "fonte.h"

#define PSF2_MAGIC 0x72b54a86u
#define PSF2_UNICODE 0x01u
#define PSF1_MAGIC 0x0436u
#define PSF1_MODO_512  0x01u
#define PSF1_MODO_UNICODE 0x02u

/* Reserva do console: quantidade de glifos do console clássico. */
#define CONSOLE_GLIFOS 256

static int comparar_mapa(const void *a, const void *b)
{
    const FonteMapa *x = a, *y = b;
    if (x->codigo < y->codigo)
        return -1;
    if (x->codigo > y->codigo)
        return 1;
    return 0;
}

/* Ordena e compacta o mapa (mantém o primeiro glifo de cada código). */
static void finalizar_mapa(Fonte *f)
{
    if (f->total_mapa <= 0)
        return;

    qsort(f->mapa, (size_t)f->total_mapa, sizeof *f->mapa, comparar_mapa);

    int escritos = 0;
    for (int i = 0; i < f->total_mapa; i++) {
        if (escritos > 0 && f->mapa[escritos - 1].codigo == f->mapa[i].codigo)
            continue;
        f->mapa[escritos++] = f->mapa[i];
    }
    f->total_mapa = escritos;
}

/* Preenche o mapa unicode de uma tabela PSF2 (UTF-8 separado por 0xFF). */
static int ler_tabela_unicode_psf2(Fonte *f, const unsigned char *tabela,
                                  size_t tamanho)
{
    if (tamanho == 0)
        return 0;

    int capacidade = f->total_glifos * 8 + 8;
    f->mapa = calloc((size_t)capacidade, sizeof *f->mapa);
    if (f->mapa == NULL)
        return -1;

    int glifo = 0;
    uint32_t codigo = 0;
    int pendente = 0; /* bits que faltam de uma sequência UTF-8 */

    for (size_t i = 0; i < tamanho && glifo < f->total_glifos; i++) {
        unsigned char b = tabela[i];

        if (b == 0xFF) {
            if (codigo != 0 && f->total_mapa < capacidade) {
                f->mapa[f->total_mapa].codigo = codigo;
                f->mapa[f->total_mapa].glifo = glifo;
                f->total_mapa++;
            }
            codigo = 0;
            pendente = 0;
            glifo++;
            continue;
        }

        if (pendente > 0) {
            codigo = (codigo << 6) | (b & 0x3F);
            pendente--;
        } else if (b >= 0xF0) {
            codigo = b & 0x07;
            pendente = 3;
        } else if (b >= 0xE0) {
            codigo = b & 0x0F;
            pendente = 2;
        } else if (b >= 0xC0) {
            codigo = b & 0x1F;
            pendente = 1;
        } else {
            codigo = b;
        }
    }

    return 0;
}

int fonte_carregar_psf2(Fonte *f, const void *dados, size_t tamanho)
{
    if (f == NULL || dados == NULL || tamanho < 32)
        return -1;

    const unsigned char *p = dados;
    uint32_t cabecalho[8];
    memcpy(cabecalho, p, sizeof cabecalho);

    if (cabecalho[0] != PSF2_MAGIC)
        return -1;

    uint32_t versao = cabecalho[1];
    uint32_t inicio = cabecalho[2];
    uint32_t sinalizadores = cabecalho[3];
    uint32_t total = cabecalho[4];
    uint32_t tamanho_glifo = cabecalho[5];
    uint32_t altura = cabecalho[6];
    uint32_t largura = cabecalho[7];

    (void)versao;
    if (total == 0 || altura == 0 || largura == 0 ||
        altura > FONTE_MAX_ALTURA || largura > 256 ||
        inicio < 32 || tamanho_glifo < (altura * ((largura + 7) / 8)) ||
        (size_t)inicio + (size_t)total * tamanho_glifo > tamanho)
        return -1;

    memset(f, 0, sizeof *f);
    f->largura = (int)largura;
    f->altura = (int)altura;
    f->passo = (int)((largura + 7) / 8);
    f->total_glifos = (int)total;
    f->altura_linha = (int)altura;
    f->desenhos = malloc((size_t)total * tamanho_glifo);
    if (f->desenhos == NULL)
        return -1;
    memcpy(f->desenhos, p + inicio, (size_t)total * tamanho_glifo);

    if (sinalizadores & PSF2_UNICODE) {
        const unsigned char *tabela = p + inicio + (size_t)total * tamanho_glifo;
        size_t restante = tamanho - (size_t)(tabela - p);
        if (ler_tabela_unicode_psf2(f, tabela, restante) != 0) {
            fonte_destruir(f);
            return -1;
        }
        finalizar_mapa(f);
    }

    return 0;
}

int fonte_carregar_psf1(Fonte *f, const void *dados, size_t tamanho)
{
    if (f == NULL || dados == NULL || tamanho < 4)
        return -1;

    const unsigned char *p = dados;
    uint16_t magica;
    memcpy(&magica, p, sizeof magica);
    if (magica != PSF1_MAGIC)
        return -1;

    int modo = p[2];
    int tamanho_glifo = p[3];
    int total = (modo & PSF1_MODO_512) ? 512 : 256;

    if (tamanho_glifo <= 0 || tamanho_glifo > FONTE_MAX_ALTURA ||
        (size_t)4 + (size_t)total * tamanho_glifo > tamanho)
        return -1;

    memset(f, 0, sizeof *f);
    f->largura = 8;
    f->altura = tamanho_glifo;
    f->passo = 1;
    f->total_glifos = total;
    f->altura_linha = tamanho_glifo;
    f->desenhos = malloc((size_t)total * tamanho_glifo);
    if (f->desenhos == NULL)
        return -1;
    memcpy(f->desenhos, p + 4, (size_t)total * tamanho_glifo);

    /* A tabela unicode do PSF1 é opcional e raramente usada; sem ela o
     * mapa fica vazio e os code points usam o próprio valor como glifo. */
    (void)PSF1_MODO_UNICODE;
    return 0;
}

int fonte_carregar_arquivo(Fonte *f, const char *caminho)
{
    int fd = open(caminho, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;

    struct stat info;
    if (fstat(fd, &info) != 0 || info.st_size <= 0 || info.st_size > 16 * 1024 * 1024) {
        close(fd);
        return -1;
    }

    unsigned char *dados = malloc((size_t)info.st_size);
    if (dados == NULL) {
        close(fd);
        return -1;
    }

    ssize_t lidos = read(fd, dados, (size_t)info.st_size);
    close(fd);

    int resultado = -1;
    if (lidos == info.st_size) {
        uint32_t primeira;
        memcpy(&primeira, dados, sizeof primeira < (size_t)lidos ? sizeof primeira : (size_t)lidos);

        if (lidos >= 4 && primeira == PSF2_MAGIC)
            resultado = fonte_carregar_psf2(f, dados, (size_t)lidos);
        else if (lidos >= 2 && ((uint16_t)(dados[0] | (dados[1] << 8))) == PSF1_MAGIC)
            resultado = fonte_carregar_psf1(f, dados, (size_t)lidos);
    }

    free(dados);
    return resultado;
}

/* Reserva: um quadrado vazado para a janela continuar legível. */
static void fonte_reserva(Fonte *f)
{
    int altura = 16, largura = 8;

    memset(f, 0, sizeof *f);
    f->largura = largura;
    f->altura = altura;
    f->passo = 1;
    f->total_glifos = CONSOLE_GLIFOS;
    f->altura_linha = altura;
    f->desenhos = calloc((size_t)CONSOLE_GLIFOS * altura, 1);
    if (f->desenhos == NULL) {
        f->total_glifos = 0;
        return;
    }

    for (int c = 0; c < CONSOLE_GLIFOS; c++) {
        unsigned char *g = f->desenhos + (size_t)c * altura;
        g[1] = 0x7E;
        g[altura - 2] = 0x7E;
        for (int l = 2; l < altura - 2; l++)
            g[l] = 0x42;
    }
}

int fonte_carregar_console(Fonte *f, int fd_console)
{
    unsigned char dados[CONSOLE_GLIFOS * 32];
    struct console_font_op operacao;

    memset(&operacao, 0, sizeof operacao);
    memset(dados, 0, sizeof dados);

    operacao.op = KD_FONT_OP_GET;
    operacao.width = 8;
    operacao.height = 16;
    operacao.charcount = CONSOLE_GLIFOS;
    operacao.data = dados;

    if (ioctl(fd_console, KDFONTOP, &operacao) != 0) {
        fonte_reserva(f);
        return -1;
    }

    int altura = (int)operacao.height;
    int largura = (int)operacao.width;
    if (altura <= 0 || altura > FONTE_MAX_ALTURA || largura <= 0 || largura > 256) {
        fonte_reserva(f);
        return -1;
    }

    int passo = (largura + 7) / 8;
    /* O KD_FONT_OP_GET clássico entrega cada glifo em passo * 32 bytes. */
    int passo_origem = passo * 32;

    memset(f, 0, sizeof *f);
    f->largura = largura;
    f->altura = altura;
    f->passo = passo;
    f->total_glifos = CONSOLE_GLIFOS;
    f->altura_linha = altura;
    f->desenhos = calloc((size_t)CONSOLE_GLIFOS * altura * passo, 1);
    if (f->desenhos == NULL)
        return -1;

    for (int c = 0; c < CONSOLE_GLIFOS; c++)
        memcpy(f->desenhos + (size_t)c * altura * passo,
               dados + (size_t)c * passo_origem,
               (size_t)altura * passo);

    /* Mapa unicode do console (GIO_UNIMAP): sem ele, Latin-1 direto. */
    struct unimapdesc descricao;
    memset(&descricao, 0, sizeof descricao);

    if (ioctl(fd_console, GIO_UNIMAP, &descricao) != 0 &&
        descricao.entry_ct > 0) {
        struct unipair *pares = calloc(descricao.entry_ct, sizeof *pares);
        if (pares != NULL) {
            descricao.entries = pares;
            if (ioctl(fd_console, GIO_UNIMAP, &descricao) == 0) {
                f->mapa = calloc(descricao.entry_ct, sizeof *f->mapa);
                if (f->mapa != NULL) {
                    for (unsigned int i = 0; i < descricao.entry_ct; i++) {
                        f->mapa[f->total_mapa].codigo = pares[i].unicode;
                        f->mapa[f->total_mapa].glifo = pares[i].fontpos;
                        f->total_mapa++;
                    }
                    finalizar_mapa(f);
                }
            }
            free(pares);
        }
    }

    return 0;
}

void fonte_destruir(Fonte *f)
{
    if (f == NULL)
        return;
    free(f->desenhos);
    free(f->mapa);
    memset(f, 0, sizeof *f);
}

int fonte_indice(const Fonte *f, uint32_t codigo)
{
    int inicio = 0, fim = f->total_mapa - 1;

    while (inicio <= fim) {
        int meio = (inicio + fim) / 2;
        if (f->mapa[meio].codigo == codigo)
            return f->mapa[meio].glifo;
        if (f->mapa[meio].codigo < codigo)
            inicio = meio + 1;
        else
            fim = meio - 1;
    }

    /* Sem tabela unicode: Latin-1 usa o próprio código como glifo. */
    if (codigo < (uint32_t)f->total_glifos)
        return (int)codigo;
    return -1;
}

const unsigned char *fonte_desenho(const Fonte *f, int glifo)
{
    if (glifo < 0 || glifo >= f->total_glifos)
        return NULL;
    return f->desenhos + (size_t)glifo * f->altura * f->passo;
}

int fonte_largura(const Fonte *f)
{
    return f->largura;
}

int fonte_altura(const Fonte *f)
{
    return f->altura;
}

int fonte_altura_linha(const Fonte *f)
{
    return f->altura_linha > 0 ? f->altura_linha : f->altura;
}
