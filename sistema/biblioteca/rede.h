#ifndef REDE_H
#define REDE_H

/* BoLinux - rede (librede.bib).
 *
 * Pilha TCP/IP do sistema: endereço local, resolução de nomes e cliente
 * HTTP simples sobre TCP. A configuração do endereço é feita pelo kernel
 * no boot (ip=dhcp); esta biblioteca cuida da parte de espaço de usuário.
 *
 * HTTPS ainda não é suportado: depende de uma pilha TLS, que o BoLinux
 * ainda não tem. O servidor de nomes fica em /configuracoes/rede.
 */

#include <stddef.h>

/* Recebe pedaços do corpo de uma resposta HTTP. */
typedef size_t (*RedeDestino)(void *contexto, const void *dados, size_t tamanho);

/* Endereço IPv4 da primeira interface ativa (fora do loopback).
 * Devolve 0 em sucesso. */
int rede_ip_local(char *saida, size_t tamanho);

/* Resolve um nome para IPv4 usando o servidor de /configuracoes/rede.
 * Se "nome" já for um endereço IPv4, ele é copiado. Devolve 0 em sucesso. */
int rede_resolver(const char *nome, char *saida, size_t tamanho);

/* Abre uma conexão TCP com host:porta. Devolve o descritor ou -1. */
int rede_conectar(const char *host, const char *porta);

/* GET HTTP (sem TLS). O corpo é entregue ao destino (pode ser NULL).
 * Devolve o status HTTP (200, 206, 304, 404...) ou -1 em falha. */
int rede_http_obter(const char *url, RedeDestino destino, void *contexto,
                    char *erro, size_t tamanho_erro);

/* Baixa "url" para "caminho", retomando de "<caminho>.parte" (Range) e
 * tentando de novo em falhas. O arquivo só aparece em "caminho" quando
 * está completo. Devolve 0 em sucesso. */
int rede_baixar_arquivo(const char *url, const char *caminho,
                        char *erro, size_t tamanho_erro);

#endif
