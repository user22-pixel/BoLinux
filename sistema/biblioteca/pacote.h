#ifndef PACOTE_H
#define PACOTE_H

/* BoLinux - pacotes .bop (libpacote.bib).
 *
 * Suporte do sistema ao formato de pacote do BoLinux:
 *
 *   "BOPAC1\n"       identificação
 *   4 bytes          tamanho do manifesto (big-endian)
 *   manifesto        seções [pacote] e [arquivo] (caminho/modo/tamanho/sha256)
 *   corpo            conteúdo dos arquivos, na ordem do manifesto
 *
 * O gerenciador de pacotes (BoLinux-Gerenciador-de-Pacotes) cria e
 * distribui os .bop; esta biblioteca permite ao sistema lê-los e
 * extraí-los com verificação de integridade.
 */

#include <stddef.h>

#define PACOTE_MAGIA "BOPAC1\n"
#define PACOTE_MAGIA_TAMANHO 7

/* Lê o manifesto de um pacote. Devolve o texto alocado (libere com free)
 * e o tamanho em "tamanho" (opcional). Retorna 0 em sucesso. */
int pacote_manifesto(const char *caminho, char **manifesto, size_t *tamanho);

/* Extrai o conteúdo do pacote sob "destino", conferindo o sha256 e o
 * tamanho de cada arquivo. Retorna 0 em sucesso; "erro" recebe o motivo
 * da falha. */
int pacote_extrair(const char *caminho, const char *destino,
                   char *erro, size_t tamanho_erro);

/* SHA-256 do BoLinux. */
void pacote_sha256(const void *dados, size_t tamanho, unsigned char saida[32]);
void pacote_sha256_hex(const unsigned char hash[32], char saida[65]);

/* SHA-256 de um arquivo (lido em blocos). 0 em sucesso. */
int pacote_sha256_arquivo(const char *caminho, unsigned char saida[32]);

/* Verifica a assinatura Ed25519 de "dados" com a chave pública em PEM.
 * 0 em sucesso; negativo se a assinatura não confere. */
int pacote_verificar_assinatura(const void *dados, size_t tamanho,
                                const unsigned char *assinatura,
                                size_t tamanho_assinatura,
                                const char *chave_publica_pem);

/* Resumo de um pacote lido de um índice. */
typedef struct {
    char nome[64];
    char versao[64];
    char build[32];
    char arquitetura[32];
    char data[32];
    char descricao[256];
    char caminho[512]; /* arquivo do pacote, relativo ao repositório */
    char sha256[65];
} PacoteResumo;

typedef void (*PacoteVisita)(void *contexto, const PacoteResumo *pacote);

/* Lê um índice (indice.bop) e visita cada pacote na ordem do arquivo.
 * Devolve o total visitado ou -1 em erro. */
int pacote_indice_visitar(const char *caminho, PacoteVisita visita, void *contexto);

/* Lê a data de geração (campo "gerado") de um índice. 0 em sucesso. */
int pacote_indice_gerado(const char *caminho, char *saida, size_t tamanho);

#endif
