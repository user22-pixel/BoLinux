/* BoLinux - rede: endereço local, DNS, HTTP e HTTPS (librede.bib).
 *
 * HTTPS usa a pilha TLS do OpenSSL (libssl/libcrypto em /bib), com os
 * certificados de segurança em /configuracoes/ca-certificados.cert.
 *
 * Documentação: wiki/arquitetura.md
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include "rede.h"

#define SERVIDOR_NOMES_PADRAO "10.0.2.3"
#define CONFIGURACAO_REDE "/configuracoes/rede"
#define CERTIFICADOS "/configuracoes/ca-certificados.cert"
#define TEMPO_LIMITE 15
#define MAXIMO_REDIRECIONAMENTOS 5

int rede_ip_local(char *saida, size_t tamanho)
{
    struct ifaddrs *lista = NULL;

    if (getifaddrs(&lista) != 0)
        return -1;

    int resultado = -1;
    for (struct ifaddrs *i = lista; i != NULL; i = i->ifa_next) {
        if (i->ifa_addr == NULL || i->ifa_addr->sa_family != AF_INET)
            continue;
        if ((i->ifa_flags & IFF_LOOPBACK) != 0)
            continue;

        const struct sockaddr_in *endereco = (const struct sockaddr_in *)i->ifa_addr;
        if (inet_ntop(AF_INET, &endereco->sin_addr, saida, (socklen_t)tamanho) != NULL) {
            resultado = 0;
            break;
        }
    }

    freeifaddrs(lista);
    return resultado;
}

/* Servidor de nomes, na ordem: o entregue pelo DHCP (o kernel o grava em
 * /info/net/pnp), o de /configuracoes/rede ("servidor-nomes = ...") e o
 * padrão do QEMU. */
static void servidor_de_nomes(char *saida, size_t tamanho)
{
    snprintf(saida, tamanho, "%s", SERVIDOR_NOMES_PADRAO);

    /* DHCP: em hardware real o DNS é o do roteador, não o 10.0.2.3 do QEMU. */
    FILE *arquivo = fopen("/info/net/pnp", "r");
    if (arquivo != NULL) {
        char linha[256];

        while (fgets(linha, sizeof linha, arquivo) != NULL) {
            if (strncmp(linha, "nameserver ", 11) != 0)
                continue;

            char *valor = linha + 11;
            char *fim = valor + strlen(valor);
            while (fim > valor && (fim[-1] == '\n' || fim[-1] == '\r' ||
                                   fim[-1] == ' '))
                *--fim = '\0';
            if (*valor != '\0') {
                snprintf(saida, tamanho, "%s", valor);
                fclose(arquivo);
                return;
            }
        }
        fclose(arquivo);
    }

    arquivo = fopen(CONFIGURACAO_REDE, "r");
    if (arquivo == NULL)
        return;

    char linha[256];
    while (fgets(linha, sizeof linha, arquivo) != NULL) {
        char *inicio = linha;
        while (*inicio == ' ' || *inicio == '\t')
            inicio++;
        if (*inicio == '#')
            continue;

        char *igual = strchr(inicio, '=');
        if (igual == NULL)
            continue;
        *igual = '\0';

        char *chave = inicio;
        char *valor = igual + 1;
        while (*chave != '\0' && (*chave == ' ' || *chave == '\t'))
            chave++;
        while (*valor == ' ' || *valor == '\t')
            valor++;

        char *fim = valor + strlen(valor);
        while (fim > valor && (fim[-1] == '\n' || fim[-1] == '\r' || fim[-1] == ' '))
            *--fim = '\0';

        if (strcmp(chave, "servidor-nomes") == 0) {
            snprintf(saida, tamanho, "%s", valor);
            break;
        }
    }

    fclose(arquivo);
}

