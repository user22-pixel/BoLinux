/* BoLinux - pacotes .bop: leitura, hash e extração (libpacote.bib).
 *
 * Documentação: wiki/arquitetura.md
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

#include "pacote.h"

/* ------------------------------- SHA-256 -------------------------------- */

#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
    0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
    0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
    0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

typedef struct {
    uint32_t estado[8];
    uint64_t total;
    unsigned char bloco[64];
    size_t usado;
} Sha256;

static void processar(Sha256 *c, const unsigned char *p)
{
    uint32_t w[64];

    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
               ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROTR(w[i - 15], 7) ^ ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROTR(w[i - 2], 17) ^ ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = c->estado[0], b = c->estado[1], cc = c->estado[2], d = c->estado[3];
    uint32_t e = c->estado[4], f = c->estado[5], g = c->estado[6], h = c->estado[7];

    for (int i = 0; i < 64; i++) {
        uint32_t s1 = ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + s1 + ch + K[i] + w[i];
        uint32_t s0 = ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22);
        uint32_t mj = (a & b) ^ (a & cc) ^ (b & cc);
        uint32_t t2 = s0 + mj;

        h = g; g = f; f = e; e = d + t1;
        d = cc; cc = b; b = a; a = t1 + t2;
    }

    c->estado[0] += a; c->estado[1] += b; c->estado[2] += cc; c->estado[3] += d;
    c->estado[4] += e; c->estado[5] += f; c->estado[6] += g; c->estado[7] += h;
}

static void iniciar(Sha256 *c)
{
    static const uint32_t inicial[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };

    memcpy(c->estado, inicial, sizeof inicial);
    c->total = 0;
    c->usado = 0;
}

static void alimentar(Sha256 *c, const void *dados, size_t tamanho)
{
    const unsigned char *p = dados;
    c->total += tamanho;

    while (tamanho > 0) {
        size_t espaco = sizeof c->bloco - c->usado;
        size_t parte = tamanho < espaco ? tamanho : espaco;

        memcpy(c->bloco + c->usado, p, parte);
        c->usado += parte;
        p += parte;
        tamanho -= parte;

        if (c->usado == sizeof c->bloco) {
            processar(c, c->bloco);
            c->usado = 0;
        }
    }
}

static void finalizar(Sha256 *c, unsigned char saida[32])
{
    uint64_t bits = c->total * 8;

    unsigned char um = 0x80;
    alimentar(c, &um, 1);

    unsigned char zero = 0;
    while (c->usado != 56)
        alimentar(c, &zero, 1);

    unsigned char tamanho[8];
    for (int i = 0; i < 8; i++)
        tamanho[i] = (unsigned char)(bits >> (56 - 8 * i));
    alimentar(c, tamanho, sizeof tamanho);

    for (int i = 0; i < 8; i++) {
        saida[i * 4]     = (unsigned char)(c->estado[i] >> 24);
        saida[i * 4 + 1] = (unsigned char)(c->estado[i] >> 16);
        saida[i * 4 + 2] = (unsigned char)(c->estado[i] >> 8);
        saida[i * 4 + 3] = (unsigned char)c->estado[i];
    }
}

void pacote_sha256(const void *dados, size_t tamanho, unsigned char saida[32])
{
    Sha256 c;
    iniciar(&c);
    alimentar(&c, dados, tamanho);
    finalizar(&c, saida);
}

void pacote_sha256_hex(const unsigned char hash[32], char saida[65])
{
    static const char digitos[] = "0123456789abcdef";

    for (int i = 0; i < 32; i++) {
        saida[i * 2] = digitos[hash[i] >> 4];
        saida[i * 2 + 1] = digitos[hash[i] & 0x0F];
    }
    saida[64] = '\0';
}

int pacote_sha256_arquivo(const char *caminho, unsigned char saida[32])
{
    FILE *arquivo = fopen(caminho, "rb");
    if (arquivo == NULL)
        return -1;

    Sha256 c;
    iniciar(&c);

    unsigned char buffer[65536];
    size_t lidos;

    while ((lidos = fread(buffer, 1, sizeof buffer, arquivo)) > 0)
        alimentar(&c, buffer, lidos);

    int erro = ferror(arquivo);
    fclose(arquivo);

    if (erro)
        return -1;

    finalizar(&c, saida);
    return 0;
}

/* ------------------------------ Utilidades ------------------------------ */

static char *ler_arquivo(const char *caminho, size_t *tamanho)
{
    FILE *arquivo = fopen(caminho, "rb");
    if (arquivo == NULL)
        return NULL;

    if (fseek(arquivo, 0, SEEK_END) != 0) {
        fclose(arquivo);
        return NULL;
    }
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

    return 0;
}