/* Consulta DNS tipo A, direto no servidor de nomes configurado. */
int rede_resolver(const char *nome, char *saida, size_t tamanho)
{
    struct in_addr direto;
    if (inet_pton(AF_INET, nome, &direto) == 1) {
        if (inet_ntop(AF_INET, &direto, saida, (socklen_t)tamanho) == NULL)
            return -1;
        return 0;
    }

    char servidor[64];
    servidor_de_nomes(servidor, sizeof servidor);

    int soquete = socket(AF_INET, SOCK_DGRAM, 0);
    if (soquete < 0)
        return -1;

    struct timeval limite = { .tv_sec = 3, .tv_usec = 0 };
    setsockopt(soquete, SOL_SOCKET, SO_RCVTIMEO, &limite, sizeof limite);

    struct sockaddr_in dns;
    memset(&dns, 0, sizeof dns);
    dns.sin_family = AF_INET;
    dns.sin_port = htons(53);
    if (inet_pton(AF_INET, servidor, &dns.sin_addr) != 1) {
        close(soquete);
        return -1;
    }

    /* Monta a consulta: cabeçalho + nome + tipo A + classe IN. */
    unsigned char consulta[512];
    size_t usado = 0;

    consulta[usado++] = 0x42; consulta[usado++] = 0x42; /* identificação */
    consulta[usado++] = 0x01; consulta[usado++] = 0x00; /* recursão desejada */
    consulta[usado++] = 0x00; consulta[usado++] = 0x01; /* uma pergunta */
    consulta[usado++] = 0x00; consulta[usado++] = 0x00;
    consulta[usado++] = 0x00; consulta[usado++] = 0x00;
    consulta[usado++] = 0x00; consulta[usado++] = 0x00;

    const char *p = nome;
    while (*p != '\0' && usado < sizeof consulta - 6) {
        const char *ponto = strchr(p, '.');
        size_t rotulo = ponto != NULL ? (size_t)(ponto - p) : strlen(p);
        if (rotulo == 0 || rotulo > 63)
            break;
        consulta[usado++] = (unsigned char)rotulo;
        memcpy(consulta + usado, p, rotulo);
        usado += rotulo;
        p += rotulo;
        if (*p == '.')
            p++;
    }
    consulta[usado++] = 0x00;
    consulta[usado++] = 0x00; consulta[usado++] = 0x01; /* tipo A */
    consulta[usado++] = 0x00; consulta[usado++] = 0x01; /* classe IN */

    int resultado = -1;

    for (int tentativa = 0; tentativa < 2 && resultado != 0; tentativa++) {
        if (sendto(soquete, consulta, usado, 0,
                   (struct sockaddr *)&dns, sizeof dns) < 0)
            continue;

        unsigned char resposta[1500];
        ssize_t lidos = recv(soquete, resposta, sizeof resposta, 0);
        if (lidos < 12)
            continue;

        int respostas = (resposta[6] << 8) | resposta[7];
        size_t posicao = 12;

        /* Pula o nome da pergunta. */
        while (posicao < (size_t)lidos && resposta[posicao] != 0) {
            if ((resposta[posicao] & 0xC0) == 0xC0) { posicao += 2; break; }
            posicao += resposta[posicao] + 1;
        }
        if (posicao < (size_t)lidos && resposta[posicao] == 0)
            posicao++;
        posicao += 4; /* tipo + classe da pergunta */

        for (int r = 0; r < respostas && posicao + 10 <= (size_t)lidos; r++) {
            /* Nome da resposta (com compressão). */
            if ((resposta[posicao] & 0xC0) == 0xC0) {
                posicao += 2;
            } else {
                while (posicao < (size_t)lidos && resposta[posicao] != 0)
                    posicao += resposta[posicao] + 1;
                posicao++;
            }

            if (posicao + 10 > (size_t)lidos)
                break;

            int tipo = (resposta[posicao] << 8) | resposta[posicao + 1];
            int tamanho_dado = (resposta[posicao + 8] << 8) | resposta[posicao + 9];
            posicao += 10;

            if (posicao + (size_t)tamanho_dado > (size_t)lidos)
                break;

            if (tipo == 1 && tamanho_dado == 4) {
                struct in_addr endereco;
                memcpy(&endereco, resposta + posicao, 4);
                if (inet_ntop(AF_INET, &endereco, saida, (socklen_t)tamanho) != NULL)
                    resultado = 0;
                break;
            }

            posicao += (size_t)tamanho_dado;
        }
    }

    close(soquete);
    return resultado;
}