static unsigned int ler_uint32(const unsigned char *p)
{
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
           ((unsigned int)p[2] << 8) | (unsigned int)p[3];
}

/* ------------------------------- Manifesto ------------------------------ */

#define MAXIMO_ARQUIVOS 256

typedef struct {
    char caminho[512];
    unsigned int modo;
    unsigned long long tamanho;
    char sha256[65];
} EntradaArquivo;

static int campo(const char *linha, const char *chave, char *saida, size_t tamanho)
{
    size_t comprimento = strlen(chave);
    if (strncmp(linha, chave, comprimento) != 0)
        return 0;

    const char *p = linha + comprimento;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p != '=')
        return 0;

    p++;
    while (*p == ' ')
        p++;

    snprintf(saida, tamanho, "%s", p);
    return 1;
}

static int analisar_manifesto(const char *texto, size_t tamanho,
                              EntradaArquivo *entradas, int *total)
{
    int atual = -1;
    size_t inicio = 0;

    *total = 0;

    while (inicio < tamanho) {
        size_t fim = inicio;
        while (fim < tamanho && texto[fim] != '\n')
            fim++;

        char linha[1024];
        size_t comprimento = fim - inicio;
        if (comprimento >= sizeof linha)
            return -1;
        memcpy(linha, texto + inicio, comprimento);
        linha[comprimento] = '\0';

        inicio = fim + 1;

        char *conteudo = linha;
        while (*conteudo == ' ' || *conteudo == '\t')
            conteudo++;
        char *ultimo = conteudo + strlen(conteudo);
        while (ultimo > conteudo && (ultimo[-1] == ' ' || ultimo[-1] == '\r'))
            *--ultimo = '\0';

        if (*conteudo == '\0' || *conteudo == '#')
            continue;

        if (*conteudo == '[') {
            if (strncmp(conteudo, "[arquivo]", 9) == 0) {
                if (*total >= MAXIMO_ARQUIVOS)
                    return -1;
                atual = (*total)++;
                memset(&entradas[atual], 0, sizeof entradas[atual]);
                entradas[atual].modo = 0644;
            } else {
                atual = -1;
            }
            continue;
        }

        if (atual < 0)
            continue;

        char valor[512];
        if (campo(conteudo, "caminho", valor, sizeof valor))
            snprintf(entradas[atual].caminho, sizeof entradas[atual].caminho, "%s", valor);
        else if (campo(conteudo, "modo", valor, sizeof valor))
            entradas[atual].modo = (unsigned int)strtoul(valor, NULL, 8);
        else if (campo(conteudo, "tamanho", valor, sizeof valor))
            entradas[atual].tamanho = strtoull(valor, NULL, 10);
        else if (campo(conteudo, "sha256", valor, sizeof valor))
            snprintf(entradas[atual].sha256, sizeof entradas[atual].sha256, "%.64s", valor);
    }

    return 0;
}

int pacote_manifesto(const char *caminho, char **manifesto, size_t *tamanho)
{
    if (manifesto == NULL)
        return -1;

    *manifesto = NULL;
    size_t total = 0;
    unsigned char *conteudo = (unsigned char *)ler_arquivo(caminho, &total);

    if (conteudo == NULL)
        return -1;

    if (total < PACOTE_MAGIA_TAMANHO + 4 ||
        memcmp(conteudo, PACOTE_MAGIA, PACOTE_MAGIA_TAMANHO) != 0) {
        free(conteudo);
        return -1;
    }

    unsigned int tamanho_manifesto = ler_uint32(conteudo + PACOTE_MAGIA_TAMANHO);
    if (tamanho_manifesto == 0 ||
        (size_t)tamanho_manifesto > total - PACOTE_MAGIA_TAMANHO - 4) {
        free(conteudo);
        return -1;
    }

    char *texto = malloc((size_t)tamanho_manifesto + 1);
    if (texto == NULL) {
        free(conteudo);
        return -1;
    }

    memcpy(texto, conteudo + PACOTE_MAGIA_TAMANHO + 4, tamanho_manifesto);
    texto[tamanho_manifesto] = '\0';

    *manifesto = texto;
    if (tamanho != NULL)
        *tamanho = tamanho_manifesto;

    free(conteudo);
    return 0;
}

/* ------------------------------- Extração ------------------------------- */
int pacote_extrair(const char *caminho, const char *destino,
                   char *erro, size_t tamanho_erro)
{
    size_t total = 0;
    unsigned char *conteudo = (unsigned char *)ler_arquivo(caminho, &total);

    if (erro != NULL && tamanho_erro > 0)
        erro[0] = '\0';

    if (conteudo == NULL) {
        if (erro) snprintf(erro, tamanho_erro, "não foi possível ler %s", caminho);
        return -1;
    }

    if (total < PACOTE_MAGIA_TAMANHO + 4 ||
        memcmp(conteudo, PACOTE_MAGIA, PACOTE_MAGIA_TAMANHO) != 0) {
        if (erro) snprintf(erro, tamanho_erro, "%s não é um pacote BoLinux válido", caminho);
        free(conteudo);
        return -1;
    }

    unsigned int tamanho_manifesto = ler_uint32(conteudo + PACOTE_MAGIA_TAMANHO);
    size_t inicio_corpo = PACOTE_MAGIA_TAMANHO + 4 + tamanho_manifesto;

    if (tamanho_manifesto == 0 || inicio_corpo > total) {
        if (erro) snprintf(erro, tamanho_erro, "manifesto truncado em %s", caminho);
        free(conteudo);
        return -1;
    }

    EntradaArquivo entradas[MAXIMO_ARQUIVOS];
    int total_entradas = 0;

    if (analisar_manifesto((const char *)conteudo + PACOTE_MAGIA_TAMANHO + 4,
                           tamanho_manifesto, entradas, &total_entradas) != 0) {
        if (erro) snprintf(erro, tamanho_erro, "manifesto inválido em %s", caminho);
        free(conteudo);
        return -1;
    }

    size_t deslocamento = inicio_corpo;
    int resultado = 0;

    for (int i = 0; i < total_entradas && resultado == 0; i++) {
        EntradaArquivo *entrada = &entradas[i];

        if (entrada->caminho[0] == '\0' || entrada->caminho[0] == '/' ||
            strstr(entrada->caminho, "..") != NULL) {
            if (erro) snprintf(erro, tamanho_erro, "caminho inválido: %s",
                               entrada->caminho[0] ? entrada->caminho : "(vazio)");
            resultado = -1;
            break;
        }

        if (entrada->tamanho > total - deslocamento) {
            if (erro) snprintf(erro, tamanho_erro, "conteúdo truncado em %s",
                               entrada->caminho);
            resultado = -1;
            break;
        }

        unsigned char hash[32];
        char hex[65];
        pacote_sha256(conteudo + deslocamento, (size_t)entrada->tamanho, hash);
        pacote_sha256_hex(hash, hex);

        if (entrada->sha256[0] != '\0' && strcmp(hex, entrada->sha256) != 0) {
            if (erro) snprintf(erro, tamanho_erro, "hash não confere para %s",
                               entrada->caminho);
            resultado = -1;
            break;
        }

        char completo[1024];
        int escrito = snprintf(completo, sizeof completo, "%s/%s", destino, entrada->caminho);
        if (escrito < 0 || (size_t)escrito >= sizeof completo) {
            /* Caminho maior que o buffer: nunca gravar em caminho errado. */
            if (erro) snprintf(erro, tamanho_erro, "caminho longo demais: %s",
                               entrada->caminho);
            resultado = -1;
            break;
        }

        if (criar_diretorios(completo) != 0) {
            if (erro) snprintf(erro, tamanho_erro, "não foi possível criar o diretório de %s",
                               completo);
            resultado = -1;
            break;
        }

        /* Grava ao lado e renomeia: um arquivo em uso nunca é truncado no
         * meio (um pacote geral substitui o próprio sistema em execução). */
        char temporario[1100];
        snprintf(temporario, sizeof temporario, "%s.novo", completo);

        FILE *arquivo = fopen(temporario, "wb");
        if (arquivo == NULL) {
            if (erro) snprintf(erro, tamanho_erro, "não foi possível gravar %s", temporario);
            resultado = -1;
            break;
        }

        size_t escritos = fwrite(conteudo + deslocamento, 1,
                                 (size_t)entrada->tamanho, arquivo);
        if (fclose(arquivo) != 0 || escritos != (size_t)entrada->tamanho) {
            if (erro) snprintf(erro, tamanho_erro, "falha ao gravar %s", temporario);
            remove(temporario);
            resultado = -1;
            break;
        }
        if (chmod(temporario, (mode_t)entrada->modo) != 0) {
            if (erro) snprintf(erro, tamanho_erro, "não foi possível ajustar as permissões de %s", temporario);
            remove(temporario);
            resultado = -1;
            break;
        }
        if (rename(temporario, completo) != 0) {
            if (erro) snprintf(erro, tamanho_erro, "não foi possível substituir %s", completo);
            remove(temporario);
            resultado = -1;
            break;
        }

        deslocamento += (size_t)entrada->tamanho;
    }

    free(conteudo);
    return resultado;
}

/* -------------------------------- Índice -------------------------------- */