int rede_conectar(const char *host, const char *porta)
{
    char endereco[64];

    if (rede_resolver(host, endereco, sizeof endereco) != 0)
        return -1;

    struct sockaddr_in destino;
    memset(&destino, 0, sizeof destino);
    destino.sin_family = AF_INET;
    destino.sin_port = htons((unsigned short)atoi(porta));

    if (inet_pton(AF_INET, endereco, &destino.sin_addr) != 1)
        return -1;

    int soquete = socket(AF_INET, SOCK_STREAM, 0);
    if (soquete < 0)
        return -1;

    struct timeval limite = { .tv_sec = TEMPO_LIMITE, .tv_usec = 0 };
    setsockopt(soquete, SOL_SOCKET, SO_RCVTIMEO, &limite, sizeof limite);
    setsockopt(soquete, SOL_SOCKET, SO_SNDTIMEO, &limite, sizeof limite);

    if (connect(soquete, (struct sockaddr *)&destino, sizeof destino) != 0) {
        close(soquete);
        return -1;
    }

    return soquete;
}

/* ------------------------- Conexão (TCP e TLS) --------------------------- */

typedef struct {
    int soquete;
    SSL *ssl;
    SSL_CTX *contexto;
} Conexao;

static void conexao_fechar(Conexao *conexao)
{
    if (conexao->ssl != NULL) {
        SSL_free(conexao->ssl);
        conexao->ssl = NULL;
    }
    if (conexao->contexto != NULL) {
        SSL_CTX_free(conexao->contexto);
        conexao->contexto = NULL;
    }
    if (conexao->soquete >= 0) {
        close(conexao->soquete);
        conexao->soquete = -1;
    }
}

static int abrir_tls(Conexao *conexao, const char *host)
{
    conexao->contexto = SSL_CTX_new(TLS_client_method());
    if (conexao->contexto == NULL)
        return -1;

    SSL_CTX_set_min_proto_version(conexao->contexto, TLS1_2_VERSION);

    if (SSL_CTX_load_verify_locations(conexao->contexto, CERTIFICADOS, NULL) != 1)
        SSL_CTX_set_default_verify_paths(conexao->contexto);

    SSL_CTX_set_verify(conexao->contexto, SSL_VERIFY_PEER, NULL);

    conexao->ssl = SSL_new(conexao->contexto);
    if (conexao->ssl == NULL)
        return -1;

    SSL_set_tlsext_host_name(conexao->ssl, host);

    unsigned char endereco[16];
    if (inet_pton(AF_INET, host, endereco) == 1)
        X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(conexao->ssl), host);
    else
        SSL_set1_host(conexao->ssl, host);

    SSL_set_fd(conexao->ssl, conexao->soquete);

    if (SSL_connect(conexao->ssl) != 1)
        return -1;

    return 0;
}

static int conexao_abrir(Conexao *conexao, const char *host, const char *porta, int tls)
{
    memset(conexao, 0, sizeof *conexao);
    conexao->soquete = -1;

    conexao->soquete = rede_conectar(host, porta);
    if (conexao->soquete < 0)
        return -1;

    if (tls && abrir_tls(conexao, host) != 0) {
        conexao_fechar(conexao);
        return -1;
    }

    return 0;
}

static ssize_t conexao_ler(Conexao *conexao, void *destino, size_t tamanho)
{
    if (conexao->ssl != NULL) {
        int lidos = SSL_read(conexao->ssl, destino, (int)tamanho);
        return lidos > 0 ? lidos : -1;
    }

    ssize_t lidos;
    do {
        lidos = read(conexao->soquete, destino, tamanho);
    } while (lidos < 0 && errno == EINTR);
    return lidos;
}

static int conexao_escrever(Conexao *conexao, const void *dados, size_t tamanho)
{
    const unsigned char *p = dados;
    size_t feito = 0;

    while (feito < tamanho) {
        int escritos;

        if (conexao->ssl != NULL) {
            escritos = SSL_write(conexao->ssl, p + feito, (int)(tamanho - feito));
            if (escritos <= 0)
                return -1;
        } else {
            ssize_t r;
            do {
                r = write(conexao->soquete, p + feito, tamanho - feito);
            } while (r < 0 && errno == EINTR);
            if (r <= 0)
                return -1;
            escritos = (int)r;
        }

        feito += (size_t)escritos;
    }

    return 0;
}

/* ------------------------- Leitura da resposta --------------------------- */

static int ler_linha(Conexao *conexao, char *linha, size_t tamanho)
{
    size_t usado = 0;

    while (usado + 1 < tamanho) {
        char letra;
        if (conexao_ler(conexao, &letra, 1) != 1)
            break;
        if (letra == '\n') {
            if (usado > 0 && linha[usado - 1] == '\r')
                usado--;
            linha[usado] = '\0';
            return (int)usado;
        }
        linha[usado++] = letra;
    }

    linha[usado] = '\0';
    return usado > 0 ? (int)usado : -1;
}

static int ler_exato(Conexao *conexao, void *destino, size_t tamanho)
{
    unsigned char *saida = destino;
    size_t total = 0;

    while (total < tamanho) {
        ssize_t lidos = conexao_ler(conexao, saida + total, tamanho - total);
        if (lidos < 0 && errno == EINTR)
            continue;
        if (lidos <= 0)
            return -1;
        total += (size_t)lidos;
    }

    return 0;
}

/* Entrega o corpo: com tamanho conhecido ou até o servidor fechar. */
static int ler_corpo(Conexao *conexao, unsigned long long tamanho,
                     RedeDestino destino, void *contexto)
{
    char bloco[4096];

    while (tamanho > 0) {
        size_t quero = tamanho < sizeof bloco ? (size_t)tamanho : sizeof bloco;
        ssize_t lidos = conexao_ler(conexao, bloco, quero);
        if (lidos < 0 && errno == EINTR)
            continue;
        if (lidos <= 0)
            return tamanho == (unsigned long long)-1 ? 0 : -1;

        if (destino != NULL && destino(contexto, bloco, (size_t)lidos) != (size_t)lidos)
            return -1;

        if (tamanho != (unsigned long long)-1)
            tamanho -= (unsigned long long)lidos;
    }

    return 0;
}

static int ler_blocos(Conexao *conexao, RedeDestino destino, void *contexto)
{
    for (;;) {
        char linha[64];
        if (ler_linha(conexao, linha, sizeof linha) < 0)
            return -1;

        unsigned long tamanho = strtoul(linha, NULL, 16);
        if (tamanho == 0) {
            while (ler_linha(conexao, linha, sizeof linha) > 0)
                ;
            return 0;
        }

        if (ler_corpo(conexao, tamanho, destino, contexto) != 0)
            return -1;

        char descarte[2];
        if (ler_exato(conexao, descarte, 2) != 0)
            return -1;
    }
}

/* ----------------------------- Requisição -------------------------------- */