int pacote_indice_visitar(const char *caminho, PacoteVisita visita, void *contexto)
{
    size_t total = 0;
    char *conteudo = ler_arquivo(caminho, &total);

    if (conteudo == NULL)
        return -1;

    PacoteResumo resumo;
    memset(&resumo, 0, sizeof resumo);

    int dentro = 0;
    int visitados = 0;
    size_t inicio = 0;

    while (inicio < total) {
        size_t fim = inicio;
        while (fim < total && conteudo[fim] != '\n')
            fim++;

        char linha[1024];
        size_t comprimento = fim - inicio;
        if (comprimento >= sizeof linha) {
            free(conteudo);
            return -1;
        }
        memcpy(linha, conteudo + inicio, comprimento);
        linha[comprimento] = '\0';
        inicio = fim + 1;

        char *texto = linha;
        while (*texto == ' ' || *texto == '\t')
            texto++;
        char *ultimo = texto + strlen(texto);
        while (ultimo > texto && (ultimo[-1] == '\r' || ultimo[-1] == ' '))
            *--ultimo = '\0';

        if (*texto == '[') {
            if (dentro && resumo.nome[0] != '\0' && visita != NULL) {
                visita(contexto, &resumo);
                visitados++;
            }
            memset(&resumo, 0, sizeof resumo);
            dentro = strncmp(texto, "[pacote]", 8) == 0;
            continue;
        }

        if (!dentro)
            continue;

        char valor[256];
        if (campo(texto, "nome", valor, sizeof valor))
            snprintf(resumo.nome, sizeof resumo.nome, "%.63s", valor);
        else if (campo(texto, "versao", valor, sizeof valor))
            snprintf(resumo.versao, sizeof resumo.versao, "%.63s", valor);
        else if (campo(texto, "build", valor, sizeof valor))
            snprintf(resumo.build, sizeof resumo.build, "%.31s", valor);
        else if (campo(texto, "arquitetura", valor, sizeof valor))
            snprintf(resumo.arquitetura, sizeof resumo.arquitetura, "%.31s", valor);
        else if (campo(texto, "data", valor, sizeof valor))
            snprintf(resumo.data, sizeof resumo.data, "%.31s", valor);
        else if (campo(texto, "descricao", valor, sizeof valor))
            snprintf(resumo.descricao, sizeof resumo.descricao, "%.255s", valor);
        else if (campo(texto, "caminho", valor, sizeof valor))
            snprintf(resumo.caminho, sizeof resumo.caminho, "%.511s", valor);
        else if (campo(texto, "sha256", valor, sizeof valor))
            snprintf(resumo.sha256, sizeof resumo.sha256, "%.64s", valor);
    }

    if (dentro && resumo.nome[0] != '\0' && visita != NULL) {
        visita(contexto, &resumo);
        visitados++;
    }

    free(conteudo);
    return visitados;
}

int pacote_indice_gerado(const char *caminho, char *saida, size_t tamanho)
{
    size_t total = 0;
    char *conteudo = ler_arquivo(caminho, &total);

    if (conteudo == NULL)
        return -1;

    int resultado = -1;
    size_t inicio = 0;

    while (inicio < total) {
        size_t fim = inicio;
        while (fim < total && conteudo[fim] != '\n')
            fim++;

        char linha[1024];
        size_t comprimento = fim - inicio;
        if (comprimento < sizeof linha) {
            memcpy(linha, conteudo + inicio, comprimento);
            linha[comprimento] = '\0';

            char valor[128];
            if (campo(linha, "gerado", valor, sizeof valor)) {
                snprintf(saida, tamanho, "%s", valor);
                resultado = 0;
                break;
            }
        }

        inicio = fim + 1;
    }

    free(conteudo);
    return resultado;
}

/* ------------------------------ Assinatura ------------------------------ */

int pacote_verificar_assinatura(const void *dados, size_t tamanho,
                                const unsigned char *assinatura,
                                size_t tamanho_assinatura,
                                const char *chave_publica_pem)
{
    if (dados == NULL || assinatura == NULL || chave_publica_pem == NULL)
        return -1;

    BIO *bio = BIO_new_mem_buf(chave_publica_pem, -1);
    if (bio == NULL)
        return -1;

    EVP_PKEY *chave = PEM_read_bio_PUBKEY(bio, NULL, NULL, NULL);
    BIO_free(bio);

    if (chave == NULL)
        return -1;

    EVP_MD_CTX *contexto = EVP_MD_CTX_new();
    int resultado = -1;

    if (contexto != NULL &&
        EVP_DigestVerifyInit(contexto, NULL, NULL, NULL, chave) == 1 &&
        EVP_DigestVerify(contexto, assinatura, tamanho_assinatura,
                         dados, tamanho) == 1)
        resultado = 0;

    EVP_MD_CTX_free(contexto);
    EVP_PKEY_free(chave);
    return resultado;
}