static int obter_interno(const char *url, unsigned long long deslocamento,
                         RedeDestino destino, void *contexto,
                         char *erro, size_t tamanho_erro, int profundidade)
{
    int tls = 0;
    const char *inicio;

    if (strncmp(url, "https://", 8) == 0) {
        tls = 1;
        inicio = url + 8;
    } else if (strncmp(url, "http://", 7) == 0) {
        inicio = url + 7;
    } else {
        snprintf(erro, tamanho_erro, "esquema não suportado: %.200s", url);
        return -1;
    }

    const char *barra = strchr(inicio, '/');
    const char *fim_host = barra != NULL ? barra : inicio + strlen(inicio);

    char host[256];
    char porta[8] = "80";
    size_t tamanho_host = (size_t)(fim_host - inicio);

    const char *dois_pontos = memchr(inicio, ':', tamanho_host);
    if (dois_pontos != NULL) {
        tamanho_host = (size_t)(dois_pontos - inicio);
        snprintf(porta, sizeof porta, "%.7s", dois_pontos + 1);
    } else if (tls) {
        snprintf(porta, sizeof porta, "443");
    }

    if (tamanho_host >= sizeof host) {
        snprintf(erro, tamanho_erro, "endereço grande demais");
        return -1;
    }
    memcpy(host, inicio, tamanho_host);
    host[tamanho_host] = '\0';

    const char *caminho = barra != NULL ? barra : "/";

    Conexao conexao;
    if (conexao_abrir(&conexao, host, porta, tls) != 0) {
        snprintf(erro, tamanho_erro, "não foi possível conectar em %s:%s", host, porta);
        return -1;
    }

    char requisicao[1024];
    int usado = snprintf(requisicao, sizeof requisicao,
                         "GET %s HTTP/1.1\r\n"
                         "Host: %s\r\n"
                         "User-Agent: bopac/BoLinux\r\n"
                         "Accept: */*\r\n"
                         "Connection: close\r\n",
                         caminho, host);
    if (deslocamento > 0 && usado > 0 && (size_t)usado < sizeof requisicao)
        usado += snprintf(requisicao + usado, sizeof requisicao - (size_t)usado,
                          "Range: bytes=%llu-\r\n", deslocamento);
    if (usado > 0 && (size_t)usado < sizeof requisicao)
        usado += snprintf(requisicao + usado, sizeof requisicao - (size_t)usado, "\r\n");
    if (usado < 0 || (size_t)usado >= sizeof requisicao ||
        conexao_escrever(&conexao, requisicao, (size_t)usado) != 0) {
        snprintf(erro, tamanho_erro, "falha ao enviar a requisição");
        conexao_fechar(&conexao);
        return -1;
    }

    char linha[1024];
    if (ler_linha(&conexao, linha, sizeof linha) < 0) {
        snprintf(erro, tamanho_erro, "resposta vazia");
        conexao_fechar(&conexao);
        return -1;
    }

    int status = 0;
    if (sscanf(linha, "HTTP/%*d.%*d %d", &status) != 1) {
        snprintf(erro, tamanho_erro, "resposta HTTP inválida");
        conexao_fechar(&conexao);
        return -1;
    }

    unsigned long long tamanho_conteudo = (unsigned long long)-1;
    int em_blocos = 0;
    char local[1024] = "";

    while (ler_linha(&conexao, linha, sizeof linha) > 0) {
        char *dois_pontos = strchr(linha, ':');
        if (dois_pontos == NULL)
            continue;
        *dois_pontos = '\0';

        char *valor = dois_pontos + 1;
        while (*valor == ' ')
            valor++;

        if (strcasecmp(linha, "Content-Length") == 0)
            tamanho_conteudo = strtoull(valor, NULL, 10);
        else if (strcasecmp(linha, "Transfer-Encoding") == 0 &&
                 strcasestr(valor, "chunked") != NULL)
            em_blocos = 1;
        else if (strcasecmp(linha, "Location") == 0)
            snprintf(local, sizeof local, "%s", valor);
    }

    /* Redirecionamento (o GitHub manda os arquivos para outro servidor). */
    if ((status == 301 || status == 302 || status == 303 ||
         status == 307 || status == 308) && local[0] != '\0' &&
        profundidade < MAXIMO_REDIRECIONAMENTOS) {

        char proxima[1024];

        if (strstr(local, "://") != NULL) {
            snprintf(proxima, sizeof proxima, "%s", local);
        } else if (local[0] == '/') {
            snprintf(proxima, sizeof proxima, "%s://%s%s",
                     tls ? "https" : "http", host, local);
        } else {
            /* Relativo ao diretório da URL atual. */
            char base[1024];
            snprintf(base, sizeof base, "%s", url);
            char *ultima = strrchr(base + (tls ? 8 : 7), '/');
            if (ultima != NULL)
                ultima[1] = '\0';
            else
                snprintf(base, sizeof base, "%s://%s/", tls ? "https" : "http", host);
            snprintf(proxima, sizeof proxima, "%s%s", base, local);
        }

        conexao_fechar(&conexao);
        return obter_interno(proxima, deslocamento, destino, contexto, erro, tamanho_erro,
                             profundidade + 1);
    }

    if ((status == 200 || status == 206) && destino != NULL) {
        int corpo;
        if (em_blocos)
            corpo = ler_blocos(&conexao, destino, contexto);
        else
            corpo = ler_corpo(&conexao, tamanho_conteudo, destino, contexto);

        if (corpo != 0) {
            snprintf(erro, tamanho_erro, "transferência interrompida");
            conexao_fechar(&conexao);
            return -1;
        }
    }

    conexao_fechar(&conexao);
    return status;
}

int rede_http_obter(const char *url, RedeDestino destino, void *contexto,
                    char *erro, size_t tamanho_erro)
{
    if (url == NULL || erro == NULL) {
        if (erro != NULL)
            snprintf(erro, tamanho_erro, "URL vazia");
        return -1;
    }

    erro[0] = '\0';
    return obter_interno(url, 0, destino, contexto, erro, tamanho_erro, 0);
}

/* Recebe o corpo em um arquivo já aberto. */
static size_t destino_em_arquivo(void *contexto, const void *dados, size_t tamanho)
{
    return fwrite(dados, 1, tamanho, (FILE *)contexto);
}

int rede_baixar_arquivo(const char *url, const char *caminho,
                        char *erro, size_t tamanho_erro)
{
    char parcial[1100];
    snprintf(parcial, sizeof parcial, "%s.parte", caminho);

    for (int tentativa = 1; tentativa <= 3; tentativa++) {
        struct stat info;
        unsigned long long existente = 0;

        if (stat(parcial, &info) == 0 && S_ISREG(info.st_mode))
            existente = (unsigned long long)info.st_size;

        FILE *arquivo = fopen(parcial, existente > 0 ? "ab" : "wb");
        if (arquivo == NULL) {
            snprintf(erro, tamanho_erro, "não foi possível gravar %s", parcial);
            return -1;
        }

        char erro_rede[256] = "";
        int status = obter_interno(url, existente, destino_em_arquivo, arquivo,
                                   erro_rede, sizeof erro_rede, 0);
        int sincronizou = fflush(arquivo) == 0;
        fclose(arquivo);

        if (!sincronizou) {
            snprintf(erro, tamanho_erro, "falha ao gravar %s", parcial);
            return -1;
        }

        /* O servidor ignorou a faixa: o parcial antigo não serve mais. */
        if (status == 200 && existente > 0) {
            remove(parcial);
            snprintf(erro, tamanho_erro, "retomada não aceita; recomeçando");
            continue;
        }

        if (status == 200 || status == 206 || (status == 416 && existente > 0)) {
            if (rename(parcial, caminho) != 0) {
                snprintf(erro, tamanho_erro, "não foi possível gravar %s", caminho);
                return -1;
            }
            return 0;
        }

        snprintf(erro, tamanho_erro, "%s",
                 erro_rede[0] != '\0' ? erro_rede : "transferência interrompida");
        sleep(1);
    }

    return -1;
}
